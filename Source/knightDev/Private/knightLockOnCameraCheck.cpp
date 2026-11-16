// Explicit, isolated Editor-game validation. No UI modifications or gameplay test overrides are shipped.
#if WITH_EDITOR
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "HUD/knightHUDLockOnMarker.h"
#include "LoadingScreenManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"

struct FknightLockOnCameraCheck
{
	TWeakObjectPtr<UGameInstance> GI;
	TWeakObjectPtr<UknightTargetLockComponent> Lock;
	TWeakObjectPtr<UknightHUDLockOnMarker> Marker;
	TArray<TWeakObjectPtr<AknightMonsterCharacterBase>> Bosses;
	TArray<FVector> BossOrigins;
	FVector PawnStart;
	FString Out, Report, Case;
	FString Samples = TEXT("time,world_dt,case,control_pitch,view_pitch,original_z,framed_z,lowering,close_alpha,actor,socket\n");
	struct FStep { FString Name; TFunction<bool()> Run; float Delay; };
	TArray<FStep> Steps;
	int32 Step=0, Checks=0, Failures=0, ActiveBoss=0;
	double Next=0, Deadline=0, RampStart=0;
	bool bAbort=false, bMonitor=false, bHasLastPitch=false;
	float LastPitch=0.f, MaxRate=0.f;
	int32 RateViolations=0;
	TArray<float> HoldPitches;
	UWorld* World() const { return GI->GetWorld(); }
	APlayerController* PC() const { return GI->GetFirstLocalPlayerController(); }
	void Check(bool Good, const FString& Label)
	{
		++Checks; Failures += !Good;
		Report += FString::Printf(TEXT("%s %s\n"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);
		UE_LOG(LogTemp,Display,TEXT("LockCameraCheck %s %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);
	}
	void Do(const FString& Name, TFunction<void()> Fn, float Delay=.7f)
	{ Steps.Add({Name,[Fn=MoveTemp(Fn)](){Fn();return true;},Delay}); }
	void Wait(const FString& Name, TFunction<bool()> Fn) { Steps.Add({Name,MoveTemp(Fn),.1f}); }
	void Capture(const FString& Name)
	{ Do(TEXT("capture ")+Name,[this,Name](){ FScreenshotRequest::RequestScreenshot(Out/(Name+TEXT(".png")),true,false); }); }
	void Freeze(AknightMonsterCharacterBase* Boss)
	{
		if (auto* AI=Cast<AAIController>(Boss->GetController())) if(AI->GetBrainComponent()) AI->GetBrainComponent()->StopLogic(TEXT("isolated camera check"));
		Boss->GetAbilitySystemComponent()->CancelAllAbilities();
		Boss->GetCharacterMovement()->DisableMovement(); Boss->GetMesh()->bPauseAnims=true;
		Boss->SetActorEnableCollision(false);
	}
	void Pose(float Distance, float HeightDifference)
	{
		auto* Boss=Bosses[ActiveBoss].Get();
		// Lift the target for the above-player case instead of putting the player below the terrain.
		Boss->SetActorLocation(BossOrigins[ActiveBoss]+FVector(0,0,FMath::Max(HeightDifference,0.f)),false,nullptr,ETeleportType::TeleportPhysics);
		FVector P=Boss->GetActorLocation()+Boss->GetActorForwardVector()*Distance;
		P.Z=PawnStart.Z+FMath::Max(-HeightDifference,0.f);
		PC()->GetPawn()->SetActorLocation(P,false,nullptr,ETeleportType::TeleportPhysics);
	}
	void Select(int32 Index)
	{
		ActiveBoss=Index;
		for(int32 I=0;I<Bosses.Num();++I) Bosses[I]->SetActorHiddenInGame(I!=Index);
		Pose(1600.f,0.f);
		const auto Points=ITargetableInterface::Execute_QueryTargetPoints(Bosses[Index].Get());
		Check(!Points.IsEmpty(),TEXT("actual boss exposes target points"));
		if(Points.IsEmpty()){bAbort=true;return;}
		Lock->SetLock({Bosses[Index].Get(),Points[0]});
		const auto* D=Bosses[Index]->GetMonsterDefinition();
		UE_LOG(LogTemp,Display,TEXT("LockCameraCheck definition %s socket=%s radius=%.1f offset=%s rise=%.1f"),
			*Bosses[Index]->GetName(),*D->FallbackLockOnSocket.ToString(),D->TargetRadius,*D->LockOnCameraOffset.ToString(),D->LockOnCameraRiseThreshold);
	}
	void CheckPose(const FString& Name)
	{
		FVector Raw,Aim; Check(Lock->GetLockedCameraLocation(Raw)&&Lock->GetFramedCameraLocation(Aim),Name+TEXT(" valid camera target"));
		const float Pitch=FRotator::NormalizeAxis(PC()->GetControlRotation().Pitch);
		const float Ceiling=FMath::Lerp(Lock->MaxPitch,FMath::Clamp(Lock->CloseMaxPitch,Lock->MinPitch,Lock->MaxPitch),Lock->CloseFramingAlpha);
		Check(Lock->IsLockedOn()&&Lock->GetLockedTarget()==Bosses[ActiveBoss].Get(),Name+TEXT(" keeps actual target identity"));
		Check(Pitch>=Lock->MinPitch-.15f&&Pitch<=Ceiling+.15f,Name+TEXT(" settled pitch respects dynamic limits"));
		Check(FVector2D(Raw-Aim).IsNearlyZero(.01f)&&Raw.Z>=Aim.Z&&Raw.Z-Aim.Z<=Lock->MaxCloseHeightCorrection+.1f,Name+TEXT(" bounded camera-only Z correction"));
		const FVector Origin=PC()->GetPawn()->GetActorLocation()+FVector(0,0,65.f);
		const float Before=FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2((Raw.Z-Origin.Z)*.65f,FMath::Max(FVector::Dist2D(Raw,Origin),480.f)))+Lock->PitchOffset,Lock->MinPitch,Lock->MaxPitch);
		UE_LOG(LogTemp,Display,TEXT("LockCameraCheck pose %s beforePitch=%.4f actualPitch=%.4f lowering=%.4f proximity=%.4f ceiling=%.4f"),*Name,Before,Pitch,Raw.Z-Aim.Z,Lock->CloseFramingAlpha,Ceiling);
	}
	void Ramp(const FString& Name, float From, float To)
	{
		Do(Name+TEXT(" start"),[this,Name](){Case=Name;RampStart=World()->GetTimeSeconds();},0.f);
		Wait(Name,[this,From,To](){const float T=FMath::Clamp((World()->GetTimeSeconds()-RampStart)/4.,0.,1.); Pose(FMath::Lerp(From,To,T),900.f);return T>=1.f;});
		Do(Name+TEXT(" settle"),[](){},2.f);
		Do(Name+TEXT(" check"),[this,Name](){CheckPose(Name);}); Capture(Name);
	}
	void Build()
	{
		Do(TEXT("isolated save copy"),[this](){auto* S=GI->GetSubsystem<UknightSaveSubsystem>();Check(S->DoesSlotExist(TEXT("Default"))&&S->SelectFixedSlot(1),TEXT("select isolated copied profile"));});
		Wait(TEXT("save ready"),[this](){return !GI->GetSubsystem<UknightSaveSubsystem>()->IsSaveInFlight();});
		Do(TEXT("lobby route"),[this](){Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestOpenMainMenu(),TEXT("existing lobby route"));});
		Wait(TEXT("lobby ready"),[this](){return World()->GetName().Contains(TEXT("L_MainMenu"))&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("raid route"),[this](){FText Why;Check(GI->GetSubsystem<UKnightGameFlowSubsystem>()->RequestStartQuest(TEXT("Quest_0001"),Why),TEXT("existing raid deployment ")+Why.ToString());});
		Wait(TEXT("raid ready"),[this](){auto* GM=World()->GetAuthGameMode<AknightRaidGameMode>();return GM&&!GM->GetTargetMonsters().IsEmpty()&&PC()&&PC()->GetPawn()&&!GI->GetSubsystem<ULoadingScreenManager>()->GetLoadingScreenDisplayStatus();});
		Do(TEXT("real camera setup"),[this](){
			Lock=PC()->GetPawn()->FindComponentByClass<UknightTargetLockComponent>();
			Check(Lock.IsValid(),TEXT("real player target lock component")); if(!Lock.IsValid()){bAbort=true;return;}
			PawnStart=PC()->GetPawn()->GetActorLocation();
			CastChecked<ACharacter>(PC()->GetPawn())->GetCharacterMovement()->DisableMovement(); PC()->GetPawn()->SetCanBeDamaged(false);
			Bosses.Add(World()->GetAuthGameMode<AknightRaidGameMode>()->GetTargetMonsters()[0]);
			BossOrigins.Add(Bosses[0]->GetActorLocation()); Freeze(Bosses[0].Get());
			auto* Class=LoadClass<AknightMonsterCharacterBase>(nullptr,TEXT("/Game/Knight/Creatures/Heukgwan/BP_Heukgwan.BP_Heukgwan_C"));
			Check(Class!=nullptr,TEXT("load actual Heukgwan class")); if(!Class){bAbort=true;return;}
			FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* Giant=World()->SpawnActor<AknightMonsterCharacterBase>(Class,BossOrigins[0],Bosses[0]->GetActorRotation(),Params);
			Check(Giant!=nullptr,TEXT("spawn isolated large boss fixture"));if(!Giant){bAbort=true;return;}
			Bosses.Add(Giant);BossOrigins.Add(Giant->GetActorLocation());Freeze(Giant);Giant->SetActorHiddenInGame(true);
			Lock->bRequireLineOfSight=false; // Fixture locations, never saved; selection/range rules are not changed in production.
			TArray<UUserWidget*> Widgets;UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World(),Widgets,UknightHUDLockOnMarker::StaticClass(),false);
			for(auto* W:Widgets)if(W->GetOwningPlayer()==PC()){Marker=Cast<UknightHUDLockOnMarker>(W);break;}
			Check(Marker.IsValid()&&!Marker->GetWidgetFromName(TEXT("LockOnContrastPlate"))&&!Marker->GetClass()->FindPropertyByName(TEXT("EdgeDirectionSpeed")),TEXT("original HUD: no added backing or edge feature"));
			UE_LOG(LogTemp,Display,TEXT("LockCameraCheck settings min=%.1f max=%.1f offset=%.1f nearMax=%.1f distance=%.1f..%.1f heightCap=%.1f radiusRatio=%.2f interp=%.1f maxPitchSpeed=%.1f"),Lock->MinPitch,Lock->MaxPitch,Lock->PitchOffset,Lock->CloseMaxPitch,Lock->CloseFramingDistance,Lock->FullHeightDistance,Lock->MaxCloseHeightCorrection,Lock->CloseHeightPerRadius,Lock->HeightCorrectionInterpSpeed,Lock->MaxPitchSpeed);
			Select(0);bMonitor=true;bHasLastPitch=false;
		},3.f);
		for(int32 I=0;I<2;++I)
		{
			const FString Prefix=I==0?TEXT("Janyeol"):TEXT("Heukgwan");
			Do(Prefix+TEXT(" actor switch"),[this,I,Prefix](){Case=Prefix+TEXT("_ActorSwitch");Select(I);},3.f);
			for(const auto& P:TArray<TPair<FString,FVector2D>>{
				{TEXT("Close"),FVector2D(900,0)}, {TEXT("Far"),FVector2D(4300,0)},
				{TEXT("TargetAbove"),FVector2D(1000,1200)}, {TEXT("PlayerAbove"),FVector2D(1000,-800)}})
			{
				const FString Name=Prefix+TEXT("_")+P.Key;
				Do(Name,[this,P,Name](){Case=Name;Pose(P.Value.X,P.Value.Y);},3.f);
				Do(Name+TEXT(" check"),[this,Name](){CheckPose(Name);});Capture(Name);
			}
			Do(Prefix+TEXT(" part switch"),[this,Prefix](){Case=Prefix+TEXT("_PartSwitch");const FName Old=Lock->GetLockedSocket();Lock->SwitchTarget(true);Check(Old!=Lock->GetLockedSocket(),TEXT("existing part-switch path changes socket"));},3.f);
			Do(Prefix+TEXT(" part check"),[this,Prefix](){CheckPose(Prefix+TEXT("_PartSwitch"));});
		}
		Do(TEXT("high target near setup"),[this](){Case=TEXT("RampSetup");Pose(900,900);},3.f);
		Ramp(TEXT("NearToFar"),900,4300);Ramp(TEXT("FarToNear"),4300,900);
		Do(TEXT("settled ceiling hold"),[this](){Case=TEXT("StableHold");HoldPitches.Reset();},3.f);
		Do(TEXT("no limit/correction oscillation"),[this](){
			float Low=999,High=-999;for(float P:HoldPitches){Low=FMath::Min(Low,P);High=FMath::Max(High,P);}
			Check(HoldPitches.Num()>20&&High-Low<.1f,TEXT("settled pitch variation below 0.1 degree"));
			Check(RateViolations==0,TEXT("continuous movement and target switches respect pitch speed cap"));
			UE_LOG(LogTemp,Display,TEXT("LockCameraCheck continuous maxRate=%.3f violations=%d holdRange=%.6f"),MaxRate,RateViolations,High-Low);
			bMonitor=false;Lock->SetComponentTickEnabled(false);
		});
		Do(TEXT("delayed frame injection"),[this](){
			const FRotator Saved=PC()->GetControlRotation();
			for(float Delta:{1.f/120.f,1.f/60.f,1.f/30.f,.2f})
			{
				PC()->SetControlRotation(FRotator(Lock->MinPitch,Saved.Yaw,0));Lock->UpdateControlRotation(Delta);
				const float Change=FMath::Abs(FMath::FindDeltaAngleDegrees(Lock->MinPitch,PC()->GetControlRotation().Pitch));
				Check(Change>0.f&&Change<=Lock->MaxPitchSpeed*Delta+.01f,TEXT("pitch bounded for injected delta ")+FString::SanitizeFloat(Delta));
				UE_LOG(LogTemp,Display,TEXT("LockCameraCheck injected dt=%.6f pitchChange=%.4f oldRInterpAlpha=%.3f"),Delta,Change,FMath::Clamp(Delta*Lock->ControlRotationInterpSpeed,0.f,1.f));
			}
			PC()->SetControlRotation(Saved);Lock->SetComponentTickEnabled(true);
		});
		Do(TEXT("switch back to first actor"),[this](){Case=TEXT("ReturnToJanyeol");Select(0);bMonitor=true;bHasLastPitch=false;},3.f);
		Do(TEXT("returned actor check"),[this](){CheckPose(TEXT("ReturnToJanyeol"));});Capture(TEXT("OriginalHUD_Restored"));
		Do(TEXT("release"),[this](){bMonitor=false;Lock->ClearLockOn();PC()->SetControlRotation(FRotator(7,18,0));});
		Do(TEXT("free camera"),[this](){Check(!Lock->IsLockedOn()&&PC()->GetControlRotation().Equals(FRotator(7,18,0),.1f),TEXT("release restores free camera without forced pitch"));Check(!UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC()->GetPawn())->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn),TEXT("release clears lock camera tag"));});
		Do(TEXT("destroy locked fixture"),[this](){Select(1);Bosses[1]->Destroy();});
		Do(TEXT("destroyed target cleanup"),[this](){
			Check(!Lock->IsLockedOn()&&!Lock->IsComponentTickEnabled(),TEXT("destroyed target stops lock updates"));
			Check(!UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PC()->GetPawn())->HasMatchingGameplayTag(knightGameplayTags::State_LockedOn),TEXT("destroyed target clears lock camera tag"));
			Check(Lock->CameraHeightCorrection==0.f&&Lock->CloseFramingAlpha==0.f,TEXT("cleanup resets camera correction"));
		});
	}
	bool Tick(float)
	{
		const double Now=FPlatformTime::Seconds();
		if(!GI.IsValid()||bAbort||Now>Deadline){Check(false,TEXT("setup failed or runtime timeout"));Finish();return false;}
		if(bMonitor&&Lock.IsValid())
		{
			FVector Raw,Aim;Lock->GetLockedCameraLocation(Raw);Lock->GetFramedCameraLocation(Aim);
			const float P=FRotator::NormalizeAxis(PC()->GetControlRotation().Pitch),Delta=World()->GetDeltaSeconds();
			if(bHasLastPitch&&Delta>SMALL_NUMBER){const float Rate=FMath::Abs(FMath::FindDeltaAngleDegrees(LastPitch,P))/Delta;MaxRate=FMath::Max(MaxRate,Rate);RateViolations+=Rate>Lock->MaxPitchSpeed+1.f;}
			LastPitch=P;bHasLastPitch=true;if(Case==TEXT("StableHold"))HoldPitches.Add(P);
			Samples+=FString::Printf(TEXT("%.6f,%.6f,%s,%.5f,%.5f,%.4f,%.4f,%.4f,%.5f,%s,%s\n"),Now,Delta,*Case,P,FRotator::NormalizeAxis(PC()->PlayerCameraManager->GetCameraRotation().Pitch),Raw.Z,Aim.Z,Lock->CameraHeightCorrection,Lock->CloseFramingAlpha,*GetNameSafe(Lock->GetLockedTarget()),*Lock->GetLockedSocket().ToString());
		}
		if(Now<Next||FScreenshotRequest::IsScreenshotRequested())return true;
		if(Step>=Steps.Num()){Finish();return false;}
		if(Steps[Step].Run()){UE_LOG(LogTemp,Display,TEXT("LockCameraCheck STEP %d %s"),Step,*Steps[Step].Name);Next=Now+Steps[Step].Delay;Deadline=Now+240.;++Step;}
		return true;
	}
	void Finish()
	{
		Report+=FString::Printf(TEXT("TOTAL checks=%d failures=%d step=%d/%d\n"),Checks,Failures,Step,Steps.Num());
		FFileHelper::SaveStringToFile(Report,*(Out/TEXT("Results.txt")));FFileHelper::SaveStringToFile(Samples,*(Out/TEXT("CameraSamples.csv")));
		UE_LOG(LogTemp,Display,TEXT("LockCameraCheck COMPLETE checks=%d failures=%d"),Checks,Failures);FPlatformMisc::RequestExit(false);
	}
};
static FAutoConsoleCommandWithWorldAndArgs CameraCheck(TEXT("knight.Camera.CheckLockOn"),TEXT("Isolated CameraOnlyTest profile required; actual lock camera verification."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* World){
		FString UserDir,NS;if(!World||Args.Num()!=1||!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),UserDir)||!UserDir.Contains(TEXT("CameraOnlyTest"))
			||!FParse::Value(FCommandLine::Get(),TEXT("KnightSaveTestNamespace="),NS)||!NS.StartsWith(TEXT("CameraOnlyTest")))return;
		auto Run=MakeShared<FknightLockOnCameraCheck>();Run->GI=World->GetGameInstance();Run->Out=Args[0];Run->Next=FPlatformTime::Seconds()+5.;Run->Deadline=FPlatformTime::Seconds()+240.;Run->Build();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float D){return Run->Tick(D);}));
	}));
#endif
