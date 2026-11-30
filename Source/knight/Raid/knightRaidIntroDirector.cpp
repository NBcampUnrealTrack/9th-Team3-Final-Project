#include "Raid/knightRaidIntroDirector.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Raid/knightRaidIntroLetterbox.h"
#include "knightPlayerController.h"
#include "Raid/knightRaidIntroAnimInstance.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "AI/knightBossAIController.h"
#include "Components/StateTreeAIComponent.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimSequence.h"
#include "AudioDevice.h"
#include "Quartz/AudioMixerClockHandle.h"
#include "Quartz/QuartzSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightPlayerCameraManager.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Combat/KnightHapticsBridge.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "System/knightGameplayTags.h"
#include "knight.h"
#include "LoadingScreenManager.h"
#include "Engine/GameInstance.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
FVector GroundWalkPosition(AknightMonsterCharacterBase& Boss, FVector Position)
{
	const auto* Capsule = Boss.GetCapsuleComponent();
	const float Height = Capsule->GetScaledCapsuleHalfHeight();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroFloor), false, &Boss);
	Query.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(&Boss, 0));
	FHitResult Floor;
	const FVector Up(0., 0., Height);
	if (Boss.GetWorld()->SweepSingleByChannel(Floor, Position + Up, Position - Up * 2., FQuat::Identity,
		Capsule->GetCollisionObjectType(), Capsule->GetCollisionShape(), Query,
		FCollisionResponseParams(Capsule->GetCollisionResponseToChannels())) && Boss.GetCharacterMovement()->IsWalkable(Floor))
	{
		Position.Z = Floor.Location.Z + (UCharacterMovementComponent::MIN_FLOOR_DIST + UCharacterMovementComponent::MAX_FLOOR_DIST) * .5f;
	}
	return Position;
}
}

AknightRaidIntroDirector::AknightRaidIntroDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetActorEnableCollision(false);
}

FVector AknightRaidIntroDirector::FindWalkStart(AknightMonsterCharacterBase& InBoss, const UknightRaidIntroDefinition& Definition)
{
	// Leave the placed combat transform as the endpoint. Shorten both stride count and travel if terrain blocks the approach.
	const FVector Forward = InBoss.GetActorTransform().GetRotation().GetForwardVector();
	const float DesiredDistance = Definition.StrideDistance * Definition.WalkCycles;
	FVector WalkStart = InBoss.GetActorTransform().GetLocation() - Forward * DesiredDistance;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroWalk), false, &InBoss);
	Query.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(&InBoss, 0));
	FHitResult Hit;
	const UCapsuleComponent* Capsule = InBoss.GetCapsuleComponent();
	if (InBoss.GetWorld()->SweepSingleByChannel(Hit, InBoss.GetActorTransform().GetLocation(), WalkStart, FQuat::Identity, ECC_WorldStatic,
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() * .9f, Capsule->GetScaledCapsuleHalfHeight() * .9f), Query))
	{
		WalkStart = FMath::Lerp(InBoss.GetActorTransform().GetLocation(), WalkStart, FMath::Max(0.f, Hit.Time - .05f));
	}
	return WalkStart;
}

