// Opt-in real-world/Slate check. Fixtures and save failure injection are editor-only and isolated.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightItemDefinitions.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidSubsystem.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameMode.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"

struct FKnightTutorialSocketCheck
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Out, Report;
	int32 Step = 0, Checks = 0, Failures = 0;
	bool bRead = false;
	double Next = 0, Deadline = 0;
	TFunction<void()> AfterCapture;
	TArray<TStrongObjectPtr<UObject>> LoadedAssets;
	const UknightSocketItemDefinition* Repair = nullptr;
	const UknightSocketItemDefinition* Attack = nullptr;
	const UknightSocketItemDefinition* Charge = nullptr;
	const UKnightQuestDefinition* First = nullptr;
	const UKnightQuestDefinition* Other = nullptr;
	const UKnightQuestDefinition* Hard = nullptr;
	FVector Camera;
	int64 Money = 0;
	TMap<FPrimaryAssetId,int32> Items;
	void Check(bool Pass, const TCHAR* Label)
	{
		++Checks; Failures += !Pass;
		Report += FString::Printf(TEXT("%s %s\n"), Pass ? TEXT("PASS") : TEXT("FAIL"), Label);
		UE_LOG(LogTemp, Display, TEXT("TutorialSocketCheck %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), Label);
	}
	bool Finish()
	{
		Report += FString::Printf(TEXT("checks=%d failures=%d\n"), Checks, Failures);
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false); return false;
	}
	void Capture(const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(Out / Name, true, false); }
	void Key(FKey K)
	{
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
	}
	void Click(UWidget* W)
	{
		if (!W) { Check(false,TEXT("click target exists")); return; }
		const auto& G = W->GetCachedGeometry(); const FVector2D P = G.LocalToAbsolute(G.GetLocalSize()*.5);
		TSet<FKey> Down; Down.Add(EKeys::LeftMouseButton);
		FPointerEvent Press(0,P,P,Down,EKeys::LeftMouseButton,0,FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(Press);
		FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,Press);
		FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,P,P,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
	}
	UKnightMainMenuWidget* Menu(UWorld* World)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World,Found,UKnightMainMenuWidget::StaticClass(),false);
		for (auto* W : Found) if (W->IsVisible()) return Cast<UKnightMainMenuWidget>(W);
		return nullptr;
	}
	void Policy(bool Maintenance, bool Sockets)
	{
		auto* P = GI->GetSubsystem<UknightProgressionSubsystem>();
		Check(P->IsMaintenanceUnlocked()==Maintenance && P->IsSocketUnlocked()==Sockets,TEXT("profile maintenance/socket policy matches expected matrix"));
	}
	void SeedOwnedSocketFixture()
	{
		auto* S = GI->GetSubsystem<UknightSaveSubsystem>(); auto* V = S->GetSaveGame();
		V->Money=12345; V->UnlockedSharedSocketSlots=1;
		V->ItemCounts.Add(Repair->GetPrimaryAssetId(),2); V->ItemCounts.Add(Attack->GetPrimaryAssetId(),2);
		V->ItemCounts.Add(Charge->GetPrimaryAssetId(),2);
		V->EquippedSocketItems={Repair->GetPrimaryAssetId()}; S->RequestSave();
	}
	void RejectMutations()
	{
		auto* S = GI->GetSubsystem<UknightSaveSubsystem>(); auto* P = GI->GetSubsystem<UknightProgressionSubsystem>();
		auto* V = S->GetSaveGame(); const auto BeforeItems=V->ItemCounts; const auto BeforeEquip=V->EquippedSocketItems;
		const int64 BeforeMoney=V->Money; const float Effect=P->GetSocketEffectTotal(Repair->Effect);
		Check(!P->EquipSocketItem(0,Attack) && !P->EquipSocketItem(1,Repair) && !P->UnequipSocketItem(0),TEXT("locked direct equip/replace/unequip rejected"));
		Check(V->ItemCounts.OrderIndependentCompareEqual(BeforeItems) && V->EquippedSocketItems==BeforeEquip && V->Money==BeforeMoney,TEXT("rejection preserves all inventory, socket assignments, money"));
		Check(P->GetSocketEffectTotal(Repair->Effect)==Effect && P->GetEquippedSocketItem(0)==Repair,TEXT("preexisting locked assignment and its effect remain restored"));
	}
	void MenuLock(UKnightMainMenuWidget* M, bool Unlocked)
	{
		Check(M->MaintenanceSocketsButton && M->MaintenanceSocketsButton->IsVisible()
			&& M->MaintenanceSocketsButton->GetIsEnabled()==Unlocked,TEXT("socket choice stays visible with correct input gate"));
		Check(M->SocketAccessLock && M->SocketAccessLock->IsVisible()==!Unlocked
			&& M->SocketAccessLockLabel && M->SocketAccessLockLabel->IsVisible()==!Unlocked,TEXT("local black shade and short lock label track current slot"));
		Check(M->MaintenanceCraftingButton->GetIsEnabled() && M->MaintenanceEnhancementButton->GetIsEnabled(),TEXT("crafting and enhancement choices remain available"));
	}
	void Settle(const UKnightQuestDefinition* Q, bool Success, EknightRaidFailReason Reason=EknightRaidFailReason::None)
	{
		auto* R = GI->GetSubsystem<UknightRaidSubsystem>(); auto* S = GI->GetSubsystem<UknightSaveSubsystem>();
		FknightRaidResult Result;
		Result.RunId=R->BeginRun(Q->StageId,Q->QuestId,Q->BossId,Q->Difficulty,S->GetActiveSlotId());
		Result.StageId=Q->StageId; Result.bSuccess=Success; Result.FailReason=Reason; Result.ElapsedTime=180.f;
		Check(R->RecordResult(Result),TEXT("existing RaidSubsystem result delegates execute actual quest settlement"));
		Check(!R->RecordResult(Result),TEXT("duplicate run settlement rejected")); R->EndRun();
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();
		if (!GI.IsValid() || Now>Deadline) { Check(false,TEXT("runtime timeout")); return Finish(); }
		if (Now<Next || FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* World=GI->GetWorld(); if (!World || !World->HasBegunPlay()) return true;
		auto* Flow=GI->GetSubsystem<UKnightGameFlowSubsystem>(); auto* S=GI->GetSubsystem<UknightSaveSubsystem>();
		auto* P=GI->GetSubsystem<UknightProgressionSubsystem>();
		if (Flow->IsTravelPending() || S->IsSaveInFlight()) return true;
		if (auto* Loading=GI->GetSubsystem<ULoadingScreenManager>(); Loading && Loading->GetLoadingScreenDisplayStatus()) return true;
		auto* M=Menu(World);
		if (AfterCapture) { auto Action=MoveTemp(AfterCapture); Action(); Next=Now+1; return true; }
		if (Step>0 && !M && (bRead || (Step!=29 && Step!=30))) return true;
		UE_LOG(LogTemp,Display,TEXT("TutorialSocketCheck step=%d read=%d world=%s"),Step,bRead,*World->GetName());
		if (Step==0)
		{
			Repair=LoadObject<UknightSocketItemDefinition>(nullptr,TEXT("/Game/Knight/Items/Sockets/DA_Socket_RepairExpansion"));
			Attack=LoadObject<UknightSocketItemDefinition>(nullptr,TEXT("/Game/Knight/Items/Sockets/DA_Socket_AttackEfficiency"));
			Charge=LoadObject<UknightSocketItemDefinition>(nullptr,TEXT("/Game/Knight/Items/Sockets/DA_Socket_ChargeAssist"));
			const auto* Catalog=UKnightQuestSettings::LoadCatalog();
			First=Catalog ? Catalog->FindQuest(KnightProgressionIds::JanyeolNormalQuest) : nullptr;
			Other=Catalog ? Catalog->FindQuest(TEXT("Quest_0002")) : nullptr;
			if (Catalog && First) for (const UKnightQuestDefinition* Q : Catalog->Quests)
				if (Q && Q->BossId==First->BossId && Q->BossDefinition==First->BossDefinition && Q->Difficulty==EKnightQuestDifficulty::Hard) Hard=Q;
			FText Reason; FKnightStageDefinition Stage;
			Check(First && First->GetPathName()==TEXT("/Game/Knight/Data/Quests/DA_Quest_Janyeol_Normal.DA_Quest_Janyeol_Normal")
				&& First->BossId==TEXT("Janyeol") && First->Difficulty==EKnightQuestDifficulty::Normal
				&& First->Objective==EKnightQuestObjective::DefeatBoss && First->HasValidConfiguration(Reason)
				&& First->PrerequisiteQuestIds.IsEmpty() && First->StageId==TEXT("Stage_0001")
				&& Flow->FindStageDefinition(First->StageId,Stage),TEXT("registered first Janyeol normal quest identity, difficulty and stage verified from loaded assets"));
			const auto* Raid=Stage.RaidDefinition.LoadSynchronous();
			Check(Raid && First && Raid->TargetMonster==First->BossDefinition
				&& Stage.GameplayMap.ToSoftObjectPath().GetLongPackageName()==TEXT("/Game/Knight/Maps/L_Raid01"),TEXT("stage map and actual raid target monster agree with quest"));
			Check(Hard!=nullptr,TEXT("registered hard definition resolved by boss identity and difficulty"));
			if (!Repair || !Attack || !Charge || !First || !Other || !Hard || Failures) return Finish();
			LoadedAssets.Emplace(const_cast<UknightSocketItemDefinition*>(Repair));
			LoadedAssets.Emplace(const_cast<UknightSocketItemDefinition*>(Attack));
			LoadedAssets.Emplace(const_cast<UknightSocketItemDefinition*>(Charge));
			LoadedAssets.Emplace(const_cast<UKnightQuestDefinition*>(First));
			LoadedAssets.Emplace(const_cast<UKnightQuestDefinition*>(Other));
			LoadedAssets.Emplace(const_cast<UKnightQuestDefinition*>(Hard));
			Report+=FString::Printf(TEXT("Quest=%s Stage=%s Boss=%s Map=%s Raid=%s\n"),*First->GetPathName(),*First->StageId.ToString(),*First->BossId.ToString(),*Stage.GameplayMap.ToString(),*Raid->GetPathName());
			Policy(false,false); Check(!P->EquipSocketItem(0,Repair)&&!P->UnequipSocketItem(0),TEXT("no active profile rejects mutation"));
			Check(S->DoesSlotExist(TEXT("Aborted"))&&S->SelectSlot(TEXT("Aborted")),TEXT("load isolated persisted incomplete fixture"));
			if (!bRead) SeedOwnedSocketFixture();
			Check(Flow->RequestOpenMainMenu(),TEXT("open actual hangar"));
		}
		else if (bRead)
		{
			switch (Step)
			{
			case 1: Policy(false,false); RejectMutations(); S->SelectSlot(TEXT("Completed")); break;
			case 2: Policy(true,false); RejectMutations(); S->SelectSlot(TEXT("Skipped")); break;
			case 3:
				Policy(true,true); Check(P->IsQuestCompleted(First->QuestId)&&S->HasPersistedQuestCompletion(First->QuestId),TEXT("new process restores successful first normal clear"));
				Check(P->GetEquippedSocketItem(0)==Repair && !P->GetEquippedSocketItem(1),TEXT("new process restores unchanged and final unequipped socket positions"));
				M->ShowPage(EKnightMainMenuPage::Maintenance); break;
			case 4: MenuLock(M,true); Capture(TEXT("Read_Unlocked.png")); AfterCapture=[S](){S->SelectSlot(TEXT("Legacy"));}; break;
			case 5:
				Policy(true,true); Check(P->NeedsTutorialProgressMigration()&&!P->HasPassedTutorial()&&!P->IsQuestCompleted(First->QuestId)
					&& P->GetEquippedSocketItem(0)==Repair,TEXT("legacy marker, unpassed tutorial, missing clear and owned assignment survive restart")); S->SelectSlot(TEXT("ActualRaid")); break;
			case 6:
				Policy(true,true); Check(S->HasPersistedQuestCompletion(First->QuestId) && S->GetSaveGame()->StageRecords.FindRef(First->StageId).ClearCount==1,
					TEXT("real-map GameMode completion survives fresh process")); S->SelectSlot(TEXT("Queued")); break;
			case 7: Policy(true,true); Check(S->HasPersistedQuestCompletion(First->QuestId),TEXT("queued save recovery survives fresh process")); return Finish();
			}
		}
		else switch (Step)
		{
		case 1:
			Policy(false,false); RejectMutations(); M->EnsureMaintenanceWidget();
			M->OpenMaintenanceDestination(EKnightMaintenanceDestination::Sockets);
			Check(!M->MaintenanceWidget->Open(EKnightMaintenanceDestination::Sockets)&&M->GetCurrentPage()==EKnightMainMenuPage::Home,TEXT("incomplete direct screen/menu socket entry rejected"));
			Capture(TEXT("01_Incomplete.png")); AfterCapture=[this,S](){S->SelectSlot(TEXT("Completed"));SeedOwnedSocketFixture();}; break;
		case 2: Policy(true,false); RejectMutations(); M->ShowPage(EKnightMainMenuPage::Maintenance); break;
		case 3:
			MenuLock(M,false); Capture(TEXT("02_Completed_SocketLocked.png"));
			AfterCapture=[this,M](){Camera=GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation(); Click(M->MaintenanceSocketsButton);M->MaintenanceSocketsButton->SetFocus();Key(EKeys::Enter);Key(EKeys::Gamepad_FaceButton_Bottom);M->OpenMaintenanceDestination(EKnightMaintenanceDestination::Sockets);}; break;
		case 4:
			Check(M->GetCurrentPage()==EKnightMainMenuPage::Home && Camera.Equals(GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation(),.1),TEXT("locked click/Enter/pad/direct route preserve page and camera"));
			Click(M->MaintenanceCraftingButton); break;
		case 5:
			Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Crafting,TEXT("crafting accessible before Janyeol clear"));
			Check(!M->MaintenanceWidget->Open(EKnightMaintenanceDestination::Sockets)&&M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Crafting
				&& M->MaintenanceWidget->IsVisible(),TEXT("rejected direct socket Open preserves currently displayed crafting"));
			M->MaintenanceWidget->SetCategory(2,true); Check(M->MaintenanceWidget->Category==2,TEXT("equipment available"));
			M->MaintenanceWidget->SetCategory(4,true); Check(M->MaintenanceWidget->Category==4,TEXT("materials available"));
			M->OpenMaintenanceDestination(EKnightMaintenanceDestination::Enhancement); break;
		case 6:
			Check(M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Enhancement,TEXT("enhancement available"));
			S->SelectSlot(TEXT("Skipped")); SeedOwnedSocketFixture(); break;
		case 7:
			Policy(true,false); RejectMutations(); M->ShowPage(EKnightMainMenuPage::Maintenance); break;
		case 8:
			MenuLock(M,false); Capture(TEXT("03_Skipped_SocketLocked.png"));
			AfterCapture=[this](){auto* R=GI->GetSubsystem<UknightRaidSubsystem>();auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>();
				const auto Run=R->BeginRun(First->StageId,First->QuestId,First->BossId,First->Difficulty,Saves->GetActiveSlotId());Policy(true,false);R->CancelRun(Run);Policy(true,false);
				Settle(First,false,EknightRaidFailReason::Abandoned);}; break;
		case 9: Policy(true,false); Check(!P->IsQuestCompleted(First->QuestId),TEXT("abandoned result does not clear first quest")); Settle(First,false,EknightRaidFailReason::KnightDestroyed); break;
		case 10: Policy(true,false); Check(!P->IsQuestCompleted(First->QuestId),TEXT("failed result does not clear first quest")); Settle(Other,true); break;
		case 11:
			Policy(true,false); Check(P->IsQuestCompleted(Other->QuestId)&&!P->IsQuestCompleted(First->QuestId),TEXT("other boss settlement cannot unlock sockets"));
			S->DebugFailNextSaves(3); Settle(First,true);
			Check(P->IsQuestCompleted(First->QuestId)&&!P->IsSocketUnlocked()&&!S->HasPersistedQuestCompletion(First->QuestId),TEXT("first normal clear live settlement remains locked before snapshot success")); break;
		case 12:
			Policy(true,false); Check(S->IsSaveRecoveryPending(),TEXT("three save failures retain locked recovery state")); RejectMutations(); MenuLock(M,false);
			Capture(TEXT("04_FailedSave_StillLocked.png")); AfterCapture=[S](){S->RequestSave();}; break;
		case 13:
			Policy(true,true); Check(!S->IsSaveRecoveryPending()&&S->HasPersistedQuestCompletion(First->QuestId),TEXT("successful retry publishes persisted quest record"));
			MenuLock(M,true); Money=S->GetSaveGame()->Money; Items=S->GetSaveGame()->ItemCounts;
			Capture(TEXT("05_FirstClear_Unlocked.png")); AfterCapture=[this,M](){Click(M->MaintenanceSocketsButton);}; break;
		case 14:
			Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Sockets,TEXT("actual socket screen opens after persisted clear"));
			Check(P->GetUnlockedSharedSocketSlots()==3,TEXT("existing first-boss socket capacity rewards preserved"));
			Check(!P->EquipSocketItem(1,Repair),TEXT("existing no-duplicate socket rule remains enforced after access unlock"));
			Capture(TEXT("06_SocketScreen.png")); AfterCapture=[M,this](){M->MaintenanceWidget->SelectSocketSlot(1);M->MaintenanceWidget->SelectSocketCandidate(Attack);}; break;
		case 15: Click(M->MaintenanceWidget->SocketEquipButton);
			AfterCapture=[this,M](){Click(M->MaintenanceWidget->Btn_ConfirmOk);}; break;
		case 16:
			Check(P->GetEquippedSocketItem(1)==Attack,TEXT("socket UI equip succeeds and persists"));
			M->MaintenanceWidget->SelectSocketCandidate(Charge); break;
		case 17: Click(M->MaintenanceWidget->SocketEquipButton);
			AfterCapture=[this,M](){Click(M->MaintenanceWidget->Btn_ConfirmOk);}; break;
		case 18:
			Check(P->GetEquippedSocketItem(1)==Charge,TEXT("socket UI replacement succeeds"));
			Check(P->GetSocketEffectTotal(Charge->Effect)>=Charge->EffectValue,TEXT("existing active effect calculation sees replacement"));
			Capture(TEXT("07_Replaced.png")); AfterCapture=[this,M]()
			{
				Click(M->MaintenanceWidget->SocketUnequipButton);
				AfterCapture=[this,M](){Click(M->MaintenanceWidget->Btn_ConfirmOk);};
			}; break;
		case 19:
			Check(!P->GetEquippedSocketItem(1)&&P->GetEquippedSocketItem(0)==Repair,TEXT("socket UI unequip preserves other assignment"));
			Check(S->GetSaveGame()->Money==Money&&S->GetSaveGame()->ItemCounts.OrderIndependentCompareEqual(Items),TEXT("equip/replace/unequip preserve owned counts and money"));
			Key(EKeys::Escape); break;
		case 20:
			Check(M->GetCurrentPage()==EKnightMainMenuPage::Home,TEXT("socket Back returns to home"));
			S->SelectSlot(TEXT("Completed")); break;
		case 21:
			Policy(true,false); Check(!M->ApplyPage(EKnightMainMenuPage::Maintenance,true),TEXT("stale socket destination cannot restore across profiles"));
			M->ShowPage(EKnightMainMenuPage::Maintenance); break;
		case 22:
			MenuLock(M,false); RejectMutations(); Capture(TEXT("08_SlotSwitch_LockedAgain.png"));
			AfterCapture=[this,S](){S->SelectSlot(TEXT("Legacy"));SeedOwnedSocketFixture();}; break;
		case 23:
			Policy(true,true); Check(P->NeedsTutorialProgressMigration()&&!P->HasPassedTutorial()&&!P->IsQuestCompleted(First->QuestId),TEXT("legacy access preserved without fabricated progress"));
			M->ShowPage(EKnightMainMenuPage::Maintenance); break;
		case 24: MenuLock(M,true); Click(M->MaintenanceSocketsButton); break;
		case 25:
			Check(M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Sockets&&P->GetEquippedSocketItem(0)==Repair,TEXT("legacy actual screen opens with preserved assignment"));
			Check(P->EquipSocketItem(0,Attack),TEXT("legacy existing replacement policy remains usable")); break;
		case 26: Check(P->EquipSocketItem(0,Repair),TEXT("restore legacy test assignment through normal API")); break;
		case 27: Capture(TEXT("09_Legacy_Access.png")); AfterCapture=[S](){S->SelectSlot(TEXT("Aborted"));}; break;
		case 28:
			Policy(false,false); Check(!M->MaintenanceWidget->IsVisible(),TEXT("profile switch hides previous socket screen")); RejectMutations();
			Check(S->DoesSlotExist(TEXT("ActualRaid")) && S->SelectSlot(TEXT("ActualRaid")),TEXT("load separate completed-tutorial fixture for real raid map"));
			Policy(true,false); { FText Reason; Check(Flow->RequestStartQuest(First->QuestId,Reason),TEXT("normal GameFlow launch accepts first Janyeol quest")); } break;
		case 29:
		{
			auto* GM=World->GetAuthGameMode<AknightRaidGameMode>();
			Check(GM && !GM->IsMapTestMode() && !GM->GetTargetMonsters().IsEmpty()
				&& World->GetName().Contains(TEXT("L_Raid01")) && GI->GetFirstLocalPlayerController()->GetPawn(),TEXT("real L_Raid01 has player, active raid GameMode and registered target"));
			Policy(true,false);
			if (!GM) return Finish();
			Capture(TEXT("10_ActualRaid_Entered.png"));
			AfterCapture=[GM](){GM->NotifyObjectiveCompleted();}; break;
		}
		case 30:
			Policy(true,true);
			Check(S->HasPersistedQuestCompletion(First->QuestId)&&S->GetSaveGame()->StageRecords.FindRef(First->StageId).ClearCount==1,
				TEXT("real-map objective completion executes GameMode result, quest settlement and successful save"));
			if (auto* GM=World->GetAuthGameMode<AknightRaidGameMode>()) GM->RequestReturnToLobby(); break;
		case 31: Check(M->GetCurrentPage()==EKnightMainMenuPage::Home,TEXT("actual raid completion returns to lobby")); M->ShowPage(EKnightMainMenuPage::Maintenance); break;
		case 32: MenuLock(M,true); Capture(TEXT("11_ActualRaid_Return_Unlocked.png")); break;
		case 33:
			Check(S->DoesSlotExist(TEXT("Queued"))&&S->SelectSlot(TEXT("Queued")),TEXT("separate completed-tutorial profile for injected-record/save ordering check"));
			Check(P->RecordQuestCompleted(Hard->QuestId),TEXT("test-only hard completion injection through legacy record API")); break;
		case 34:
			Policy(true,false); Check(P->IsQuestCompleted(Hard->QuestId)&&!P->IsQuestCompleted(First->QuestId),TEXT("hard completion alone cannot substitute for first normal clear"));
			S->RequestSave(); // Start a snapshot WITHOUT the first normal completion.
			Check(P->RecordQuestCompleted(First->QuestId),TEXT("test-only queued normal record injection accepted"));
			S->DebugFailNextSaves(3); // Already launched snapshot succeeds; its follow-up fails.
			Check(!P->IsSocketUnlocked(),TEXT("queued live completion not unlocked by outstanding older snapshot")); break;
		case 35:
			Policy(true,false); Check(S->IsSaveRecoveryPending()&&!S->HasPersistedQuestCompletion(First->QuestId),TEXT("older snapshot success cannot publish newer failed completion"));
			S->RequestSave(); break;
		case 36: Policy(true,true); Check(S->HasPersistedQuestCompletion(First->QuestId),TEXT("correct queued snapshot success unlocks")); return Finish();
		}
		++Step; Next=Now+1.5; return true;
	}
};

static FAutoConsoleCommandWithWorldAndArgs TutorialSocketCheckCommand(TEXT("knight.TutorialSocketCheck"),TEXT("Isolated Phase4 gate/settlement/Slate/capture check; optional Read."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World)
	{
		FString Dir, Namespace;
		if (!World || Args.IsEmpty() || !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir) || !Dir.Contains(TEXT("TutorialFlowTest"))
			|| !FPaths::ProjectSavedDir().Contains(TEXT("TutorialFlowTest")) || !FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)
			|| !Namespace.StartsWith(TEXT("TutorialPhase4"))) return;
		auto T=MakeShared<FKnightTutorialSocketCheck>(); T->GI=World->GetGameInstance();T->Out=Args[0];T->bRead=Args.Contains(TEXT("Read"));
		T->Deadline=FPlatformTime::Seconds()+900;T->Next=FPlatformTime::Seconds()+5;
		IFileManager::Get().MakeDirectory(*T->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float DT){return T->Tick(DT);}));
	}));
#endif
