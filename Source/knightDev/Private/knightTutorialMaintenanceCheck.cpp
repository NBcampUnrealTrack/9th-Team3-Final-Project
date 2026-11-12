// Opt-in rendered integration check. Reads only isolated Phase 2 flow fixtures, never user saves.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonButtonBase.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightButtonFillExtension.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightProgressionSubsystem.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

struct FKnightTutorialMaintenanceCheck
{
 TWeakObjectPtr<UGameInstance> GI;
 FString Out, Report;
 TFunction<void()> PendingVisualAction;
 int32 Step=0, Checks=0, Failures=0;
 double Next=0, Deadline=0;
 FVector CameraBefore;
 int64 Money=0;
 TMap<FPrimaryAssetId,int32> Items;
 void Check(bool Pass,const TCHAR* Label)
 {
  ++Checks; Failures+=!Pass; Report+=FString::Printf(TEXT("%s %s\n"),Pass?TEXT("PASS"):TEXT("FAIL"),Label);
  UE_LOG(LogTemp,Display,TEXT("TutorialMaintenanceCheck %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),Label);
 }
 bool Finish()
 {
  Report+=FString::Printf(TEXT("checks=%d failures=%d\n"),Checks,Failures);
  FFileHelper::SaveStringToFile(Report,*(Out/(Failures?TEXT("FAILED.txt"):TEXT("PASSED.txt"))));
  FPlatformMisc::RequestExit(false);return false;
 }
 void Capture(const TCHAR* Name){FScreenshotRequest::RequestScreenshot(Out/Name,true,false);}
 void Key(FKey K)
 {
  FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
  FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
 }
 void Click(UWidget* W)
 {
  if(!W){Check(false,TEXT("click target exists"));return;}
  const auto& G=W->GetCachedGeometry();const FVector2D P=G.LocalToAbsolute(G.GetLocalSize()*.5);
  TSet<FKey> Down;Down.Add(EKeys::LeftMouseButton);
  FPointerEvent Press(0,P,P,Down,EKeys::LeftMouseButton,0,FModifierKeysState());
  FSlateApplication::Get().ProcessMouseMoveEvent(Press);FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,Press);
  FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,P,P,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
 }
 UKnightMainMenuWidget* Menu(UWorld* W)
 {
  TArray<UUserWidget*> Found;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Found,UKnightMainMenuWidget::StaticClass(),false);
  for(auto* It:Found)if(It->IsVisible())return Cast<UKnightMainMenuWidget>(It);return nullptr;
 }
 void Labels(UKnightMainMenuWidget* M,const TCHAR* Phase)
 {
  for(auto* B:{M->Button_Stage.Get(),M->Button_Maintenance.Get(),M->Button_Settings.Get(),M->Button_Codex.Get(),M->Button_ReturnToTitle.Get()})
   if(auto* T=B?Cast<UTextBlock>(B->GetWidgetFromName(TEXT("Txt_Label"))):nullptr)
   {
    Check(!T->GetText().IsEmpty(),TEXT("main-menu label data present (pixels checked separately)"));
    UE_LOG(LogTemp,Display,TEXT("TutorialMaintenanceCheck label phase=%s button=%s text=%s opacity=%f color=%s size=%s"),
     Phase,*B->GetName(),*T->GetText().ToString(),T->GetRenderOpacity(),*T->GetColorAndOpacity().GetSpecifiedColor().ToString(),*T->GetCachedGeometry().GetLocalSize().ToString());
   }
 }
 void HomeState(UKnightMainMenuWidget* M,bool Allowed)
 {
  Check(M && M->GetCurrentPage()==EKnightMainMenuPage::Home,TEXT("hangar home remains selected"));if(!M)return;
  Check(M->Button_Maintenance->IsVisible() && M->Button_Maintenance->GetIsEnabled()==Allowed,TEXT("maintenance stays visible and enabled only for allowed profile"));
  Check(M->MaintenanceLock && M->MaintenanceLock->IsVisible()==!Allowed && M->MaintenanceLockLabel && M->MaintenanceLockLabel->IsVisible()==!Allowed,TEXT("local black lock overlay and badge follow profile"));
  if(!Allowed && M->MaintenanceLockLabel->GetCachedGeometry().GetLocalSize().X>0)
   Check(M->MaintenanceLockLabel->GetCachedGeometry().GetAbsolutePosition().X >= M->Button_Maintenance->GetCachedGeometry().LocalToAbsolute(M->Button_Maintenance->GetCachedGeometry().GetLocalSize()).X,TEXT("lock badge does not overlap maintenance label"));
 }
 void Blocked(UKnightMainMenuWidget* M)
 {
  auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>();
  const int64 BeforeMoney=Saves->GetSaveGame()->Money;const auto BeforeItems=Saves->GetSaveGame()->ItemCounts;
  Check(!M->ShowPage(EKnightMainMenuPage::Maintenance) && !M->ToggleMaterialsShortcut()
   && !M->ShowPage(EKnightMainMenuPage::Inventory) && !M->ApplyPage(EKnightMainMenuPage::Maintenance,true),TEXT("submenu, I/legacy Materials, and page restoration cannot bypass gate"));
  M->EnsureMaintenanceWidget();auto* W=M->MaintenanceWidget.Get();Check(W!=nullptr,TEXT("shared maintenance widget loads"));if(!W)return;
  for(auto D:{EKnightMaintenanceDestination::Crafting,EKnightMaintenanceDestination::Enhancement,EKnightMaintenanceDestination::Sockets})
  {
   M->OpenMaintenanceDestination(D);Check(!W->Open(D) && !W->IsVisible() && !W->CanUseMaintenance(),TEXT("direct destination and shared-widget Open rejected"));
  }
  W->RestoreWeaponEquipmentSelection();W->RequestExecute();W->ExecuteSelection();W->RequestWeaponUpgrade();W->UnequipSelection();
  W->RequestSocketEquip();W->RequestSocketUnequip();W->ConfirmMaterialSale();W->EquipCraftResult();W->ConfirmEquipmentReplacement();
  W->BeginEntrance(nullptr,FSimpleDelegate::CreateLambda([this](){Check(false,TEXT("blocked entrance callback unexpectedly executed"));}));
  Check(!W->IsTransitionActive() && !W->IsVisible(),TEXT("stale restoration/entrance callbacks cannot reveal controls"));
  Check(Saves->GetSaveGame()->Money==BeforeMoney && Saves->GetSaveGame()->ItemCounts.OrderIndependentCompareEqual(BeforeItems),TEXT("blocked UI callbacks do not change resources or inventory"));
  M->HandleMaintenanceClicked();M->SetMaintenanceSubmenuOpen(true);
  Check(!M->MaintenanceSubmenu || !M->MaintenanceSubmenu->IsVisible(),TEXT("stale menu click cannot expose submenu"));
  HomeState(M,false);
 }
 bool Tick(float)
 {
  const double Now=FPlatformTime::Seconds();if(!GI.IsValid()||Now>Deadline){Check(false,TEXT("runtime timeout"));return Finish();}
  if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
  auto* W=GI->GetWorld();if(!W||!W->HasBegunPlay())return true;
  auto* Flow=GI->GetSubsystem<UKnightGameFlowSubsystem>();auto* Saves=GI->GetSubsystem<UknightSaveSubsystem>();auto* P=GI->GetSubsystem<UknightProgressionSubsystem>();
  if(Flow->IsTravelPending()||Saves->IsSaveInFlight())return true;
  if(auto* L=GI->GetSubsystem<ULoadingScreenManager>();L&&L->GetLoadingScreenDisplayStatus())return true;
  auto* M=Menu(W);
  if(PendingVisualAction){auto Action=MoveTemp(PendingVisualAction);Action();Next=Now+1;return true;}
  UE_LOG(LogTemp,Display,TEXT("TutorialMaintenanceCheck step=%d world=%s"),Step,*W->GetName());
  if(Step>0&&!M)return true;
  switch(Step)
  {
  case 0:
   Check(!Saves->HasSelectedSlot()&&!P->IsMaintenanceUnlocked()&&!Flow->CanOpenMaintenance(),TEXT("no selected save blocks maintenance"));
   Check(Saves->DoesSlotExist(TEXT("Aborted"))&&Saves->SelectSlot(TEXT("Aborted")),TEXT("read persisted incomplete isolated profile"));
   Check(Flow->RequestOpenMainMenu(),TEXT("enter actual hangar"));break;
  case 1:HomeState(M,false);Labels(M,TEXT("first"));Capture(TEXT("01_First_Locked.png"));break;
  case 2:
   CameraBefore=GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation();
   Blocked(M);Click(M->Button_Maintenance);M->SetFocus();Key(EKeys::I);M->Button_Maintenance->SetFocus();Key(EKeys::Enter);Key(EKeys::Gamepad_FaceButton_Bottom);break;
  case 3:
   HomeState(M,false);Check(CameraBefore.Equals(GI->GetFirstLocalPlayerController()->PlayerCameraManager->GetCameraLocation(),.1),TEXT("blocked entry never starts maintenance camera"));
   Capture(TEXT("02_Locked_After_Input.png"));PendingVisualAction=[this,Saves](){Check(Saves->SelectSlot(TEXT("Completed")),TEXT("load separately persisted Completed profile"));};break;
  case 4:
   HomeState(M,true);Check(P->GetTutorialProgress()==EKnightTutorialProgress::Completed&&P->IsMaintenanceUnlocked(),TEXT("saved Completed unlocks maintenance on restart"));
   Money=Saves->GetSaveGame()->Money;Items=Saves->GetSaveGame()->ItemCounts;Capture(TEXT("03_Completed_Unlocked.png"));PendingVisualAction=[this,M](){Click(M->Button_Maintenance);};break;
  case 5:
   Check(M->MaintenanceSubmenu&&M->MaintenanceSubmenu->IsVisible(),TEXT("mouse click opens unlocked maintenance submenu"));Click(M->MaintenanceCraftingButton);break;
  case 6:
   Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->CanUseMaintenance()&&M->MaintenanceWidget->Category==0,TEXT("actual crafting screen opens after unlock"));
   Capture(TEXT("04_Completed_Crafting.png"));PendingVisualAction=[M](){M->MaintenanceWidget->SetCategory(2,true);};break;
  case 7:
   Check(M->MaintenanceWidget->Category==2 && M->MaintenanceWidget->EquipmentSlotButtons.Num()==5,TEXT("equipment overview keeps all five slots"));
   M->MaintenanceWidget->SelectEquipmentSlot(knightGameplayTags::Equipment_Slot_Weapon);
   Capture(TEXT("05_Equipment.png"));PendingVisualAction=[M](){M->MaintenanceWidget->RequestNearbyWeaponEnhancement();};break;
  case 8:
   Check(M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Enhancement && M->bReturnToWeaponEquipment,TEXT("equipped weapon enhancement shortcut remains connected"));
   Capture(TEXT("06_Enhancement.png"));PendingVisualAction=[this](){Key(EKeys::Escape);};break;
  case 9:
   Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->Category==2&&M->MaintenanceWidget->SelectedEquipmentSlot==knightGameplayTags::Equipment_Slot_Weapon,TEXT("shortcut Back returns to weapon equipment selection"));
   M->MaintenanceWidget->SetCategory(4,true);break;
  case 10:
   Check(M->MaintenanceWidget->IsMaterialsViewOpen(),TEXT("materials screen remains accessible"));Capture(TEXT("07_Materials.png"));
   Check(Saves->GetSaveGame()->Money==Money && Saves->GetSaveGame()->ItemCounts.OrderIndependentCompareEqual(Items),TEXT("screen navigation spends nothing and preserves ownership"));
   PendingVisualAction=[this,Saves](){Check(Saves->SelectSlot(TEXT("Aborted")),TEXT("switch open maintenance to incomplete profile"));};break;
  case 11:
   HomeState(M,false);Check(M->MaintenanceWidget&&!M->MaintenanceWidget->IsVisible()&&!M->MaintenanceWidget->IsTransitionActive(),TEXT("profile switch closes old screen and cancels old animation"));
   Blocked(M);Capture(TEXT("08_Switched_Locked.png"));PendingVisualAction=[this,Saves](){Check(Saves->SelectSlot(TEXT("Skipped")),TEXT("load persisted Skipped profile"));};break;
  case 12:
   HomeState(M,true);Check(P->GetTutorialProgress()==EKnightTutorialProgress::Skipped&&P->IsMaintenanceUnlocked(),TEXT("saved Skipped unlocks maintenance on restart"));
   Capture(TEXT("09_Skipped_Unlocked.png"));PendingVisualAction=[this,M](){M->SetFocus();Key(EKeys::I);};break;
  case 13:
   Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->IsMaterialsViewOpen(),TEXT("injected I opens actual Materials after skip"));Key(EKeys::Escape);break;
  case 14:
   HomeState(M,true);Labels(M,TEXT("reentry"));Capture(TEXT("10_Home_Reentry.png"));
   PendingVisualAction=[this,M](){M->Button_Maintenance->SetFocus();Key(EKeys::Enter);};break;
  case 15:
   Check(M->MaintenanceSubmenu&&M->MaintenanceSubmenu->IsVisible(),TEXT("keyboard Enter activates unlocked maintenance"));
   M->MaintenanceEnhancementButton->SetFocus();Key(EKeys::Enter);break;
  case 16:
   Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->GetDestination()==EKnightMaintenanceDestination::Enhancement,TEXT("keyboard Enter opens enhancement without attempting it"));
   Check(Saves->SelectSlot(TEXT("Completed")),TEXT("allowed-to-allowed profile switch"));break;
  case 17:
   HomeState(M,true);M->Button_Maintenance->SetFocus();Key(EKeys::Gamepad_FaceButton_Bottom);break;
  case 18:
   Check(M->MaintenanceSubmenu&&M->MaintenanceSubmenu->IsVisible(),TEXT("synthetic gamepad confirm activates unlocked maintenance"));
   M->MaintenanceSocketsButton->SetFocus();Key(EKeys::Gamepad_FaceButton_Bottom);break;
  case 19:
   Check(M->GetCurrentPage()==EKnightMainMenuPage::Home&&!M->MaintenanceSocketsButton->GetIsEnabled(),TEXT("Phase4 socket gate preserves maintenance access but requires first normal clear"));
   Check(Saves->SelectSlot(TEXT("Legacy")),TEXT("load persisted legacy fixture"));break;
  case 20:
   HomeState(M,true);Check(P->NeedsTutorialProgressMigration()&&!P->HasPassedTutorial()&&P->IsMaintenanceUnlocked(),TEXT("legacy access retained without marking tutorial passed"));
   M->ShowPage(EKnightMainMenuPage::Maintenance);M->OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting);break;
  case 21:
   Check(M->IsMaintenanceDestinationOpen()&&M->MaintenanceWidget->CanUseMaintenance(),TEXT("legacy actually opens crafting"));Capture(TEXT("11_Legacy_Crafting.png"));
   PendingVisualAction=[this,Saves](){Check(Saves->SelectSlot(TEXT("Aborted")),TEXT("return legacy to incomplete profile"));};break;
  case 22:
   HomeState(M,false);M->ShowPage(EKnightMainMenuPage::Stage);break;
  case 23:Check(M->SelectQuest(TEXT("Quest_0004")),TEXT("incomplete tutorial remains selectable"));break;
  case 24:
   if(auto* B=Cast<UUserWidget>(M->QuestWidget->GetFocusButton()))if(auto* T=Cast<UTextBlock>(B->GetWidgetFromName(TEXT("Txt_Label"))))
    UE_LOG(LogTemp,Display,TEXT("TutorialMaintenanceCheck map label=%s opacity=%f size=%s"),*T->GetText().ToString(),T->GetRenderOpacity(),*T->GetCachedGeometry().GetLocalSize().ToString());
   Capture(TEXT("12_Map_FirstEntry.png"));PendingVisualAction=[M](){M->RequestBack();};break;
  case 25:HomeState(M,false);M->ShowPage(EKnightMainMenuPage::Stage);break;
  case 26:M->SelectQuest(TEXT("Quest_0004"));break;
  case 27:Capture(TEXT("13_Map_Reentry.png"));break;
  case 28:
   M->ApplyPage(EKnightMainMenuPage::Home,true);Saves->SelectSlot(TEXT("Completed"));M->Button_Stage->SetFocus();
   FSlateApplication::Get().ProcessMouseMoveEvent(FPointerEvent(0,FVector2D(1500,500),FVector2D(120,650),TSet<FKey>(),FKey(),0,FModifierKeysState()));break;
  case 29:
   HomeState(M,true);Check(M->Button_Maintenance->GetExtension<UKnightButtonFillExtension>()->GetProgress()==0.f,TEXT("unlocked idle button has no stuck hover/pressed fill"));
   Capture(TEXT("14_Unlocked_Idle.png"));break;
  case 30:return Finish();
  }
  ++Step;Next=Now+2.5;return true;
 }
};
static FAutoConsoleCommandWithWorldAndArgs TutorialMaintenanceCheckCommand(TEXT("knight.TutorialMaintenanceCheck"),TEXT("Isolated maintenance access/capture check after TutorialFlowCheck."),
 FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World)
 {
  FString Dir,Namespace;
  if(!World||Args.IsEmpty()||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir)||!Dir.Contains(TEXT("TutorialFlowTest"))
   ||!FPaths::ProjectSavedDir().Contains(TEXT("TutorialFlowTest"))||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("TutorialPhase3")))return;
  auto T=MakeShared<FKnightTutorialMaintenanceCheck>();T->GI=World->GetGameInstance();T->Out=Args[0];T->Deadline=FPlatformTime::Seconds()+900;T->Next=FPlatformTime::Seconds()+5;
  IFileManager::Get().MakeDirectory(*T->Out,true);FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float DT){return T->Tick(DT);}));
 }));
#endif