bool AknightRaidIntroDirector::Start(AknightMonsterCharacterBase& InBoss, APlayerController& InPC, const UknightRaidIntroDefinition& InDefinition, const FTransform& CombatTransform)
{
	if (InDefinition.Flight && !(InDefinition.LiftOffTime >= 0.f && InDefinition.FlightDuration > 0.f &&
		InDefinition.LiftOffTime < InDefinition.TouchdownTime && InDefinition.TouchdownTime <= InDefinition.Flight->GetPlayLength())) return false;
	if (bPlaying || !InPC.GetPawn() || !InBoss.GetMesh() || !InDefinition.Idle || !InDefinition.Roar || (!InDefinition.Flight && !InDefinition.Walk)) return false;
	if (InBoss.GetMesh()->GetBoneIndex(InDefinition.HeadBone) == INDEX_NONE) return false;
	Boss = &InBoss; PC = &InPC; Definition = &InDefinition;
	RaidState = GetWorld()->GetGameState<AknightRaidGameState>();
	FinalTransform = CombatTransform;
	if (Definition->bGroundWalk)
	{
		// The character capsule stays upright. The four limbs, rather than the placed actor pitch, follow the slope.
		FinalTransform.SetRotation(FRotator(0., CombatTransform.Rotator().Yaw, 0.).Quaternion());
		FinalTransform.SetLocation(GroundWalkPosition(InBoss, CombatTransform.GetLocation()));
		InBoss.SetActorLocationAndRotation(GroundWalkPosition(InBoss, InBoss.GetActorLocation()),
			FinalTransform.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	OriginalView = InPC.GetViewTarget();
	EntryFOV = InPC.PlayerCameraManager ? InPC.PlayerCameraManager->GetFOVAngle() : InDefinition.FieldOfView;
	FActorSpawnParameters Spawn; Spawn.ObjectFlags |= RF_Transient;
	Camera = GetWorld()->SpawnActor<ACineCameraActor>(Spawn);
	if (!Camera) return false;
	const knightCinematicCamera::EFilmPreset BossFilmPreset = knightCinematicCamera::ResolvePresetForBoss(&InBoss);
	constexpr float IntroAperture = 5.6f;
	knightCinematicCamera::ConfigureCineCamera(Camera, Definition->FieldOfView, IntroAperture, false);
	UCineCameraComponent* const CineComp = Camera->GetCineCameraComponent();
	// Keep the level's exposure calibration (the night raid uses a large exposure bias).
	// A small presentation-only gain can restrain emissive highlights without replacing that calibration.
	if (!FMath::IsNearlyZero(Definition->ExposureBias))
	{
		const float Gain = FMath::Pow(2.f, Definition->ExposureBias);
		CineComp->PostProcessSettings.bOverride_ColorGain = true;
		CineComp->PostProcessSettings.ColorGain = FVector4(Gain, Gain, Gain, 1.f);
	}
	// 보스 등장 컷신에 시네 DOF·은은한 스크린 블러를 입히되, 맵 고유의 색 보정·노출은 그대로 유지한다.
	knightCinematicCamera::ApplyCutsceneFilmLook(CineComp, BossFilmPreset, IntroAperture, 0.f, true);
	bRoarShakePlayed = false;
	// 달밤 수면 맵(잔향)은 0.2 Lux 수동 노출(+12 EV) 환경이라 매 틱 거리 보정(최대 1200 lm)되는 필라이트가
	// 잔향을 과노출시키고 줌아웃 전환 시 색감 차이를 만든다. 잔향 등장에서는 필라이트를 생성하지 않아 실제 달빛만 사용한다.
	Fill = nullptr;
	if (BossFilmPreset != knightCinematicCamera::EFilmPreset::Janhyang && Definition->FillIntensity > 0.f)
	{
		USpotLightComponent* KeyLight = NewObject<USpotLightComponent>(Camera);
		KeyLight->SetOuterConeAngle(32.f);
		KeyLight->SetInnerConeAngle(22.f);
		Fill = KeyLight;
		Fill->SetupAttachment(Camera->GetRootComponent());
		Fill->SetIntensityUnits(ELightUnits::Lumens);
		Fill->SetIntensity(Definition->FillIntensity);
		Fill->SetLightColor(Definition->FillColor);
		Fill->SetAttenuationRadius(5000.f);
		Fill->SetCastShadows(false);
		Fill->RegisterComponent();
		Fill->SetRelativeLocation(FVector(0, -200, 160));
	}
	if (AknightBossAIController* AI = Cast<AknightBossAIController>(InBoss.GetController()))
	{
		AI->StopMovement(); AI->ClearFocus(EAIFocusPriority::Gameplay);
		AI->GetStateTreeComponent()->StopLogic(TEXT("Raid entrance"));
	}
	USkeletalMeshComponent* Mesh = InBoss.GetMesh();
	SavedAnimationMode = Mesh->GetAnimationMode(); SavedAnimClass = Mesh->GetAnimClass();
	bSavedMeshTick = Mesh->IsComponentTickEnabled();
	SavedVisibilityTickOption = Mesh->VisibilityBasedAnimTickOption;
	// Keep cinematic poses eligible for rendering during loading-screen warmup as well.
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	SavedMovementMode = InBoss.GetCharacterMovement()->MovementMode;
	SavedCustomMovementMode = InBoss.GetCharacterMovement()->CustomMovementMode;
	InBoss.GetCharacterMovement()->StopMovementImmediately();
	InBoss.GetCharacterMovement()->DisableMovement();
	Mesh->SetAnimInstanceClass(UknightRaidIntroAnimInstance::StaticClass());
	if (Definition->bGroundWalk)
		CastChecked<UknightRaidIntroAnimInstance>(Mesh->GetAnimInstance())->UseCombatLegPlacement(SavedAnimClass);
	// The pose-only instance cannot execute combat notifies. Keep the component ticking:
	// visibility/LOD and cloth must follow the cinematic camera, not freeze at the player's distant view.
	Mesh->SetComponentTickEnabled(true);
	WalkStart = InBoss.GetActorLocation();
	if (Definition->Flight)
	{
		LaunchRotation = InBoss.GetActorQuat();
		const double EndZ = FinalTransform.GetLocation().Z;
		const double ApexZ = FMath::Max(WalkStart.Z, EndZ) + Definition->JumpHeight;
		ArcCoefficient = FMath::Square(FMath::Sqrt(ApexZ - WalkStart.Z) + FMath::Sqrt(ApexZ - EndZ));
		FlightApexProgress = ArcCoefficient > 0. ? .5 * (1. + (EndZ - WalkStart.Z) / ArcCoefficient) : 0.;
		// Invert the ascending half of the parabola at the authored height. Start
		// building forward speed before vertical speed reaches zero at the crest.
		const double Rise = FMath::Clamp<double>(Definition->VerticalRiseFraction, 0., .98);
		VerticalEndProgress = FlightApexProgress * (1. - FMath::Sqrt(1. - Rise));
		bUseFlightCurve = Definition->HasValidFlightCurve();
		if (!bUseFlightCurve) UE_LOG(Logknight, Warning, TEXT("%s: invalid FlightProgress, using linear path progress"), *Definition->GetName());
	}
	const double Travel = Definition->bGroundWalk ? FVector::Dist2D(WalkStart, FinalTransform.GetLocation()) : FVector::Dist(WalkStart, FinalTransform.GetLocation());
	EffectiveWalkCycles = Definition->StrideDistance > 0.f ? Travel / Definition->StrideDistance : 0.f;
	InPC.SetIgnoreMoveInput(true); InPC.SetIgnoreLookInput(true);
	if (auto* KnightPC = Cast<AknightPlayerController>(&InPC))
	{
		KnightPC->BeginBossEntranceInput();
	}
	else
	{
		if (ACharacter* Player = Cast<ACharacter>(InPC.GetPawn())) Player->GetCharacterMovement()->StopMovementImmediately();
		InPC.GetPawn()->ConsumeMovementInputVector();
	}
	bSavedCursor = InPC.bShowMouseCursor; InPC.bShowMouseCursor = false;
	if (UknightAbilitySystemComponent* ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InPC.GetPawn())))
	{
		ASC->ClearAbilityInput(); ASC->AddLooseGameplayTag(knightGameplayTags::State_InputBlocked); bPlayerBlocked = true; BlockedPlayerASC = ASC;
	}
	bPlaying = true;
	Pose(Definition->Opening ? Definition->Opening.Get() : Definition->Idle.Get(), 0.f);
	InitialHead = Mesh->GetSocketLocation(Definition->HeadBone);
	UpdateCamera(0.f, true);
	InPC.SetViewTarget(Camera);
	// Overlap may arrive after the player's camera tick. Publish the first shot before revealing the boss.
	if (InPC.PlayerCameraManager)
	{
		InPC.PlayerCameraManager->UpdateCamera(0.f);
		// Discard the approach view's temporal history on this hard cut, before the newly visible mesh is drawn.
		InPC.PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	Bars = CreateWidget<UknightRaidIntroLetterbox>(&InPC);
	if (Bars) { Bars->SetVisibility(ESlateVisibility::HitTestInvisible); Bars->AddToPlayerScreen(1200); }
	if (RaidState.IsValid()) RaidState->SetIntroPlaying(true);
	SetActorTickEnabled(true);
	UE_LOG(Logknight, Log, TEXT("Boss intro started: %s, travel animation %s, endpoint %s"), *InBoss.GetName(),
		*GetNameSafe(Definition->Flight ? Definition->Flight.Get() : Definition->Walk.Get()), *FinalTransform.GetLocation().ToString());
	return true;
}

void AknightRaidIntroDirector::Pose(UAnimSequence* Sequence, float Time, bool bSnapGround)
{
	if (!Boss.IsValid() || !Sequence) return;
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	UknightRaidIntroAnimInstance* Anim = Cast<UknightRaidIntroAnimInstance>(Mesh->GetAnimInstance());
	if (!Anim) return;
	// Cinematic samples never execute gameplay attack/movement/damage notifies in the source animation.
	Anim->Sample(Sequence, Time, GetWorld()->GetDeltaSeconds());
	Mesh->TickAnimation(0.f, false);
	Mesh->RefreshBoneTransforms();
	if (Definition->bGroundWalk) Anim->GroundSample(bSnapGround);
	// This sample runs after the normal mesh tick. Publish it so the rendered pose matches
	// the head/feet used by the camera on this frame, including physics-blended bosses.
	Mesh->UpdateBounds();
	Mesh->MarkRenderTransformDirty();
	Mesh->MarkRenderDynamicDataDirty();
	Mesh->RefreshFollowerComponents();
	Mesh->UpdateComponentToWorld();
}

void AknightRaidIntroDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bPlaying) return;
	if (!Boss.IsValid() || !PC.IsValid() || !PC->GetPawn())
	{
		Stop(false);
		if (AknightRaidGameMode* Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>()) Raid->RequestReturnToLobby();
		return;
	}
	// Evaluate again after skeletal initialization, while loading still covers the scene.
	// SetAnimInstanceClass can initially expose the reference pose rather than the idle head position.
	if (!bCameraAnchored)
	{
		Pose(Definition->Opening ? Definition->Opening.Get() : Definition->Idle.Get(), 0.f);
		InitialHead = Boss->GetMesh()->GetSocketLocation(Definition->HeadBone);
		UpdateCamera(0.f, true);
	}
	// The common loading widget may hold one or more render frames after Deploy. Do not spend the close-up behind it.
	if (const ULoadingScreenManager* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenManager>())
		if (Loading->GetLoadingScreenDisplayStatus()) return;
	if (!bCameraAnchored && !bReturning && Definition->bUseLandingShot && Definition->Flight && Definition->LandingSound)
		QueueLandingSound();
	bCameraAnchored = true;
	const auto* KnightPC = Cast<AknightPlayerController>(PC.Get());
	const float SkipProgress = KnightPC ? KnightPC->GetBossEntranceSkipProgress() : -1.f;
	if (!bReturning && SkipProgress >= 1.f) Skip();
	if (Bars) Bars->SetSkipProgress(bReturning ? -1.f : SkipProgress);
	AdvancePresentationTime(DeltaSeconds);
	const float WalkEnd = Definition->CloseDuration + Definition->TravelDuration();
	if (bReturning)
	{
		ReturnTime += DeltaSeconds;
		// With a dedicated opening, Idle is the combat graph's neutral loop. Finish
		// its last breath at the loop boundary where the restored AnimBP starts.
		const float IdleTime = Definition->Opening
			? Definition->Idle->GetPlayLength() - (Definition->ReturnDuration - ReturnTime)
			: ReturnTime;
		Pose(Definition->Idle, IdleTime);
		if (Fill) Fill->SetIntensity(ReturnLightIntensity * (1.f - FMath::SmoothStep(0.f, Definition->ReturnDuration, ReturnTime)));
		if (Bars) Bars->Amount = 1.f - FMath::SmoothStep(0.f, Definition->ReturnDuration, ReturnTime);
		if (ReturnTime >= Definition->ReturnDuration)
		{
			TFunction<void()> Done = MoveTemp(OnDone);
			Stop(true);
			if (Done) Done();
			Destroy();
		}
		return;
	}
	if (Bars) Bars->Amount = FMath::SmoothStep(0.f, .3f, Elapsed);
	const float TravelTime = Elapsed - Definition->CloseDuration;
	if (Elapsed < Definition->CloseDuration)
	{
		if (Definition->Opening)
			Pose(Definition->Opening, Definition->Opening->GetPlayLength() * (Elapsed / Definition->CloseDuration));
		else
			Pose(Definition->Idle, FMath::Fmod(Elapsed, Definition->Idle->GetPlayLength()));
	}
	else if (Elapsed < WalkEnd)
	{
		if (Definition->Flight)
		{
			const float AirTime = FMath::Clamp((TravelTime - Definition->LiftOffTime) / Definition->FlightDuration, 0.f, 1.f);
			const double U = bUseFlightCurve ? Definition->FlightProgress.GetRichCurveConst()->Eval(AirTime) : AirTime;
			FlightPathProgress = U;
			const FVector Landing = FinalTransform.GetLocation();
			const double Horizontal = VerticalEndProgress > 0. ? FMath::SmoothStep(VerticalEndProgress, 1., U) : U;
			FVector Position = FMath::Lerp(WalkStart, Landing, Horizontal);
			Position.Z = FMath::Lerp(WalkStart.Z, Landing.Z, U) + ArcCoefficient * U * (1. - U);
			if (Definition->bUseLandingShot)
			{
				// Finish the turn before sampling the planted foot. The settle, roar and skip
				// all use this same orientation, so no rotation is applied around a planted toe.
				const double TurnStart = VerticalEndProgress > 0. ? VerticalEndProgress : FlightApexProgress;
				const double Turn = FMath::SmoothStep(TurnStart, 1., U);
				const FQuat Rotation = U >= 1. ? FinalTransform.GetRotation() : FQuat::Slerp(LaunchRotation, FinalTransform.GetRotation(), Turn);
				Boss->SetActorLocationAndRotation(Position, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
			}
			else Boss->SetActorLocation(Position, false, nullptr, ETeleportType::TeleportPhysics);
			const float ClipTime = FMath::Min(TravelTime, Definition->LiftOffTime)
				+ AirTime * (Definition->TouchdownTime - Definition->LiftOffTime)
				+ FMath::Max(0.f, TravelTime - Definition->LandingTime());
			Pose(Definition->Flight, ClipTime);
		}
		else
		{
			const float Alpha = (Elapsed - Definition->CloseDuration) / Definition->TravelDuration();
			FVector Position = FMath::Lerp(WalkStart, FinalTransform.GetLocation(), Alpha);
			if (Definition->bGroundWalk) Position = GroundWalkPosition(*Boss.Get(), Position);
			Boss->SetActorLocation(Position, false, nullptr, ETeleportType::TeleportPhysics);
			Pose(Definition->Walk, FMath::Fmod(Alpha * EffectiveWalkCycles, 1.f) * Definition->Walk->GetPlayLength());
		}
	}
	else
	{
		Boss->SetActorTransform(FinalTransform, false, nullptr, ETeleportType::TeleportPhysics);
		const float RoarTime = Elapsed - WalkEnd;
		Pose(Definition->Roar, Definition->RoarStartTime + RoarTime * Definition->RoarPlayRate);
		if (!bSoundStarted && RoarTime >= Definition->SoundDelay)
		{
			bSoundStarted = true;
			UKnightHapticsBridge::PlayMonsterRoar(Boss.Get());
			Voice = UGameplayStatics::SpawnSound2D(this, Definition->RoarSound);
		}
		if (RoarTime >= Definition->RoarDuration) { BeginReturn(); return; }
	}
	// Query the planted pose after this frame's capsule and bones have both been updated.
	if (Definition->Flight && LandingImpactAt < 0.f && TravelTime >= Definition->LandingTime())
		PlayLandingImpact();
	UpdateCamera(DeltaSeconds);
}

