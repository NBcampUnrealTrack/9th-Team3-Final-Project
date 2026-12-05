// Opt-in real-renderer/Slate checks using isolated profiles only. No production save access.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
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
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidSubsystem.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"

struct FKnightCraftUnlockCapture : TSharedFromThis<FKnightCraftUnlockCapture>
{
	TWeakObjectPtr<UGameInstance> Instance;
	FString Out, Report;
	int32 Step = 0, Failures = 0;
	double Next = 0, Deadline = 0;
	bool Check(bool Pass, const TCHAR* What)
	{
		Report += FString::Printf(TEXT("%s %s\n"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		UE_LOG(LogTemp, Display, TEXT("CraftUnlockCapture %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
		if (!Pass) ++Failures; return Pass;
	}
	void Capture(const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }
	void Click(UWidget* Widget)
	{
		const FVector2D P = Widget->GetCachedGeometry().GetAbsolutePosition() + Widget->GetCachedGeometry().GetAbsoluteSize() * .5;
		TSet<FKey> Down; Down.Add(EKeys::LeftMouseButton);
		FPointerEvent Press(0, P, P, Down, EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Press); FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, Press);
		FPointerEvent Release(0, P, P, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState());
		FSlateApplication::Get().ProcessMouseButtonUpEvent(Release);
	}
	bool Finish()
	{
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false); return false;
	}
	void VerifyRows(UKnightMaintenanceWidget* UI, UknightProgressionSubsystem* Progress)
	{
		Check(!UI->Entries.IsEmpty(), TEXT("actual recipe rows present"));
		for (UKnightMaintenanceEntryWidget* Row : UI->Entries)
		{
			// The starting weapon is an inspectable row without a crafting recipe.
			const bool Locked = Row->GetRecipe() && !Progress->IsCraftRecipeUnlocked(Row->GetRecipe());
			const UknightPartItemDefinition* Part = Row->GetPart();
			if (Part && Part->SlotTag == knightGameplayTags::Equipment_Slot_Weapon)
			{
				const UImage* Icon = Cast<UImage>(Row->GetWidgetFromName(TEXT("Img_Icon")));
				Check(Icon && Part->Icon.IsValid() && Icon->GetBrush().GetResourceObject() == Part->Icon.Get(),
					TEXT("weapon row displays the item icon"));
			}
			auto* Shade = Cast<UImage>(Row->GetWidgetFromName(TEXT("CraftLockShade")));
			auto* Label = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("Txt_State")));
			Check(Shade && Shade->IsVisible() == Locked && Label && (Label->GetText().ToString() == TEXT("미해금")) == Locked,
				TEXT("row shade and short label match active profile quest record"));
			Check(Row->GetIsEnabled() && !Row->GetLocked(), TEXT("locked recipe row remains selectable"));
			if (Locked && Shade)
			{
				Check(Shade->GetVisibility() == ESlateVisibility::HitTestInvisible
					&& Shade->GetCachedGeometry().GetLocalSize().X <= Row->GetCachedGeometry().GetLocalSize().X + 1,
					TEXT("shade is non-interactive and confined to row"));
			}
		}
	}
	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Instance.IsValid() || Now > Deadline) { Check(false, TEXT("bounded runtime check timeout")); return Finish(); }
		if (Now < Next || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* World = Instance->GetWorld(); if (!World) return true;
		auto* Saves = Instance->GetSubsystem<UknightSaveSubsystem>();
		auto* Progress = Instance->GetSubsystem<UknightProgressionSubsystem>();
		auto* Flow = Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		if (!Saves || !Progress || !Flow || Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		TArray<UUserWidget*> Menus; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Menus, UKnightMainMenuWidget::StaticClass(), false);
		auto* Menu = Menus.IsEmpty() ? nullptr : Cast<UKnightMainMenuWidget>(Menus[0]);
		auto* UI = Menu ? Menu->MaintenanceWidget.Get() : nullptr;
		if (Step > 1 && !Menu) return true;
		if (Step > 2 && (!UI || UI->IsTransitionActive())) return true;
		auto Clear = [&](FName QuestId)
		{
			const auto* Quest = UKnightQuestSettings::LoadCatalog()->FindQuest(QuestId);
			auto* Raid = Instance->GetSubsystem<UknightRaidSubsystem>(); FknightRaidResult Result;
			Result.RunId = Raid->BeginRun(Quest->StageId, Quest->QuestId, Quest->BossId, Quest->Difficulty, Saves->GetActiveSlotId());
			Result.StageId = Quest->StageId; Result.bSuccess = true; Result.ElapsedTime = 60;
			Check(Raid->RecordResult(Result), TEXT("confirmed result drives existing progression/UI notification")); Raid->EndRun();
		};
		switch (Step)
		{
		case 0:
			if (Saves->DoesSlotExist(TEXT("Visual"))) { Check(false, TEXT("fresh isolated profile required")); return Finish(); }
			if (!Check(Saves->SelectSlot(TEXT("Visual")), TEXT("select isolated profile"))) return Finish();
			Saves->GetSaveGame()->TutorialProgress = EKnightTutorialProgress::Completed;
			Saves->GetSaveGame()->Money = 999999;
			for (const UknightCraftRecipeDefinition* Recipe : UknightEquipmentSettings::LoadCatalog()->Recipes)
				if (Recipe) for (const auto& Cost : Recipe->Costs) Saves->GetSaveGame()->ItemCounts.Add(Cost.Item->GetPrimaryAssetId(), 99);
			Saves->RequestSave(); break;
		case 1: if (!Flow->RequestOpenMainMenu()) return true; break;
		case 2: Menu->ShowPage(EKnightMainMenuPage::Maintenance); Menu->OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting); break;
		case 3: UI->SetSlot(knightGameplayTags::Equipment_Slot_Weapon, false); break;
		case 4: if (UI->Entries.Num() < 3) { Check(false, TEXT("three boss weapon rows")); return Finish(); } Click(UI->Entries[1]); break;
		case 5:
		{
			VerifyRows(UI, Progress);
			Check(UI->SelectedPart && UI->SelectedRecipe && UI->Btn_Execute->GetLocked(), TEXT("locked item selected for details; craft action locked"));
			const auto Before = Saves->GetSaveGame()->ItemCounts; const int64 Money = Progress->GetMoney();
			Click(UI->Btn_Execute); UI->HandleConfirmKey(); UI->RequestExecute();
			Check(!UI->HasOpenDialog() && Before.OrderIndependentCompareEqual(Saves->GetSaveGame()->ItemCounts) && Money == Progress->GetMoney(),
				TEXT("mouse/Enter/repeated execute on locked selection produce no dialog, item or charge"));
			Capture(TEXT("01_AllLocked.png")); break;
		}
		case 6: Clear(TEXT("Quest_0001")); break;
		case 7: VerifyRows(UI, Progress); Capture(TEXT("02_JanyeolUnlocked.png")); break;
		case 8: Clear(TEXT("Quest_0002")); break;
		case 9:
			VerifyRows(UI, Progress);
			Check(UI->SelectedRecipe && !UI->Btn_Execute->GetLocked(), TEXT("existing selected item unlocks in place"));
			Check(!UI->Txt_Status || UI->Txt_Status->GetText().IsEmpty(), TEXT("old rejected-click notice clears on unlock"));
			Capture(TEXT("03_JanhyangUnlocked.png")); break;
		case 10: Clear(TEXT("Quest_0003")); break;
		case 11: VerifyRows(UI, Progress); Capture(TEXT("04_AllUnlocked.png")); UI->RequestExecute(); break;
		case 12: Check(UI->HasOpenDialog(), TEXT("unlocked craft follows original confirmation flow")); UI->HandleBack(); UI->SetSlot(knightGameplayTags::Equipment_Slot_Torso, false); break;
		case 13: VerifyRows(UI, Progress); Capture(TEXT("05_ArmorVariants.png")); break;
		case 14:
			if (!Check(!Saves->DoesSlotExist(TEXT("Other")) && Saves->SelectSlot(TEXT("Other")), TEXT("select fresh comparison profile"))) return Finish();
			Saves->GetSaveGame()->TutorialProgress = EKnightTutorialProgress::Completed;
			Saves->RequestSave();
			Check(!UI->bMaintenanceOpen, TEXT("profile switch closes the previous maintenance screen"));
			if (!Check(UI->Open(EKnightMaintenanceDestination::Crafting), TEXT("reopen crafting for the comparison profile"))) return Finish();
			UI->SetSlot(knightGameplayTags::Equipment_Slot_Torso, false);
			break;
		case 15: VerifyRows(UI, Progress); Check(!UI->SelectedRecipe, TEXT("profile switch clears stale recipe selection")); Capture(TEXT("06_OtherProfileLocked.png")); break;
		case 16: Saves->SelectSlot(TEXT("Visual")); UI->Close(); UI->Open(EKnightMaintenanceDestination::Crafting); UI->SetSlot(knightGameplayTags::Equipment_Slot_Weapon, false); break;
		case 17: VerifyRows(UI, Progress); Capture(TEXT("07_Reopened.png")); break;
		case 18: return Finish();
		}
		++Step; Next = Now + 2.5; return true;
	}
};
static FAutoConsoleCommandWithWorldAndArgs CraftUnlockCaptureCommand(
	TEXT("knight.UI.CaptureCraftUnlock"), TEXT("Requires fresh CraftUnlockTest UserDir; argument is capture directory."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString UserDir;
		if (!World || Args.Num() != 1 || !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir)
			|| !UserDir.Contains(TEXT("CraftUnlockTest")) || !FPaths::ProjectSavedDir().Contains(TEXT("CraftUnlockTest"))) return;
		auto Run = MakeShared<FKnightCraftUnlockCapture>(); Run->Instance = World->GetGameInstance(); Run->Out = Args[0];
		Run->Deadline = FPlatformTime::Seconds() + 240; Run->Next = FPlatformTime::Seconds() + 5;
		IFileManager::Get().MakeDirectory(*Run->Out, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }));
	}));
#endif
