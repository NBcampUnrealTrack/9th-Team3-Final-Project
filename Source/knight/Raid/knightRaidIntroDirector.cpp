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
#include "Engine/GameViewportClient.h"
#include "RenderCommandFence.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "HAL/IConsoleManager.h"

namespace
{
#if !UE_BUILD_SHIPPING
TAutoConsoleVariable<int32> CVarIntroSpeedEdit(TEXT("knight.Intro.SpeedEdit"), 1,
	TEXT("Apply encounter speed ramps. Sampled when the shot starts for matched-camera comparisons."));
TAutoConsoleVariable<int32> CVarTraceIntroEdit(TEXT("knight.Intro.TraceEdit"), 0,
	TEXT("Record source time, presentation time, speed and lens for each rendered encounter tick."));
#endif

// Integral of smoothstep across a finite ease, then a unit slope after the ease.
// Sampling the integral keeps poses and cue crossings on the same clock even on long GPU frames.
float IntegratedEase(float Time, float Duration)
{
	const float U = FMath::Clamp(Time / Duration, 0.f, 1.f);
	return Duration * U * U * U * (1.f - .5f * U) + FMath::Max(0.f, Time - Duration);
}

float SampleRamp(float Time, float Start, float MinRate, float EaseIn, float Hold, float EaseOut, float& Rate)
{
	const float Age = Time - Start;
	const float ReleaseAge = Age - EaseIn - Hold;
	Rate = 1.f - (1.f - MinRate) * (FMath::SmoothStep(0.f, EaseIn, Age) - FMath::SmoothStep(0.f, EaseOut, ReleaseAge));
	return Time - (1.f - MinRate) * (IntegratedEase(Age, EaseIn) - IntegratedEase(ReleaseAge, EaseOut));
}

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
	// Evaluate the planted pose and lens before the world samples the player's POV.
	if (Definition->bUseLandingShot && Definition->Flight) SetTickGroup(TG_PostPhysics);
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
	// The walking close-up cuts to a new camera position. Establish its own lens on
	// the first visible frame, with only a small push towards the authored framing.
	EntryFOV = InDefinition.FieldOfView + (InDefinition.Flight ? 0.f : 5.f);
	FActorSpawnParameters Spawn; Spawn.ObjectFlags |= RF_Transient;
	Camera = GetWorld()->SpawnActor<ACineCameraActor>(Spawn);
	if (!Camera) return false;
	BossFilmPreset = knightCinematicCamera::ResolvePresetForBoss(&InBoss);
#if !UE_BUILD_SHIPPING
	bUseSpeedEdit = CVarIntroSpeedEdit.GetValueOnGameThread() != 0;
#endif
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
		PrepareLandingGroundOffset();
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
	if (BossFilmPreset == knightCinematicCamera::EFilmPreset::Janhyang) PrepareJanhyangPass();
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

float AknightRaidIntroDirector::SampleSourceTime(float& Rate) const
{
	Rate = 1.f;
	if (!bUseSpeedEdit) return PlaybackTime;
	using knightCinematicCamera::EFilmPreset;
	switch (BossFilmPreset)
	{
	case EFilmPreset::Janyeol:
	{
		const float Glow = Definition->CloseDuration + Definition->TravelDuration()
			+ (ThroatGlowPose - Definition->RoarStartTime) / Definition->RoarPlayRate;
		return SampleRamp(PlaybackTime, Glow, .65f, .48f, .10f, .16f, Rate);
	}
	case EFilmPreset::Janhyang:
	{
		const float WingSkim = Definition->CloseDuration + Definition->WalkDuration * WingSkimPhase;
		return SampleRamp(PlaybackTime, WingSkim - .13f, .60f, .12f, .19f, .10f, Rate);
	}
	case EFilmPreset::Heukgwan:
		// The descent runs at unity. Arm the settle only once a planted foot actually hits the arena.
		if (LandingImpactAt >= 0.f) return SampleRamp(PlaybackTime, LandingImpactAt, .65f, .045f, .28f, .16f, Rate);
		break;
	default:
		break;
	}
	return PlaybackTime;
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
	{
		LandingAudio = UGameplayStatics::CreateSound2D(this, Definition->LandingSound);
		if (LandingAudio)
		{
			// Allocate the mixer source while silent so first-use decoding isn't on the contact frame.
			LandingAudio->SetPaused(true);
			LandingAudio->Play();
		}
	}
	bCameraAnchored = true;
	const auto* KnightPC = Cast<AknightPlayerController>(PC.Get());
	const float SkipProgress = KnightPC ? KnightPC->GetBossEntranceSkipProgress() : -1.f;
	if (!bReturning && SkipProgress >= 1.f) Skip();
	if (Bars) Bars->SetSkipProgress(bReturning ? -1.f : SkipProgress);
	const float PreviousTime = Elapsed;
	PlaybackTime += DeltaSeconds;
	Elapsed = bReturning ? Elapsed + DeltaSeconds : SampleSourceTime(PlaybackRate);
	const float WalkEnd = Definition->CloseDuration + Definition->TravelDuration();
	if (bReturning)
	{
		ReturnTime += DeltaSeconds;
		const float CutWeight = 1.f - FMath::SmoothStep(0.f, Definition->ReturnDuration, ReturnTime);
		Camera->GetCineCameraComponent()->PostProcessBlendWeight = CutWeight;
		ApplyLandingMeshOffset(LandingGroundOffset * (1. - FMath::SmoothStep(0.f, Definition->ReturnDuration, ReturnTime)));
		// With a dedicated opening, Idle is the combat graph's neutral loop. Finish
		// its last breath at the loop boundary where the restored AnimBP starts.
		const float IdleTime = Definition->Opening
			? Definition->Idle->GetPlayLength() - (Definition->ReturnDuration - ReturnTime)
			: ReturnTime;
		Pose(Definition->Idle, IdleTime);
		if (Fill) Fill->SetIntensity(ReturnLightIntensity * CutWeight);
		if (Bars) Bars->Amount = CutWeight;
		if (ReturnTime >= Definition->ReturnDuration)
		{
			TFunction<void()> Done = MoveTemp(OnDone);
			Stop(true);
			if (Done) Done();
			Destroy();
		}
		return;
	}
	if (LandingSoundFence && LandingSoundFence->IsFenceComplete())
	{
		LandingSoundFence.Reset();
		if (IsValid(LandingAudio))
		{
			LandingAudio->SetPaused(false);
			UE_LOG(Logknight, Verbose, TEXT("Boss landing sound released after contact draw: frame=%llu"), GFrameCounter);
		}
	}
	if (Bars) Bars->Amount = FMath::SmoothStep(0.f, .3f, Elapsed);
	const float TravelTime = Elapsed - Definition->CloseDuration;
	if (Elapsed < Definition->CloseDuration)
	{
		if (Definition->Opening)
		{
			const float Hold = FMath::Clamp(Definition->OpeningHoldTime, 0.f, FMath::Max(0.f, Definition->CloseDuration - KINDA_SMALL_NUMBER));
			const float Progress = FMath::Clamp((Elapsed - Hold) / FMath::Max(KINDA_SMALL_NUMBER, Definition->CloseDuration - Hold), 0.f, 1.f);
			Pose(Definition->Opening, Definition->Opening->GetPlayLength() * Progress);
		}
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
			ApplyLandingMeshOffset(LandingGroundOffset * FMath::SmoothStep(Definition->LandingTime() - .45f, Definition->LandingTime(), TravelTime));
			Pose(Definition->Flight, ClipTime);
		}
		else if (BossFilmPreset == knightCinematicCamera::EFilmPreset::Janhyang)
		{
			SampleJanhyangPass(TravelTime);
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
	if (BossFilmPreset == knightCinematicCamera::EFilmPreset::Janyeol) TickJanyeolCues(PreviousTime, Elapsed);
	if (BossFilmPreset == knightCinematicCamera::EFilmPreset::Janhyang)
	{
		TickJanhyangCues(PreviousTime, Elapsed);
		// The wing, its wake and the two shot-owned sprays share a beat. Keep other water FX on world time.
		for (const auto& Effect : ShotEffects)
			if (UNiagaraComponent* Spray = Effect.Get()) Spray->SetCustomTimeDilation(PlaybackRate);
	}
	if (Definition->Flight && FlightPathProgress > FlightApexProgress && Elapsed < WalkEnd)
		CheckLandingContact(TravelTime);
	if (BossFilmPreset == knightCinematicCamera::EFilmPreset::Heukgwan) TickHeukgwanGroundCues(PreviousTime, Elapsed);
	UpdateCamera(Elapsed - PreviousTime);
#if !UE_BUILD_SHIPPING
	if (CVarTraceIntroEdit.GetValueOnGameThread())
	{
		UE_LOG(Logknight, Log, TEXT("IntroEdit frame=%llu playback=%.5f source=%.5f rate=%.5f lens=%.3f"),
			GFrameCounter, PlaybackTime, Elapsed, PlaybackRate, Camera->GetCineCameraComponent()->GetHorizontalFieldOfView());
	}
#endif
}

void AknightRaidIntroDirector::CheckLandingContact(float TravelTime)
{
	const USkeletalMeshComponent* Mesh = Boss->GetMesh();
	// The flight passes above other geometry before it reaches the arena.
	if (FVector::DistSquared2D(Boss->GetActorLocation(), FinalTransform.GetLocation())
		> FMath::Square(Boss->GetCapsuleComponent()->GetScaledCapsuleRadius())) return;
	const bool bHasFoot = Mesh->DoesSocketExist(Definition->LandingContactBone);
	FVector Sole = bHasFoot
		? Mesh->GetSocketTransform(Definition->LandingContactBone).TransformPosition(Definition->LandingSoleOffset)
		: Boss->GetActorLocation();
	FHitResult Floor;
	const FVector Up(0., 0., Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroTouchdown), true, Boss.Get());
	Query.AddIgnoredActor(PC->GetPawn());
	const bool bHasFloor = bHasFoot && GetWorld()->LineTraceSingleByChannel(Floor, Sole + Up, Sole - Up, ECC_Visibility, Query)
		&& Boss->GetCharacterMovement()->IsWalkable(Floor);
	// 하강 중 발바닥이 지면 1cm 이내에 닿는 첫 프레임에 즉시 발동하고,
	// 아레나 지형 경사나 캡슐 여백으로 발바닥이 미세하게 떠 있더라도 착지 시각에 도달하면 누락 없이 발동한다.
	const bool bFootContact = bHasFloor && Sole.Z <= Floor.ImpactPoint.Z + 1.;
	if (!bFootContact && TravelTime < Definition->LandingTime()) return;
	if (bHasFloor && Definition->bUseLandingShot)
	{
		// Keep the skinned sole on the actual triangle as the hock flexes during the settle.
		const double Limit = Boss->GetCharacterMovement()->MaxStepHeight;
		LandingGroundOffset = FMath::Clamp(AppliedLandingOffset + Floor.ImpactPoint.Z - Sole.Z, -Limit, Limit);
		ApplyLandingMeshOffset(LandingGroundOffset);
		Sole = Mesh->GetSocketTransform(Definition->LandingContactBone).TransformPosition(Definition->LandingSoleOffset);
	}
	if (LandingImpactAt >= 0.f) return;

	LandingImpactAt = Elapsed;
	if (IsValid(LandingAudio))
	{
		if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
		{
			LandingSoundViewport = Viewport;
			Viewport->OnEndDraw().AddUObject(this, &ThisClass::OnLandingViewportDrawn);
		}
		else
		{
			LandingAudio->SetPaused(false);
		}
	}
	if (bHasFloor && Definition->LandingDust)
	{
		const FRotator SurfaceRotation = FRotationMatrix::MakeFromZX(Floor.ImpactNormal, Boss->GetActorForwardVector()).Rotator();
		LandingDust = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Definition->LandingDust,
			Floor.ImpactPoint + Floor.ImpactNormal, SurfaceRotation, Definition->LandingDustScale,
			true, true, ENCPoolMethod::None, false);
	}
	UE_LOG(Logknight, Log, TEXT("Boss cinematic touchdown: t=%.3f frame=%llu surface=%d sole=%s floor=%s sound=%s"),
		Elapsed, GFrameCounter, bHasFloor, *Sole.ToCompactString(), *Floor.ImpactPoint.ToCompactString(), *GetNameSafe(LandingAudio.Get()));
}

