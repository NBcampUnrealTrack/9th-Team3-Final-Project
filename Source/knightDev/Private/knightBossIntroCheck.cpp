// Opt-in real-map cinematic probe. Seeds prerequisite records only in an explicitly isolated profile.
#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroLetterbox.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Components/AudioComponent.h"
#include "UObject/UObjectIterator.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "HUD/knightHUDLayout.h"
#include "Screens/knightPauseMenu.h"
#include "InputKeyEventArgs.h"
#include "System/knightGameplayTags.h"
#include "knightPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "LoadingScreenManager.h"
#include "UnrealClient.h"

namespace KnightBossIntroCheck
{
struct FRun
{
	TWeakObjectPtr<UGameInstance> GI;
	FString Out, Quest, Mode, Report, FrameTimes;
	int32 Step=0, Round=0, Checks=0, Failures=0, ShotIndex=0, Frame=0;
	double Deadline=0, Next=0;
	float LastCapture=-1.f, InitialHealth=0.f;
	bool bCheckedAudio=false;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	FTransform Final;
	void Check(bool OK, const TCHAR* Label)
	{
		++Checks; Failures += !OK;
		Report += FString::Printf(TEXT("%s %s\n"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
		UE_LOG(LogTemp,Display,TEXT("BossIntroCheck %s %s"),OK?TEXT("PASS"):TEXT("FAIL"),Label);
	}
	bool Finish()
	{
		Report+=FString::Printf(TEXT("COMPLETE checks=%d failures=%d; real map/actor; seeded prerequisites; injected keys, no physical device\n"),Checks,Failures);
		FFileHelper::SaveStringToFile(Report,*(Out/TEXT("Report.txt")));
		if(!FrameTimes.IsEmpty()) FFileHelper::SaveStringToFile(FrameTimes,*(Out/TEXT("FrameTimes.csv")));
		UE_LOG(LogTemp,Display,TEXT("BossIntroCheck COMPLETE checks=%d failures=%d"),Checks,Failures);
		FPlatformMisc::RequestExit(false); return false;
	}
	bool Tick(float)
	{
		if (!GI.IsValid()) return false;
		if (FPlatformTime::Seconds()>Deadline) {Check(false,TEXT("bounded runtime timeout"));return Finish();}
		UWorld* W=GI->GetWorld(); if(!W)return true;
		auto* S=GI->GetSubsystem<UknightSaveSubsystem>();
		auto* F=GI->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* GM=W->GetAuthGameMode<AknightRaidGameMode>();
		auto* GS=W->GetGameState<AknightRaidGameState>();
		auto* PC=Cast<AknightPlayerController>(W->GetFirstPlayerController());
		if(!S||!F)return true;
		if(Step==0)
		{
			Check(S->SelectSlot(TEXT("Intro")),TEXT("isolated test slot selected"));
			auto* Save=S->GetSaveGame();
			Save->bHasTutorialProgressData=true; Save->TutorialProgress=EKnightTutorialProgress::Completed;
			Save->CompletedQuestIds={TEXT("Quest_0001"),TEXT("Quest_0002"),TEXT("Quest_0003"),TEXT("Quest_0004")};
			Save->UnlockedStages={TEXT("Stage_0001"),TEXT("Stage_0002"),TEXT("Stage_0003")};
			S->RequestSave(); Step=1;return true;
		}
		if(Step==1)
		{
			if(S->IsSaveInFlight()||F->GetCurrentFlowState()!=EKnightFlowState::MainMenu)return true;
			FText Reason; const bool OK=F->RequestStartQuest(FName(*Quest),Reason);
			Check(OK,TEXT("actual quest navigation accepted"));
			if(!OK){UE_LOG(LogTemp,Error,TEXT("BossIntroCheck launch: %s"),*Reason.ToString());return Finish();}
			Step=2;return true;
		}
		if(Step==2)
		{
			if(!PC||!GM||!GM->GetBossEntrance()||!GS||!GS->IsIntroPlaying())return true;
			if(auto* Loading=GI->GetSubsystem<ULoadingScreenManager>(); Loading&&Loading->GetLoadingScreenDisplayStatus())return true;
			Boss=GM->GetTargetMonsters()[0]; Final=GM->GetBossEntrance()->GetCombatTransform();
			InitialHealth=Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
			Check(!W->IsPaused()&&GS->GetRaidPhase()==EknightRaidPhase::Deploy&&GS->GetElapsedRaidTime()==0.f,TEXT("intro animates unpaused while raid clock remains zero"));
			Check(!GM->RequestStartRaid()&&!UknightPauseMenu::CanOpen(W),TEXT("direct start and pause cannot bypass entrance"));
			Check(!PC->OpenSettingsFromMenu(),TEXT("direct settings cannot cover the entrance"));
			for (AActor* Actor : {static_cast<AActor*>(Boss.Get()),static_cast<AActor*>(PC->GetPawn())})
			{
				auto* ASC=UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
				float Health=ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute());
				UGameplayEffect* Damage=NewObject<UGameplayEffect>();Damage->DurationPolicy=EGameplayEffectDurationType::Instant;
				auto& Mod=Damage->Modifiers.AddDefaulted_GetRef();Mod.Attribute=UknightCoreAttributeSet::GetDamageAttribute();Mod.ModifierOp=EGameplayModOp::Additive;Mod.ModifierMagnitude=FScalableFloat(100000.f);
				ASC->ApplyGameplayEffectToSelf(Damage,1.f,ASC->MakeEffectContext());
				Check(Health>0.f&&Health==ASC->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()),TEXT("real GAS damage rejected during entrance"));
			}
			Check(PC->IsMoveInputIgnored()&&PC->IsLookInputIgnored(),TEXT("player movement and look blocked"));
			const auto* AI=Cast<AAIController>(Boss->GetController());
			Check(AI&&AI->GetBrainComponent()&&!AI->GetBrainComponent()->IsRunning(),TEXT("real boss AI stopped"));
			TArray<UUserWidget*> HUD;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,HUD,UknightHUDLayout::StaticClass(),false);
			Check(HUD.Num()>0&&!HUD[0]->IsVisible(),TEXT("entire combat HUD hidden"));
			int Count=0;for(TActorIterator<AknightMonsterCharacterBase> It(W);It;++It)if(It->GetMonsterDefinition()==Boss->GetMonsterDefinition())++Count;
			Check(Count==1,TEXT("one real combat boss, no presentation duplicate"));
			if(Mode==TEXT("Video")&&Round==0){FApp::SetFixedDeltaTime(1./30.);FApp::SetUseFixedTimeStep(true);}
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck %s initial health %.1f root=%s head=%s"),*Quest,InitialHealth,*Boss->GetActorLocation().ToString(),*Boss->GetMesh()->GetSocketLocation(TEXT("head")).ToString());
			UE_LOG(LogTemp,Display,TEXT("BossIntroCheck mesh=%s followers=%d cloth=%d"),*Boss->GetMesh()->GetName(),Boss->GetMesh()->GetFollowerPoseComponents().Num(),Boss->GetMesh()->GetClothingSimulationInstances().Num());
			Step=3;return true;
		}
		if(Step==3)
		{
			if(!GM||!GS)return true;
			if(auto* Intro=GM->GetBossEntrance())
			{
				float T=Intro->GetPresentationTime();
				if(Round==0&&!bCheckedAudio&&T>=5.9f&&FParse::Param(FCommandLine::Get(),TEXT("BossIntroAudio")))
				{
					bCheckedAudio=true; bool Playing=false;
					for(TObjectIterator<UAudioComponent> It;It;++It)
						if(It->GetWorld()==W&&It->Sound==GM->GetRaidDefinition()->Entrance->RoarSound&&It->IsPlaying()) Playing=true;
					Check(Playing,TEXT("roar audio component playing during authored roar timing"));
				}
				const float Times[]={.5f,1.5f,2.6f,4.f,5.7f,6.7f,7.3f};
				if(Round==0&&ShotIndex<UE_ARRAY_COUNT(Times)&&T>=Times[ShotIndex])
				{
					FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Shot_%02d_%.1f.png"),ShotIndex,T),true,false);++ShotIndex;
					UE_LOG(LogTemp,Display,TEXT("BossIntroCheck sample %.3f head=%s camera=%s"),T,*Boss->GetMesh()->GetSocketLocation(TEXT("head")).ToString(),*PC->GetViewTarget()->GetActorLocation().ToString());
				}
				if(Mode==TEXT("Video")&&Round==0&&T-LastCapture>=1.f/15.f-.001f)
				{
					LastCapture=T;
					FrameTimes+=FString::Printf(TEXT("Frame_%04d.png,%.6f\n"),Frame,T);
					FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Frame_%04d.png"),Frame++),true,false);
				}
				if((Round==1||Round==3)&&T>=.8f)
				{
					const FKey Key=Round==3?EKeys::Gamepad_FaceButton_Right:EKeys::Escape;
					// Controller key dispatch is intentionally identified separately from physical Slate/device operation.
					PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
					PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Repeat,1.f));
					PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
				}
				if(Round==2&&T>=1.f){GM->RequestReturnToLobby();++Round;Step=5;}
				return true;
			}
			if(GS->GetRaidPhase()!=EknightRaidPhase::Explore&&GS->GetRaidPhase()!=EknightRaidPhase::Combat)return true;
			if(Mode==TEXT("Video"))FApp::SetUseFixedTimeStep(false);
			Check(!GS->IsIntroPlaying()&&!PC->IsMoveInputIgnored()&&!PC->IsLookInputIgnored()&&!W->IsPaused(),TEXT("end/skip restores input and unpaused combat"));
			Check(PC->GetViewTarget()==PC->GetPawn(),TEXT("player camera restored"));
			Check(FVector::Dist2D(Final.GetLocation(),Boss->GetActorLocation())<25.f,TEXT("normal end/skip uses the authored combat location"));
			Check(Boss.IsValid()&&Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute())==InitialHealth,TEXT("same boss health preserved"));
			const auto* AI=Cast<AAIController>(Boss->GetController());
			Check(AI&&AI->GetBrainComponent()->IsRunning(),TEXT("combat AI resumed"));
			TArray<UUserWidget*> HUD;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,HUD,UknightHUDLayout::StaticClass(),false);
			Check(HUD.Num()>0&&HUD[0]->IsVisible(),TEXT("combat HUD restored"));
			TArray<UUserWidget*> Bars;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Bars,UknightRaidIntroLetterbox::StaticClass(),true);
			Check(Bars.IsEmpty(),TEXT("letterbox removed"));
			FScreenshotRequest::RequestScreenshot(Out/FString::Printf(TEXT("Combat_%d.png"),Round),true,false);
			Next=FPlatformTime::Seconds()+1.;Step=4;return true;
		}
		if(Step==4)
		{
			if(FPlatformTime::Seconds()<Next)return true;
			if(++Round>=(Mode==TEXT("Regression")?4:2))return Finish();
			GM->RequestReturnToLobby();Step=5;return true;
		}
		if(Step==5)
		{
			if(GM||F->GetCurrentFlowState()!=EKnightFlowState::MainMenu)return true;
			TArray<UUserWidget*> Bars;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Bars,UknightRaidIntroLetterbox::StaticClass(),true);
			Check(Bars.IsEmpty()&&!W->IsPaused(),TEXT("travel leaves no cinematic overlay or global pause"));
			Check(true,TEXT("retry returns through existing lobby path"));Step=1;return true;
		}
		return true;
	}
};
void Start(const TArray<FString>& Args,UWorld* W)
{
	FString Namespace,UserDir,Out;
	if(!W||Args.Num()<1||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),Namespace)||!Namespace.StartsWith(TEXT("BossIntro"))
		||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)||!UserDir.Contains(TEXT("BossIntroTest"))
		||!FParse::Value(FCommandLine::Get(),TEXT("BossIntroOut="),Out))return;
	auto R=MakeShared<FRun>();R->GI=W->GetGameInstance();R->Quest=Args[0];R->Mode=Args.Num()>1?Args[1]:TEXT("Check");R->Out=Out;R->Deadline=FPlatformTime::Seconds()+300.;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float D){return R->Tick(D);}),.02f);
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("knight.BossIntroCheck"),TEXT("Isolated real raid entrance check: QuestId [Video]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Start),ECVF_Cheat);
}
#endif
