// Explicit opt-in real game renderer + Slate checks. Never accesses production profiles.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/HorizontalBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightEquipmentData.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Quest/KnightProgressionIds.h"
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
	bool bResultFeedback = false;
	bool bClickedCraftResultEquip = false;
	FKnightWeaponUpgradeQuote BeforeUpgrade;
	FText BeforeSocketEffect;
	float BeforeScroll = 0.f;
	bool FrameFlashed(UCommonButtonBase* Button) const
	{
		auto* Frame = Button ? Button->GetSingleMaterialStyleMID() : nullptr;
		return Frame && FMath::IsNearlyEqual(Frame->K2_GetScalarParameterValue(TEXT("FrameHighlight")), 1.f);
	}
	bool HasFocus(UWidget* Widget) const { return Widget && (Widget->HasAnyUserFocus() || Widget->HasFocusedDescendants()); }
	bool HasValuePulse(UKnightMaintenanceWidget* UI, UTextBlock* Text) const
	{
		return UI->ResultValuePulses.ContainsByPredicate([Text](const auto& Pulse) { return Pulse.Text.Get() == Text; });
	}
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
	bool CheckResults(double Now, UKnightMainMenuWidget* Menu, UKnightMaintenanceWidget* UI,
		UknightProgressionSubsystem* Progress, UknightSaveGame* Data, const UknightCraftRecipeDefinition* Recipe,
		const UknightWeaponItemDefinition* Weapon, const UknightSocketItemDefinition* Socket)
	{
		const FPrimaryAssetId WeaponId = Weapon->GetPrimaryAssetId();
		auto CraftRow = [UI, Recipe]() -> UKnightMaintenanceEntryWidget*
		{
			for (UKnightMaintenanceEntryWidget* Row : UI->Entries) if (Row->GetRecipe() == Recipe) return Row;
			return nullptr;
		};
		auto DisplayChance = [](float Chance)
		{
			FNumberFormattingOptions Percent;
			Percent.MinimumFractionalDigits = Percent.MaximumFractionalDigits = 1;
			return FText::AsPercent(Chance, &Percent);
		};
		switch (Step)
		{
		case 3:
			UI->SetSlot(Weapon->SlotTag, false);
			UI->SelectEntry(CraftRow());
			Check(UI->SelectedRecipe == Recipe, TEXT("real recipe selected"));
			break;
		case 4: Click(UI->Btn_Execute); break;
		case 5:
			Check(!UI->HasOpenDialog() && UI->ResultValuePulses.IsEmpty() && Progress->GetItemCount(Weapon) == 0,
				TEXT("insufficient materials give no item, dialog or result highlight"));
			for (const auto& Cost : Recipe->Costs) Data->ItemCounts.Add(Cost.Item->GetPrimaryAssetId(), 99);
			UI->RefreshCraftingAfterTransaction();
			// The fixture has three weapons. Give those rows enough space to exercise a nonzero scroll offset.
			for (UKnightMaintenanceEntryWidget* Row : UI->Entries)
				if (auto* ScrollSlot = Cast<UScrollBoxSlot>(Row->Slot))
					ScrollSlot->SetPadding(FMargin(0.f, 80.f, 10.f, 170.f));
			UI->List_Items->SetScrollOffset(24.f);
			break;
		case 6:
			BeforeScroll = UI->List_Items->GetScrollOffset();
			Check(BeforeScroll > 1.f, TEXT("craft fixture scrolled to a nonzero offset"));
			Click(UI->Btn_Execute); break;
		case 7:
			Check(UI->Panel_Confirm->IsVisible(), TEXT("craft confirmation receives Slate click"));
			Click(UI->Btn_ConfirmCancel);
			Check(Progress->GetItemCount(Weapon) == 0 && UI->ResultValuePulses.IsEmpty()
				&& Progress->GetItemCount(Recipe->Costs[0].Item) == 99 && HasFocus(CraftRow()),
				TEXT("cancel leaves counts, feedback, and initiating focus unchanged"));
			break;
		case 8: Click(UI->Btn_Execute); break;
		case 9:
		{
			Click(UI->Btn_ConfirmOk); Click(UI->Btn_ConfirmOk);
			Check(UI->IsCraftResultOpen() && Progress->GetItemCount(Weapon) == 1, TEXT("rapid confirm creates exactly one weapon"));
			TArray<FText> Expected{FText::FromString(TEXT("0 → 1"))};
			for (const auto& Cost : Recipe->Costs)
			{
				const int32 Actual = Progress->GetItemCount(Cost.Item);
				Check(Actual == 99 - Cost.Count, TEXT("actual material count charged once"));
				Expected.Add(FText::Format(FText::FromString(TEXT("{0} → {1}")), 99, Actual));
			}
			Check(UI->CraftResultChanges->GetChildrenCount() == Expected.Num() && UI->ResultValuePulses.Num() == Expected.Num(),
				TEXT("exactly the changed quantity rows pulse"));
			for (int32 Index = 0; Index < UI->CraftResultChanges->GetChildrenCount() && Index < Expected.Num(); ++Index)
			{
				auto* Row = Cast<UHorizontalBox>(UI->CraftResultChanges->GetChildAt(Index));
				auto* Quantity = Row ? Cast<UTextBlock>(Row->GetChildAt(1)) : nullptr;
				Check(Quantity && Quantity->GetText().EqualTo(Expected[Index]) && HasValuePulse(UI, Quantity),
					TEXT("quantity displayed equals actual before and after"));
				Report += Expected[Index].ToString() + LINE_TERMINATOR;
			}
			Capture(TEXT("01_CraftQuantities.png"));
			break;
		}
		case 10:
			if (!bClickedCraftResultEquip)
			{
				Click(UI->CraftResultEquip);
				bClickedCraftResultEquip = true;
				Next = Now + .1;
				return true;
			}
			Check(Progress->GetEquippedPart(Weapon->SlotTag) == Weapon && !UI->IsCraftResultOpen(),
				TEXT("craft result equip commits and closes existing result dialog"));
			Check(HasFocus(CraftRow()), TEXT("craft result restores original recipe focus"));
			Report += FString::Printf(TEXT("Craft scroll %.1f -> %.1f\n"), BeforeScroll, UI->List_Items->GetScrollOffset());
			Check(FMath::IsNearlyEqual(UI->List_Items->GetScrollOffset(), BeforeScroll, 1.f),
				TEXT("craft result preserves nonzero scroll after layout"));
			UI->SetCategory(2, true);
			UI->SelectEquipmentSlot(Weapon->SlotTag);
			break;
		case 11:
			Click(UI->Btn_Unequip);
			Check(!Progress->GetEquippedPart(Weapon->SlotTag) && FrameFlashed(UI->EquipmentSlotButtons[0])
				&& UI->StatCurrentTexts[2]->GetText().ToString() == TEXT("—"),
				TEXT("equipment unequip refreshes the changed slot and pulses its frame"));
			break;
		case 12: UI->OpenEquipmentPicker(); break;
		case 13:
			for (int32 Index = 0; Index < UI->EquipmentPickerParts.Num(); ++Index)
				if (UI->EquipmentPickerParts[Index] == Weapon) { Click(UI->EquipmentPickerButtons[Index]); break; }
			break;
		case 14:
		{
			Click(UI->Btn_ConfirmOk);
			FNumberFormattingOptions Signed;
			Signed.AlwaysSign = true;
			Check(Progress->GetEquippedPart(Weapon->SlotTag) == Weapon && FrameFlashed(UI->EquipmentSlotButtons[0])
				&& UI->Txt_PartName->GetText().EqualTo(Weapon->DisplayName)
				&& UI->StatCurrentTexts[2]->GetText().EqualTo(FText::AsNumber(FMath::RoundToInt(Weapon->GetWeaponAttackAtLevel(0)), &Signed)),
				TEXT("equipment picker refreshes displayed attack and pulses the changed slot"));
			Capture(TEXT("02_EquipmentEquipped.png")); break;
		}
		case 15: Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Sockets); break;
		case 16: Click(UI->SocketSlotButtons[0]); break;
		case 17:
			BeforeSocketEffect = UI->SocketEffectsText->GetText();
			for (int32 Index = 0; Index < UI->SocketCandidateIds.Num(); ++Index)
				if (UI->SocketCandidateIds[Index] == Socket->GetPrimaryAssetId()) { Click(UI->SocketCandidateButtons[Index]); break; }
			break;
		case 18: Click(UI->SocketEquipButton); break;
		case 19:
			Click(UI->Btn_ConfirmOk);
			Check(Progress->GetEquippedSocketItem(0) == Socket && Progress->GetRepairKitCapacityBonus() == FMath::RoundToInt(Socket->EffectValue)
				&& UI->SocketEffectsText->GetText().ToString().Contains(TEXT("+") + FString::FromInt(Progress->GetRepairKitCapacityBonus()))
				&& FrameFlashed(UI->SocketSlotButtons[0]) && !FrameFlashed(UI->SocketSlotButtons[1]),
				TEXT("socket equip refreshes effect and pulses only the updated slot"));
			Capture(TEXT("03_SocketEquipped.png")); break;
		case 20: Click(UI->SocketUnequipButton); break;
		case 21:
			Click(UI->Btn_ConfirmOk);
			Check(!Progress->GetEquippedSocketItem(0) && Progress->GetRepairKitCapacityBonus() == 0
				&& UI->SocketEffectsText->GetText().EqualTo(BeforeSocketEffect) && FrameFlashed(UI->SocketSlotButtons[0]),
				TEXT("socket unequip restores empty-slot effect and pulses the slot"));
			break;
		case 22: Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Enhancement); break;
		case 23: UI->OpenEnhancementWeapon(WeaponId); break;
		case 24:
			Progress->GetWeaponUpgradeQuote(Weapon, BeforeUpgrade);
			BeforeMoney = Data->Money;
			Check(FMath::IsNearlyEqual(BeforeUpgrade.EffectiveSuccessChance, 1.0), TEXT("success fixture uses the authored guaranteed roll"));
			Key(EKeys::Enter);
			Check(!UI->HasOpenDialog() && Data->Money == BeforeMoney, TEXT("confirm on the selected weapon row does not spend resources"));
			break;
		case 25:
		{
			Click(UI->UpgradeButton);
			const auto* Saves = Instance->GetSubsystem<UknightSaveSubsystem>();
			Check(Saves->IsSaveInFlight() && Data->Money == BeforeMoney - BeforeUpgrade.MoneyCost && !UI->HasOpenDialog(),
				TEXT("one Upgrade click starts a save and deducts cost immediately without a dialog"));
			Click(UI->UpgradeButton); Click(UI->UpgradeButton);
			Check(Data->Money == BeforeMoney - BeforeUpgrade.MoneyCost,
				TEXT("rapid Upgrade clicks during the pending save do not charge again"));
			FKnightWeaponUpgradeQuote After;
			Progress->GetWeaponUpgradeQuote(Weapon, After);
			auto* Level = UI->EnhancementTargetButton
				? Cast<UTextBlock>(UI->EnhancementTargetButton->GetWidgetFromName(TEXT("Txt_State"))) : nullptr;
			Check(After.CurrentLevel == BeforeUpgrade.CurrentLevel + 1 && After.CurrentWeaponAttack > BeforeUpgrade.CurrentWeaponAttack
				&& UI->UpgradeAttack->GetText().EqualTo(FText::AsNumber(After.CurrentWeaponAttack))
				&& Level && Level->GetText().ToString() == TEXT("+") + FString::FromInt(After.CurrentLevel)
				&& HasValuePulse(UI, Level) && HasValuePulse(UI, UI->UpgradeAttack)
				&& !HasValuePulse(UI, UI->UpgradeChance), TEXT("upgrade success highlights actual changed level and attack"));
			Report += FString::Printf(TEXT("Level %d -> %d, attack %.2f -> %.2f\n"), BeforeUpgrade.CurrentLevel, After.CurrentLevel,
				BeforeUpgrade.CurrentWeaponAttack, After.CurrentWeaponAttack);
			Capture(TEXT("04_UpgradeSuccess.png")); break;
		}
		case 26:
			// Set only the fixture level and roll outcome. Input still goes through the live button and transaction.
			Data->ItemUpgradeLevels.Add(WeaponId, 10);
			UI->RefreshEnhancementDetails();
			Progress->GetWeaponUpgradeQuote(Weapon, BeforeUpgrade);
			BeforeMoney = Data->Money;
			Progress->SetDebugNextWeaponUpgradeOutcome(0);
			UI->EnhancementTargetButton->SetFocus();
			Key(EKeys::Right);
			Check(HasFocus(UI->UpgradeButton) && UI->bEnhancementBarsSucceeded,
				TEXT("keyboard can reach Upgrade while previous result still plays"));
			break;
		case 27:
		{
			Key(EKeys::Enter);
			FKnightWeaponUpgradeQuote After;
			Progress->GetWeaponUpgradeQuote(Weapon, After);
			Check(After.CurrentLevel == BeforeUpgrade.CurrentLevel && Data->Money == BeforeMoney - BeforeUpgrade.MoneyCost
				&& After.EffectiveSuccessChance > BeforeUpgrade.EffectiveSuccessChance
				&& UI->UpgradeChance->GetText().EqualTo(DisplayChance(After.EffectiveSuccessChance))
				&& UI->ResultValuePulses.Num() == 1 && HasValuePulse(UI, UI->UpgradeChance) && !UI->HasOpenDialog(),
				TEXT("keyboard activation runs the existing failure path and highlights only the increased chance"));
			Report += FString::Printf(TEXT("Failed level %d, chance %.1f%% -> %.1f%%\n"), After.CurrentLevel,
				BeforeUpgrade.EffectiveSuccessChance * 100., After.EffectiveSuccessChance * 100.);
			Capture(TEXT("05_UpgradeFailChance.png")); break;
		}
		case 28:
			if (UI->bEnhancementBarsSucceeded || UI->EnhancementBarPhase != UKnightMaintenanceWidget::EEnhancementBarPhase::Failure)
				return true;
			Capture(TEXT("06_ExistingUpgradeFailure.png")); break;
		case 29:
			if (!UI->ResultValuePulses.IsEmpty()) return true;
			Data->ItemUpgradeLevels.Add(WeaponId, 9);
			Progress->GetWeaponUpgradeQuote(Weapon, BeforeUpgrade);
			if (!Check(BeforeUpgrade.GateMaterial != nullptr, TEXT("+9 fixture has the authored gate material"))) return Finish();
			Data->ItemCounts.Remove(BeforeUpgrade.GateMaterial->GetPrimaryAssetId());
			UI->RefreshEnhancementDetails();
			break;
		case 30:
		{
			BeforeMoney = Data->Money;
			Progress->GetWeaponUpgradeQuote(Weapon, BeforeUpgrade);
			Check(UI->UpgradeButton->GetLocked() && BeforeUpgrade.Availability == EKnightWeaponUpgradeAvailability::MissingMaterial
				&& UI->UpgradeGate->GetText().EqualTo(BeforeUpgrade.GateMaterial->DisplayName)
				&& UI->UpgradeGateCount->IsVisible(),
				TEXT("missing gate material locks Upgrade and its requirement remains visible"));
			Click(UI->UpgradeButton);
			Check(Data->Money == BeforeMoney && Progress->GetUpgradeLevel(Weapon) == 9 && !UI->HasOpenDialog(),
				TEXT("a click with missing material does not spend money or change level"));
			Data->ItemCounts.Add(BeforeUpgrade.GateMaterial->GetPrimaryAssetId(), BeforeUpgrade.GateMaterialNeeded);
			Data->Money = 0;
			UI->RefreshEnhancementDetails();
			break;
		}
		case 31:
			Progress->GetWeaponUpgradeQuote(Weapon, BeforeUpgrade);
			Check(UI->UpgradeButton->GetLocked() && BeforeUpgrade.Availability == EKnightWeaponUpgradeAvailability::InsufficientMoney
				&& UI->UpgradeMoney->GetText().ToString().Contains(FText::AsNumber(BeforeUpgrade.MoneyCost).ToString())
				&& UI->UpgradeChance->GetText().EqualTo(DisplayChance(BeforeUpgrade.EffectiveSuccessChance)),
				TEXT("insufficient funds lock Upgrade while cost and success rate stay visible"));
			Click(UI->UpgradeButton);
			Check(Data->Money == 0 && Progress->GetUpgradeLevel(Weapon) == 9 && !UI->HasOpenDialog()
				&& Progress->GetItemCount(BeforeUpgrade.GateMaterial) == BeforeUpgrade.GateMaterialNeeded,
				TEXT("a click with insufficient funds does not spend material or change level"));
			return Finish();
		}
		++Step; Next = Now + .15; return true;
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
		const auto* Socket = bResultFeedback ? LoadObject<UknightSocketItemDefinition>(nullptr,
			TEXT("/Game/Knight/Items/Sockets/DA_Socket_RepairExpansion")) : nullptr;
		if (bResultFeedback && !Socket) { Check(false, TEXT("real socket loads")); return Finish(); }
		if (bResultFeedback && Step >= 3) return CheckResults(Now, Menu, UI, Progress, Data, Recipe, Weapon, Socket);
		switch (Step)
		{
		case 0:
			if (Saves->DoesSlotExist(TEXT("Visual"))) { Check(false, TEXT("requires fresh isolated Visual profile")); return Finish(); }
			Saves->SelectSlot(TEXT("Visual")); Data = Saves->GetSaveGame(); Data->Money = 999999;
			Data->bHasTutorialProgressData = true;
			Data->TutorialProgress = EKnightTutorialProgress::Completed;
			if (!Recipe->RequiredCompletedQuestId.IsNone()) Data->CompletedQuestIds.Add(Recipe->RequiredCompletedQuestId);
			for (const auto& Cost : Recipe->Costs) Data->ItemCounts.Add(Cost.Item->GetPrimaryAssetId(), 99);
			if (bResultFeedback)
			{
				Data->CompletedQuestIds.Add(KnightProgressionIds::JanyeolNormalQuest);
				Data->UnlockedSharedSocketSlots = 2;
				Data->ItemCounts.Add(Socket->GetPrimaryAssetId(), 1);
				Data->ItemCounts.Remove(Recipe->Costs[0].Item->GetPrimaryAssetId());
			}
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
			Click(UI->UpgradeButton); Click(UI->UpgradeButton); ++Attempts; break;
		case 20: Check(!UI->HasOpenDialog(), TEXT("direct upgrade has no confirmation dialog")); break;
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
		if (!World || !Args.IsValidIndex(0) || !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir)
			|| !UserDir.Contains(TEXT("MaintenanceBonusTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("MaintenanceBonusTest"))) return;
		auto Run = MakeShared<FKnightMaintenanceCorrectionsCapture>(); Run->Instance = World->GetGameInstance(); Run->Out = Args[0];
		Run->bResultFeedback = Args.IsValidIndex(1) && Args[1] == TEXT("ResultFeedback");
		Run->Deadline = FPlatformTime::Seconds() + 240; Run->Next = FPlatformTime::Seconds() + 5;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }));
	}));
#endif
