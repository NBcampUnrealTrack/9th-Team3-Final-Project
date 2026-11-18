// Opt-in integration check. Runs real menu/travel/save paths using isolated profiles only.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightPauseMenu.h"
#include "Screens/knightRaidResultScreen.h"
#include "Screens/knightConfirmModal.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "UnrealClient.h"
#include "knightPlayerController.h"

struct FKnightTutorialFlowCheck
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Out, Report;
	int32 Step = 0, Failures = 0, Checks = 0;
	double Next = 0, Deadline = 0;
	bool bRead = false;
	FVector PawnBefore = FVector::ZeroVector;
	int64 Money = 0;
	TMap<FPrimaryAssetId,int32> Items;
	void Check(bool Pass, const TCHAR* Label)
	{
		++Checks; Failures += !Pass;
		Report += FString::Printf(TEXT("%s %s\n"), Pass ? TEXT("PASS") : TEXT("FAIL"), Label);
		UE_LOG(LogTemp, Display, TEXT("TutorialFlowCheck %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), Label);
	}
	bool Finish()
	{
		Report += FString::Printf(TEXT("checks=%d failures=%d\n"), Checks, Failures);
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		UE_LOG(LogTemp, Display, TEXT("TutorialFlowCheck COMPLETE checks=%d failures=%d"), Checks, Failures);
		FPlatformMisc::RequestExit(false); return false;
	}
	void Capture(const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }
	void Click(UWidget* Widget)
	{
		if (!Widget) { Check(false,TEXT("click widget exists")); return; }
		const auto& G = Widget->GetCachedGeometry(); const FVector2D P = G.LocalToAbsolute(G.GetLocalSize() * .5);
		TSet<FKey> Down; Down.Add(EKeys::LeftMouseButton);
		FPointerEvent Press(0,P,P,Down,EKeys::LeftMouseButton,0,FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Press); FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,Press);
		FPointerEvent Release(0,P,P,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()); FSlateApplication::Get().ProcessMouseButtonUpEvent(Release);
	}
	template<typename T> T* Widget(UWorld* World)
	{
		TArray<UUserWidget*> Found; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Found,T::StaticClass(),false);
		for (auto* W : Found) if (W->IsVisible()) return Cast<T>(W);
		return nullptr;
	}
	void Gates(UKnightGameFlowSubsystem* Flow, bool Tutorial)
	{
		Check(GI->GetSubsystem<UknightProgressionSubsystem>()->IsMaintenanceUnlocked()==!Tutorial, TEXT("tutorial maintenance policy agrees with saved profile state"));
		FText Reason; const auto* Catalog = UKnightQuestSettings::LoadCatalog();
		TArray<FKnightStageDefinition> Stages; Flow->GetStageDefinitions(Stages);
		Check(Tutorial ? Stages.Num()==1 && Stages[0].StageId==KnightProgressionIds::TutorialStage
			: !Stages.ContainsByPredicate([](const auto& S){ return S.StageId==KnightProgressionIds::TutorialStage; }), TEXT("per-slot stage enumeration"));
		Check(Catalog->IsQuestVisibleForProfile(KnightProgressionIds::TutorialQuest,GI.Get())==Tutorial
			&& Catalog->CanSelectQuest(KnightProgressionIds::TutorialQuest,GI.Get(),Reason)==Tutorial
			&& Flow->CanLaunchStage(KnightProgressionIds::TutorialStage,Reason)==Tutorial, TEXT("tutorial visibility and authoritative quest/stage gates agree"));
		Check(Catalog->CanSelectQuest(TEXT("Quest_0001"),GI.Get(),Reason)==!Tutorial
			&& Flow->CanLaunchStage(TEXT("Stage_0001"),Reason)==!Tutorial, TEXT("first normal quest opens only after tutorial or for legacy"));
		const bool bClearedFirstNormal = GI->GetSubsystem<UknightProgressionSubsystem>()->IsQuestCompleted(KnightProgressionIds::JanyeolNormalQuest);
		Check(Catalog->CanSelectQuest(TEXT("Quest_0002"),GI.Get(),Reason) == (!Tutorial && bClearedFirstNormal),
			TEXT("next normal quest follows the saved first normal clear"));
	}
	void NoCombatChanges(UknightSaveGame* Save)
	{
		const auto* Catalog = UKnightQuestSettings::LoadCatalog();
		const auto* Tutorial = Catalog ? Catalog->FindQuest(KnightProgressionIds::TutorialQuest) : nullptr;
		const int64 Gold = Tutorial && Save->TutorialProgress == EKnightTutorialProgress::Completed ? Tutorial->MoneyReward : 0;
		Check(Save->Money==Money+Gold && Save->ItemCounts.OrderIndependentCompareEqual(Items)
			&& Save->StageRecords.IsEmpty() && Save->AppliedRaidRuns.IsEmpty() && Save->FirstDefeatedBossIds.IsEmpty()
			&& !Save->CompletedQuestIds.Contains(TEXT("Quest_0001")), TEXT("only normal tutorial completion pays quest gold; no items, boss counters or raid clear"));
	}
	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!GI.IsValid() || Now>Deadline) { Check(false,TEXT("runtime timeout")); return Finish(); }
		if (Now<Next || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* World=GI->GetWorld(); if (!World || !World->HasBegunPlay()) return true;
		auto* Flow=GI->GetSubsystem<UKnightGameFlowSubsystem>(); auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>();
		auto* Progress=GI->GetSubsystem<UknightProgressionSubsystem>(); auto* Run=GI->GetSubsystem<UknightRaidSubsystem>();
		if (Flow->IsTravelPending() || Saves->IsSaveInFlight()) return true;
		if (const auto* Loading=GI->GetSubsystem<ULoadingScreenManager>(); Loading && Loading->GetLoadingScreenDisplayStatus()) return true;
		auto* Menu=Widget<UKnightMainMenuWidget>(World); FText Reason;
		UE_LOG(LogTemp,Display,TEXT("TutorialFlowCheck step=%d world=%s"),Step,*World->GetName());
		if (bRead)
		{
			const TCHAR* Slots[]={TEXT("Completed"),TEXT("Skipped"),TEXT("Aborted"),TEXT("Legacy")};
			if (Step==0 && !Flow->RequestOpenMainMenu()) return true;
			if (Step>=1 && Step<=4)
			{
				Check(Saves->SelectSlot(Slots[Step-1]),TEXT("restart selects persisted isolated slot"));
				const auto Expected=Step==1?EKnightTutorialProgress::Completed:Step==2?EKnightTutorialProgress::Skipped:EKnightTutorialProgress::Incomplete;
				Check(Progress->GetTutorialProgress()==Expected && Progress->NeedsTutorialProgressMigration()==(Step==4),TEXT("restart preserves distinct outcome and legacy marker"));
				Gates(Flow,Step==3);
			}
			if (Step==5)
			{
				Check(Saves->SelectSlot(TEXT("Aborted")),TEXT("reopen persisted incomplete map"));
				if (!Menu) return true;
				Menu->ShowPage(EKnightMainMenuPage::Stage);
			}
			if (Step==6 && Menu) Menu->SelectQuest(KnightProgressionIds::TutorialQuest);
			if (Step==7 && Menu && Menu->QuestWidget)
			{
				auto* Button=Cast<UUserWidget>(Menu->QuestWidget->GetFocusButton());
				if (auto* Label=Button?Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Txt_Label"))):nullptr)
				{
					UE_LOG(LogTemp,Display,TEXT("TutorialFlowCheck label=%s opacity=%f visibility=%d color=%s position=%s size=%s"),*Label->GetText().ToString(),
						Label->GetRenderOpacity(),int(Label->GetVisibility()),*Label->GetColorAndOpacity().GetSpecifiedColor().ToString(),
						*Label->GetCachedGeometry().GetAbsolutePosition().ToString(),*Label->GetCachedGeometry().GetLocalSize().ToString());
				}
				Capture(TEXT("07_Restart_IncompleteMap.png"));
			}
			if (Step==8) return Finish();
			++Step; Next=Now+1; return true;
		}
		switch (Step)
		{
		case 0:
			Check(!Saves->HasSelectedSlot() && !Flow->SkipTutorial() && !Flow->CompleteTutorial(),TEXT("no active slot cannot finish or skip"));
			if (Saves->DoesSlotExist(TEXT("Completed"))) { Check(false,TEXT("fresh namespace required")); return Finish(); }
			Check(Saves->SelectSlot(TEXT("Completed")),TEXT("new isolated slot")); Saves->RequestSave(); break;
		case 1: Check(Flow->RequestOpenMainMenu(),TEXT("normal lobby entry")); break;
		case 2:
			if (!Menu) return true;
			Money=Saves->GetSaveGame()->Money; Items=Saves->GetSaveGame()->ItemCounts; Gates(Flow,true);
			Check(!Flow->SkipTutorial() && !Flow->CompleteTutorial(),TEXT("wrong map cannot finish or skip"));
			Check(!Flow->RequestStartQuest(TEXT("Quest_0001"),Reason) && !Flow->RequestStartStage(TEXT("Stage_0001")),TEXT("stale normal quest/direct stage deployment rejected"));
			Check(Menu->ShowPage(EKnightMainMenuPage::Stage),TEXT("open actual operation map")); break;
		case 3:
			if (!Menu) return true;
			Check(Menu->StageOrder.Num()==1 && Menu->QuestRegionById.Num()==1 && Menu->SelectQuest(KnightProgressionIds::TutorialQuest),TEXT("actual map contains only selectable tutorial")); break;
		case 4: Capture(TEXT("01_NewSlot_TutorialOnly.png")); break;
		case 5: if (!Menu || !Menu->QuestWidget) return true; Click(Menu->QuestWidget->GetFocusButton()); break;
		case 6:
		{
			if (!Flow->IsInTutorial()) return true;
			Check(World->GetAuthGameMode<AKnightTutorialGameMode>() && !World->GetAuthGameMode<AknightRaidGameMode>(),TEXT("Stage_0004 arrives in original L_Tutorial with non-raid GameMode"));
			int32 Monsters=0; for(TActorIterator<AknightMonsterCharacterBase> It(World);It;++It)++Monsters;
			FKnightQuestRunContext Context; FknightRaidResult Result;
			Check(Monsters==1 && !Run->GetCurrentRunId().IsValid() && !Run->GetActiveQuestRunContext(Context) && !Run->GetLastResult(Result),TEXT("one placed trainer, no raid run or automatic result"));
			auto* PC=GI->GetFirstLocalPlayerController(); APawn* Pawn=PC?PC->GetPawn().Get():nullptr;
			Check(Cast<ACharacter>(Pawn)!=nullptr && !PC->IsMoveInputIgnored(),TEXT("gameplay character spawned, possessed and input enabled"));
			if (Pawn) PawnBefore=Pawn->GetActorLocation();
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::W,FModifierKeysState(),0,false,0,0));
			Next=Now+.7; ++Step; return true;
		}
		case 7:
		{
			FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(EKeys::W,FModifierKeysState(),0,false,0,0));
			APawn* Pawn=GI->GetFirstLocalPlayerController()->GetPawn();
			Check(Pawn && FVector::Dist2D(PawnBefore,Pawn->GetActorLocation())>10,TEXT("injected W key moves actual possessed player"));
			Capture(TEXT("02_Tutorial_Player.png")); NoCombatChanges(Saves->GetSaveGame()); break;
		}
		case 8:
			Saves->DebugFailNextSaves(3);
			Check(Flow->CompleteTutorial(),TEXT("explicit completion endpoint starts staged save"));
			Check(!Flow->CompleteTutorial() && !Flow->SkipTutorial() && !Flow->RequestOpenMainMenu() && !Saves->SelectSlot(TEXT("Other")),TEXT("pending transaction rejects duplicate finish/travel/profile switch"));
			Check(!Progress->IsMaintenanceUnlocked() && !Progress->HasPassedTutorial() && !Progress->IsQuestCompleted(KnightProgressionIds::TutorialQuest),TEXT("live progress stays incomplete before save success")); break;
		case 9:
			Check(Saves->GetSaveGame()->Money == Money, TEXT("exhausted save retries discard the gold grant"));
			Check(Flow->IsInTutorial() && Progress->RequiresTutorial() && !Progress->IsMaintenanceUnlocked() && !Flow->IsTutorialOutcomePending()
				&& !Progress->IsQuestCompleted(KnightProgressionIds::TutorialQuest) && Saves->CanStartAtomicTransaction(),TEXT("exhausted save retries discard outcome, stay in map and permit retry"));
			Check(Flow->CompleteTutorial(),TEXT("retry normal completion endpoint accepted")); break;
		case 10:
			if (!Menu)
			{
				if (Widget<UknightRaidResultScreen>(World)) Flow->ConfirmTutorialResult();
				return true;
			}
			Check(Progress->GetTutorialProgress()==EKnightTutorialProgress::Completed && Progress->HasPassedTutorial()
				&& Progress->IsQuestCompleted(KnightProgressionIds::TutorialQuest),TEXT("saved Completed returns to lobby with consistent tutorial record"));
			NoCombatChanges(Saves->GetSaveGame()); Gates(Flow,false);
			Check(!Flow->RequestStartQuest(KnightProgressionIds::TutorialQuest,Reason) && !Flow->RequestStartStage(KnightProgressionIds::TutorialStage),TEXT("passed tutorial cannot reenter via stale quest or stage"));
			Menu->ShowPage(EKnightMainMenuPage::Stage); break;
		case 11: if (!Menu) return true; Menu->SelectQuest(TEXT("Quest_0001")); break;
		case 12:
			Check(Menu && !Menu->QuestRegionById.Contains(KnightProgressionIds::TutorialQuest),TEXT("tutorial removed from actual map after completion")); Capture(TEXT("03_Completed_NormalMap.png")); break;
		case 13: Check(Saves->SelectSlot(TEXT("Skipped")),TEXT("switch to fresh second slot")); Saves->RequestSave(); break;
		case 14:
			if (!Menu) return true;
			Gates(Flow,true); Check(Menu->QuestRegionById.Num()==1 && Menu->SelectQuest(KnightProgressionIds::TutorialQuest),TEXT("live profile switch rebuilds map without prior selection")); break;
		case 15: if (!Menu || !Menu->QuestWidget) return true; Click(Menu->QuestWidget->GetFocusButton()); break;
		case 16:
			if (!Flow->IsInTutorial()) return true;
			Check(IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"),*GLog,World),TEXT("registered Knight.SkipTutorial command executes"));
			Check(Flow->IsTutorialOutcomePending() && !Flow->SkipTutorial(),TEXT("skip accepted once, duplicate ignored")); break;
		case 17:
			if (!Menu) return true;
			Check(Progress->GetTutorialProgress()==EKnightTutorialProgress::Skipped && Progress->HasPassedTutorial()
				&& Progress->IsQuestCompleted(KnightProgressionIds::TutorialQuest),TEXT("saved Skipped returns to lobby without converting to Completed"));
			NoCombatChanges(Saves->GetSaveGame()); Gates(Flow,false); Menu->ShowPage(EKnightMainMenuPage::Stage); break;
		case 18: if (!Menu) return true; Menu->SelectQuest(TEXT("Quest_0001")); Capture(TEXT("04_Skipped_NormalMap.png")); break;
		case 19: Check(Saves->SelectSlot(TEXT("Aborted")),TEXT("fresh incomplete third slot")); Saves->RequestSave(); break;
		case 20: if (!Menu) return true; Menu->SelectQuest(KnightProgressionIds::TutorialQuest); break;
		case 21: if (!Menu || !Menu->QuestWidget) return true; Click(Menu->QuestWidget->GetFocusButton()); break;
		case 22:
			if (!Flow->IsInTutorial()) return true;
			if (auto* PC=Cast<AknightPlayerController>(GI->GetFirstLocalPlayerController()))
			{ Check(PC->PauseMenuRequestHandler.IsBound(),TEXT("gameplay pause route is bound")); PC->PauseMenuRequestHandler.ExecuteIfBound(); }
			else Check(false,TEXT("Knight player controller")); break;
		case 23:
		{
			auto* Pause=Widget<UknightPauseMenu>(World); Check(Pause!=nullptr,TEXT("existing pause menu opens in tutorial"));
			if (Pause) Click(Pause->GetWidgetFromName(TEXT("Btn_Abandon"))); break;
		}
		case 24:
		{
			auto* Confirm=Widget<UknightConfirmModal>(World); Check(Confirm!=nullptr,TEXT("existing leave confirmation opens"));
			if (Confirm) Confirm->Confirm(); break;
		}
		case 25:
			if (!Menu) return true;
			Check(Progress->RequiresTutorial() && !Progress->IsQuestCompleted(KnightProgressionIds::TutorialQuest) && !World->IsPaused(),TEXT("early return leaves incomplete progress and restores lobby input"));
			Gates(Flow,true); Menu->ShowPage(EKnightMainMenuPage::Stage); break;
		case 26: if (!Menu) return true; Check(Menu->SelectQuest(KnightProgressionIds::TutorialQuest),TEXT("aborted tutorial remains selectable")); Capture(TEXT("05_Aborted_TutorialOnly.png")); break;
		case 27: Check(Flow->RequestStartQuest(KnightProgressionIds::TutorialQuest,Reason),TEXT("incomplete tutorial reentry accepted")); break;
		case 28: if (!Flow->IsInTutorial()) return true; Check(Flow->RequestOpenMainMenu(),TEXT("second early return uses same lobby path")); break;
		case 29:
			if (!Menu) return true;
			Check(Saves->DoesSlotExist(TEXT("Legacy")) && Saves->SelectSlot(TEXT("Legacy")),TEXT("load real pre-Phase1 save fixture")); break;
		case 30:
			Check(Progress->NeedsTutorialProgressMigration() && !Progress->HasPassedTutorial() && !Progress->RequiresTutorial(),TEXT("legacy incomplete is not treated as a new tutorial profile"));
			Gates(Flow,false); Check(!Flow->SkipTutorial() && !Flow->CompleteTutorial(),TEXT("legacy progress cannot be implicitly completed"));
			if (!Menu) return true; Menu->ShowPage(EKnightMainMenuPage::Stage); Saves->RequestSave(); break;
		case 31: if (!Menu) return true; Menu->SelectQuest(TEXT("Quest_0001")); Capture(TEXT("06_Legacy_NormalMap.png")); break;
		case 32:
			Check(Saves->SelectSlot(TEXT("Completed")) && Progress->GetTutorialProgress()==EKnightTutorialProgress::Completed,TEXT("completed slot reload stays completed")); break;
		case 33:
			Check(Saves->SelectSlot(TEXT("Skipped")) && Progress->GetTutorialProgress()==EKnightTutorialProgress::Skipped,TEXT("skipped slot reload stays skipped")); break;
		case 34: return Finish();
		}
		++Step; Next=Now+2.5; return true;
	}
};
static FAutoConsoleCommandWithWorldAndArgs TutorialFlowCheckCommand(TEXT("knight.TutorialFlowCheck"),TEXT("Isolated real tutorial flow. Args: output folder, optional Read."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World)
	{
		FString UserDir, Namespace;
		if (!World || Args.IsEmpty() || !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir) || !UserDir.Contains(TEXT("TutorialFlowTest"))
			|| !FPaths::ProjectSavedDir().Contains(TEXT("TutorialFlowTest")) || !FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)
			|| !(Namespace.StartsWith(TEXT("TutorialPhase2")) || Namespace.StartsWith(TEXT("TutorialPhase3")))) return;
		auto Test=MakeShared<FKnightTutorialFlowCheck>(); Test->GI=World->GetGameInstance(); Test->Out=Args[0]; Test->bRead=Args.Num()>1 && Args[1]==TEXT("Read");
		Test->Deadline=FPlatformTime::Seconds()+900; Test->Next=FPlatformTime::Seconds()+5;
		IFileManager::Get().MakeDirectory(*Test->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float DT){return Test->Tick(DT);}));
	}));
#endif
