#include "SKnightCombatHaptics.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolMenus.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnightCombatHapticsEditorWorkflow, "Knight.Combat.Haptics.EditorWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
	TSharedPtr<SWidget> FindTaggedWidget(const TSharedRef<SWidget>& Root, const FName Tag)
	{
		if (Root->GetTag() == Tag) return Root;
		FChildren* Children = Root->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (TSharedPtr<SWidget> Found = FindTaggedWidget(Children->GetChildAt(Index), Tag)) return Found;
		}
		return nullptr;
	}
}

bool FKnightCombatHapticsEditorWorkflow::RunTest(const FString&)
{
	if (!TestTrue(TEXT("Slate editor initialized"), FSlateApplication::IsInitialized())) return false;
	const FName TabId(TEXT("KnightCombatHaptics"));
	UToolMenu* Tools = UToolMenus::Get()->FindMenu("LevelEditor.MainMenu.Tools");
	FToolMenuSection* Section = Tools ? Tools->FindSection("Knight") : nullptr;
	FToolMenuEntry* Entry = Section ? Section->FindEntry("OpenKnightCombatHaptics") : nullptr;
	if (!TestNotNull(TEXT("Tools / Knight / 전투 진동 has an entry"), Entry)) return false;
	auto TabManager = FGlobalTabmanager::Get();
	if (!TabManager->FindExistingLiveTab(TabId))
	{
		if (!TestTrue(TEXT("Menu action executed"), Entry->TryExecuteToolUIAction(FToolMenuContext()))) return false;
		TSharedPtr<SDockTab> LiveTab = TabManager->FindExistingLiveTab(TabId);
		if (!TestTrue(TEXT("Menu opened the editor tab"), LiveTab.IsValid())) return false;
		TestTrue(TEXT("Tab has the profile save button"), FindTaggedWidget(LiveTab->GetContent(), "SaveProfile").IsValid());
		LiveTab->RequestCloseTab();
	}

	// Both saved copies belong exclusively to this run. Keep all production packages and open user tabs intact.
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString ScratchPath = TEXT("/Temp/Automation/") + Unique;
	const FString PackageName = ScratchPath + TEXT("/DA_Test");
	const FString ReloadName = ScratchPath + TEXT("/Reload/DA_Test");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	const FString ReloadFilename = FPackageName::LongPackageNameToFilename(ReloadName, FPackageName::GetAssetPackageExtension());
	IFileManager& Files = IFileManager::Get();
	if (!TestTrue(TEXT("Scratch directory created"), Files.MakeDirectory(*FPaths::GetPath(ReloadFilename), true))) return false;
	ON_SCOPE_EXIT
	{
		// SavePackages queues normal asset validation on the next editor tick.
		AddCommand(new FFunctionLatentCommand([this, PackageName, ReloadName, Filename, ReloadFilename, ReadyFrame = GFrameCounter + 2]()
		{
			if (GFrameCounter < ReadyFrame) return false;
			for (const FString& Name : {PackageName, ReloadName})
			{
				if (UPackage* SavedPackage = FindPackage(nullptr, *Name))
				{
					ResetLoaders(SavedPackage);
					if (UObject* Asset = FindObject<UKnightHapticProfile>(SavedPackage, TEXT("DA_Test"))) Asset->ClearFlags(RF_Standalone);
					SavedPackage->SetDirtyFlag(false);
				}
			}
			IFileManager& Manager = IFileManager::Get();
			TestTrue(TEXT("Reload copy removed"), Manager.Delete(*ReloadFilename));
			TestTrue(TEXT("Scratch asset removed"), Manager.Delete(*Filename));
			TestTrue(TEXT("Reload directory removed"), Manager.DeleteDirectory(*FPaths::GetPath(ReloadFilename), false, false));
			TestTrue(TEXT("Scratch directory removed"), Manager.DeleteDirectory(*FPaths::GetPath(Filename), false, false));
			return true;
		}));
	};
	UPackage* Package = CreatePackage(*PackageName);
	UKnightHapticProfile* Scratch = NewObject<UKnightHapticProfile>(Package, TEXT("DA_Test"), RF_Public | RF_Standalone);
	const auto Editor = SNew(SKnightCombatHaptics).EditingProfile(Scratch);
	auto Click = [this, &Editor](FName Tag)
	{
		const TSharedPtr<SWidget> Found = FindTaggedWidget(Editor, Tag);
		if (!TestTrue(FString::Printf(TEXT("Button %s exists"), *Tag.ToString()), Found.IsValid())) return false;
		StaticCastSharedPtr<SButton>(Found)->SimulateClick();
		return true;
	};
	for (int32 Index = 0; Index < static_cast<int32>(EKnightHapticEvent::Count); ++Index)
	{
		if (!Click(FName(*FString::Printf(TEXT("Select_%d"), Index)))) return false;
		TestEqual(TEXT("Selected expected profile entry"), static_cast<int32>(Editor->Selected), Index);
		TestTrue(TEXT("Cell offers its own preview"), FindTaggedWidget(Editor, FName(*FString::Printf(TEXT("Preview_%d"), Index))).IsValid());
	}

	const int32 Charge = static_cast<int32>(EKnightHapticEvent::Charge2H);
	if (!Click(FName(*FString::Printf(TEXT("Select_%d"), Charge)))) return false;
	auto Spin = StaticCastSharedPtr<SSpinBox<float>>(FindTaggedWidget(Editor, FName(TEXT("진동 강도"))));
	if (!TestTrue(TEXT("Strength control present"), Spin.IsValid())) return false;
	const float Original = Scratch->Entries[Charge].Strength;
	constexpr float Edited = 0.517f;
	Spin->SetValue(Edited, true);
	TestTrue(TEXT("Edit marks draft dirty"), Editor->IsDirty());
	TestEqual(TEXT("Profile untouched until save"), Scratch->Entries[Charge].Strength, Original);
	if (!Click("SaveProfile")) return false;
	TestEqual(TEXT("Save applies edited strength"), Scratch->Entries[Charge].Strength, Edited);
	TestFalse(TEXT("Save clears draft dirty state"), Editor->IsDirty());
	if (!TestTrue(TEXT("Profile package written to scratch directory"), Files.FileExists(*Filename))) return false;
	// A second package name forces the loader to read bytes from disk instead of returning the first UObject.
	if (!TestTrue(TEXT("Saved package available for independent reload"), Files.Copy(*ReloadFilename, *Filename) == COPY_OK)) return false;
	auto* Disk = LoadObject<UKnightHapticProfile>(nullptr, *(ReloadName + TEXT(".DA_Test")));
	if (!TestNotNull(TEXT("Saved package reloads"), Disk)) return false;
	TestEqual(TEXT("Reloaded profile contains the edited strength"), Disk->Entries[Charge].Strength, Edited);
	ResetLoaders(Disk->GetOutermost());
	Scratch->Entries[Charge].Strength = Original;
	if (!Click("ReloadProfile")) return false;
	TestEqual(TEXT("Reload button refreshes the draft from the profile"), Editor->Current().Strength, Original);
	TestFalse(TEXT("Reloaded draft is clean"), Editor->IsDirty());

	if (!Click(FName(*FString::Printf(TEXT("Preview_%d"), Charge)))) return false;
	TestTrue(TEXT("Preview either routes to a detected pad or reports its unavailable state"),
		Editor->Playback.IsValid() || Editor->PreviewStatus.ToString().Contains(TEXT("패드")));
	if (!Click("StopPreview")) return false;
	TestFalse(TEXT("Stop releases preview effect"), Editor->PreviewEffect.IsValid());
	TestFalse(TEXT("Stop unregisters ticker"), Editor->Ticker.IsValid());
	return true;
}

#endif
