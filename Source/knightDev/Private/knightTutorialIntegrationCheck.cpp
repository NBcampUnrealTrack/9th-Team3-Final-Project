// Opt-in Phase 5 integration runner. Real worlds, fixed-slot UI, async saves and rendered Slate input.
// No tutorial/raid completion records are injected into the three player-flow slots.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Screens/knightRaidResultScreen.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightButtonFillExtension.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightOperationMapStateSubsystem.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Menu/UI/KnightSaveSlotCard.h"
#include "Menu/UI/KnightTitleMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightConfirmModal.h"
#include "Screens/knightPauseMenu.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "Widgets/Text/STextBlock.h"
#include "knightPlayerController.h"

struct FKnightTutorialIntegrationCheck
{
 TWeakObjectPtr<UGameInstance> GI;
 FString Out, Mode, Report;
 struct FStep { FString Name; TFunction<bool()> Run; };
 TArray<FStep> Steps;
 TArray<TStrongObjectPtr<UObject>> Assets;
 const UknightSocketItemDefinition* Repair=nullptr;
 const UknightSocketItemDefinition* Attack=nullptr;
 int32 Step=0, Checks=0, Failures=0;
 double Next=0, Deadline=0, StepStarted=0;
 FVector PawnBefore, CameraBefore;
 FVector2D StatusAtHome;
 TArray<uint8> Bytes1, Bytes2, Bytes3;
 int64 Money=0;
 TMap<FPrimaryAssetId,int32> Items;
 UWorld* World() const { return GI->GetWorld(); }
 UknightSaveSubsystem* S() const { return GI->GetSubsystem<UknightSaveSubsystem>(); }
 UknightProgressionSubsystem* P() const { return GI->GetSubsystem<UknightProgressionSubsystem>(); }
 UKnightGameFlowSubsystem* F() const { return GI->GetSubsystem<UKnightGameFlowSubsystem>(); }
 template<class T> T* Widget() const
 {
  TArray<UUserWidget*> Found; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),Found,T::StaticClass(),false);
  for(auto* W:Found) if(W->IsVisible()) return Cast<T>(W); return nullptr;
 }
 UKnightMainMenuWidget* M() const { return Widget<UKnightMainMenuWidget>(); }
 UKnightTitleMenuWidget* T() const { return Widget<UKnightTitleMenuWidget>(); }
 UknightConfirmModal* Modal() const
 {
  TArray<UUserWidget*> Found;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),Found,UknightConfirmModal::StaticClass(),false);
  for(auto* W:Found) if(Cast<UknightConfirmModal>(W)->IsActivated()) return Cast<UknightConfirmModal>(W);return nullptr;
 }
 UKnightSaveSlotCard* Card(int N) const { return T()?Cast<UKnightSaveSlotCard>(T()->GetWidgetFromName(*FString::Printf(TEXT("Button_Slot%d"),N))):nullptr; }
 void Check(bool OK,const TCHAR* Label)
 {
  ++Checks; Failures+=!OK; Report+=FString::Printf(TEXT("%s %s\n"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
  UE_LOG(LogTemp,Display,TEXT("TutorialIntegration [%s:%d] %s %s"),*Mode,Step,OK?TEXT("PASS"):TEXT("FAIL"),Label);
 }
 void Do(const TCHAR* Name,TFunction<void()> Fn) { Steps.Add({Name,[Fn=MoveTemp(Fn)](){Fn();return true;}}); }
 void Wait(const TCHAR* Name,TFunction<bool()> Fn) { Steps.Add({Name,MoveTemp(Fn)}); }
 void Key(FKey K)
 {
  FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
  FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
 }
 void Click(UWidget* W)
 {
  if(!W){Check(false,TEXT("click target exists"));return;}
  const auto& G=W->GetCachedGeometry(); const FVector2D Pos=G.LocalToAbsolute(G.GetLocalSize()*.5);
  TSet<FKey> Down;Down.Add(EKeys::LeftMouseButton);
  FPointerEvent E(0,Pos,Pos,Down,EKeys::LeftMouseButton,0,FModifierKeysState());
  FSlateApplication::Get().ProcessMouseMoveEvent(E);FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,E);
  FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,Pos,Pos,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
 }
 void Shot(const FString& Name) { Do(TEXT("render capture"),[this,Name](){FScreenshotRequest::RequestScreenshot(Out/(Name+TEXT(".png")),true,false);}); }
 TArray<uint8> Disk(int N) const { TArray<uint8> B;UGameplayStatics::LoadDataFromSlot(B,S()->GetFixedSlotFileName(N),0);return B; }
 bool Exists(int N) const { return UGameplayStatics::DoesSaveGameExist(S()->GetFixedSlotFileName(N),0); }
 void Policy(bool Maintenance,bool Socket)
 {
  Check(P()->IsMaintenanceUnlocked()==Maintenance&&P()->IsSocketUnlocked()==Socket,TEXT("profile maintenance/socket policy"));
  if(M()) Check(F()->CanOpenMaintenance()==Maintenance&&F()->CanOpenSockets()==Socket,TEXT("lobby authoritative access matches profile"));
 }
 void State(EKnightTutorialProgress Expected,bool Socket)
 {
  Check(S()->HasSelectedSlot()&&!P()->NeedsTutorialProgressMigration()&&P()->GetTutorialProgress()==Expected,TEXT("native slot retains distinct tutorial outcome"));
  Policy(Expected!=EKnightTutorialProgress::Incomplete,Socket);
  if(M())
  {
   const FString ExpectedLabel=FString::Printf(TEXT("저장 %d"),S()->GetActiveFixedSlotNumber());
   auto* Label=M()->Text_ActiveProfile.Get();
   Check(Label&&Label->GetText().ToString()==ExpectedLabel,TEXT("profile label property follows active fixed slot"));
   const auto Painted=Label?Label->GetCachedWidget():TSharedPtr<SWidget>();
   Check(Painted&&Painted->GetType()==TEXT("STextBlock")&&StaticCastSharedPtr<STextBlock>(Painted)->GetText().ToString()==ExpectedLabel,TEXT("painted Slate profile label follows active fixed slot after reparenting"));
  }
 }
 void Labels()
 {
  for(auto* B:{M()->Button_Stage.Get(),M()->Button_Maintenance.Get(),M()->Button_Codex.Get(),M()->Button_Settings.Get(),M()->Button_ReturnToTitle.Get()})
  {
   auto* Text=B?Cast<UTextBlock>(B->GetWidgetFromName(TEXT("Txt_Label"))):nullptr;
   Check(Text&&!Text->GetText().IsEmpty(),TEXT("home label text present; rendered pixels reviewed separately"));
   if(Text) UE_LOG(LogTemp,Display,TEXT("TutorialIntegration label=%s opacity=%f size=%s"),*Text->GetText().ToString(),Text->GetRenderOpacity(),*Text->GetCachedGeometry().GetLocalSize().ToString());
  }
 }
 void RejectSocketChanges()
 {
  auto* V=S()->GetSaveGame(); const auto BeforeItems=V->ItemCounts;const auto BeforeEquip=V->EquippedSocketItems;const auto BeforeMoney=V->Money;
  Check(!P()->EquipSocketItem(0,Attack)&&!P()->EquipSocketItem(1,Repair)&&!P()->UnequipSocketItem(0),TEXT("locked direct equip/replace/unequip rejected"));
  Check(V->Money==BeforeMoney&&V->ItemCounts.OrderIndependentCompareEqual(BeforeItems)&&V->EquippedSocketItems==BeforeEquip,TEXT("blocked mutations preserve resources and assignments"));
 }
 void Title()
 {
  Do(TEXT("return title"),[this](){if(F()->GetCurrentFlowState()!=EKnightFlowState::Title)Check(F()->RequestOpenTitle(),TEXT("existing title return accepted"));});
  Wait(TEXT("title loaded"),[this](){return T()!=nullptr;});
  Wait(TEXT("title intro ready"),[this](){
   auto* Intro=T()->GetWidgetFromName(TEXT("Panel_Intro"));auto* Prompt=T()->GetWidgetFromName(TEXT("Txt_PressKey"));
   if((Intro&&Intro->IsVisible())||(Prompt&&Prompt->IsVisible())){Key(EKeys::Enter);Next=FPlatformTime::Seconds()+1.2;return false;}
   return true;
  });
  Do(TEXT("save page"),[this](){Check(T()->ShowPage(EKnightTitlePage::SaveSelect),TEXT("open existing fixed-slot page"));});
 }
 void StartSlot(int N)
 {
  Title();Do(TEXT("click fixed slot"),[this,N](){Click(Card(N));});
  Wait(TEXT("slot enters lobby"),[this,N](){if(!M())return false;Check(S()->GetActiveFixedSlotNumber()==N&&Exists(N),TEXT("actual card/start/save/lobby flow"));return true;});
 }
 void SelectSlot(int N)
 {
  Do(TEXT("switch fixed slot"),[this,N](){Check(S()->SelectFixedSlot(N),TEXT("switch persisted fixed slot"));});
  Do(TEXT("home after switch"),[this](){Check(M()!=nullptr,TEXT("lobby survives profile switch"));if(M())M()->ApplyPage(EKnightMainMenuPage::Home,true);});
 }
 void Map(bool Tutorial,const FString& Capture)
 {
  Do(TEXT("open map button"),[this](){Click(M()->Button_Stage);});
  Do(TEXT("map filter"),[this,Tutorial](){auto* Menu=M();Check(Menu&&Menu->GetCurrentPage()==EKnightMainMenuPage::Stage,TEXT("actual map screen opened"));if(!Menu)return;
   const auto* C=UKnightQuestSettings::LoadCatalog();FText Why;
   Check(Menu->QuestRegionById.Contains(KnightProgressionIds::TutorialQuest)==Tutorial,TEXT("actual map tutorial marker follows slot"));
   Check(!Tutorial||(Menu->QuestRegionById.Num()==1&&Menu->StageOrder.Num()==1),TEXT("incomplete map contains only tutorial"));
   Check(C->CanSelectQuest(KnightProgressionIds::TutorialQuest,GI.Get(),Why)==Tutorial&&F()->CanLaunchStage(KnightProgressionIds::TutorialStage,Why)==Tutorial,TEXT("quest/stage gates reject stale tutorial selection"));
   Check(C->CanSelectQuest(TEXT("Quest_0001"),GI.Get(),Why)==!Tutorial,TEXT("first normal available only after tutorial"));
   Check(Menu->SelectQuest(Tutorial?KnightProgressionIds::TutorialQuest:FName(TEXT("Quest_0001"))),TEXT("correct displayed quest selectable"));
  });Shot(Capture);
 }
 void EnterTutorial()
 {
  Do(TEXT("tutorial launch click"),[this](){Click(M()->QuestWidget->GetFocusButton());});
  Wait(TEXT("tutorial real map"),[this](){return F()->IsInTutorial();});
  Do(TEXT("tutorial idle checks"),[this](){
   int32 Monsters=0;for(TActorIterator<AknightMonsterCharacterBase> It(World());It;++It)++Monsters;
   Check(World()->GetAuthGameMode<AKnightTutorialGameMode>()&&Monsters==1&&!GI->GetSubsystem<UknightRaidSubsystem>()->GetCurrentRunId().IsValid(),TEXT("real tutorial has dedicated mode, one trainer and no raid run"));
   Check(P()->RequiresTutorial()&&!P()->HasPassedTutorial()&&S()->GetSaveGame()->StageRecords.IsEmpty(),TEXT("entry/idle does not auto-complete or fail"));
   auto* PC=GI->GetFirstLocalPlayerController();Check(PC&&Cast<ACharacter>(PC->GetPawn())&&!PC->IsMoveInputIgnored(),TEXT("tutorial player spawned, possessed and input enabled"));
  });
 }
 void Maintenance(bool Socket,const FString& Capture)
 {
  Do(TEXT("maintenance button"),[this](){Click(M()->Button_Maintenance);});
  Do(TEXT("socket submenu gate"),[this,Socket](){Check(M()->MaintenanceSubmenu&&M()->MaintenanceSubmenu->IsVisible(),TEXT("maintenance submenu opens"));
   Check(M()->MaintenanceSocketsButton->GetIsEnabled()==Socket&&M()->SocketAccessLockLabel->IsVisible()==!Socket,TEXT("socket button lock/enabled state"));
  });Shot(Capture);
  Do(TEXT("crafting entry"),[this](){Click(M()->MaintenanceCraftingButton);});
  Do(TEXT("crafting usable"),[this,Socket](){auto* W=M()->MaintenanceWidget.Get();Check(W&&W->CanUseMaintenance()&&W->GetDestination()==EKnightMaintenanceDestination::Crafting,TEXT("real crafting accessible after tutorial"));
   if(!W)return;if(!Socket)Check(!W->Open(EKnightMaintenanceDestination::Sockets)&&W->GetDestination()==EKnightMaintenanceDestination::Crafting,TEXT("direct locked socket Open preserves current screen"));
   W->SetCategory(2,true);Check(W->Category==2,TEXT("equipment accessible"));W->SetCategory(4,true);Check(W->IsMaterialsViewOpen(),TEXT("materials accessible"));
  });
  Do(TEXT("enhancement entry"),[this](){M()->OpenMaintenanceDestination(EKnightMaintenanceDestination::Enhancement);});
  Do(TEXT("enhancement inspect"),[this](){Check(M()->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Enhancement,TEXT("enhancement screen accessible without attempt"));Key(EKeys::Escape);});
 }
 void QueueNew()
 {
  Do(TEXT("fresh namespace"),[this](){Check(!Exists(1)&&!Exists(2)&&!Exists(3),TEXT("fresh fixed-slot namespace"));});
  StartSlot(1);
  Do(TEXT("new native policy"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();
   Check(!F()->SkipTutorial()&&!F()->CompleteTutorial(),TEXT("wrong-map outcome calls rejected"));IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"),*GLog,World());
   FText Why;Check(!F()->RequestStartQuest(TEXT("Quest_0001"),Why)&&!F()->RequestStartStage(TEXT("Stage_0001")),TEXT("incomplete direct normal deployment rejected"));
   CameraBefore=GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation();Click(M()->Button_Maintenance);M()->SetFocus();Key(EKeys::I);M()->Button_Maintenance->SetFocus();Key(EKeys::Enter);Key(EKeys::Gamepad_FaceButton_Bottom);
  });
  Do(TEXT("blocked maintenance routes"),[this](){auto* Menu=M();Check(Menu->GetCurrentPage()==EKnightMainMenuPage::Home&&!Menu->Button_Maintenance->GetIsEnabled()&&!Menu->GetWidgetFromName(TEXT("MaintenanceLockLabel")),TEXT("new slot maintenance disabled without extra lock label"));
   Check(!Menu->ToggleMaterialsShortcut()&&!Menu->ShowPage(EKnightMainMenuPage::Maintenance)&&!Menu->ShowPage(EKnightMainMenuPage::Inventory)&&!Menu->ApplyPage(EKnightMainMenuPage::Maintenance,true),TEXT("I/direct/restore maintenance routes blocked"));
   Menu->EnsureMaintenanceWidget();for(auto D:{EKnightMaintenanceDestination::Crafting,EKnightMaintenanceDestination::Enhancement,EKnightMaintenanceDestination::Sockets}){Menu->OpenMaintenanceDestination(D);Check(!Menu->MaintenanceWidget->Open(D),TEXT("shared maintenance Open blocked"));}
   Check(CameraBefore.Equals(GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation(),.1),TEXT("blocked routes do not start camera transition"));RejectSocketChanges();
  });Shot(TEXT("01_New_MaintenanceLocked"));Map(true,TEXT("02_New_TutorialMap"));EnterTutorial();Shot(TEXT("03_TutorialEntered"));
  Do(TEXT("movement down"),[this](){PawnBefore=GI->GetFirstLocalPlayerController()->GetPawn()->GetActorLocation();FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::W,FModifierKeysState(),0,false,0,0));});
  Do(TEXT("movement up"),[this](){FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(EKeys::W,FModifierKeysState(),0,false,0,0));Check(FVector::Dist2D(PawnBefore,GI->GetFirstLocalPlayerController()->GetPawn()->GetActorLocation())>10,TEXT("injected W moves actual tutorial pawn"));
   auto* PC=Cast<AknightPlayerController>(GI->GetFirstLocalPlayerController());Check(PC&&PC->PauseMenuRequestHandler.IsBound(),TEXT("pause route bound"));if(PC)PC->PauseMenuRequestHandler.ExecuteIfBound();});
  Do(TEXT("leave tutorial button"),[this](){auto* Pause=Widget<UknightPauseMenu>();Click(Pause?Pause->GetWidgetFromName(TEXT("Btn_Abandon")):nullptr);});
  Do(TEXT("confirm early return"),[this](){Check(Modal()!=nullptr,TEXT("early return confirmation"));if(Modal())Modal()->Confirm();});
  Wait(TEXT("early return lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("abort remains incomplete"),[this](){State(EKnightTutorialProgress::Incomplete,false);Check(!World()->IsPaused()&&S()->GetSaveGame()->CompletedQuestIds.IsEmpty(),TEXT("abort restores input without progress"));});
  Map(true,TEXT("04_Aborted_ReentryMap"));EnterTutorial();
  Do(TEXT("completion save failure"),[this](){S()->DebugFailNextSaves(3);Check(F()->CompleteTutorial(),TEXT("CompleteTutorial endpoint accepted"));
   Check(!F()->CompleteTutorial()&&!F()->SkipTutorial()&&!F()->RequestOpenMainMenu()&&!S()->SelectFixedSlot(2),TEXT("pending outcome blocks duplicates travel and slot switch"));Policy(false,false);});
  Do(TEXT("failed completion remains"),[this](){Check(F()->IsInTutorial()&&!F()->IsTutorialOutcomePending()&&P()->RequiresTutorial()&&!P()->IsQuestCompleted(TEXT("Quest_0004")),TEXT("failed completion snapshot leaves incomplete in tutorial"));Policy(false,false);Check(F()->CompleteTutorial(),TEXT("normal completion retry"));});
  Wait(TEXT("confirm completed tutorial report"),[this](){return Widget<UknightRaidResultScreen>() && F()->ConfirmTutorialResult();});
  Wait(TEXT("completed lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("completion result"),[this](){State(EKnightTutorialProgress::Completed,false);Check(P()->IsQuestCompleted(TEXT("Quest_0004"))&&S()->GetSaveGame()->StageRecords.IsEmpty()&&S()->GetSaveGame()->FirstDefeatedBossIds.IsEmpty(),TEXT("completion records tutorial only, no boss counters"));Labels();});
  Shot(TEXT("05_Completed_Home"));Maintenance(false,TEXT("06_Completed_SocketLocked"));Map(false,TEXT("07_Completed_NormalMap"));
  Do(TEXT("completed cannot reenter"),[this](){FText Why;Check(!F()->RequestStartQuest(TEXT("Quest_0004"),Why)&&!F()->RequestStartStage(TEXT("Stage_0004")),TEXT("completed stale tutorial reentry rejected"));});
  StartSlot(2);Do(TEXT("second slot independent"),[this](){State(EKnightTutorialProgress::Incomplete,false);});Map(true,TEXT("08_Second_TutorialMap"));EnterTutorial();
  Do(TEXT("skip save failure"),[this](){S()->DebugFailNextSaves(3);Check(IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"),*GLog,World()),TEXT("registered skip command invoked"));Check(F()->IsTutorialOutcomePending()&&!F()->CompleteTutorial()&&!F()->SkipTutorial(),TEXT("skip pending and duplicate calls rejected"));Policy(false,false);});
  Do(TEXT("failed skip remains"),[this](){Check(F()->IsInTutorial()&&P()->RequiresTutorial()&&!F()->IsTutorialOutcomePending()&&!P()->IsQuestCompleted(TEXT("Quest_0004")),TEXT("failed skip snapshot leaves incomplete in tutorial"));Policy(false,false);IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Knight.SkipTutorial"),*GLog,World());});
  Wait(TEXT("skipped lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("skip result"),[this](){State(EKnightTutorialProgress::Skipped,false);Check(S()->GetSaveGame()->StageRecords.IsEmpty()&&S()->GetSaveGame()->FirstDefeatedBossIds.IsEmpty(),TEXT("skip adds no raid clear or boss rewards"));});
  Maintenance(false,TEXT("09_Skipped_SocketLocked"));Map(false,TEXT("10_Skipped_NormalMap"));
  Do(TEXT("skipped cannot reenter"),[this](){FText Why;Check(!F()->RequestStartQuest(TEXT("Quest_0004"),Why)&&!F()->RequestStartStage(TEXT("Stage_0004")),TEXT("skipped stale tutorial reentry rejected"));});
  StartSlot(3);Do(TEXT("third new slot"),[this](){State(EKnightTutorialProgress::Incomplete,false);});
  SelectSlot(1);Do(TEXT("reload completed"),[this](){State(EKnightTutorialProgress::Completed,false);});
  SelectSlot(2);Do(TEXT("reload skipped"),[this](){State(EKnightTutorialProgress::Skipped,false);});
  SelectSlot(3);Do(TEXT("reload incomplete"),[this](){State(EKnightTutorialProgress::Incomplete,false);});Shot(TEXT("11_Switch_BackToLocked"));
 }
 void LaunchRaid(FName Quest,const FString& Capture)
 {
  Do(TEXT("raid map menu"),[this](){M()->ApplyPage(EKnightMainMenuPage::Home,true);Click(M()->Button_Stage);});
  Do(TEXT("select raid quest"),[this,Quest](){Check(M()->SelectQuest(Quest),TEXT("actual raid quest selected"));});
  Do(TEXT("launch selected raid"),[this](){Click(M()->QuestWidget->GetFocusButton());});
  Wait(TEXT("real raid loaded"),[this](){return World()->GetAuthGameMode<AknightRaidGameMode>()!=nullptr;});
  Do(TEXT("raid context"),[this,Quest](){auto* GM=World()->GetAuthGameMode<AknightRaidGameMode>();FKnightQuestRunContext Context;
   Check(GM&&!GM->IsMapTestMode()&&!GM->GetTargetMonsters().IsEmpty()&&GI->GetFirstLocalPlayerController()->GetPawn(),TEXT("real raid map has player and registered boss"));
   Check(GI->GetSubsystem<UknightRaidSubsystem>()->GetActiveQuestRunContext(Context)&&Context.QuestId==Quest,TEXT("deployed run matches selected quest"));
  });Shot(Capture);
 }
 void QueueRaid()
 {
  StartSlot(3);Do(TEXT("restart incomplete"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();});Shot(TEXT("01_Restart_Locked_1440"));Map(true,TEXT("02_Restart_TutorialMap_1440"));
  SelectSlot(2);Do(TEXT("restart skipped"),[this](){State(EKnightTutorialProgress::Skipped,false);});Maintenance(false,TEXT("03_Restart_Skipped_Locked_1440"));
  SelectSlot(1);Do(TEXT("restart completed"),[this](){State(EKnightTutorialProgress::Completed,false);
   // Inventory-only test fixture: no progression, tutorial outcome, clear record or capacity is granted.
   S()->GetSaveGame()->ItemCounts.Add(Repair->GetPrimaryAssetId(),2);S()->GetSaveGame()->ItemCounts.Add(Attack->GetPrimaryAssetId(),2);S()->RequestSave();});
  Do(TEXT("owned sockets still locked"),[this](){RejectSocketChanges();});Maintenance(false,TEXT("04_Restart_Completed_Locked_1440"));
  LaunchRaid(TEXT("Quest_0001"),TEXT("05_Janyeol_Abandon"));
  Do(TEXT("actual abandon"),[this](){World()->GetAuthGameMode<AknightRaidGameMode>()->AbandonRaid();});
  Wait(TEXT("abandon lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("abandon policy"),[this](){State(EKnightTutorialProgress::Completed,false);Check(!P()->IsQuestCompleted(TEXT("Quest_0001")),TEXT("real raid abandon does not unlock sockets"));});
  LaunchRaid(TEXT("Quest_0001"),TEXT("06_Janyeol_Failure"));
  Do(TEXT("actual defeat endpoint"),[this](){World()->GetAuthGameMode<AknightRaidGameMode>()->NotifyPlayerDefeated();});
  Do(TEXT("defeat return"),[this](){Check(!P()->IsQuestCompleted(TEXT("Quest_0001"))&&!P()->IsSocketUnlocked(),TEXT("real GameMode defeat does not unlock sockets"));if(auto* GM=World()->GetAuthGameMode<AknightRaidGameMode>())GM->RequestReturnToLobby();});
  Wait(TEXT("defeat lobby"),[this](){return M()!=nullptr;});
  LaunchRaid(TEXT("Quest_0001"),TEXT("07_Janyeol_Completion"));
  Do(TEXT("actual completion endpoint"),[this](){S()->DebugFailNextSaves(3);World()->GetAuthGameMode<AknightRaidGameMode>()->NotifyObjectiveCompleted();
   Check(P()->IsQuestCompleted(TEXT("Quest_0001"))&&!S()->HasPersistedQuestCompletion(TEXT("Quest_0001"))&&!P()->IsSocketUnlocked(),TEXT("live quest settlement remains socket-locked before saved snapshot"));});
  Do(TEXT("failed raid save retry"),[this](){Check(S()->IsSaveRecoveryPending()&&!P()->IsSocketUnlocked()&&!S()->HasPersistedQuestCompletion(TEXT("Quest_0001")),TEXT("raid save failure keeps sockets locked"));S()->RequestSave();});
  Do(TEXT("saved raid result"),[this](){Check(S()->HasPersistedQuestCompletion(TEXT("Quest_0001"))&&P()->IsSocketUnlocked()&&S()->GetSaveGame()->StageRecords.FindRef(TEXT("Stage_0001")).ClearCount==1,TEXT("GameMode settlement saved exactly one first normal clear"));
   if(auto* GM=World()->GetAuthGameMode<AknightRaidGameMode>())GM->RequestReturnToLobby();});
  Wait(TEXT("clear lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("clear policy"),[this](){State(EKnightTutorialProgress::Completed,true);Click(M()->Button_Maintenance);});
  Do(TEXT("unlocked socket submenu"),[this](){Check(M()->MaintenanceSocketsButton->GetIsEnabled()&&!M()->SocketAccessLockLabel->IsVisible(),TEXT("saved clear removes socket lock"));});Shot(TEXT("08_SocketUnlocked_1440"));
  Do(TEXT("socket UI entry"),[this](){Click(M()->MaintenanceSocketsButton);});
  Do(TEXT("select first socket"),[this](){auto* W=M()->MaintenanceWidget.Get();Check(W&&W->GetDestination()==EKnightMaintenanceDestination::Sockets,TEXT("real socket screen opened"));if(!W)return;
   Money=S()->GetSaveGame()->Money;Items=S()->GetSaveGame()->ItemCounts;W->SelectSocketSlot(0);W->SelectSocketCandidate(Repair);});
  Do(TEXT("equip socket click"),[this](){Click(M()->MaintenanceWidget->SocketEquipButton);});
  Do(TEXT("confirm equip socket"),[this](){Click(M()->MaintenanceWidget->Btn_ConfirmOk);});
  Do(TEXT("equipped socket"),[this](){Check(P()->GetEquippedSocketItem(0)==Repair,TEXT("socket UI equips owned socket"));M()->MaintenanceWidget->SelectSocketCandidate(Attack);});
  Do(TEXT("replace socket click"),[this](){Click(M()->MaintenanceWidget->SocketEquipButton);});
  Do(TEXT("confirm replace socket"),[this](){Click(M()->MaintenanceWidget->Btn_ConfirmOk);});
  Do(TEXT("replaced socket"),[this](){Check(P()->GetEquippedSocketItem(0)==Attack,TEXT("socket UI replaces without losing ownership"));});Shot(TEXT("09_SocketEquipped_1440"));
  Do(TEXT("unequip click"),[this](){Click(M()->MaintenanceWidget->SocketUnequipButton);});
  Do(TEXT("confirm unequip"),[this](){Click(M()->MaintenanceWidget->Btn_ConfirmOk);});
  Do(TEXT("unequipped"),[this](){Check(!P()->GetEquippedSocketItem(0),TEXT("socket UI unequips"));M()->MaintenanceWidget->SelectSocketCandidate(Repair);});
  Do(TEXT("reequip for restart"),[this](){Click(M()->MaintenanceWidget->SocketEquipButton);});
  Do(TEXT("confirm reequip"),[this](){Click(M()->MaintenanceWidget->Btn_ConfirmOk);});
  Do(TEXT("socket ownership"),[this](){Check(P()->GetEquippedSocketItem(0)==Repair&&S()->GetSaveGame()->Money==Money&&S()->GetSaveGame()->ItemCounts.OrderIndependentCompareEqual(Items),TEXT("socket operations preserve owned quantities and currency"));});
  SelectSlot(2);Do(TEXT("switch from open socket"),[this](){State(EKnightTutorialProgress::Skipped,false);Check(!M()->MaintenanceWidget->IsVisible(),TEXT("profile switch closes stale socket UI"));RejectSocketChanges();});
  Maintenance(false,TEXT("10_Slot2_StillLocked_1440"));SelectSlot(3);Do(TEXT("slot3 no leakage"),[this](){State(EKnightTutorialProgress::Incomplete,false);});
  SelectSlot(1);Do(TEXT("slot1 assignment persists"),[this](){State(EKnightTutorialProgress::Completed,true);Check(P()->GetEquippedSocketItem(0)==Repair,TEXT("slot switch restores socket assignment"));});
 }
 void QueueCleanup()
 {
  StartSlot(1);Do(TEXT("restart cleared"),[this](){State(EKnightTutorialProgress::Completed,true);Check(P()->GetEquippedSocketItem(0)==Repair&&S()->GetSaveGame()->StageRecords.FindRef(TEXT("Stage_0001")).ClearCount==1,TEXT("new process retains first clear and equipped socket"));});
  Maintenance(true,TEXT("01_Restart_SocketUnlocked_1080"));
  Do(TEXT("legacy fixture"),[this](){Check(S()->SelectSlot(TEXT("Legacy")),TEXT("isolated legacy fixture selected"));auto* V=S()->GetSaveGame();
   // Explicit test fixture only. Normal player-flow slots above never receive injected progress.
   V->SaveVersion=9;V->bHasTutorialProgressData=false;V->TutorialProgress=EKnightTutorialProgress::Incomplete;
   V->CompletedQuestIds={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003"),TEXT("Quest_Heukgwan_Normal")};
   V->StageRecords.FindOrAdd(TEXT("Stage_0003")).ClearCount=2;V->UnlockedSharedSocketSlots=1;
   V->ItemCounts.Add(Repair->GetPrimaryAssetId(),2);V->EquippedSocketItems={Repair->GetPrimaryAssetId()};S()->RequestSave();});
  SelectSlot(2);Do(TEXT("legacy reload"),[this](){Check(S()->SelectSlot(TEXT("Legacy")),TEXT("reload legacy file through normal loader"));});
  Do(TEXT("legacy preserved"),[this](){Policy(true,true);Check(P()->NeedsTutorialProgressMigration()&&!P()->HasPassedTutorial()&&P()->GetEquippedSocketItem(0)==Repair&&S()->GetSaveGame()->CompletedQuestIds.Contains(TEXT("Quest_Heukgwan_Normal")),TEXT("legacy outcome, old record and equipped data preserved"));
   auto& C=GI->GetSubsystem<UKnightOperationMapStateSubsystem>()->Profiles.FindOrAdd(S()->GetActiveSlotId());C.RegionId=TEXT("Region_Heukgwan");C.QuestId=TEXT("Quest_Heukgwan_Normal");Click(M()->Button_Stage);});
  Do(TEXT("retired quest audit"),[this](){FText Why;const auto* C=UKnightQuestSettings::LoadCatalog();int Num=0;
   Check(!M()->SelectQuest(TEXT("Quest_Heukgwan_Normal"))&&!F()->RequestStartQuest(TEXT("Quest_Heukgwan_Normal"),Why)&&!M()->QuestRegionById.Contains(TEXT("Quest_Heukgwan_Normal")),TEXT("removed quest absent from map/selection/direct deployment"));
   for(const UKnightQuestDefinition* Q:C->Quests)if(Q&&Q->BossId==TEXT("Heukgwan")){++Num;FKnightStageDefinition D;Check(!Q->bMapExplorationOnly&&Q->StageId==TEXT("Stage_0003")&&F()->FindStageDefinition(Q->StageId,D)&&D.GameplayMap.ToSoftObjectPath().GetLongPackageName()==TEXT("/Game/Knight/Maps/L_Raid03"),TEXT("Heukgwan normal/hard retain shared Stage_0003 map"));}
   Check(Num==2&&C->CanSelectQuest(TEXT("Quest_Heukgwan_Hard"),GI.Get(),Why),TEXT("exactly two Heukgwan quests, configured hard selectable after existing prerequisites"));Check(M()->SelectQuest(TEXT("Quest_0003")),TEXT("retained normal Quest_0003 selectable"));
  });Shot(TEXT("02_Heukgwan_NormalHard"));
  Do(TEXT("Heukgwan normal actual launch"),[this](){Click(M()->QuestWidget->GetFocusButton());});
  Wait(TEXT("Heukgwan map loaded"),[this](){return World()->GetName().Contains(TEXT("L_Raid03"));});
  Do(TEXT("Heukgwan map context"),[this](){FKnightQuestRunContext C;auto* GM=World()->GetAuthGameMode<AknightRaidGameMode>();
   Check(GM&&GI->GetFirstLocalPlayerController()->GetPawn()&&GI->GetSubsystem<UknightRaidSubsystem>()->GetActiveQuestRunContext(C)&&C.QuestId==TEXT("Quest_0003")&&C.StageId==TEXT("Stage_0003"),TEXT("actual normal Heukgwan launch resolves correct world and run"));});Shot(TEXT("03_Heukgwan_Entered"));
  Do(TEXT("Heukgwan return"),[this](){World()->GetAuthGameMode<AknightRaidGameMode>()->AbandonRaid();});Wait(TEXT("Heukgwan lobby"),[this](){return M()!=nullptr;});
  SelectSlot(1);Title();
  Do(TEXT("snapshot before cancel"),[this](){Bytes1=Disk(1);Bytes2=Disk(2);Bytes3=Disk(3);Click(Card(1)->GetDeleteButton());});
  Do(TEXT("delete dialog separated"),[this](){Check(Modal()&&F()->GetCurrentFlowState()==EKnightFlowState::Title&&S()->GetActiveFixedSlotNumber()==1,TEXT("delete opens modal without starting or changing slot"));});Shot(TEXT("04_DeleteConfirmation_1080"));
  Do(TEXT("cancel delete mouse"),[this](){Click(Card(2));T()->SelectFixedSlot(2);Check(Modal()&&S()->GetActiveFixedSlotNumber()==1,TEXT("delete modal blocks underlying card and stale callback"));Click(Modal()->GetWidgetFromName(TEXT("Btn_Cancel")));});
  Do(TEXT("cancel unchanged"),[this](){Check(!Modal()&&Disk(1)==Bytes1&&Disk(2)==Bytes2&&Disk(3)==Bytes3,TEXT("cancel preserves all slot bytes"));Card(1)->SetFocus();Key(EKeys::Down);Key(EKeys::Enter);});
  Do(TEXT("Esc delete"),[this](){Check(Modal()!=nullptr,TEXT("keyboard delete navigation does not activate slot"));Key(EKeys::Escape);});
  Do(TEXT("Esc unchanged"),[this](){Check(!Modal()&&Disk(1)==Bytes1,TEXT("Esc preserves target save"));Card(1)->GetDeleteButton()->SetFocus();Key(EKeys::Gamepad_FaceButton_Bottom);});
  Do(TEXT("pad cancel"),[this](){Check(Modal()!=nullptr,TEXT("gamepad event opens delete dialog"));Key(EKeys::Gamepad_DPad_Right);Key(EKeys::Gamepad_FaceButton_Right);});
  Do(TEXT("pad unchanged"),[this](){Check(!Modal()&&Disk(1)==Bytes1,TEXT("gamepad cancel preserves target save"));Click(Card(1)->GetDeleteButton());});
  Do(TEXT("confirm active with save in flight"),[this](){S()->RequestSave();S()->RequestSave();Check(S()->IsSaveInFlight(),TEXT("real async write and queued save outstanding"));
   Key(EKeys::Right);Key(EKeys::Enter);Key(EKeys::Enter);
   Check(S()->IsSlotDeletionPending()&&!S()->DeleteFixedSlot(1)&&!S()->SelectFixedSlot(2),TEXT("confirmed delete waits for write, blocks duplicate and switch"));});
  Do(TEXT("deletion committed"),[this](){Check(!Exists(1)&&!S()->HasSelectedSlot()&&!S()->GetSaveGame()&&Disk(2)==Bytes2&&Disk(3)==Bytes3,TEXT("only active slot deleted; other slots byte-identical"));Policy(false,false);
   Check(!F()->CanOpenMaintenance()&&!F()->CanOpenSockets(),TEXT("deleted/no active slot blocks access"));S()->RequestSave();});
  Do(TEXT("no resurrection"),[this](){Check(!Exists(1)&&Card(1)->GetSlotView().State==EKnightSaveSlotState::Empty&&!Card(1)->GetDeleteButton()->IsVisible(),TEXT("stale save cannot recreate deleted slot; card empty"));
   FFileHelper::SaveArrayToFile(Bytes2,*(FPaths::GetPath(Out)/TEXT("Slot2BeforeDelete.sav")));FFileHelper::SaveArrayToFile(Bytes3,*(FPaths::GetPath(Out)/TEXT("Slot3BeforeDelete.sav")));});Shot(TEXT("05_Deleted_1080"));
 }
 void QueueProfiles()
 {
  StartSlot(3);Do(TEXT("profile3 label"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();});Shot(TEXT("01_Profile3_Locked_1440"));
  SelectSlot(2);Do(TEXT("profile2 label"),[this](){State(EKnightTutorialProgress::Skipped,false);Labels();});Maintenance(false,TEXT("02_Profile2_Skipped_1440"));
  SelectSlot(1);Do(TEXT("profile1 label"),[this](){State(EKnightTutorialProgress::Completed,true);Labels();});Maintenance(true,TEXT("03_Profile1_Unlocked_1440"));
 }
 void QueueRecreate()
 {
  Do(TEXT("restart deletion"),[this](){TArray<uint8> B2,B3;FFileHelper::LoadFileToArray(B2,*(FPaths::GetPath(Out)/TEXT("Slot2BeforeDelete.sav")));FFileHelper::LoadFileToArray(B3,*(FPaths::GetPath(Out)/TEXT("Slot3BeforeDelete.sav")));
   Check(!Exists(1)&&Exists(2)&&Exists(3)&&Disk(2)==B2&&Disk(3)==B3,TEXT("restart deleted slot absent and other slots unchanged"));});
  Title();Shot(TEXT("01_Deleted_Restart_1440"));
  Do(TEXT("restart delete modal"),[this](){Click(Card(2)->GetDeleteButton());});Shot(TEXT("02_DeleteConfirmation_1440"));
  Do(TEXT("restart modal Esc"),[this](){Key(EKeys::Escape);});
  Do(TEXT("create deleted slot"),[this](){Click(Card(1));});Wait(TEXT("recreated lobby"),[this](){return M()!=nullptr;});
  Do(TEXT("recreated native progress"),[this](){State(EKnightTutorialProgress::Incomplete,false);auto* V=S()->GetSaveGame();Check(S()->GetActiveFixedSlotNumber()==1&&V->CompletedQuestIds.IsEmpty()&&V->StageRecords.IsEmpty()&&V->FirstDefeatedBossIds.IsEmpty()&&V->AppliedRaidRuns.IsEmpty()&&!P()->GetEquippedSocketItem(0),TEXT("recreated slot contains no old tutorial/raid/socket history"));Labels();});
  Shot(TEXT("03_Recreated_Locked_1440"));Map(true,TEXT("04_Recreated_TutorialMap_1440"));
  SelectSlot(2);Do(TEXT("skipped remains"),[this](){State(EKnightTutorialProgress::Skipped,false);});
  SelectSlot(3);Do(TEXT("incomplete remains"),[this](){State(EKnightTutorialProgress::Incomplete,false);});
  Do(TEXT("legacy restart"),[this](){Check(S()->SelectSlot(TEXT("Legacy")),TEXT("new process reloads legacy fixture"));});
  Do(TEXT("legacy restart intact"),[this](){Policy(true,true);Check(P()->NeedsTutorialProgressMigration()&&!P()->HasPassedTutorial()&&P()->GetEquippedSocketItem(0)==Repair&&S()->GetSaveGame()->CompletedQuestIds.Contains(TEXT("Quest_Heukgwan_Normal")),TEXT("legacy progress and assignment survive full process restart"));});
 }
 void QueueFinal()
 {
  StartSlot(1);Do(TEXT("recreated persistence"),[this](){State(EKnightTutorialProgress::Incomplete,false);Check(S()->GetSaveGame()->CompletedQuestIds.IsEmpty()&&S()->GetSaveGame()->StageRecords.IsEmpty(),TEXT("recreated native state survives another process restart"));});Map(true,TEXT("Final_Recreated_Map"));
 }
 void QueueDeleteVisual()
 {
  Do(TEXT("fresh visual namespace"),[this](){Check(!Exists(1)&&!Exists(2)&&!Exists(3),TEXT("visual regression uses separate empty namespace"));});
  StartSlot(1);Title();
  Do(TEXT("remember authored status position"),[this](){T()->ShowPage(EKnightTitlePage::Home);StatusAtHome=T()->GetWidgetFromName(TEXT("Text_Status"))->GetRenderTransform().Translation;T()->ShowPage(EKnightTitlePage::SaveSelect);Click(Card(1)->GetDeleteButton());});
  Shot(TEXT("01_DeleteConfirmation"));
  Do(TEXT("cancel mouse"),[this](){Check(Modal()!=nullptr,TEXT("delete modal visible"));Bytes1=Disk(1);Click(Modal()->GetWidgetFromName(TEXT("Btn_Cancel")));});
  Do(TEXT("cancel regression"),[this](){Check(!Modal()&&Disk(1)==Bytes1,TEXT("mouse cancel leaves exact save bytes"));Click(Card(1)->GetDeleteButton());});
  Do(TEXT("Esc regression"),[this](){Key(EKeys::Escape);});
  Do(TEXT("reopen and confirm"),[this](){Check(!Modal()&&Disk(1)==Bytes1,TEXT("Esc leaves exact save bytes"));Click(Card(1)->GetDeleteButton());});
  Do(TEXT("confirm repeated input"),[this](){Key(EKeys::Right);Key(EKeys::Enter);Key(EKeys::Enter);});
  Do(TEXT("status no footer overlap"),[this](){
   auto* Status=Cast<UTextBlock>(T()->GetWidgetFromName(TEXT("Text_Status")));auto* Hint=T()->GetWidgetFromName(TEXT("Txt_SaveCardHints"));
   Check(!Exists(1)&&!Modal()&&Card(1)->GetSlotView().State==EKnightSaveSlotState::Empty,TEXT("confirmed delete remains on empty card with no duplicate activation"));
   Check(Status&&Hint&&!Status->GetText().IsEmpty(),TEXT("delete feedback and keyboard hints present"));
   if(Status&&Hint){const auto& G=Status->GetCachedGeometry();const float Bottom=G.LocalToAbsolute(FVector2D(0,G.GetLocalSize().Y)).Y;const float Top=Hint->GetCachedGeometry().LocalToAbsolute(FVector2D::ZeroVector).Y;
    Check(Bottom+8<=Top,TEXT("delete feedback has clear gap above footer hints"));UE_LOG(LogTemp,Display,TEXT("TutorialIntegration footer statusBottom=%f hintsTop=%f"),Bottom,Top);}
  });Shot(TEXT("02_DeleteFeedback_Clear"));
  Do(TEXT("restore other pages"),[this](){T()->ShowPage(EKnightTitlePage::Home);Check(T()->GetWidgetFromName(TEXT("Text_Status"))->GetRenderTransform().Translation.Equals(StatusAtHome),TEXT("other title pages restore authored status placement"));});
 }
 void QueueLabels()
 {
  StartSlot(2);Do(TEXT("initial skipped label"),[this](){State(EKnightTutorialProgress::Skipped,false);Labels();});
  Maintenance(false,TEXT("01_Slot2_BeforeReturn"));
  SelectSlot(1);Do(TEXT("recreated label after maintenance"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();});Shot(TEXT("02_Slot1_AfterReturn"));
  SelectSlot(2);Do(TEXT("switch back skipped"),[this](){State(EKnightTutorialProgress::Skipped,false);});
  Maintenance(false,TEXT("03_Slot2_Again"));
  SelectSlot(3);Do(TEXT("third label after maintenance"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();});Shot(TEXT("04_Slot3_AfterReturn"));
  Map(true,TEXT("05_Slot3_Map"));Do(TEXT("map back"),[this](){Key(EKeys::Escape);});
  SelectSlot(2);Do(TEXT("profile after map reparent"),[this](){State(EKnightTutorialProgress::Skipped,false);Labels();});Shot(TEXT("06_Slot2_AfterMap"));
  Map(false,TEXT("07_Slot2_Map"));Do(TEXT("map back again"),[this](){Key(EKeys::Escape);});
  SelectSlot(1);Do(TEXT("profile after repeated map return"),[this](){State(EKnightTutorialProgress::Incomplete,false);Labels();});Shot(TEXT("08_Slot1_AfterMap"));
 }
 void MaintenanceInk(bool Allowed)
 {
  auto* Menu=M();auto* Button=Menu->Button_Maintenance.Get();
  auto* Label=Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Txt_Label")));
  Check(Button->GetIsEnabled()==Allowed&&F()->CanOpenMaintenance()==Allowed,TEXT("text presentation preserves authoritative access"));
  Check(!Menu->GetWidgetFromName(TEXT("MaintenanceTutorialLock"))&&!Menu->GetWidgetFromName(TEXT("MaintenanceLockLabel")),TEXT("removed shade and badge consume no widgets or space"));
  if(!Allowed)
  {
   Check(Label&&Label->GetColorAndOpacity().GetSpecifiedColor().Equals(FLinearColor(FColor(176,176,176))),TEXT("disabled ink stays gray after hover/focus/input"));
   Check(Button->GetExtension<UKnightButtonFillExtension>()->GetProgress()==0.f,TEXT("disabled button has no animated fill"));
   if(auto* Edge=Button->GetWidgetFromName(TEXT("Bracket_L")))Check(Edge->GetRenderOpacity()<.01f,TEXT("disabled button has no bright focus edge"));
  }
 }
 void HoverMaintenance(bool On)
 {
  const auto& G=M()->Button_Maintenance->GetCachedGeometry();const auto Pos=G.LocalToAbsolute(On?G.GetLocalSize()*.5:FVector2D(650,-200));
  FSlateApplication::Get().ProcessMouseMoveEvent(FPointerEvent(0,Pos,Pos,TSet<FKey>(),FKey(),0,FModifierKeysState()));
 }
 void QueueMaintenanceInk()
 {
  StartSlot(1);Do(TEXT("locked idle"),[this](){State(EKnightTutorialProgress::Incomplete,false);M()->SetFocus();HoverMaintenance(false);CameraBefore=GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation();});
  Do(TEXT("locked ink"),[this](){MaintenanceInk(false);});Shot(TEXT("01_Locked_Idle"));
  Do(TEXT("locked hover"),[this](){HoverMaintenance(true);});Do(TEXT("locked hover check"),[this](){MaintenanceInk(false);});Shot(TEXT("02_Locked_Hover"));
  Do(TEXT("blocked input"),[this](){Click(M()->Button_Maintenance);M()->SetFocus();Key(EKeys::I);M()->Button_Maintenance->SetFocus();Key(EKeys::Enter);Key(EKeys::Gamepad_FaceButton_Bottom);
   Check(!M()->ToggleMaterialsShortcut()&&!M()->ShowPage(EKnightMainMenuPage::Maintenance)&&!M()->ApplyPage(EKnightMainMenuPage::Maintenance,true),TEXT("I and direct/restore maintenance requests stay blocked"));
   M()->EnsureMaintenanceWidget();for(auto D:{EKnightMaintenanceDestination::Crafting,EKnightMaintenanceDestination::Enhancement,EKnightMaintenanceDestination::Sockets}){M()->OpenMaintenanceDestination(D);Check(!M()->MaintenanceWidget->Open(D),TEXT("direct shared maintenance Open stays blocked"));}
  });
  Do(TEXT("blocked focus check"),[this](){MaintenanceInk(false);Check(M()->GetCurrentPage()==EKnightMainMenuPage::Home&&!M()->MaintenanceSubmenu->IsVisible()&&CameraBefore.Equals(GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation(),.1),TEXT("blocked inputs keep menu and camera unchanged"));});Shot(TEXT("03_Locked_AfterInput"));
  SelectSlot(2);Do(TEXT("unlocked idle setup"),[this](){State(EKnightTutorialProgress::Skipped,false);M()->SetFocus();HoverMaintenance(false);});
  Do(TEXT("unlocked normal ink"),[this](){MaintenanceInk(true);auto* Label=Cast<UTextBlock>(M()->Button_Maintenance->GetWidgetFromName(TEXT("Txt_Label")));auto* Other=Cast<UTextBlock>(M()->Button_Settings->GetWidgetFromName(TEXT("Txt_Label")));Check(Label&&Other&&Label->GetColorAndOpacity()==Other->GetColorAndOpacity(),TEXT("unlock restores authored normal ink"));});Shot(TEXT("04_Unlocked_Idle"));
  Do(TEXT("unlocked hover"),[this](){HoverMaintenance(true);});Do(TEXT("unlocked hover check"),[this](){Check(M()->Button_Maintenance->GetExtension<UKnightButtonFillExtension>()->GetProgress()>.99f,TEXT("unlock restores full hover animation"));});Shot(TEXT("05_Unlocked_Hover"));
  Do(TEXT("unlocked confirm"),[this](){Click(M()->Button_Maintenance);});Do(TEXT("unlocked submenu"),[this](){Check(M()->MaintenanceSubmenu->IsVisible(),TEXT("unlocked mouse click opens existing submenu"));Click(M()->MaintenanceCraftingButton);});
  Do(TEXT("actual unlocked crafting"),[this](){Check(M()->IsMaintenanceDestinationOpen()&&M()->MaintenanceWidget->CanUseMaintenance(),TEXT("unlocked action enters actual maintenance"));Key(EKeys::Escape);});
  Do(TEXT("keyboard focus"),[this](){HoverMaintenance(false);M()->Button_Maintenance->SetFocus();});Do(TEXT("keyboard confirm"),[this](){Check(M()->Button_Maintenance->GetExtension<UKnightButtonFillExtension>()->GetProgress()>.99f,TEXT("unlocked keyboard focus restores existing fill"));Key(EKeys::Enter);Check(M()->MaintenanceSubmenu->IsVisible(),TEXT("unlocked Enter opens submenu"));M()->SetMaintenanceSubmenuOpen(false);M()->Button_Maintenance->SetFocus();Key(EKeys::Gamepad_FaceButton_Bottom);Check(M()->MaintenanceSubmenu->IsVisible(),TEXT("unlocked injected gamepad confirm opens submenu"));M()->SetMaintenanceSubmenuOpen(false);});
  SelectSlot(1);Do(TEXT("relocked focus"),[this](){HoverMaintenance(true);M()->Button_Maintenance->SetFocus();});Do(TEXT("relocked ink"),[this](){MaintenanceInk(false);});Shot(TEXT("06_Relocked_AfterReturn"));
 }
 bool Finish()
 {
  Report+=FString::Printf(TEXT("mode=%s checks=%d failures=%d step=%d/%d\n"),*Mode,Checks,Failures,Step,Steps.Num());
  FFileHelper::SaveStringToFile(Report,*(Out/(Failures?TEXT("FAILED.txt"):TEXT("PASSED.txt"))));FPlatformMisc::RequestExit(false);return false;
 }
 bool Tick(float)
 {
  if(Failures)return Finish();const double Now=FPlatformTime::Seconds();
  if(!GI.IsValid()||Now>Deadline){Check(false,TEXT("runtime timeout"));return Finish();}
  if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
  if(!World()||!World()->HasBegunPlay()||F()->IsTravelPending()||S()->IsSaveInFlight()||S()->IsSlotDeletionPending())return true;
  if(auto* L=GI->GetSubsystem<ULoadingScreenManager>();L&&L->GetLoadingScreenDisplayStatus())return true;
  if(!Steps.IsValidIndex(Step))return Finish();
  if(StepStarted==0)StepStarted=Now;
  if(Steps[Step].Run()){UE_LOG(LogTemp,Display,TEXT("TutorialIntegration STEP %s %d/%d %s world=%s"),*Mode,Step,Steps.Num(),*Steps[Step].Name,*World()->GetName());++Step;StepStarted=0;Next=Now+1.2;}
  else if(Now-StepStarted>30){FScreenshotRequest::RequestScreenshot(Out/TEXT("WaitFailure.png"),true,false);Check(false,TEXT("expected UI/world did not arrive within 30 seconds after loading completed"));}
  return true;
 }
 void Initialize()
 {
  Do(TEXT("initial assets and no-slot gates"),[this](){Repair=LoadObject<UknightSocketItemDefinition>(nullptr,TEXT("/Game/Knight/Items/Sockets/DA_Socket_RepairExpansion"));Attack=LoadObject<UknightSocketItemDefinition>(nullptr,TEXT("/Game/Knight/Items/Sockets/DA_Socket_AttackEfficiency"));
   Check(Repair&&Attack,TEXT("actual socket definitions loaded"));Assets.Emplace(const_cast<UknightSocketItemDefinition*>(Repair));Assets.Emplace(const_cast<UknightSocketItemDefinition*>(Attack));
   Check(!S()->HasSelectedSlot()&&!F()->CanOpenMaintenance()&&!F()->CanOpenSockets()&&!F()->SkipTutorial()&&!F()->CompleteTutorial(),TEXT("fresh process without active slot cannot access or complete"));Policy(false,false);
   const auto* C=UKnightQuestSettings::LoadCatalog();const auto* Q=C?C->FindQuest(TEXT("Quest_0001")):nullptr;FKnightStageDefinition D;
   Check(Q&&Q->GetPathName()==TEXT("/Game/Knight/Data/Quests/DA_Quest_Janyeol_Normal.DA_Quest_Janyeol_Normal")&&Q->StageId==TEXT("Stage_0001")&&Q->BossId==TEXT("Janyeol")&&Q->Difficulty==EKnightQuestDifficulty::Normal&&F()->FindStageDefinition(Q->StageId,D)&&D.GameplayMap.ToSoftObjectPath().GetLongPackageName()==TEXT("/Game/Knight/Maps/L_Raid01"),TEXT("authoritative first normal quest and map identity"));
  });
  if(Mode==TEXT("New"))QueueNew();else if(Mode==TEXT("Raid"))QueueRaid();else if(Mode==TEXT("Cleanup"))QueueCleanup();else if(Mode==TEXT("Profiles"))QueueProfiles();else if(Mode==TEXT("Recreate"))QueueRecreate();else if(Mode==TEXT("Final"))QueueFinal();else if(Mode==TEXT("DeleteVisual"))QueueDeleteVisual();else if(Mode==TEXT("Labels"))QueueLabels();else if(Mode==TEXT("MaintenanceInk"))QueueMaintenanceInk();else Check(false,TEXT("unknown test mode"));
 }
};
static FAutoConsoleCommandWithWorldAndArgs TutorialIntegrationCheckCommand(TEXT("knight.TutorialIntegrationCheck"),TEXT("Isolated Phase5 real flow. Args: output, New/Raid/Profiles/Cleanup/Recreate/Final/DeleteVisual/Labels."),
 FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
 {
  FString Dir,Namespace;
  if(!W||Args.Num()!=2||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir)||!Dir.Contains(TEXT("TutorialIntegrationTest"))
   ||!FPaths::ProjectSavedDir().Contains(TEXT("TutorialIntegrationTest"))||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("TutorialPhase5")))return;
  auto Run=MakeShared<FKnightTutorialIntegrationCheck>();Run->GI=W->GetGameInstance();Run->Out=Args[0];Run->Mode=Args[1];Run->Next=FPlatformTime::Seconds()+5;Run->Deadline=FPlatformTime::Seconds()+1800;
  IFileManager::Get().MakeDirectory(*Run->Out,true);Run->Initialize();FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT){return Run->Tick(DT);}));
 }));
#endif