void AknightRaidIntroDirector::OnLandingViewportDrawn()
{
	// This viewport has submitted the contact pose, the dust and the camera downbeat.
	// Let the prepared voice join that frame once the renderer has processed the draw.
	if (LandingSoundViewport.IsValid()) LandingSoundViewport->OnEndDraw().RemoveAll(this);
	LandingSoundViewport.Reset();
	LandingSoundFence = MakeShared<FRenderCommandFence>();
	LandingSoundFence->BeginFence();
}

void AknightRaidIntroDirector::CancelPendingLandingSound()
{
	if (LandingSoundViewport.IsValid()) LandingSoundViewport->OnEndDraw().RemoveAll(this);
	LandingSoundViewport.Reset();
	LandingSoundFence.Reset();
}

UNiagaraComponent* AknightRaidIntroDirector::GetLandingDust() const
{
	return LandingDust.Get();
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
	if (bInitial || Definition->FocusSpeed <= 0.f)
		Focus = DesiredFocus;
	else if (Definition->Flight)
		Focus = FMath::VInterpTo(Focus, DesiredFocus, DeltaSeconds, Definition->FocusSpeed);
	else
		Focus = FMath::Lerp(Focus, DesiredFocus, 1.f - FMath::Exp(-Definition->FocusSpeed * DeltaSeconds));
	const float PullbackEnd = Definition->Flight ? Definition->LiftOffTime : Definition->TravelDuration();
	const float WalkRaw = FMath::Clamp((Elapsed - Definition->CloseDuration) / FMath::Max(PullbackEnd, 0.01f), 0.f, 1.f);
	const float RoarRaw = FMath::Clamp((Elapsed - (Definition->CloseDuration + Definition->TravelDuration())) / 0.7f, 0.f, 1.f);
	const auto DollyProgress = [this](float Progress)
	{
		const float Ease = FMath::SmoothStep(0.f, 1.f, Progress);
		return Definition->Flight ? FMath::Lerp(Ease, Progress * Progress, .35f) : Ease;
	};
	const float WalkAlpha = DollyProgress(WalkRaw);
	const float RoarAlpha = DollyProgress(RoarRaw);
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
		const FVector TravelFromStair = BossLocation - WalkStart;
		const FVector Launched = Stair + FVector(TravelFromStair.X, TravelFromStair.Y, .95 * Lift);
		const FVector Eye = Stair + LaunchRotation.RotateVector(Definition->WideOffset)
			+ .25 * Lift * FVector::UpVector;
		Focus = FMath::Lerp(Focus, Launched, TakeoffFrame);
		Desired = FMath::Lerp(Desired, Eye, TakeoffFrame);
	}
	FVector CollisionOrigin = Focus;
	// FrameLanding may snapshot the outgoing shoulder shot for the roar blend.
	if (LandingCameraDrop > 0.f)
	{
		Camera->AddActorWorldOffset(FVector::UpVector * LandingCameraDrop);
		LandingCameraDrop = 0.f;
	}
	bool bCameraCut = false;
	if (Definition->bUseLandingShot && Definition->Flight && ArcCoefficient > 0.)
	{
		bCameraCut = !bInLandingShot && FlightPathProgress >= FlightApexProgress
			&& Elapsed >= Definition->CloseDuration + Definition->LandingTime() - 1.65f;
		bInLandingShot |= bCameraCut;
		if (bInLandingShot) FrameLanding(WalkEnd, Desired, CollisionOrigin);
	}
	float ShotFOV = Definition->FieldOfView;
	FVector Aim = Focus;
	const bool bEmber = BossFilmPreset == knightCinematicCamera::EFilmPreset::Janyeol;
	const bool bWater = BossFilmPreset == knightCinematicCamera::EFilmPreset::Janhyang;
	if (bEmber) FrameJanyeol(DeltaSeconds, bInitial, Desired, Aim, ShotFOV);
	if (bWater) FrameJanhyang(DeltaSeconds, bInitial, Desired, Aim, ShotFOV);
	if (bEmber || bWater) CollisionOrigin = Aim;
	const float RoarShakeTime = Elapsed - (WalkEnd + Definition->SoundDelay);
	if (!bWater && !Definition->Flight && RoarShakeTime > 0.f && RoarShakeTime < .55f)
	{
		const auto* Manager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager);
		const float Strength = Manager ? Manager->GetShakeScale() : 1.f;
		const float Attack = FMath::SmoothStep(0.f, .07f, RoarShakeTime);
		const float Release = 1.f - FMath::SmoothStep(.07f, .55f, RoarShakeTime);
		Desired.Z -= Definition->RoarShake * Strength * Attack * Release;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RaidIntroCamera), false, Boss.Get());
	Query.AddIgnoredActor(this); Query.AddIgnoredActor(Camera); Query.AddIgnoredActor(PC->GetPawn());
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, CollisionOrigin, Desired, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(24.f), Query))
		Desired = Hit.Location + Hit.Normal * 25.f;
	const TArray<const AActor*> IgnoredForFloor = { Boss.Get(), PC->GetPawn(), Camera.Get() };
	Desired = knightCinematicCamera::ClampToSafeSpace(GetWorld(), Aim, Desired, IgnoredForFloor, 55.f, 32.f);
	if (TakeoffFrame > 0.f && !bInLandingShot)
	{
		FrameTakeoff(Desired, TakeoffFrame, DeltaSeconds);
		Aim = Focus;
	}
	if (Definition->Flight && !Definition->bUseLandingShot && RoarShakeTime >= 0.f && !bRoarShakePlayed)
	{
		bRoarShakePlayed = true;
		if (AknightPlayerCameraManager* const CameraManager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager))
		{
			CameraManager->PlayHeavyImpactShake(0.95f);
		}
	}
	const FRotator CamRot = (Aim - Desired).Rotation();
	if (IsLandingCameraWide() && LandingImpactAt >= 0.f && Definition->LandingShakeDuration > 0.f)
	{
		const auto* Manager = Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager);
		const float Strength = Manager ? Manager->GetShakeScale() : 1.f;
		const float Recovery = FMath::SmoothStep(0.f, Definition->LandingShakeDuration, PlaybackTime - LandingImpactAt);
		LandingCameraDrop = Strength * Definition->LandingShake * (1.f - Recovery);
		Desired.Z -= LandingCameraDrop;
	}
	Camera->SetActorLocationAndRotation(Desired, CamRot);
	UCineCameraComponent* const CineView = Camera->GetCineCameraComponent();
	// The black bars open over the full viewport. Ease the horizontal lens along with them;
	// the flight and shoulder shots continue to use their projected limb bounds.
	if (bEmber || bWater)
		knightCinematicCamera::SetCinematicFOV(CineView, ShotFOV);
	else if (Elapsed < Definition->CloseDuration && TakeoffFrame <= 0.f)
	{
		const float EntryDuration = FMath::Min(Definition->CloseDuration, Definition->Flight ? .30f : .60f);
		const float Entry = FMath::SmoothStep(0.f, EntryDuration, Elapsed);
		knightCinematicCamera::SetCinematicFOV(CineView, FMath::Lerp(EntryFOV, Definition->FieldOfView, Entry));
	}
	else if (!Definition->Flight)
	{
		const float Widening = FMath::Lerp(8.f * WalkAlpha, 3.f, RoarAlpha);
		knightCinematicCamera::SetCinematicFOV(CineView, Definition->FieldOfView + Widening);
	}
	if (bCameraCut && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->UpdateCamera(0.f);
		PC->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	const bool bDetail = Elapsed < Definition->CloseDuration && TakeoffFrame <= 0.f;
	CineView->FocusSettings.FocusMethod = bDetail ? ECameraFocusMethod::Manual : ECameraFocusMethod::Disable;
	if (bDetail) knightCinematicCamera::UpdateManualFocus(CineView, Desired, Aim);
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
	ApplyLandingMeshOffset(0.);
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

void AknightRaidIntroDirector::StopShotEffects()
{
	StopJanyeolLights();
	StopJanhyangWake();
	StopHeukgwanGroundCues();
	for (const auto& Effect : ShotEffects)
		if (Effect.IsValid()) Effect->DestroyComponent();
	for (const auto& Sound : ShotSounds)
		if (Sound.IsValid()) { Sound->Stop(); Sound->DestroyComponent(); }
	ShotEffects.Reset();
	ShotSounds.Reset();
	if (LandingDust.IsValid()) LandingDust->DestroyComponent();
	LandingDust.Reset();
}

void AknightRaidIntroDirector::BeginReturn()
{
	if (bReturning || !bPlaying) return;
	bReturning = true; ReturnTime = 0.f;
	StopShotEffects();
	const bool bMovedToEnd = !Boss->GetActorLocation().Equals(FinalTransform.GetLocation(), 1.);
	if ((LandingImpactAt < 0.f || IsLandingSoundPending()) && IsValid(LandingAudio))
		LandingAudio->Stop();
	CancelPendingLandingSound();
	Boss->SetActorTransform(FinalTransform, false, nullptr, ETeleportType::TeleportPhysics);
	if (Definition->bGroundWalk && bMovedToEnd) Pose(Definition->Idle, 0.f, true);
	if (Definition->bUseLandingShot && Definition->Flight && bMovedToEnd)
	{
		ApplyLandingMeshOffset(LandingGroundOffset);
		Pose(Definition->Flight, Definition->Flight->GetPlayLength());
	}
	if (Voice) Voice->FadeOut(Definition->ReturnDuration, 0.f);
	if (Fill) ReturnLightIntensity = Fill->Intensity;
	if (LandingCameraDrop > 0.f)
	{
		Camera->AddActorWorldOffset(FVector::UpVector * LandingCameraDrop);
		LandingCameraDrop = 0.f;
	}
	// The cut camera stays on its last mark. Re-evaluate its fading post-process
	// weight during the blend, including when a skip interrupts a graded shot.
	if (PC.IsValid()) PC->SetViewTargetWithBlend(OriginalView.IsValid() ? OriginalView.Get() : PC->GetPawn(), Definition->ReturnDuration, VTBlend_Cubic, 0.f, false);
}

void AknightRaidIntroDirector::Skip()
{
	if (bPlaying && !bReturning) { UE_LOG(Logknight, Log, TEXT("Boss intro skipped at %.2fs"), Elapsed); BeginReturn(); }
}

void AknightRaidIntroDirector::Stop(bool bResumeCombat)
{
	if (!bPlaying) return;
	bPlaying = false; SetActorTickEnabled(false); OnDone = nullptr;
	CancelPendingLandingSound();
	const bool bCommitOpening = bResumeCombat && Definition->Opening != nullptr;
	RestoreBoss(bCommitOpening);
	if (Bars) { Bars->RemoveFromParent(); Bars = nullptr; }
	if (Voice) { Voice->Stop(); Voice = nullptr; }
	if (IsValid(LandingAudio)) LandingAudio->Stop();
	StopShotEffects();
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
