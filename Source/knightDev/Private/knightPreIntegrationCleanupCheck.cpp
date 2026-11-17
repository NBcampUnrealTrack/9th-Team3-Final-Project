// Opt-in focused runtime checks. Never available in packaged builds or outside an isolated UserDir.
#if WITH_EDITOR
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Menu/UI/KnightTitleMenuWidget.h"
#include "Menu/UI/KnightSaveSlotCard.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Menu/UI/KnightOperationMapStateSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Screens/knightConfirmModal.h"
#include "UnrealClient.h"

namespace KnightPreIntegrationCheck
{
struct FRun : TSharedFromThis<FRun>
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Out, Report; bool Read = false;
	int32 Step = 0, Checks = 0, Failures = 0, DeleteEvents = 0;
	double Next = 0, Deadline = 0;
	TArray<uint8> Bytes1, Bytes2, Bytes3;
	void Check(bool OK, const TCHAR* Label)
	{
		++Checks; Failures += !OK;
		Report += FString::Printf(TEXT("%s %s\n"), OK ? TEXT("PASS") : TEXT("FAIL"), Label);
		UE_LOG(LogTemp, Display, TEXT("PreIntegrationCheck %s %s"), OK ? TEXT("PASS") : TEXT("FAIL"), Label);
	}
	bool Finish()
	{
		Report += FString::Printf(TEXT("checks=%d failures=%d step=%d\n"), Checks, Failures, Step);
		FFileHelper::SaveStringToFile(Report, *(Out / (Failures ? TEXT("FAILED.txt") : TEXT("PASSED.txt"))));
		FPlatformMisc::RequestExit(false); return false;
	}
	template<class T> T* Widget()
	{
		TArray<UUserWidget*> Found; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GI->GetWorld(),Found,T::StaticClass(),false);
		for (auto* W : Found) if (W->IsVisible()) return Cast<T>(W);
		return nullptr;
	}
	UknightConfirmModal* Modal()
	{
		TArray<UUserWidget*> Found; UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GI->GetWorld(),Found,UknightConfirmModal::StaticClass(),false);
		for (auto* W : Found) if (Cast<UknightConfirmModal>(W)->IsActivated()) return Cast<UknightConfirmModal>(W);
		return nullptr;
	}
	void Key(FKey K)
	{
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(K,FModifierKeysState(),0,false,0,0));
	}
	void Click(UWidget* W)
	{
		if (!W) { Check(false,TEXT("mouse target exists")); return; }
		const FVector2D P=W->GetCachedGeometry().LocalToAbsolute(W->GetCachedGeometry().GetLocalSize()*.5);
		TSet<FKey> Down; Down.Add(EKeys::LeftMouseButton);
		FPointerEvent E(0,P,P,Down,EKeys::LeftMouseButton,0,FModifierKeysState());
		FSlateApplication::Get().ProcessMouseMoveEvent(E);
		FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,E);
		FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0,P,P,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState()));
	}
	UKnightSaveSlotCard* Card(int32 N)
	{
		auto* T=Widget<UKnightTitleMenuWidget>();
		return T?Cast<UKnightSaveSlotCard>(T->WidgetTree->FindWidget(*FString::Printf(TEXT("Button_Slot%d"),N))):nullptr;
	}
	void DeleteClick(int32 N) { auto* C=Card(N); Click(C?C->GetDeleteButton():nullptr); }
	void ModalClick(const TCHAR* Name) { auto* M=Modal(); Click(M?M->WidgetTree->FindWidget(Name):nullptr); }
	void Capture(const TCHAR* Name) { FScreenshotRequest::RequestScreenshot(Out/Name,true,false); }
	TArray<uint8> Disk(int32 N)
	{
		TArray<uint8> Bytes; UGameplayStatics::LoadDataFromSlot(Bytes,GI->GetSubsystem<UknightSaveSubsystem>()->GetFixedSlotFileName(N),0); return Bytes;
	}
	bool Exists(int32 N) { return UGameplayStatics::DoesSaveGameExist(GI->GetSubsystem<UknightSaveSubsystem>()->GetFixedSlotFileName(N),0); }
	void Seed(int32 N)
	{
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>(); Check(S->SelectFixedSlot(N),TEXT("isolated fixed slot selected"));
		auto* D=S->GetSaveGame(); if(!D) return;
		D->Money=100000+N; D->TotalPlayTime=3600*N;
		D->bHasTutorialProgressData=N!=2; D->TutorialProgress=N==3?EKnightTutorialProgress::Skipped:EKnightTutorialProgress::Completed;
		D->CompletedQuestIds={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003"),TEXT("Quest_Heukgwan_Normal")};
		D->StageRecords.FindOrAdd(TEXT("Stage_0003")).ClearCount=2;
		S->RequestSave();
	}
	bool Tick(float)
	{
		if (Failures) return Finish(); // Stop safely before later steps assume a successful navigation.
		const double Now=FPlatformTime::Seconds();
		if(!GI.IsValid()||Now>Deadline) { Check(false,TEXT("runtime deadline or instance lost")); return Finish(); }
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested()) return true;
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>(); auto* P=GI->GetSubsystem<UknightProgressionSubsystem>();
		auto* F=GI->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Loading=GI->GetSubsystem<ULoadingScreenManager>();
		if(!S||!F||F->IsTravelPending()||S->IsSaveInFlight()||S->IsSlotDeletionPending()||(Loading&&Loading->GetLoadingScreenDisplayStatus()))return true;
		auto* T=Widget<UKnightTitleMenuWidget>(); auto* M=Widget<UKnightMainMenuWidget>();
		if(Read)
		{
			switch(Step)
			{
			case 0:
				Check(!Exists(1)&&Exists(2)&&!Exists(3),TEXT("restart: deleted slots remain absent and slot 2 remains"));
				FFileHelper::LoadFileToArray(Bytes2,*(FPaths::GetPath(Out)/TEXT("Slot2Before.sav")));
				Check(Disk(2)==Bytes2,TEXT("restart: untouched slot 2 byte-identical")); Key(EKeys::Enter); break;
			case 1: Key(EKeys::Enter); break;
			case 2: if(!T||!T->ShowPage(EKnightTitlePage::SaveSelect))return true; break;
			case 3:
				Check(Card(1)&&!Card(1)->GetDeleteButton()->IsVisible()&&Card(2)->GetDeleteButton()->IsVisible()&&!Card(3)->GetDeleteButton()->IsVisible(),TEXT("delete shown only for occupied cards after restart"));
				Capture(TEXT("Read_EmptySlots_2560.png")); break;
			case 4: Click(Card(1)); break;
			case 5:
				if(F->GetCurrentFlowState()!=EKnightFlowState::MainMenu||!M)return true;
				Check(S->GetActiveFixedSlotNumber()==1&&Exists(1),TEXT("empty slot recreated through actual card/start/save/lobby flow"));
				Check(S->GetSaveGame()->bHasTutorialProgressData&&!P->NeedsTutorialProgressMigration()&&!P->HasPassedTutorial()
					&&P->GetTutorialProgress()==EKnightTutorialProgress::Incomplete&&!P->IsMaintenanceUnlocked()&&!P->IsSocketUnlocked(),TEXT("recreated slot native incomplete tutorial, maintenance/socket locked"));
				M->ShowPage(EKnightMainMenuPage::Stage); break;
			case 6:
				{const auto* C=UKnightQuestSettings::LoadCatalog(); int32 Visible=0; for(const UKnightQuestDefinition* Q:C->Quests) Visible+=C->IsQuestVisibleForProfile(Q->QuestId,GI.Get());
				Check(Visible==1&&C->IsQuestVisibleForProfile(TEXT("Quest_0004"),GI.Get()),TEXT("recreated slot map exposes tutorial alone"));}
				Capture(TEXT("Read_NewSlot_TutorialOnly.png")); break;
			case 7: F->RequestOpenTitle(); break;
			case 8: if(!T)return true; Key(EKeys::Enter); break;
			case 9: if(!T)return true; T->ShowPage(EKnightTitlePage::SaveSelect); break;
			case 10: Click(Card(2)); break;
			case 11:
				if(F->GetCurrentFlowState()!=EKnightFlowState::MainMenu||!M)return true;
				Check(S->GetActiveFixedSlotNumber()==2&&P->NeedsTutorialProgressMigration()&&P->IsMaintenanceUnlocked()&&P->IsSocketUnlocked(),TEXT("legacy fixture retains access without tutorial migration"));
				Check(S->GetSaveGame()->CompletedQuestIds.Contains(TEXT("Quest_0003"))&&S->GetSaveGame()->CompletedQuestIds.Contains(TEXT("Quest_Heukgwan_Normal")),TEXT("old exploration/removed placeholder records load unchanged"));
				{auto& Context=GI->GetSubsystem<UKnightOperationMapStateSubsystem>()->Profiles.FindOrAdd(S->GetActiveSlotId()); Context.RegionId=TEXT("Region_Heukgwan");Context.QuestId=TEXT("Quest_Heukgwan_Normal");}
				M->ShowPage(EKnightMainMenuPage::Stage); break;
			case 12:
				Check(M&&!M->SelectQuest(TEXT("Quest_Heukgwan_Normal")),TEXT("stale removed quest selection rejected"));
				{FText Why; Check(!F->RequestStartQuest(TEXT("Quest_Heukgwan_Normal"),Why)&&!F->IsTravelPending(),TEXT("removed quest cannot launch via direct stale ID"));}
				Check(M&&M->SelectQuest(TEXT("Quest_0003")),TEXT("retained normal explicitly selectable")); break;
			case 13:
				{const auto* C=UKnightQuestSettings::LoadCatalog(); int32 Num=0;
				for(const UKnightQuestDefinition* Q:C->Quests) if(Q&&Q->BossId==TEXT("Heukgwan")){++Num;FKnightStageDefinition D; Check(!Q->bMapExplorationOnly&&F->FindStageDefinition(Q->StageId,D)&&D.GameplayMap.ToSoftObjectPath().GetLongPackageName()==TEXT("/Game/Knight/Maps/L_Raid03"),TEXT("retained Heukgwan quest resolves shared Raid03 map, not exploration"));}
				Check(Num==2,TEXT("exactly normal and hard Heukgwan definitions"));
				FText Why; const bool NormalAvailable=C->CanSelectQuest(TEXT("Quest_0003"),GI.Get(),Why);
				Check(C->CanSelectQuest(TEXT("Quest_Heukgwan_Hard"),GI.Get(),Why)==(NormalAvailable && S->HasPersistedQuestCompletion(TEXT("Quest_0003"))),TEXT("hard requires saved Heukgwan normal completion"));}
				Capture(TEXT("Read_Heukgwan_NormalHard.png")); break;
			case 14: return Finish();
			}
		}
		else
		{
			switch(Step)
			{
			case 0: if(!T)return true; Check(!Exists(1)&&!Exists(2)&&!Exists(3),TEXT("fresh isolated test slots")); Key(EKeys::Enter); break;
			case 1: Key(EKeys::Enter); break;
			case 2: Seed(1); break;
			case 3: Seed(2); break;
			case 4: Seed(3); break;
			case 5:
				Bytes1=Disk(1);Bytes2=Disk(2);Bytes3=Disk(3);
				FFileHelper::SaveArrayToFile(Bytes2,*(FPaths::GetPath(Out)/TEXT("Slot2Before.sav")));
				if(!T||!T->ShowPage(EKnightTitlePage::SaveSelect))return true; break;
			case 6: Capture(TEXT("01_DeleteButtons.png")); break;
			case 7: DeleteClick(1); break;
			case 8:
				Check(Modal()&&F->GetCurrentFlowState()==EKnightFlowState::Title&&S->GetActiveFixedSlotNumber()==3&&T->GetSelectedSlotNumber()==3,TEXT("delete click opens common modal without selecting/loading slot"));
				Capture(TEXT("02_CommonDeleteConfirmation.png")); break;
			case 9: Click(Card(2)); T->SelectFixedSlot(2); Check(S->GetActiveFixedSlotNumber()==3&&Modal(),TEXT("modal blocks background click and direct stale activation")); ModalClick(TEXT("Btn_Cancel")); break;
			case 10:
				Check(!Modal()&&Disk(1)==Bytes1&&Disk(2)==Bytes2&&Disk(3)==Bytes3,TEXT("mouse cancel changes no save bytes"));
				Card(2)->SetFocus(); Key(EKeys::Down); break;
			case 11: Key(EKeys::Enter); break;
			case 12:
				Check(Modal()!=nullptr,TEXT("keyboard down/enter opens delete instead of starting slot"));
				Key(EKeys::Right);
				if(auto* Dialog=Modal()) { auto* Confirm=Dialog->WidgetTree->FindWidget(TEXT("Btn_Confirm")); Check(Confirm&&(Confirm->HasUserFocus(Dialog->GetOwningPlayer())||Confirm->HasUserFocusedDescendants(Dialog->GetOwningPlayer())),TEXT("keyboard direction reaches confirmation action")); }
				Key(EKeys::Escape); break;
			case 13:
				Check(!Modal()&&Disk(2)==Bytes2&&F->GetCurrentFlowState()==EKnightFlowState::Title,TEXT("Esc cancellation preserves file and page"));
				Card(3)->GetDeleteButton()->SetFocus(); Key(EKeys::Gamepad_FaceButton_Bottom); break;
			case 14:
				Check(Modal()!=nullptr,TEXT("gamepad confirm opens delete modal")); Key(EKeys::Gamepad_DPad_Right);
				if(auto* Dialog=Modal()) { auto* Confirm=Dialog->WidgetTree->FindWidget(TEXT("Btn_Confirm")); Check(Confirm&&(Confirm->HasUserFocus(Dialog->GetOwningPlayer())||Confirm->HasUserFocusedDescendants(Dialog->GetOwningPlayer())),TEXT("gamepad direction reaches confirmation action")); }
				Key(EKeys::Gamepad_FaceButton_Right); break;
			case 15:
				Check(!Modal()&&Disk(3)==Bytes3,TEXT("gamepad back cancels without changes")); DeleteClick(1); break;
			case 16: S->DebugFailNextDelete(); ModalClick(TEXT("Btn_Confirm")); break;
			case 17:
				Check(Exists(1)&&Disk(1)==Bytes1&&Card(1)->GetSlotView().State==EKnightSaveSlotState::Ready,TEXT("delete failure retains file, ownership and occupied card"));
				Capture(TEXT("03_DeleteFailure.png")); break;
			case 18:
				Check(S->SelectFixedSlot(1),TEXT("select active profile for inflight deletion"));
				GI->GetSubsystem<UKnightOperationMapStateSubsystem>()->Profiles.FindOrAdd(TEXT("Default")).QuestId=TEXT("Quest_0003");
				S->RequestSave();S->RequestSave(); // Real asynchronous write plus queued follow-up.
				Check(S->IsSaveInFlight()&&S->DeleteFixedSlot(1)&&S->IsSlotDeletionPending(),TEXT("active deletion waits for actual outstanding write"));
				Check(!S->DeleteFixedSlot(1)&&!S->SelectFixedSlot(2),TEXT("pending deletion rejects duplicate delete/profile switch")); S->RequestSave(); break;
			case 19:
				Check(!Exists(1)&&!S->GetSaveGame()&&!S->HasSelectedSlot()&&!S->IsSaveInFlight(),TEXT("active delete clears file, memory and queued saves"));
				Check(!P->IsMaintenanceUnlocked()&&!P->IsSocketUnlocked()&&!GI->GetSubsystem<UKnightOperationMapStateSubsystem>()->Profiles.Contains(TEXT("Default")),TEXT("active delete clears access and stale map context"));
				Check(Disk(2)==Bytes2&&Disk(3)==Bytes3,TEXT("active delete touches no other fixed slot"));
				S->RequestSave(); break; // A stale save callback must never recreate the file.
			case 20:
				Check(!Exists(1)&&Card(1)->GetSlotView().State==EKnightSaveSlotState::Empty&&!Card(1)->GetDeleteButton()->IsVisible(),TEXT("deleted card empty and stale save cannot recreate file"));
				Capture(TEXT("04_ActiveSlotDeleted.png")); break;
			case 21: DeleteClick(3); break;
			case 22:
				Key(EKeys::Gamepad_DPad_Right); Key(EKeys::Gamepad_FaceButton_Bottom); Key(EKeys::Enter); Key(EKeys::Enter); break;
			case 23:
				Check(!Exists(3)&&Disk(2)==Bytes2&&!Exists(1)&&F->GetCurrentFlowState()==EKnightFlowState::Title,TEXT("confirmed inactive delete affects only target; rapid confirmation cannot start game"));
				Check(Card(2)->GetSlotView().bActive&&!Card(1)->GetSlotView().bActive&&!Card(3)->GetSlotView().bActive,TEXT("recent badge recalculated from remaining actual files"));
				Capture(TEXT("05_OnlySlot2Remains.png"));break;
			case 24: return Finish();
			}
		}
		++Step; Next=Now+1.0; return true;
	}
};
static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.Check.PreIntegrationCleanup"),TEXT("Isolated PreIntegrationTest UserDir, namespace and output; optional Read."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
	{
		FString Dir, Namespace;
		if(!W||Args.IsEmpty()||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir)||!Dir.Contains(TEXT("PreIntegrationTest"))
			||!FPaths::ProjectSavedDir().Contains(TEXT("PreIntegrationTest"))||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("PreIntegration")))return;
		auto Run=MakeShared<FRun>();Run->GI=W->GetGameInstance();Run->Out=Args[0];Run->Read=Args.Contains(TEXT("Read"));
		Run->Deadline=FPlatformTime::Seconds()+360;Run->Next=FPlatformTime::Seconds()+5; IFileManager::Get().MakeDirectory(*Run->Out,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt){return Run->Tick(Dt);}));
	}));
}
#endif