void AknightRaidIntroDirector::QueueLandingSound()
{
	UQuartzSubsystem* Quartz = GetWorld()->GetSubsystem<UQuartzSubsystem>();
	if (!Quartz || !GetWorld()->GetAudioDevice().IsValid()) return;
	const FName ClockName(TEXT("KnightRaidLanding"), GetUniqueID());
	UQuartzClockHandle* Clock = Quartz->CreateNewClock(this, ClockName, FQuartzClockSettings());
	if (!Clock) return;
	LandingClock = Clock;
	const float TickSeconds = Clock->GetSecondsPerTick(this);
	const float Contact = Definition->CloseDuration + Definition->LandingTime();
	const float SoundTime = Contact + Definition->LandingSoundDisplayDelay;
	if (TickSeconds > 0.f && Contact >= TickSeconds)
		LandingAudio = UGameplayStatics::CreateSound2D(this, Definition->LandingSound);
	if (!LandingAudio)
	{
		ReleaseLandingClock();
		return;
	}

	// Start the stopped transport only once the original SFX voice is queued on the mixer.
	// Its first sample and the animation's contact marker share this clock across frame hitches.
	FQuartzQuantizationBoundary AtContact(EQuartzCommandQuantization::Tick, SoundTime / TickSeconds,
		EQuarztQuantizationReference::CurrentTimeRelative, false);
	AtContact.bResumeClockOnQueued = true;
	LastMixerUpdate = FPlatformTime::Seconds();
	LandingAudio->PlayQuantized(this, Clock, AtContact, FOnQuartzCommandEventBP());
	UE_LOG(Logknight, Log, TEXT("Boss intro queued landing on Quartz at %.3fs (pose %.3fs)"), SoundTime, Contact);
}

