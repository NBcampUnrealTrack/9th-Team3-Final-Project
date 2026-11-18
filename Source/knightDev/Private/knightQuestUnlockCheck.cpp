// Opt-in isolated checks. Completion fixtures and injected lethal damage are explicitly reported.
#if WITH_EDITOR
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/UI/KnightMainMenuWidget.h"
#include "Menu/UI/KnightOperationMapPresentation.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightQuestData.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "UnrealClient.h"
#include "UObject/UObjectIterator.h"

namespace
{
struct FQuestUnlockCheck
{
	TWeakObjectPtr<UGameInstance> GI;
	TWeakObjectPtr<UKnightQuestMenuWidget> Detail;
	FString Mode, Out, Namespace, Report;
	int32 Step=0, RunIndex=0, Assertions=0, Failures=0;
	double Deadline=0, Next=0;
	FknightRaidResult LiveResult;
	const TCHAR* Normals[3]={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003")};
	const TCHAR* Hards[3]={TEXT("Quest_Janyeol_Hard"),TEXT("Quest_Janhyang_Hard"),TEXT("Quest_Heukgwan_Hard")};
	void Check(bool Pass, const FString& Label)
	{
		++Assertions; Failures+=!Pass;
		Report+=FString::Printf(TEXT("%s %s\n"),Pass?TEXT("PASS"):TEXT("FAIL"),*Label);
		UE_LOG(LogTemp,Display,TEXT("QuestUnlockCheck %s %s"),Pass?TEXT("PASS"):TEXT("FAIL"),*Label);
	}
	bool Finish()
	{
		Report+=FString::Printf(TEXT("assertions=%d failures=%d\n"),Assertions,Failures);
		FFileHelper::SaveStringToFile(Report,*(Out/(Mode+TEXT(".txt"))));
		UE_LOG(LogTemp,Display,TEXT("QuestUnlockCheck COMPLETE mode=%s assertions=%d failures=%d"),*Mode,Assertions,Failures);
		FPlatformMisc::RequestExit(false); return false;
	}
	void Matrix(int32 NormalClears, bool CheckLaunch=true)
	{
		const auto* C=UKnightQuestSettings::LoadCatalog(); auto* F=GI->GetSubsystem<UKnightGameFlowSubsystem>();
		for(int32 B=0;B<3;++B) for(int32 H=0;H<2;++H)
		{
			const FName Id=H?Hards[B]:Normals[B]; const bool Expected=NormalClears>=B+H;
			FText Why; const bool Available=C->CanSelectQuest(Id,GI.Get(),Why);
			const auto View=KnightOperationMapPresentation::Query(C,C->FindQuest(Id),GI.Get());
			Check(Available==Expected && View.bCanLaunch==Expected,Id.ToString()+FString::Printf(TEXT(" matrix=%d available=%d"),NormalClears,Available));
			if(CheckLaunch && !Expected && F->GetCurrentFlowState()==EKnightFlowState::MainMenu)
				Check(!F->RequestStartQuest(Id,Why) && !F->IsTravelPending(),Id.ToString()+TEXT(" locked direct launch rejected without travel"));
		}
		if(NormalClears>=0 && NormalClears<2 && CheckLaunch && F->GetCurrentFlowState()==EKnightFlowState::MainMenu)
		{
			const FName LockedStage=NormalClears==0?TEXT("Stage_0002"):TEXT("Stage_0003");
			Check(!F->RequestStartStage(LockedStage) && !F->IsTravelPending(),TEXT("shared-stage direct entry cannot bypass saved normal prerequisite"));
		}
	}
	bool NewSlot(const FString& Id, EKnightTutorialProgress Tutorial=EKnightTutorialProgress::Incomplete)
	{
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>();
		const bool Fresh=!S->DoesSlotExist(Id) && S->SelectSlot(Id);
		Check(Fresh,TEXT("fresh isolated slot ")+Id); if(!Fresh) return false;
		S->GetSaveGame()->TutorialProgress=Tutorial; // Fixture, not a tutorial objective test.
		S->RequestSave(); return true;
	}
	void Record(FName Id, bool Success, EknightRaidFailReason Why)
	{
		auto* R=GI->GetSubsystem<UknightRaidSubsystem>(); auto* S=GI->GetSubsystem<UknightSaveSubsystem>();
		const auto* Q=UKnightQuestSettings::LoadCatalog()->FindQuest(Id);
		FknightRaidResult Result; Result.StageId=Q->StageId; Result.bSuccess=Success; Result.FailReason=Why;
		Result.RunId=R->BeginRun(Q->StageId,Q->QuestId,Q->BossId,Q->Difficulty,S->GetActiveSlotId());
		Check(R->RecordResult(Result),TEXT("isolated settlement API ")+Id.ToString()); R->EndRun();
	}
	void OpenMap(FName Id)
	{
		for(TObjectIterator<UKnightMainMenuWidget> It;It;++It) if(It->GetWorld()==GI->GetWorld() && It->IsInViewport())
		{
			Check(It->ShowPage(EKnightMainMenuPage::Stage),TEXT("existing operation map opened"));
			Check(It->SelectQuest(Id),TEXT("existing map selected ")+Id.ToString()); break;
		}
		for(TObjectIterator<UKnightQuestMenuWidget> It;It;++It) if(It->GetWorld()==GI->GetWorld()) { Detail=*It; break; }
	}
	void Capture(const FString& Name) { FScreenshotRequest::RequestScreenshot(Out/(Name+TEXT(".png")),true,false); }
	bool Tick(float)
	{
		if(!GI.IsValid() || FPlatformTime::Seconds()>Deadline) { Check(false,TEXT("bounded runtime/dependency timeout")); return Finish(); }
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>(); auto* P=GI->GetSubsystem<UknightProgressionSubsystem>();
		auto* F=GI->GetSubsystem<UKnightGameFlowSubsystem>(); auto* R=GI->GetSubsystem<UknightRaidSubsystem>();
		const auto* C=UKnightQuestSettings::LoadCatalog();
		if(!S || !P || !F || !R || !C) { Check(false,TEXT("subsystems/catalog")); return Finish(); }
		if(S->IsSaveInFlight() || FPlatformTime::Seconds()<Next || F->IsTravelPending()) return true;
		if(S->IsSaveRecoveryPending() && !(Mode==TEXT("Rules") && Step==6)) { Check(false,TEXT("unexpected save recovery")); return Finish(); }
		if(Mode==TEXT("Restore"))
		{
			const TCHAR* Slots[]={TEXT("Live"),TEXT("Skipped"),TEXT("FailedSave"),TEXT("HardOnly"),TEXT("LegacyNormals"),TEXT("Other")};
			const int32 Expected[]={3,0,1,0,3,-1};
			if(Step>=6) return Finish();
			Check(S->DoesSlotExist(Slots[Step]) && S->SelectSlot(Slots[Step]),FString(TEXT("new-process persisted load "))+Slots[Step]);
			Matrix(Expected[Step]);
			if(Step==0) for(const auto* Id:Hards) Check(!P->IsQuestCompleted(Id),TEXT("normal-only live progression never needed hard completion"));
			if(Step==1) Check(P->GetTutorialProgress()==EKnightTutorialProgress::Skipped && P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),TEXT("skip preserved; maintenance open, sockets closed"));
			if(Step==3 || Step==4) Check(P->NeedsTutorialProgressMigration() && !P->HasPassedTutorial(),TEXT("legacy tutorial not rewritten"));
			++Step; return true;
		}
		if(Mode==TEXT("Rules"))
		{
			switch(Step++)
			{
			case 0:
				for(int32 B=0;B<3;++B)
				{
					const auto* N=C->FindQuest(Normals[B]); const auto* H=C->FindQuest(Hards[B]);
					Check(N && H && N->bRepeatable && H->bRepeatable && H->PrerequisiteQuestIds==TArray<FName>{N->QuestId}
						&& N->PrerequisiteQuestIds==(B?TArray<FName>{FName(Normals[B-1])}:TArray<FName>{}),TEXT("exact normal/hard prerequisites and repeatability"));
				}
				Check(!S->HasSelectedSlot() && !P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),TEXT("no active profile stays blocked"));
				if(!NewSlot(TEXT("Incomplete"))) return Finish(); break;
			case 1:
				Matrix(-1); Check(P->RequiresTutorial() && !P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),TEXT("new incomplete only tutorial; maintenance/socket locked"));
				{FText Why; Check(C->CanSelectQuest(TEXT("Quest_0004"),GI.Get(),Why),TEXT("tutorial selectable"));}
				if(!NewSlot(TEXT("Skipped"),EKnightTutorialProgress::Skipped)) return Finish(); break;
			case 2:
				Matrix(0); Check(P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),TEXT("skipped opens maintenance only"));
				if(!NewSlot(TEXT("FailedSave"),EKnightTutorialProgress::Completed)) return Finish(); break;
			case 3:
				Matrix(0); OpenMap(TEXT("Quest_0002"));
				Record(Normals[0],false,EknightRaidFailReason::KnightDestroyed); Next=FPlatformTime::Seconds()+2; break;
			case 4:
				Matrix(0); Check(Detail.IsValid() && !Detail->GetFocusButton(),TEXT("locked actual quest panel action"));
				Record(Normals[0],false,EknightRaidFailReason::Abandoned); break;
			case 5:
				Matrix(0); S->DebugFailNextSaves(3); Record(Normals[0],true,EknightRaidFailReason::None);
				Matrix(0); Check(!P->IsSocketUnlocked(),TEXT("pending snapshot cannot unlock socket")); break;
			case 6:
				Matrix(0); Check(S->IsSaveRecoveryPending() && P->IsQuestCompleted(Normals[0]) && !S->HasPersistedQuestCompletion(Normals[0]),TEXT("failed save keeps live completion private to unlock gate"));
				Check(Detail.IsValid() && !Detail->GetFocusButton() && !P->IsSocketUnlocked(),TEXT("failed save keeps map action/socket locked"));
				Capture(TEXT("Rules_SaveFailed_Locked")); S->RequestSave(); Next=FPlatformTime::Seconds()+2; break;
			case 7:
				Matrix(1); Check(P->IsSocketUnlocked() && Detail.IsValid() && Detail->GetSelectedQuestId()==FName(TEXT("Quest_0002")) && Detail->GetFocusButton(),TEXT("save success refreshes same selected quest panel and sockets"));
				Capture(TEXT("Rules_Saved_Unlocked"));
				Next=FPlatformTime::Seconds()+1; break;
			case 8:
				if(!NewSlot(TEXT("HardOnly"))) return Finish();
				S->GetSaveGame()->bHasTutorialProgressData=false;
				for(int32 B=0;B<3;++B) { S->GetSaveGame()->CompletedQuestIds.Add(Hards[B]); const FName Stage(*FString::Printf(TEXT("Stage_000%d"),B+1)); S->GetSaveGame()->StageRecords.FindOrAdd(Stage).ClearCount=99; S->GetSaveGame()->UnlockedStages.Add(Stage); }
				S->RequestSave(); break;
			case 9:
				Matrix(0); Check(P->NeedsTutorialProgressMigration() && P->IsMaintenanceUnlocked() && P->IsSocketUnlocked(),TEXT("legacy keeps previous maintenance/socket access but no invented normal clears"));
				if(!NewSlot(TEXT("LegacyNormals"))) return Finish(); break;
			case 10:
				S->GetSaveGame()->bHasTutorialProgressData=false;
				for(const auto* Id:Normals) S->GetSaveGame()->CompletedQuestIds.Add(Id);
				S->RequestSave(); break;
			case 11:
				Matrix(3); Check(S->GetSaveGame()->StageRecords.IsEmpty(),TEXT("saved normal quests alone suffice without shared stage counts or hard clears"));
				if(!NewSlot(TEXT("Other"))) return Finish(); break;
			case 12:
				Matrix(-1); Check(!P->IsMaintenanceUnlocked() && !P->IsSocketUnlocked(),TEXT("switch from unlocked legacy to incomplete does not leak state"));
				Check(S->SelectSlot(TEXT("FailedSave")),TEXT("reload cleared slot")); break;
			case 13: Matrix(1); return Finish();
			}
			return true;
		}
		// Live: each normal map is failed, abandoned, then cleared through the real boss death path.
		if(Step==0)
		{
			if(!NewSlot(TEXT("Live"),EKnightTutorialProgress::Completed)) return Finish();
			Step=1; return true;
		}
		UWorld* World=GI->GetWorld(); auto* GM=World?Cast<AknightRaidGameMode>(World->GetAuthGameMode()):nullptr;
		auto* GS=World?World->GetGameState<AknightRaidGameState>():nullptr;
		const int32 BossIndex=RunIndex/3, Action=RunIndex%3;
		if(Step==1)
		{
			if(F->GetCurrentFlowState()!=EKnightFlowState::MainMenu) { F->RequestOpenMainMenu(); return true; }
			Matrix(BossIndex);
			if(RunIndex>=9) return Finish();
			OpenMap(Hards[BossIndex]); Step=10; Next=FPlatformTime::Seconds()+2; return true;
		}
		if(Step==10)
		{
			if(Action==0) Capture(FString::Printf(TEXT("Live_BeforeNormal%d"),BossIndex+1));
			Step=11; Next=FPlatformTime::Seconds()+1; return true;
		}
		if(Step==11)
		{
			FText Why; Check(F->RequestStartQuest(Normals[BossIndex],Why),FString(TEXT("real normal launch "))+Normals[BossIndex]+TEXT(" ")+Why.ToString());
			if(Failures) return Finish(); Step=2; return true;
		}
		if(Step==2)
		{
			if(!GM || !GS || (GS->GetRaidPhase()!=EknightRaidPhase::Explore && GS->GetRaidPhase()!=EknightRaidPhase::Combat)) return true;
			const auto* Q=C->FindQuest(Normals[BossIndex]); AknightMonsterCharacterBase* Boss=nullptr;
			for(const auto& M:GM->GetTargetMonsters()) if(M.IsValid() && M->GetMonsterDefinition()==Q->BossDefinition) Boss=M.Get();
			Check(Boss && World->GetMapName().EndsWith(FString::Printf(TEXT("L_Raid0%d"),BossIndex+1)),TEXT("actual map and configured normal target"));
			if(!Boss) return Finish();
			Matrix(BossIndex,false); // Admission alone cannot unlock either follow-up quest.
			if(Action==0) GM->NotifyPlayerDefeated();
			else if(Action==1) GM->AbandonRaid();
			else
			{
				auto* ASC=Boss->GetAbilitySystemComponent(); auto* Damage=NewObject<UGameplayEffect>(); Damage->DurationPolicy=EGameplayEffectDurationType::Instant;
				auto& Mod=Damage->Modifiers.AddDefaulted_GetRef(); Mod.Attribute=UknightCoreAttributeSet::GetDamageAttribute();
				Mod.ModifierOp=EGameplayModOp::Additive; Mod.ModifierMagnitude=FScalableFloat(10000000.f);
				ASC->ApplyGameplayEffectToSelf(Damage,1,ASC->MakeEffectContext());
				Check(Boss->IsDead(),TEXT("injected damage invokes actual boss death / GameMode completion"));
				Matrix(BossIndex,false); // The save callback has not run yet on this game-thread tick.
			}
			Check(R->GetLastResult(LiveResult),TEXT("settlement captured before lobby cleanup")); Step=3; return true;
		}
		if(Step==3)
		{
			if(GS && GS->IsFinishPresentationPlaying()) return true;
			Check(LiveResult.bSuccess==(Action==2),TEXT("real result success/failure matches outcome"));
			Check(S->HasPersistedQuestCompletion(Normals[BossIndex])==(Action==2),TEXT("only saved normal clear recorded"));
			Matrix(BossIndex+(Action==2),false);
			for(const auto* Id:Hards) Check(!P->IsQuestCompleted(Id),TEXT("no hard quest completion used"));
			if(GM) GM->RequestReturnToLobby(); else if(F->GetCurrentFlowState()!=EKnightFlowState::MainMenu) F->RequestOpenMainMenu();
			Step=4; return true;
		}
		if(Step==4)
		{
			if(F->GetCurrentFlowState()!=EKnightFlowState::MainMenu) return true;
			if(Action==2) { OpenMap(Hards[BossIndex]); Step=5; Next=FPlatformTime::Seconds()+2; return true; }
			++RunIndex; Step=1; return true;
		}
		if(Step==5)
		{
			Check(Detail.IsValid() && Detail->GetFocusButton(),TEXT("newly unlocked hard panel offers launch"));
			Capture(FString::Printf(TEXT("Live_AfterNormal%d"),BossIndex+1)); ++RunIndex; Step=1; Next=FPlatformTime::Seconds()+1;
		}
		return true;
	}
};
void StartQuestUnlockCheck(const TArray<FString>& Args,UWorld* World)
{
	FString Namespace,UserDir,Out;
	if(!World || Args.Num()!=1 || (Args[0]!=TEXT("Rules") && Args[0]!=TEXT("Live") && Args[0]!=TEXT("Restore"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace) || !Namespace.StartsWith(TEXT("QuestUnlockTest"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir) || !UserDir.Contains(TEXT("QuestUnlockTest"))
		|| !FParse::Value(FCommandLine::Get(),TEXT("QuestUnlockOut="),Out))
	{ UE_LOG(LogTemp,Error,TEXT("QuestUnlockCheck requires isolated QuestUnlockTest namespace/UserDir and QuestUnlockOut")); return; }
	auto Test=MakeShared<FQuestUnlockCheck>(); Test->GI=World->GetGameInstance(); Test->Mode=Args[0]; Test->Out=Out; Test->Namespace=Namespace;
	Test->Deadline=FPlatformTime::Seconds()+1800;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float D){return Test->Tick(D);}),.15f);
}
FAutoConsoleCommandWithWorldAndArgs QuestUnlockCommand(TEXT("knight.QuestUnlockCheck"),TEXT("Isolated Rules, Live or Restore unlock check"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartQuestUnlockCheck),ECVF_Cheat);
}
#endif
