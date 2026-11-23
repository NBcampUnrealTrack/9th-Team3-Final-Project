// Explicit opt-in real game renderer + Slate checks. Never accesses production profiles.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightEquipmentData.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"

struct FKnightMaintenanceCorrectionsCapture : TSharedFromThis<FKnightMaintenanceCorrectionsCapture>
{
	TWeakObjectPtr<UGameInstance> Instance;
	FString Out, Report;
	int32 Step = 0, Failures = 0, Attempts = 0;
	double Next = 0, Deadline = 0;
	int64 BeforeMoney = 0;
	int32 BeforePoints = 0;
	bool Check(bool Pass, const TCHAR* What)
	{
		Report += FString::Printf(TEXT("%s %s\n"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		UE_LOG(LogTemp, Display, TEXT("MaintenanceCapture %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		if (!Pass) ++Failures;
		return Pass;
	}
	void Capture(const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }
	void Key(FKey Key)
	{
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0));
	}
	void Click(UWidget* Widget)
	{
		const FVector2D P = Widget->GetCachedGeometry().GetAbsolutePosition() + Widget->GetCachedGeometry().GetAbsoluteSize() * .5;
		TSet<FKey> Down; Down.Add(EKeys::LeftMouseButton);
		FPointerEvent Press(0, P, P, Down, EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Press);
		FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, Press);
		FPointerEvent Release(0, P, P, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Release);
		FSlateApplication::Get().ProcessMouseButtonUpEvent(Release);
	}
	bool Finish()
	{
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false); return false;
	}
	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Instance.IsValid() || Now > Deadline) { Check(false, *FString::Printf(TEXT("timeout step=%d"), Step)); return Finish(); }
		if (Now < Next || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* World = Instance->GetWorld(); if (!World) return true;
		auto* Saves = Instance->GetSubsystem<UknightSaveSubsystem>();
		auto* Progress = Instance->GetSubsystem<UknightProgressionSubsystem>();
		auto* Flow = Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		if (!Saves || !Progress || !Flow || Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		TArray<UUserWidget*> Menus; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Menus, UKnightMainMenuWidget::StaticClass(), false);
		auto* Menu = Menus.IsEmpty() ? nullptr : Cast<UKnightMainMenuWidget>(Menus[0]);
		auto* UI = Menu ? Menu->MaintenanceWidget.Get() : nullptr;
		const auto* Recipe = LoadObject<UknightCraftRecipeDefinition>(nullptr, TEXT("/Game/Knight/Data/Equipment/Janyeol/Recipes/DA_Recipe_Equipment_Janyeol_Weapon"));
		const auto* Weapon = Recipe ? Cast<UknightWeaponItemDefinition>(Recipe->Result) : nullptr;
		if (!Recipe || !Weapon) { Check(false, TEXT("real recipe loads")); return Finish(); }
		if (Step > 1 && !Menu) return true;
		if (Step > 2 && (!UI || UI->IsTransitionActive())) return true;
		auto* Data = Saves->GetSaveGame();
		switch (Step)
		{
		case 0:
			if (Saves->DoesSlotExist(TEXT("Visual"))) { Check(false, TEXT("requires fresh isolated Visual profile")); return Finish(); }
			Saves->SelectSlot(TEXT("Visual")); Data = Saves->GetSaveGame(); Data->Money = 999999;
			Data->bHasTutorialProgressData = true;
			Data->TutorialProgress = EKnightTutorialProgress::Completed;
			if (!Recipe->RequiredCompletedQuestId.IsNone()) Data->CompletedQuestIds.Add(Recipe->RequiredCompletedQuestId);
			for (const auto& Cost : Recipe->Costs) Data->ItemCounts.Add(Cost.Item->GetPrimaryAssetId(), 99);
			Saves->RequestSave(); break;
		case 1: if (!Flow->RequestOpenMainMenu()) return true; break;
		case 2: Menu->ShowPage(EKnightMainMenuPage::Maintenance); Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting); break;
		case 3:
			UI->SetSlot(Recipe->Result->SlotTag, false);
			for (UKnightMaintenanceEntryWidget* Row : UI->Entries) if (Row->GetRecipe() == Recipe) UI->SelectEntry(Row);
			UI->RequestExecute(); break;
		case 4:
			Check(UI->Panel_Confirm->IsVisible(), TEXT("craft confirm opens"));
			Check(!Menu->GetWidgetFromName(TEXT("Button_Back"))->IsVisible(), TEXT("sibling menu footer hidden behind dialog"));
			Check(CastChecked<UImage>(UI->WidgetTree->FindWidget(TEXT("Img_ConfirmDim")))->GetColorAndOpacity().Equals(FLinearColor(0.f, 0.f, 0.f, .30f)),
				TEXT("actual full-screen image is black at 30 percent opacity"));
			Capture(TEXT("01_CraftConfirm.png")); break;
		case 5:
			Click(UI->Btn_Head); // Behind the modal: an actual Slate hit test must not reach this button.
			Check(UI->Slot == Recipe->Result->SlotTag && UI->Panel_Confirm->IsVisible(), TEXT("black shield blocks underlying Slate clicks"));
			Click(UI->Btn_ConfirmCancel); break;
		case 6:
			Check(!UI->Panel_Confirm->IsVisible(), TEXT("mouse cancel removes confirmation and black shield"));
			Check(Menu->GetWidgetFromName(TEXT("Button_Back"))->IsVisible(), TEXT("sibling menu footer restored after close"));
			UI->RequestExecute(); break;
		case 7: Key(EKeys::Escape); break;
		case 8:
			Check(!UI->Panel_Confirm->IsVisible() && Menu->GetCurrentPage() == EKnightMainMenuPage::Maintenance, TEXT("real Slate Esc closes only dialog"));
			UI->RequestExecute(); break;
		case 9: Click(UI->Btn_ConfirmOk); Click(UI->Btn_ConfirmOk); break;
		case 10:
			Check(UI->IsCraftResultOpen() && Progress->GetItemCount(Weapon) == 1, TEXT("confirm creates exactly one item and result modal"));
			Check(UI->WidgetTree->FindWidget(TEXT("CraftResultBackdrop"))->GetCachedGeometry().GetAbsoluteSize().Equals(
				UI->GetCachedGeometry().GetAbsoluteSize(), 1.), TEXT("result shield actually fills the full screen"));
			Capture(TEXT("02_CraftResult.png")); break;
		case 11: Click(UI->CraftResultEquip); break;
		case 12:
			Check(!UI->IsCraftResultOpen() && Progress->GetEquippedPart(Weapon->SlotTag) == Weapon, TEXT("equip result closes shield and equips crafted weapon"));
			UI->SetCategory(2, true); UI->SelectEquipmentSlot(Weapon->SlotTag); UI->OpenEquipmentPicker(); break;
		case 13: Capture(TEXT("03_EquipmentPicker.png")); break;
		case 14: Click(UI->Btn_ConfirmCancel); break;
		case 15:
			Check(!UI->Panel_Confirm->IsVisible() && !UI->bEquipmentPickerOpen, TEXT("equipment cancel restores underlying screen"));
			Click(UI->Btn_Unequip); break;
		case 16:
			Check(!Progress->GetEquippedPart(Weapon->SlotTag) && Progress->GetItemCount(Weapon) == 1, TEXT("existing direct unequip keeps ownership"));
			UI->OpenEquipmentPicker(); break;
		case 17: Key(EKeys::Escape); break;
		case 18:
			Check(!UI->bEquipmentPickerOpen, TEXT("repeated equipment dialog Esc clears shield"));
			Data->ItemUpgradeLevels.Add(Weapon->GetPrimaryAssetId(), 10); Data->WeaponUpgradeBonusPoints.Reset();
			UI->Open(EKnightMaintenanceDestination::Enhancement); UI->OpenEnhancementWeapon(Weapon->GetPrimaryAssetId());
			Capture(TEXT("04_BeforeEnhancement.png")); break;
		case 19:
			BeforePoints = Data->WeaponUpgradeBonusPoints.FindRef(Weapon->GetPrimaryAssetId()); BeforeMoney = Data->Money;
			Click(UI->UpgradeButton); ++Attempts; break;
		case 20: Click(UI->Btn_ConfirmOk); Click(UI->Btn_ConfirmOk); break;
		case 21:
		{
			Check(Data->Money == BeforeMoney - Weapon->UpgradeSteps[10].MoneyCost, TEXT("rapid UI clicks charge exactly one attempt"));
			if (Data->WeaponUpgradeBonusPoints.FindRef(Weapon->GetPrimaryAssetId()) <= BeforePoints && Attempts < 30)
			{
				Data->ItemUpgradeLevels.Add(Weapon->GetPrimaryAssetId(), 10); UI->RebuildEnhancementTarget(); Step = 19; Next = Now + 2; return true;
			}
			Check(Data->WeaponUpgradeBonusPoints.FindRef(Weapon->GetPrimaryAssetId()) > BeforePoints, TEXT("actual UI probability roll failed and accrued bonus"));
			FKnightWeaponUpgradeQuote Quote; Progress->GetWeaponUpgradeQuote(Weapon, Quote);
			Report += FString::Printf(TEXT("Probability base=%.1f%% bonus=%dpp effective=%.1f%%\n"), Quote.BaseSuccessChance * 100.,
				Data->WeaponUpgradeBonusPoints.FindRef(Weapon->GetPrimaryAssetId()), Quote.EffectiveSuccessChance * 100.);
			FNumberFormattingOptions Percent; Percent.MinimumFractionalDigits = 1; Percent.MaximumFractionalDigits = 1;
			Check(UI->UpgradeChance->GetText().EqualTo(FText::AsPercent(Quote.EffectiveSuccessChance, &Percent)), TEXT("displayed probability equals next actual roll quote after failure"));
			Check(UI->UpgradeResult->GetVisibility() == ESlateVisibility::Collapsed, TEXT("failure explanation and its space are collapsed"));
			Capture(TEXT("04_EnhancementAfterFailure.png")); break;
		}
		case 22: UI->Close(); UI->Open(EKnightMaintenanceDestination::Enhancement); UI->OpenEnhancementWeapon(Weapon->GetPrimaryAssetId()); break;
		case 23: Capture(TEXT("05_ReopenedEnhancement.png")); break;
		case 24: return Finish();
		}
		++Step; Next = Now + 2.5; return true;
	}
};
static FAutoConsoleCommandWithWorldAndArgs MaintenanceCorrectionCaptureCommand(
	TEXT("knight.UI.CaptureMaintenanceCorrections"), TEXT("Requires isolated MaintenanceBonusTest UserDir and output directory."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString UserDir;
		if (!World || Args.Num() != 1 || !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir)
			|| !UserDir.Contains(TEXT("MaintenanceBonusTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("MaintenanceBonusTest"))) return;
		auto Run = MakeShared<FKnightMaintenanceCorrectionsCapture>(); Run->Instance = World->GetGameInstance(); Run->Out = Args[0];
		Run->Deadline = FPlatformTime::Seconds() + 240; Run->Next = FPlatformTime::Seconds() + 5;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }));
	}));
#endif