void AknightRaidIntroDirector::AdvancePresentationTime(float DeltaSeconds)
{
	if (LandingClock)
	{
		const FAudioDeviceHandle Device = GetWorld()->GetAudioDevice();
		const float ClockTime = LandingClock->GetEstimatedRunTime(this);
		const double Now = FPlatformTime::Seconds();
		if (ClockTime > LastMixerTime)
		{
			LastMixerTime = ClockTime;
			LastMixerUpdate = Now;
		}
		if (Device.IsValid() && Now - LastMixerUpdate < 0.5)
		{
			if (ClockTime > 0.f)
			{
				// Quartz reports whole render buffers. The device interpolates the current
				// buffer's phase, so poses also advance between audio callbacks on fast displays.
				const double BufferStart = Device->GetAudioTime();
				const double Phase = FMath::Clamp(Device->GetInterpolatedAudioClock() - BufferStart, 0., 0.04);
				Elapsed = FMath::Max(Elapsed, ClockTime + static_cast<float>(Phase));
			}
			return;
		}
		// A suspended/replaced device or unavailable voice must never hold the raid here.
		UE_LOG(Logknight, Warning, TEXT("Boss intro lost landing mixer clock at %.3fs; continuing on game time"), Elapsed);
		if (LandingImpactAt < 0.f && IsValid(LandingAudio)) LandingAudio->Stop();
		ReleaseLandingClock();
	}
	Elapsed += DeltaSeconds;
}

void AknightRaidIntroDirector::ReleaseLandingClock()
{
	if (!LandingClock) return;
	UQuartzClockHandle* Clock = LandingClock;
	Clock->StopClock(this, true, Clock);
	if (UQuartzSubsystem* Quartz = GetWorld()->GetSubsystem<UQuartzSubsystem>())
		Quartz->DeleteClockByHandle(this, Clock);
	LandingClock = nullptr;
}

void AknightRaidIntroDirector::PlayLandingImpact()
{
	LandingImpactAt = Elapsed;
	if (PC.IsValid())
	{
		// 거대 보스 발이 바닥을 내리찍는 순간 강한 충격 쉐이크와 풍압 충격파 모디파이어로 묵직한 '쿵!' 체감을 준다(화면이 밝아지는 섬광 페이드는 넣지 않는다).
		if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
		{
			CameraManager->PlayHeavyImpactShake(2.6f);
			const FVector PushDir = (Camera && Boss.IsValid())
				? (Camera->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal()
				: FVector::ZeroVector;
			CameraManager->PlayMonsterWindBlast(1.0f, PushDir);
		}
	}
	if (Boss.IsValid())
	{
		UKnightHapticsBridge::PlayMonsterRoar(Boss.Get());
	}
	if (!LandingClock && Definition->LandingSound)
		LandingAudio = UGameplayStatics::SpawnSound2D(this, Definition->LandingSound);
	const USkeletalMeshComponent* Mesh = Boss->GetMesh();
	if (!Definition->LandingDust || !Mesh->DoesSocketExist(Definition->LandingContactBone)) return;

	const FVector Toe = Mesh->GetSocketLocation(Definition->LandingContactBone);
	const FVector Up(0., 0., Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroTouchdown), true, Boss.Get());
	Query.AddIgnoredActor(PC->GetPawn());
	FHitResult Floor;
	if (GetWorld()->LineTraceSingleByChannel(Floor, Toe + Up, Toe - Up, ECC_Visibility, Query))
	{
		const FRotator SurfaceRotation = FRotationMatrix::MakeFromZX(Floor.ImpactNormal, Boss->GetActorForwardVector()).Rotator();
		LandingDust = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Definition->LandingDust,
			Floor.ImpactPoint + Floor.ImpactNormal, SurfaceRotation, Definition->LandingDustScale,
			true, true, ENCPoolMethod::None, false);
	}
	UE_LOG(Logknight, Log, TEXT("Boss cinematic touchdown: t=%.3f marker=%.3f delay=%.3f toe=%s floor=%s dust=%s sound=%s"),
		Elapsed, Definition->TouchdownTime, Elapsed - Definition->CloseDuration - Definition->LandingTime(),
		*Toe.ToCompactString(), *Floor.ImpactPoint.ToCompactString(), *GetNameSafe(LandingDust.Get()), *GetNameSafe(LandingAudio.Get()));
}

