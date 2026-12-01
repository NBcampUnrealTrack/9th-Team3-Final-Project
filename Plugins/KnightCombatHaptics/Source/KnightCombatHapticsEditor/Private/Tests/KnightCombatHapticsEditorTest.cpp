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
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Text/STextBlock.h"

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

	// All scratch packages belong exclusively to this run.
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString ScratchPath = TEXT("/Temp/Automation/") + Unique;
	const FString PackageName = ScratchPath + TEXT("/DA_Test");
	const FString ReloadName = ScratchPath + TEXT("/Reload/DA_Test");
	const FString Legacy31Name = ScratchPath + TEXT("/Legacy31/DA_Test");
	const FString Legacy43Name = ScratchPath + TEXT("/Legacy43/DA_Test");
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	const FString ReloadFilename = FPackageName::LongPackageNameToFilename(ReloadName, FPackageName::GetAssetPackageExtension());
	IFileManager& Files = IFileManager::Get();
	if (!TestTrue(TEXT("Scratch directory created"), Files.MakeDirectory(*FPaths::GetPath(ReloadFilename), true))) return false;
	ON_SCOPE_EXIT
	{
		// SavePackages queues normal asset validation on the next editor tick.
		AddCommand(new FFunctionLatentCommand([this, PackageName, ReloadName, Legacy31Name, Legacy43Name, ReadyFrame = GFrameCounter + 2]()
		{
			if (GFrameCounter < ReadyFrame) return false;
			IFileManager& Manager = IFileManager::Get();
			for (const FString& Name : {ReloadName, Legacy31Name, Legacy43Name, PackageName})
			{
				if (UPackage* SavedPackage = FindPackage(nullptr, *Name))
				{
					ResetLoaders(SavedPackage);
					if (UObject* Asset = FindObject<UKnightHapticProfile>(SavedPackage, TEXT("DA_Test"))) Asset->ClearFlags(RF_Standalone);
					SavedPackage->SetDirtyFlag(false);
				}
				const FString ScratchFile = FPackageName::LongPackageNameToFilename(Name, FPackageName::GetAssetPackageExtension());
				const FString Directory = FPaths::GetPath(ScratchFile);
				if (Manager.FileExists(*ScratchFile)) TestTrue(TEXT("Scratch asset removed"), Manager.Delete(*ScratchFile));
				if (Manager.DirectoryExists(*Directory)) TestTrue(TEXT("Scratch directory removed"), Manager.DeleteDirectory(*Directory, false, false));
			}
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
	using E = EKnightHapticEvent;
	const auto DistanceControls = FindTaggedWidget(Editor, "RockDistanceFalloff");
	const auto FullDistance = StaticCastSharedPtr<SSpinBox<float>>(FindTaggedWidget(Editor, FName(TEXT("최대 강도 거리 (m)"))));
	const auto Cutoff = StaticCastSharedPtr<SSpinBox<float>>(FindTaggedWidget(Editor, FName(TEXT("진동 종료 거리 (m)"))));
	const auto Examples = StaticCastSharedPtr<STextBlock>(FindTaggedWidget(Editor, "RockDistanceExamples"));
	if (!TestTrue(TEXT("Rock distance controls present"), DistanceControls && FullDistance && Cutoff && Examples)) return false;
	for (int32 Index = 0; Index < static_cast<int32>(E::Count); ++Index)
	{
		if (!Click(FName(*FString::Printf(TEXT("Select_%d"), Index)))) return false;
		TestEqual(TEXT("Selected expected profile entry"), static_cast<int32>(Editor->Selected), Index);
		TestTrue(TEXT("Cell offers its own preview"), FindTaggedWidget(Editor, FName(*FString::Printf(TEXT("Preview_%d"), Index))).IsValid());
		const bool bThrow = Editor->Selected == E::HeukgwanRockThrow;
		const bool bLeap = Editor->Selected == E::HeukgwanWindLeapRock;
		DistanceControls->UpdateAllAttributes();
		TestEqual(TEXT("Only the two rock landings expose distances"), DistanceControls->GetVisibility().IsVisible(), bThrow || bLeap);
		if (bThrow || bLeap)
		{
			Examples->UpdateAllAttributes();
			const FString DefaultLabels = Examples->GetText().ToString();
			for (int32 Meters : {6, 9, 12})
			{
				TestTrue(TEXT("Default distance example shown"), DefaultLabels.Contains(FText::AsNumber(Meters).ToString() + TEXT("m")));
			}
			FullDistance->SetValue(bThrow ? 6.f : 2.f, true);
			Cutoff->SetValue(bThrow ? 18.f : 10.f, true);
			Examples->UpdateAllAttributes();
			TestTrue(TEXT("Midpoint follows selected rock's draft"), Examples->GetText().ToString().Contains(
				FText::AsNumber(bThrow ? 12 : 6).ToString() + TEXT("m · 50%")));
			TestEqual(TEXT("Distance edits stay in the draft until save"), Scratch->Entries[Index].CutoffDistanceMeters, 15.f);
		}
	}

	auto Spin = StaticCastSharedPtr<SSpinBox<float>>(FindTaggedWidget(Editor, FName(TEXT("진동 강도"))));
	auto StartStrength = StaticCastSharedPtr<SSpinBox<float>>(FindTaggedWidget(Editor, FName(TEXT("짧은 해방 강도"))));
	const auto Pattern = FindTaggedWidget(Editor, "Pattern");
	const auto MinimumStrength = FindTaggedWidget(Editor, "MinimumStrength");
	const auto ImpactPreview = FindTaggedWidget(Editor, "ImpactChargePreview");
	if (!TestTrue(TEXT("Charge editing controls present"), Spin && StartStrength && Pattern && MinimumStrength && ImpactPreview)) return false;
	auto IsVisible = [](const TSharedPtr<SWidget>& Widget)
	{
		// The scratch widget is not attached to a window with a Slate paint pass.
		Widget->UpdateAllAttributes();
		return Widget->GetVisibility().IsVisible();
	};
	int32 NewEventIndex = 0;
	for (E Event : {E::ChargeHold1H, E::ChargeHold2H, E::ChargeFull1H, E::ChargeFull2H})
	{
		const int32 Index = static_cast<int32>(Event);
		if (!Click(FName(*FString::Printf(TEXT("Select_%d"), Index)))) return false;
		const bool bHold = FKnightCombatHaptics::IsChargeHold(Event);
		TestEqual(TEXT("Only full cue has a selectable pattern"), IsVisible(Pattern), !bHold);
		TestEqual(TEXT("Only hold has a ramp start"), IsVisible(MinimumStrength), bHold);
		TestFalse(TEXT("New charge phases do not use impact preview slider"), IsVisible(ImpactPreview));
		const float Strength = .50f + NewEventIndex++ * .05f;
		Spin->SetValue(Strength, true);
		if (bHold)
		{
			StartStrength->SetValue(Strength + .1f, true);
			TestEqual(TEXT("Ramp start stays within its end strength"), Editor->Current().MinStrength, Strength);
			StartStrength->SetValue(.08f, true);
		}
		TestEqual(TEXT("Selected new phase stores its strength"), Editor->Current().Strength, Strength);
		if (!Click(FName(*FString::Printf(TEXT("Preview_%d"), Index)))) return false;
		TestTrue(TEXT("Phase preview uses pad or reports unavailable"), Editor->Playback.IsValid() || Editor->PreviewStatus.ToString().Contains(TEXT("패드")));
		if (!Click("StopPreview")) return false;
	}

	const int32 Charge = static_cast<int32>(E::Charge2H);
	if (!Click(FName(*FString::Printf(TEXT("Select_%d"), Charge)))) return false;
	TestTrue(TEXT("Charge impact still has its own preview slider"), IsVisible(ImpactPreview));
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
	const auto& SavedThrow = Disk->Entries[static_cast<int32>(E::HeukgwanRockThrow)];
	const auto& SavedLeap = Disk->Entries[static_cast<int32>(E::HeukgwanWindLeapRock)];
	TestEqual(TEXT("Normal rock keeps its full-strength distance"), SavedThrow.FullStrengthDistanceMeters, 6.f);
	TestEqual(TEXT("Normal rock keeps its cutoff"), SavedThrow.CutoffDistanceMeters, 18.f);
	TestEqual(TEXT("Leap rock keeps its full-strength distance"), SavedLeap.FullStrengthDistanceMeters, 2.f);
	TestEqual(TEXT("Leap rock keeps its cutoff"), SavedLeap.CutoffDistanceMeters, 10.f);
	for (int32 Index = static_cast<int32>(E::ChargeHold1H); Index < static_cast<int32>(E::Count); ++Index)
	{
		TestTrue(TEXT("New phase roundtrips independently"), FKnightHapticSettings::StaticStruct()->CompareScriptStruct(
			&Disk->Entries[Index], &Editor->Draft[Index], 0));
	}
	ResetLoaders(Disk->GetOutermost());
	// Saved 31- and 43-entry profiles must retain their own overrides when missing entries get appended.
	const auto CurrentEntries = Scratch->Entries;
	const auto& Defaults = GetDefault<UKnightHapticProfile>()->Entries;
	for (const int32 LegacyCount : {31, 43})
	{
		const FString& LegacyName = LegacyCount == 31 ? Legacy31Name : Legacy43Name;
		const FString LegacyFilename = FPackageName::LongPackageNameToFilename(LegacyName, FPackageName::GetAssetPackageExtension());
		Scratch->Entries.SetNum(LegacyCount);
		Scratch->Entries.Last().Duration = .314f;
		const auto OldEntries = Scratch->Entries;
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSavedLegacy = Files.MakeDirectory(*FPaths::GetPath(LegacyFilename), true)
			&& UPackage::SavePackage(Package, Scratch, *LegacyFilename, Args);
		Scratch->Entries = CurrentEntries;
		if (!TestTrue(TEXT("Legacy profile written to disk"), bSavedLegacy)) return false;
		auto* Migrated = LoadObject<UKnightHapticProfile>(nullptr, *(LegacyName + TEXT(".DA_Test")));
		if (!TestNotNull(TEXT("Legacy profile loads"), Migrated)
			|| !TestEqual(TEXT("Legacy profile gains missing presets"), Migrated->Entries.Num(), Defaults.Num())) return false;
		for (int32 Index = 0; Index < Defaults.Num(); ++Index)
		{
			const auto& Expected = OldEntries.IsValidIndex(Index) ? OldEntries[Index] : Defaults[Index];
			TestTrue(FString::Printf(TEXT("Migration from %d keeps authored or default value for %d"), LegacyCount, Index),
				FKnightHapticSettings::StaticStruct()->CompareScriptStruct(&Migrated->Entries[Index], &Expected, 0));
		}
	}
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