void AknightRaidIntroDirector::FrameLanding(const FVector& Face, float WalkEnd, FVector& Eye, FVector& CollisionOrigin)
{
	const APawn* Player = PC->GetPawn();
	const auto* Capsule = Cast<UCapsuleComponent>(Player->GetRootComponent());
	const double HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : Player->GetSimpleCollisionHalfHeight();
	const FVector Feet = Player->GetActorLocation() - FVector::UpVector * HalfHeight;
	const FVector Landing = FinalTransform.GetLocation() - FVector::UpVector * Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FBoxSphereBounds Bounds = Boss->GetMesh()->Bounds;
	const FVector Forward = (Landing - Feet).GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector Offset = Definition->ShoulderOffset;
	const FVector Pivot = Feet + FVector::UpVector * Offset.Z;
	const FVector ShoulderEye = Pivot + Forward * Offset.X + Right * Offset.Y;
	int32 Width = 0, Height = 0;
	PC->GetViewportSize(Width, Height);
	const double ShotAspect = FMath::Max(2.39, static_cast<double>(Width) / FMath::Max(Height, 1));
	if (LandingImpactAt >= 0.f)
	{
		const float Start = FMath::Max(WalkEnd - Definition->RoarReframeDuration, LandingImpactAt + Definition->LandingShakeDuration);
		if (Elapsed >= Start)
		{
			if (!bInRoarShot)
			{
				const auto* Knight = Cast<ACharacter>(Player);
				const auto* Mesh = Knight ? Knight->GetMesh() : nullptr;
				const FVector Head = Mesh && Mesh->DoesSocketExist(Definition->PlayerRoarSocket)
					? Mesh->GetSocketLocation(Definition->PlayerRoarSocket) : Player->GetPawnViewLocation();
				LocalPlayerHeadAtReframe = Player->GetActorTransform().InverseTransformPosition(Head);
				RoarBlendFrom = Camera->GetActorTransform();
				RoarBlendFromFOV = Camera->GetCameraComponent()->FieldOfView;
				bInRoarShot = true;
			}
			const FVector HeadAnchor = Player->GetActorTransform().TransformPosition(LocalPlayerHeadAtReframe);
			const FVector& Shift = Definition->RoarEyeOffset;
			const FVector RoarEye = HeadAnchor + Forward * Shift.X + Right * Shift.Y + FVector::UpVector * Shift.Z;
			const FVector AimMark = FinalTransform.TransformPositionNoScale(Definition->RoarAimOffset);
			const float Weight = FMath::SmoothStep(Start, FMath::Max(Start + .1f, WalkEnd), Elapsed);
			Eye = FMath::Lerp(RoarBlendFrom.GetLocation(), RoarEye, Weight);
			CollisionOrigin = FMath::Lerp(Pivot, HeadAnchor, Weight);
			// Blend sightlines at the same subject depth. At full weight the world-space
			// target and lens are independent of both characters' animated bones.
			const FVector StartAim = RoarBlendFrom.GetLocation() + RoarBlendFrom.GetRotation().GetForwardVector()
				* FVector::Dist(RoarBlendFrom.GetLocation(), AimMark);
			Focus = FMath::Lerp(StartAim, AimMark, Weight);
			const double Lens = FMath::RadiansToDegrees(2. * FMath::Atan(ShotAspect / 2.39
				* FMath::Tan(FMath::DegreesToRadians(Definition->RoarShotFOV * .5))));
			knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), static_cast<float>(FMath::Lerp<double>(RoarBlendFromFOV, Lens, Weight)));
			return;
		}
	}
	const FVector Aim = ((Bounds.Origin - ShoulderEye).GetSafeNormal2D() + (Landing - ShoulderEye).GetSafeNormal2D()).GetSafeNormal2D();
	const auto Elevation = [&](const FVector& Point, const FVector& Heading)
	{
		const FVector Ray = Point - ShoulderEye;
		return FMath::Atan2(Ray.Z, FMath::Max(1., FVector::DotProduct(Ray, Heading)));
	};
	// Frame both depth planes inside the letterbox. Include the shoulder in the lower frame
	// and leave headroom above the airborne silhouette even on the first frame of the cut.
	const double Bottom = FMath::Min(Elevation(Landing, Aim), Elevation(Feet + FVector::UpVector * HalfHeight, Aim));
	// A flying wing can extend beyond the fixed skeletal bounds. Reserve extra space
	// above the head while airborne, giving it back gradually as the boss plants its feet.
	const double Airborne = FMath::SmoothStep(0., 1200., Boss->GetActorLocation().Z - FinalTransform.GetLocation().Z);
	const double Top = FMath::Max3(Bottom, Elevation(Bounds.Origin + FVector::UpVector * Bounds.BoxExtent.Z, Aim),
		Elevation(Face, Aim) + FMath::DegreesToRadians(16.) * Airborne);
	const FRotator Look(FMath::RadiansToDegrees((Top + Bottom) * .5), Aim.Rotation().Yaw, 0.);
	const double HalfAngle = (Top - Bottom) * .5 + FMath::DegreesToRadians(3.);
	const double FramingFOV = FMath::RadiansToDegrees(2. * FMath::Atan(ShotAspect * FMath::Tan(HalfAngle)));
	const float WideFOV = FMath::Clamp(static_cast<float>(FramingFOV), Definition->ShoulderFOV, 122.f);
	Eye = ShoulderEye;
	CollisionOrigin = Pivot;
	Focus = Eye + Look.Vector() * FVector::Dist(Eye, Bounds.Origin);
	knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), WideFOV);
}

void AknightRaidIntroDirector::FrameTakeoff(const FVector& Eye, float Weight, float DeltaSeconds)
{
	const FVector Heading = (Focus - Eye).GetSafeNormal2D();
	const USkeletalMeshComponent* Mesh = Boss->GetMesh();
	const FTransform& MeshTransform = Mesh->GetComponentTransform();
	const double Distance = FVector::Dist(Eye, Focus);
	const double Aim = FMath::Atan2(Focus.Z - Eye.Z, (Focus - Eye).Dot(Heading));
	double Top = Aim, Bottom = Aim;
	auto Include = [&](const FVector& Point)
	{
		const FVector Offset = Point - Eye;
		const double Angle = FMath::Atan2(Offset.Z, Offset.Dot(Heading));
		Top = FMath::Max(Top, Angle);
		Bottom = FMath::Min(Bottom, Angle);
	};
	// Fixed skeletal bounds miss the tips of the raised wings. Fit the evaluated
	// pose after resolving lens collision, retaining the step as a scale reference.
	for (const FTransform& Bone : Mesh->GetComponentSpaceTransforms())
		Include(MeshTransform.TransformPosition(Bone.GetTranslation()));
	const double Lift = FMath::Max(0., Boss->GetActorLocation().Z - WalkStart.Z);
	Include(WalkStart + LaunchRotation.RotateVector(FVector(310., 0., -Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()))
		+ .22 * Lift * FVector::UpVector);
	const double Margin = FMath::DegreesToRadians(2.0);
	// Frame visible skin, including the muzzle and the wing membranes beyond the
	// skeleton. Lead the tilt before the impulse so they clear the top letterbox
	// even on the fast frames immediately following toe-off.
	const double ToeOff = Definition->CloseDuration + Definition->LiftOffTime;
	const double LaunchLead = FMath::SmoothStep(ToeOff - .12, ToeOff + .16, static_cast<double>(Elapsed));
	Top += Margin + FMath::DegreesToRadians(15.) * LaunchLead;
	Bottom -= Margin;
	int32 Width, Height;
	PC->GetViewportSize(Width, Height);
	const double Aspect = FMath::Max(2.39, Height > 0 ? static_cast<double>(Width) / Height : 2.39);
	const double RequiredFOV = FMath::RadiansToDegrees(2. * FMath::Atan(Aspect * FMath::Tan(.5 * (Top - Bottom))));
	const double Lens = FMath::Max<double>(Definition->FieldOfView, RequiredFOV);
	auto* CameraComponent = Camera->GetCameraComponent();
	double FOV = FMath::Max(Lens, FMath::FInterpTo<double>(CameraComponent->FieldOfView, Lens, DeltaSeconds, 3.));
	const double HalfAngle = FMath::Atan(FMath::Tan(FMath::DegreesToRadians(.5 * FOV)) / Aspect);
	const double Pitch = FMath::Clamp(Aim, Top - HalfAngle, Bottom + HalfAngle);
	const FRotator Look(FMath::RadiansToDegrees(Pitch), Heading.Rotation().Yaw, 0.);
	const FVector Forward = Look.Vector(), Right(-Heading.Y, Heading.X, 0.);
	double WingSpan = 0.;
	for (const FTransform& Bone : Mesh->GetComponentSpaceTransforms())
	{
		const FVector Offset = MeshTransform.TransformPosition(Bone.GetTranslation()) - Eye;
		WingSpan = FMath::Max(WingSpan, FMath::Abs(Offset.Dot(Right)) / FMath::Max(1., Offset.Dot(Forward)));
	}
	FOV = FMath::Max(FOV, FMath::RadiansToDegrees(2. * (FMath::Atan(WingSpan) + Margin)));
	Focus = FMath::Lerp(Focus, Eye + Distance * Look.Vector(), Weight);
	knightCinematicCamera::SetCinematicFOV(Camera->GetCineCameraComponent(), static_cast<float>(FMath::Lerp<double>(Definition->FieldOfView, FOV, Weight)));
}

void AknightRaidIntroDirector::UpdateCamera(float DeltaSeconds, bool bInitial)
{
	const FQuat Facing = Boss->GetActorQuat();
	const FVector Head = Boss->GetMesh()->GetSocketLocation(Definition->HeadBone);
	const FVector FaceFocus = Head + Facing.RotateVector(Definition->FocusOffset);
	const float WalkEnd = Definition->CloseDuration + Definition->TravelDuration();
	float BodyWeight = 0.f;
	if (Definition->Flight)
	{
		BodyWeight = FMath::SmoothStep(Definition->CloseDuration, Definition->CloseDuration + Definition->LiftOffTime, Elapsed)
			* (1.f - FMath::SmoothStep(WalkEnd, WalkEnd + 1.f, Elapsed));
	}
	const FVector BossLocation = Boss->GetActorLocation();
	const FVector DesiredFocus = FMath::Lerp(FaceFocus, Boss->GetMesh()->Bounds.Origin, BodyWeight);
	// Let head/wing motion settle locally. World-space smoothing alone would leave the camera
	// looking several metres behind the boss during the fast descent.
	if (Definition->Flight && !bInitial) Focus += BossLocation - PreviousCameraBossLocation;
	PreviousCameraBossLocation = BossLocation;
	Focus = bInitial ? DesiredFocus : FMath::VInterpTo(Focus, DesiredFocus, DeltaSeconds, Definition->FocusSpeed);
	const float PullbackEnd = Definition->Flight ? Definition->LiftOffTime : Definition->TravelDuration();
	const float WalkRaw = FMath::Clamp((Elapsed - Definition->CloseDuration) / FMath::Max(PullbackEnd, 0.01f), 0.f, 1.f);
	const float WalkAlpha = FMath::Lerp(FMath::SmoothStep(0.f, 1.f, WalkRaw), FMath::InterpEaseIn(0.f, 1.f, WalkRaw, 2.f), 0.35f);
	const float RoarRaw = FMath::Clamp((Elapsed - (Definition->CloseDuration + Definition->TravelDuration())) / 0.7f, 0.f, 1.f);
	const float RoarAlpha = FMath::Lerp(FMath::SmoothStep(0.f, 1.f, RoarRaw), FMath::InterpEaseIn(0.f, 1.f, RoarRaw, 2.f), 0.35f);
	FVector Offset = FMath::Lerp(Definition->CloseOffset, Definition->WideOffset, WalkAlpha);
	Offset = FMath::Lerp(Offset, Definition->RoarOffset, RoarAlpha);
	// Dolly follows the root; the look-at follows a damped head. Roar head bob cannot snap the camera translation.
	const FVector Anchor = FMath::Lerp(InitialHead + Boss->GetActorLocation() - WalkStart, Focus, BodyWeight);
	FVector Desired = Anchor + Facing.RotateVector(Offset);
	if (Definition->Flight)
	{
		// Pan across the flight line as well as tracking it, so the stairs recede behind the jump.
		const FVector Midpoint = (WalkStart + FinalTransform.GetLocation()) * .5f;
		const FVector AlongRoute(Midpoint.X - BossLocation.X, Midpoint.Y - BossLocation.Y, 0.);
		Desired += AlongRoute * (.22 * BodyWeight);
	}
	const float TakeoffFrame = VerticalEndProgress > 0. && !bInLandingShot
		? FMath::SmoothStep(Definition->CloseDuration - .78f, Definition->CloseDuration, Elapsed) : 0.f;
	if (TakeoffFrame > 0.f)
	{
		// Establish the tread before the legs load. Keep the camera planted on the push;
		// tilt and crane at a fraction of the lift so the feet visibly clear the stone.
		const double Lift = FMath::Max(0., BossLocation.Z - WalkStart.Z);
		const FVector Stair = WalkStart + LaunchRotation.RotateVector(FVector(310., 0., 180.));
		const FVector Launched = Stair + .95 * Lift * FVector::UpVector;
		const FVector Eye = Stair + LaunchRotation.RotateVector(Definition->WideOffset)
			+ .25 * Lift * FVector::UpVector;
		Focus = FMath::Lerp(Focus, Launched, TakeoffFrame);
		Desired = FMath::Lerp(Desired, Eye, TakeoffFrame);
	}
	FVector CollisionOrigin = Focus;
	bool bCameraCut = false;
	if (Definition->bUseLandingShot && Definition->Flight && ArcCoefficient > 0.)
	{
		bCameraCut = !bInLandingShot && FlightPathProgress >= FlightApexProgress;
		bInLandingShot |= bCameraCut;
		if (bInLandingShot) FrameLanding(FaceFocus, WalkEnd, Desired, CollisionOrigin);
	}
	float LandingPitchKick = 0.f;
	float LandingYawKick = 0.f;
	float LandingRoll = 0.f;
	float LandingFovPunch = 0.f;
	if (LandingImpactAt >= 0.f)
	{
		const float ImpactElapsed = Elapsed - LandingImpactAt;
		// 카메라 Z 하강은 정의된 LandingShake/Duration의 단일 다운비트를 유지해 숄더 높이를 정확히 복귀시킨다.
		if (Definition->LandingShake > 0.f && Definition->LandingShakeDuration > 0.f
			&& ImpactElapsed >= 0.f && ImpactElapsed < Definition->LandingShakeDuration)
		{
			Desired.Z -= Definition->LandingShake * FMath::Sin(PI * ImpactElapsed / Definition->LandingShakeDuration);
		}
		// 포효 샷 진입 전 짧은 구간에 회전 충격(Pitch/Yaw/Roll)과 FOV 충격파 펀치를 얹어 묵직한 착지감을 강화한다.
		constexpr float JoltDuration = 0.42f;
		if (bInLandingShot && !bInRoarShot && ImpactElapsed >= 0.f && ImpactElapsed < JoltDuration)
		{
			const float T = ImpactElapsed / JoltDuration;
			const float Decay = FMath::Pow(1.f - T, 2.2f);
			LandingPitchKick = (-2.8f * FMath::Exp(-ImpactElapsed * 14.f)) + (1.5f * FMath::Sin(ImpactElapsed * 58.f) * Decay);
			LandingYawKick = 1.2f * FMath::Sin(ImpactElapsed * 47.f + 1.3f) * Decay;
			LandingRoll = 2.4f * FMath::Sin(ImpactElapsed * 41.f) * Decay;
			LandingFovPunch = 5.0f * FMath::Exp(-ImpactElapsed * 14.f);
		}
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroCamera), false, Boss.Get());
	Query.AddIgnoredActor(this); Query.AddIgnoredActor(Camera); Query.AddIgnoredActor(PC->GetPawn());
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, CollisionOrigin, Desired, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(24.f), Query))
		Desired = Hit.Location + Hit.Normal * 25.f;
	const TArray<const AActor*> IgnoredForFloor = { Boss.Get(), PC->GetPawn(), Camera.Get() };
	Desired = knightCinematicCamera::ClampToSafeSpace(GetWorld(), Focus, Desired, IgnoredForFloor, 55.f, 32.f);
	if (TakeoffFrame > 0.f && !bInLandingShot) FrameTakeoff(Desired, TakeoffFrame, DeltaSeconds);
	const float RoarShakeTime = Elapsed - (WalkEnd + Definition->SoundDelay);
	if (RoarShakeTime >= 0.f && !bRoarShakePlayed)
	{
		bRoarShakePlayed = true;
		if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
		{
			CameraManager->PlayHeavyImpactShake(0.95f);
		}
	}
	if (!Definition->Flight && RoarShakeTime > 0.f && RoarShakeTime < .55f)
		Desired += Facing.RotateVector(FVector(0, FMath::Sin(RoarShakeTime * 55.f), FMath::Sin(RoarShakeTime * 71.f)))
			* Definition->RoarShake * (1.f - RoarShakeTime / .55f);
	FRotator CamRot = (Focus - Desired).Rotation();
	CamRot.Pitch += LandingPitchKick;
	CamRot.Yaw += LandingYawKick;
	CamRot.Roll += LandingRoll;
	Camera->SetActorLocationAndRotation(Desired, CamRot);
	UCineCameraComponent* const CineView = Camera->GetCineCameraComponent();
	// The black bars open over the full viewport. Ease the horizontal lens along with them;
	// the flight and shoulder shots continue to use their projected limb bounds.
	if (Elapsed < Definition->CloseDuration && TakeoffFrame <= 0.f)
	{
		const float Entry = FMath::SmoothStep(0.f, .30f, Elapsed);
		knightCinematicCamera::SetCinematicFOV(CineView, FMath::Lerp(EntryFOV, Definition->FieldOfView, Entry));
	}
	else if (!Definition->Flight)
	{
		const float Widening = FMath::Lerp(8.f * WalkAlpha, 3.f, RoarAlpha);
		knightCinematicCamera::SetCinematicFOV(CineView, Definition->FieldOfView + Widening);
	}
	if (LandingFovPunch > 0.05f)
	{
		knightCinematicCamera::SetCinematicFOV(CineView, CineView->FieldOfView + LandingFovPunch);
	}
	if (bCameraCut && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->UpdateCamera(0.f);
		PC->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	const bool bDetail = Elapsed < Definition->CloseDuration && TakeoffFrame <= 0.f;
	CineView->FocusSettings.FocusMethod = bDetail ? ECameraFocusMethod::Manual : ECameraFocusMethod::Disable;
	if (bDetail) knightCinematicCamera::UpdateManualFocus(CineView, Desired, Focus);
	if (Fill && Definition->bUseLandingShot && Definition->Flight)
	{
		// The distant shoulder shot puts a camera-mounted light outside its attenuation radius.
		// Rake the scales from the side so the dark wings remain readable against the rocks.
		const FVector Subject = FMath::Lerp(Boss->GetMesh()->Bounds.Origin, FaceFocus, .4);
		const FVector Key = Subject + Facing.RotateVector(Definition->LandingKeyOffset);
		Fill->SetWorldLocationAndRotation(Key, (Subject - Key).Rotation());
		Fill->SetIntensity(Definition->FillIntensity);
	}
	else if (Fill)
	{
		const float ReferenceDistanceSquared = FMath::Max(1.f, (Definition->CloseOffset - Definition->FocusOffset).SizeSquared());
		const float DistanceScale = FMath::Clamp(FVector::DistSquared(Desired, Focus) / ReferenceDistanceSquared, .25f, 6.f);
		Fill->SetIntensity(Definition->FillIntensity * DistanceScale);
	}
}

void AknightRaidIntroDirector::RestoreBoss(bool bCommitOpening)
{
	if (bRestoredBoss || !Boss.IsValid()) return;
	bRestoredBoss = true;
	Boss->SetActorTransform(FinalTransform, false, nullptr, ETeleportType::TeleportPhysics);
	// Commit the landing and encounter before the combat AnimBP can acquire its target.
	if (bCommitOpening) Boss->MarkEntrancePresented();
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	Mesh->SetAnimInstanceClass(SavedAnimClass);
	Mesh->SetAnimationMode(SavedAnimationMode, !bCommitOpening);
	if (Definition->bGroundWalk) UknightRaidIntroAnimInstance::PrimeCombatGround(*Mesh);
	Mesh->SetComponentTickEnabled(bSavedMeshTick);
	Mesh->VisibilityBasedAnimTickOption = SavedVisibilityTickOption;
	Boss->GetCharacterMovement()->SetMovementMode(SavedMovementMode, SavedCustomMovementMode);
	Boss->GetCharacterMovement()->StopMovementImmediately();
}

void AknightRaidIntroDirector::BeginReturn()
{
	if (bReturning || !bPlaying) return;
	bReturning = true; ReturnTime = 0.f;
	const bool bMovedToEnd = !Boss->GetActorLocation().Equals(FinalTransform.GetLocation(), 1.);
	if (LandingImpactAt < 0.f && IsValid(LandingAudio)) LandingAudio->Stop();
	ReleaseLandingClock();
	Boss->SetActorTransform(FinalTransform, false, nullptr, ETeleportType::TeleportPhysics);
	if (Definition->bGroundWalk && bMovedToEnd) Pose(Definition->Idle, 0.f, true);
	if (Definition->bUseLandingShot && Definition->Flight && bMovedToEnd)
		Pose(Definition->Flight, Definition->Flight->GetPlayLength());
	if (Voice) Voice->FadeOut(Definition->ReturnDuration, 0.f);
	if (Fill) ReturnLightIntensity = Fill->Intensity;
	if (PC.IsValid()) PC->SetViewTargetWithBlend(OriginalView.IsValid() ? OriginalView.Get() : PC->GetPawn(), Definition->ReturnDuration, VTBlend_Cubic, 0.f, true);
}

void AknightRaidIntroDirector::Skip()
{
	if (bPlaying && !bReturning) { UE_LOG(Logknight, Log, TEXT("Boss intro skipped at %.2fs"), Elapsed); BeginReturn(); }
}

void AknightRaidIntroDirector::Stop(bool bResumeCombat)
{
	if (!bPlaying) return;
	bPlaying = false; SetActorTickEnabled(false); OnDone = nullptr;
	const bool bCommitOpening = bResumeCombat && Definition->Opening != nullptr;
	RestoreBoss(bCommitOpening);
	if (Bars) { Bars->RemoveFromParent(); Bars = nullptr; }
	if (Voice) { Voice->Stop(); Voice = nullptr; }
	if (IsValid(LandingAudio)) LandingAudio->Stop();
	ReleaseLandingClock();
	if (LandingDust.IsValid()) LandingDust->DestroyComponent();
	if (PC.IsValid())
	{
		PC->SetViewTarget(OriginalView.IsValid() ? OriginalView.Get() : PC->GetPawn());
		if (auto* KnightPC = Cast<AknightPlayerController>(PC.Get())) KnightPC->EndBossEntranceInput();
		PC->SetIgnoreMoveInput(false); PC->SetIgnoreLookInput(false); PC->bShowMouseCursor = bSavedCursor;
	}
	if (bPlayerBlocked && BlockedPlayerASC.IsValid())
	{
		BlockedPlayerASC->ClearAbilityInput();
		BlockedPlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_InputBlocked);
	}
	BlockedPlayerASC.Reset(); bPlayerBlocked = false;
	if (Camera) { Camera->Destroy(); Camera = nullptr; Fill = nullptr; }
	if (RaidState.IsValid()) RaidState->SetIntroPlaying(false);
	if (bResumeCombat && !bCommitOpening && Boss.IsValid())
	{
		Boss->MarkEntrancePresented();
	}
	UE_LOG(Logknight, Log, TEXT("Boss intro cleaned up; combat=%d"), bResumeCombat);
}

void AknightRaidIntroDirector::EndPlay(const EEndPlayReason::Type Reason)
{
	Stop(false);
	Super::EndPlay(Reason);
}
