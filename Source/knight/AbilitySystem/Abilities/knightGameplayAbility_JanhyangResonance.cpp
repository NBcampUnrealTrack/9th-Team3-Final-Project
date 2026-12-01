#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"

#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Algo/AllOf.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/AssetManager.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	constexpr float WingImpact = .53f; // Low point of wing_ray1_04_L in the 1.25s combat idle.
	constexpr float MaxWingSyncDelay = .10f;
	constexpr float OutwardSpeed = 4000.f;
	constexpr float EchoSpeed = 5000.f;
	constexpr float WallWarningTime = .85f;
	constexpr float RoarImpact = .75f; // Shockwave notify in AM_Janhyang_Roar.
	// A roll moves for 0.8 s and can be used again 0.5 s later, so rings must reach the player at least this far apart.
	constexpr float MinArrivalGap = 1.4f;
	constexpr float ReleaseSlack = .15f;
	// The echo fades this far past the player.
	constexpr float EchoOvershoot = 2500.f;
	const FVector WaveSurfaceLift(0.f, 0.f, 95.f);
	const FName WaveDirectionParameter(TEXT("User.Direction"));

	FLinearColor SurfaceDirection(const FVector& Direction)
	{
		return FLinearColor(Direction.X, Direction.Y, 0.f);
	}

	struct FResonancePulse
	{
		float WindupRate;
		float FollowThroughRate;
		bool bEcho;
		/** Seconds this ring (and its echo) keep from every other ring reaching the player. */
		float Gap;
	};

	// Two phrases: an opening beat, a quicker beat with an echo, then an accented beat with an echo.
	constexpr FResonancePulse Pulses[] =
	{
		{1.00f, 1.18f, false, 2.4f}, {1.28f, 1.50f, true, 2.2f}, {1.12f, 1.00f, true, 2.6f},
		{1.18f, 1.25f, false, 2.0f}, {1.42f, 1.60f, true, 1.8f}, {1.16f, .95f, true, 1.6f},
	};
}

UknightGameplayAbility_JanhyangResonance::UknightGameplayAbility_JanhyangResonance(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	WingMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/States/AN_Janhyang_V2_025_idle_fight.AN_Janhyang_V2_025_idle_fight"));
	RoarMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Montages/AM_Janhyang_Roar.AM_Janhyang_Roar"));
	FallMotion = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Animations/Reactions/AN_Janhyang_V2_012_land_hit.AN_Janhyang_V2_012_land_hit"));

	WaveEffect.System = FSoftObjectPath(TEXT("/Game/External/__AoeVFX/NS/NS_AOE_LightningHoop.NS_AOE_LightningHoop"));
	WaveEffect.OnlyEmitters = {TEXT("Hoop")};
	OutwardWaveEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceOutward.NS_ResonanceOutward"));
	EchoWaveEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceEcho.NS_ResonanceEcho"));
	WallWarningEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/FinalResonance/NS_ResonanceWallWarning.NS_ResonanceWallWarning"));
	WingbeatEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBurst.NS_Janhyang_SonicBurst"));
	ChargeEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicBreathCharge_Resonance.NS_Janhyang_SonicBreathCharge_Resonance"));
	WaveHitEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicHit.NS_Janhyang_SonicHit"));
	ReflectEffect.System = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/VFX/Systems/NS_Janhyang_SonicParry.NS_Janhyang_SonicParry"));
	ReflectImpactEffect.System = WaveHitEffect.System;
	ReflectImpactEffect.Scale = 2.f;
	WingbeatSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_WingFlap.SC_Janhyang_WingFlap"));
	WaveSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/S_Janhyang_Sonic_Shot.S_Janhyang_Sonic_Shot"));
	WallWarningSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_DarkEcho.SC_Janhyang_DarkEcho"));
	EchoSound = WaveSound;
	ReflectSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janhyang/Sounds/SC_Janhyang_HitScreech.SC_Janhyang_HitScreech"));
	// 대공명 북소리(DrumSound), 음파 피격음(WaveHitSound), 추락 착지(LandEffect, LandSound)는 맞는 기존 소스가 없어 비워 둔다.
}

void UknightGameplayAbility_JanhyangResonance::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);
	TArray<FSoftObjectPath> Paths;
	for (const FknightResonanceEffect* Effect : {&WaveEffect, &OutwardWaveEffect, &EchoWaveEffect, &WallWarningEffect,
		&WingbeatEffect, &ChargeEffect, &WaveHitEffect, &ReflectEffect, &ReflectImpactEffect, &LandEffect})
	{
		if (!Effect->System.IsNull()) Paths.AddUnique(Effect->System.ToSoftObjectPath());
	}
	for (const TSoftObjectPtr<USoundBase>* Sound : {&WingbeatSound, &WaveSound, &WallWarningSound, &EchoSound, &DrumSound, &WaveHitSound, &ReflectSound, &LandSound})
	{
		if (!Sound->IsNull()) Paths.AddUnique(Sound->ToSoftObjectPath());
	}
	for (const FSoftObjectPath& Motion : {WingMotion.ToSoftObjectPath(), RoarMotion.ToSoftObjectPath(), FallMotion.ToSoftObjectPath()})
	{
		if (!Motion.IsNull()) Paths.AddUnique(Motion);
	}
	if (!Paths.IsEmpty() && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Preload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
}

void UknightGameplayAbility_JanhyangResonance::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	if (Preload.IsValid()) Preload->ReleaseHandle();
	Preload.Reset();
	Super::OnRemoveAbility(ActorInfo, Spec);
}

void UknightGameplayAbility_JanhyangResonance::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	Hover = Boss.IsValid() ? Boss->FindComponentByClass<UknightMonsterHoverComponent>() : nullptr;
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !Hover.IsValid()
		|| !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const FVector Home = Boss->GetHomeLocation();
	Arena.Init();
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Home))
		{
			Arena = Bounds;
			break;
		}
	}
	if (!Arena.IsValid || !UNavigationSystemV1::K2_ProjectPointToNavigation(Boss.Get(), Arena.GetCenter(), Center,
		nullptr, {}, FVector(250, 250, Arena.GetExtent().Z)))
	{
		UE_LOG(LogknightAI, Error, TEXT("Resonance could not find a walkable arena center."));
		// Leave the existing execution interaction available if the level lacks arena navigation.
		Boss->FinishFinalUltimate();
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Start = Boss->GetActorLocation();
	WaveNumber = 0;
	Elapsed = 0.f;
	ClearRings();
	bScreamReflected = false;
	bLanded = false;
	WaveOrigin = Center;
	WaveRadius = 0.f;
	SetDarkness(true);
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Hover->SetAirborne(true, 1.6f);
	PlayMotion(WingMotion.LoadSynchronous());
	LastTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	SetStage(EknightResonanceStage::Ascend);
	if (IsActive() && (!Boss.IsValid() || !Boss->StartFinalUltimateRound(1))) K2_EndAbility();
}

void UknightGameplayAbility_JanhyangResonance::SetStage(EknightResonanceStage NewStage)
{
	StageTime = 0.f;
	Stage = NewStage;
	OnStageChanged.Broadcast(Stage);
}

void UknightGameplayAbility_JanhyangResonance::PlayMotion(UAnimSequence* Sequence, float Rate)
{
	UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
	PlayingMontage = Anim && Sequence ? Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), .12f, .15f, Rate) : nullptr;
}

void UknightGameplayAbility_JanhyangResonance::PrepareWingbeat()
{
	const FResonancePulse& Pulse = Pulses[WaveNumber++];
	PlayMotion(WingMotion.LoadSynchronous(), Pulse.WindupRate);
	SetStage(EknightResonanceStage::Wingbeat);
}

const APawn* UknightGameplayAbility_JanhyangResonance::Target() const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}

FVector UknightGameplayAbility_JanhyangResonance::FindWall(const FVector& From, const FVector& Through) const
{
	const APawn* Player = Target();
	const FVector Direction = (Through - From).GetSafeNormal2D(UE_SMALL_NUMBER, Boss->GetActorForwardVector());
	const FVector Beyond = Through + Direction * Arena.GetSize().Size2D();
	// Trace outwards from the player so the echo comes from the boundary behind them.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ResonanceWall), false, Boss.Get());
	if (Player) Query.AddIgnoredActor(Player);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Through, Beyond, ECC_Pawn, Query) && !Boss->GetCharacterMovement()->IsWalkable(Hit))
	{
		return Hit.ImpactPoint;
	}
	FVector Wall;
	if (UNavigationSystemV1::NavigationRaycast(Boss.Get(), Through, Beyond, Wall)) return Wall;
	// An open boundary may have neither a blocking collider nor a nav edge.
	FVector Normal;
	float Time;
	if (!FMath::LineExtentBoxIntersection(Arena, Beyond, From, FVector::ZeroVector, Wall, Normal, Time))
	{
		Wall = Arena.GetClosestPointTo(Beyond);
	}
	return Wall;
}

float UknightGameplayAbility_JanhyangResonance::PredictArrival(const FVector& Origin, float Speed, float Release) const
{
	const APawn* Player = Target();
	return Player ? Release + float(FVector::Dist2D(Origin, Player->GetActorLocation())) / Speed : Release;
}

float UknightGameplayAbility_JanhyangResonance::PredictEchoArrival(const FVector& Origin, float Speed, float Release) const
{
	const APawn* Player = Target();
	if (!Player) return Release;
	const FVector At = Player->GetActorLocation();
	const FVector Wall = FindWall(Origin, At);
	return Release + float(FVector::Dist2D(Origin, Wall)) / Speed + WallWarningTime + float(FVector::Dist2D(Wall, At)) / EchoSpeed;
}

bool UknightGameplayAbility_JanhyangResonance::IsArrivalFree(float Arrival, float Gap) const
{
	for (const float Reserved : Arrivals)
	{
		if (FMath::Abs(Reserved - Arrival) < Gap) return false;
	}
	return true;
}

void UknightGameplayAbility_JanhyangResonance::TryStartWingbeat()
{
	if (WaveNumber >= UE_ARRAY_COUNT(Pulses))
	{
		// The grand resonance waits for the last echo to pass.
		const bool bArrivalsDone = Algo::AllOf(Arrivals, [this](float Arrival) { return Arrival < Elapsed - .6f; });
		if (Rings.IsEmpty() && WallCues.IsEmpty() && bArrivalsDone) BeginGrandResonance();
		return;
	}
	const FResonancePulse& Next = Pulses[WaveNumber];
	const float Windup = WingImpact / Next.WindupRate;
	// The release waits for the wing to come down, which can land up to ~0.1 s after the estimate.
	const float Gap = FMath::Max(MinArrivalGap, Next.Gap) + ReleaseSlack;
	// Earliest release whose ring (and its echo) reach the player clear of every ring already on the way.
	// Two rings closer than a roll's recovery could not both be rolled through.
	float Release = Elapsed + Windup;
	for (int32 Try = 0; Try < 160; ++Try, Release += .05f)
	{
		if (IsArrivalFree(PredictArrival(Center, OutwardSpeed, Release), Gap)
			&& (!Next.bEcho || IsArrivalFree(PredictEchoArrival(Center, OutwardSpeed, Release), Gap)))
		{
			break;
		}
	}
	if (Release - Windup <= Elapsed + KINDA_SMALL_NUMBER) PrepareWingbeat();
}

void UknightGameplayAbility_JanhyangResonance::ReleasePulse()
{
	const FResonancePulse& Pulse = Pulses[WaveNumber - 1];
	// 날갯짓 박이 곧 음파가 나가는 순간이다.
	if (UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance(); Anim && PlayingMontage)
	{
		Anim->Montage_SetPlayRate(PlayingMontage, Pulse.FollowThroughRate);
	}
	SpawnEffect(WingbeatEffect, Boss->GetActorLocation(), Boss->GetActorRotation());
	PlaySoundAttached(WingbeatSound.Get());
	const APawn* Player = Target();
	const FVector Origin = Center;
	const FVector At = Player ? Player->GetActorLocation() : Origin + Boss->GetActorForwardVector() * 1000.f;
	Arrivals.Add(PredictArrival(Origin, OutwardSpeed, Elapsed));
	if (Pulse.bEcho) Arrivals.Add(PredictEchoArrival(Origin, OutwardSpeed, Elapsed));
	LaunchRing(Origin, FindWall(Origin, At), Origin, OutwardSpeed, false, Pulse.bEcho);
	SetStage(EknightResonanceStage::Outward);
}

void UknightGameplayAbility_JanhyangResonance::LaunchRing(const FVector& Origin, const FVector& Wall, const FVector& Source, float Speed, bool bEcho, bool bSpawnsEcho)
{
	FRing& Ring = Rings.AddDefaulted_GetRef();
	Ring.Origin = Origin;
	Ring.Wall = Wall;
	Ring.Source = Source;
	Ring.Speed = Speed;
	Ring.bEcho = bEcho;
	Ring.bSpawnsEcho = bSpawnsEcho;
	if (bEcho)
	{
		// The echo fades once it is well past the player instead of crossing the whole arena again.
		const APawn* Player = Target();
		const float Full = 2.f * float(FVector::Dist2D(Source, Wall));
		Ring.Reach = Player ? FMath::Min(Full, float(FVector::Dist2D(Wall, Player->GetActorLocation())) + EchoOvershoot) : Full;
	}
	else
	{
		Ring.Reach = float(FVector::Dist2D(Origin, Wall));
	}
	const FVector GroundOrigin = GroundAt(Origin);
	PlaySound((bEcho ? EchoSound : WaveSound).Get(), GroundOrigin);
	Ring.Effect = SpawnEffect(bEcho ? EchoWaveEffect : OutwardWaveEffect, GroundOrigin + WaveSurfaceLift);
	if (!Ring.Effect.IsValid())
	{
		Ring.Effect = SpawnEffect(WaveEffect, GroundOrigin);
	}
	else if (bEcho)
	{
		Ring.Effect->SetVariableLinearColor(WaveDirectionParameter, SurfaceDirection((Source - Wall).GetSafeNormal2D()));
	}
	WaveOrigin = Origin;
	WallPoint = Wall;
	WaveRadius = 0.f;
}

EknightHitOutcome UknightGameplayAbility_JanhyangResonance::HitPlayer(APawn& Player, bool bScream, const FVector& From)
{
	FknightMeleeHitParams Params;
	Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Params.BaseDamage = bScream ? 22.f : 12.f;
	Params.MotionValue = 0.f;
	Params.PoiseDamage = 0.f;
	Params.bCanBeParried = true;
	Params.bParryBuildsPoise = false;
	Params.HitStopDuration = 0.f;
	Params.ParryHitStopDuration = 0.f;
	const FVector At = Player.GetActorLocation();
	FHitResult Hit(&Player, Cast<UPrimitiveComponent>(Player.GetRootComponent()), At, (From - At).GetSafeNormal2D());
	Hit.TraceStart = From;
	Hit.TraceEnd = At;
	const auto Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Hit, Params, this);
	UE_LOG(LogknightAI, Verbose, TEXT("Resonance %s %d at %.2f: %s"), bScream ? TEXT("Scream") : TEXT("Ring"), WaveNumber, Elapsed,
		*UEnum::GetValueAsString(Outcome));
	return Outcome;
}

bool UknightGameplayAbility_JanhyangResonance::UpdateRing(FRing& Ring, float Delta)
{
	const float Before = Ring.Radius;
	Ring.Radius = FMath::Min(Ring.Reach, Before + Ring.Speed * Delta);
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugCircle(GetWorld(), Ring.Origin + FVector(0, 0, 40), Ring.Radius, 64, Ring.bEcho ? FColor::Cyan : FColor::Purple, false, 0.f, 0, 5.f,
			FVector::ForwardVector, FVector::RightVector, false);
	}
#endif
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Player || Ring.Contacts.Contains(Player)) continue;
		const float Dist = FVector::Dist2D(Ring.Origin, Player->GetActorLocation());
		const float Offset = Dist - Ring.Radius;
		const float Previous = Ring.PreviousOffsets.FindRef(Player, Dist - Before);
		Ring.PreviousOffsets.Add(Player, Offset);
		const float Width = 50.f + Player->GetSimpleCollisionRadius();
		if (FMath::Min(Offset, Previous) <= Width && FMath::Max(Offset, Previous) >= -Width)
		{
			Ring.Contacts.Add(Player);
			const EknightHitOutcome Outcome = HitPlayer(*Player, false, Ring.Origin);
			if (Outcome == EknightHitOutcome::Hit || Outcome == EknightHitOutcome::Guarded)
			{
				SpawnEffect(WaveHitEffect, Player->GetActorLocation(), (Ring.Origin - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
				PlaySound(WaveHitSound.Get(), Player->GetActorLocation());
			}
		}
	}
	if (UNiagaraComponent* const Effect = Ring.Effect.Get())
	{
		Effect->SetVariableFloat(WaveRadiusParameter, Ring.Radius * WaveRadiusParameterScale);
	}
	if (Ring.Radius < Ring.Reach) return true;
	ReleaseWaveEffect(Ring.Effect);
	if (Ring.bSpawnsEcho)
	{
		// 반사파가 오기 전에 벽 쪽(대개 플레이어 등 뒤)에서 먼저 소리가 난다.
		FWallCue& Cue = WallCues.AddDefaulted_GetRef();
		Cue.Wall = Ring.Wall;
		Cue.Source = Ring.Origin;
		Cue.TimeLeft = WallWarningTime;
		PlaySound(WallWarningSound.Get(), Ring.Wall);
		Cue.Effect = SpawnEffect(WallWarningEffect, GroundAt(Ring.Wall) + WaveSurfaceLift);
		if (UNiagaraComponent* const Warning = Cue.Effect.Get())
		{
			Warning->SetVariableLinearColor(WaveDirectionParameter, SurfaceDirection((Ring.Origin - Ring.Wall).GetSafeNormal2D()));
		}
	}
	return false;
}

void UknightGameplayAbility_JanhyangResonance::UpdateRings(float Delta)
{
	for (int32 Index = Rings.Num() - 1; Index >= 0; --Index)
	{
		if (!UpdateRing(Rings[Index], Delta)) Rings.RemoveAt(Index);
	}
}

void UknightGameplayAbility_JanhyangResonance::UpdateWallCues(float Delta)
{
	for (int32 Index = WallCues.Num() - 1; Index >= 0; --Index)
	{
		FWallCue& Cue = WallCues[Index];
		Cue.TimeLeft -= Delta;
		if (Cue.TimeLeft > 0.f) continue;
		ReleaseWaveEffect(Cue.Effect);
		const FVector Wall = Cue.Wall;
		const FVector Source = Cue.Source;
		WallCues.RemoveAt(Index);
		LaunchRing(Wall, Wall, Source, EchoSpeed, true, false);
	}
}

void UknightGameplayAbility_JanhyangResonance::ClearRings()
{
	for (FRing& Ring : Rings) ReleaseWaveEffect(Ring.Effect);
	for (FWallCue& Cue : WallCues) ReleaseWaveEffect(Cue.Effect);
	Rings.Reset();
	WallCues.Reset();
	Arrivals.Reset();
}

void UknightGameplayAbility_JanhyangResonance::BeginGrandResonance()
{
	WaveOrigin = Center;
	PlayMotion(WingMotion.LoadSynchronous());
	SetStage(EknightResonanceStage::GrandResonance);
	Charge = SpawnEffectAttached(ChargeEffect, MouthSocket);
}

void UknightGameplayAbility_JanhyangResonance::BeginFall()
{
	// The same gravity support used on airborne death, without starting the defeat flow.
	Hover->FallToGround(-Boss->GetCharacterMovement()->GetGravityZ());
	if (auto* Air = Boss->FindComponentByClass<UknightMonsterAirTurnComponent>()) Air->EndAirTurnNow(0.f);
	Hover->SetAirborne(false, 0.f);
	PlayMotion(FallMotion.LoadSynchronous());
	SetStage(EknightResonanceStage::Fall);
	if (UNiagaraComponent* const Gather = Charge.Get()) Gather->Deactivate();
	Charge.Reset();
	// 어둠은 걷히는 데 몇 초 걸린다. 떨어지기 시작할 때 걷어야 바닥에 쓰러져 처형을 기다릴 때 보스가 보인다.
	SetDarkness(false);
}

void UknightGameplayAbility_JanhyangResonance::Step()
{
	if (!Boss.IsValid() || !Hover.IsValid() || !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTime) * Boss->CustomTimeDilation;
	LastTime = Now;
	if (Delta <= 0.f) return;
	const float Before = StageTime;
	StageTime += Delta;
	Elapsed += Delta;
	// Rings live apart from the stages so an outward ring and an echo can be on their way together.
	UpdateRings(Delta);
	UpdateWallCues(Delta);
	Arrivals.RemoveAll([this](float Arrival) { return Arrival < Elapsed - 3.f; });
	switch (Stage)
	{
	case EknightResonanceStage::Ascend:
	{
		const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Min(StageTime / 1.6f, 1.f));
		FVector At = FMath::Lerp(Start, Center, Alpha);
		At.Z = Boss->GetActorLocation().Z; // The walking capsule follows the floor while the mesh flies.
		// No sweep: the player standing in the way would stop the boss short of the center the rings start from.
		Boss->SetActorLocation(At, false);
		if (StageTime >= 1.6f) TryStartWingbeat();
		break;
	}
	case EknightResonanceStage::Wingbeat:
	{
		const UAnimInstance* const Anim = Boss->GetMesh()->GetAnimInstance();
		const float ExpectedMotionTime = StageTime * Pulses[WaveNumber - 1].WindupRate;
		const float MotionTime = Anim && PlayingMontage && Anim->Montage_IsPlaying(PlayingMontage)
			? Anim->Montage_GetPosition(PlayingMontage)
			: ExpectedMotionTime;
		// Keep gameplay moving when an off-screen or server mesh does not advance the montage.
		if (MotionTime >= WingImpact || ExpectedMotionTime >= WingImpact + MaxWingSyncDelay) ReleasePulse();
		break;
	}
	case EknightResonanceStage::Outward:
		TryStartWingbeat();
		break;
	case EknightResonanceStage::GrandResonance:
	{
		// Align the first two drum cues with the low points of the wing clips and the third with the roar.
		constexpr float SecondWing = 1.25f;
		constexpr float RoarStart = SecondWing + 1.25f / .85f;
		const auto Crossed = [this, Before](float Time) { return Before < Time && StageTime >= Time; };
		if (Crossed(WingImpact))
		{
			OnGrandBeat.Broadcast(1);
			PlaySoundAttached(DrumSound.Get());
		}
		if (Crossed(SecondWing)) PlayMotion(WingMotion.LoadSynchronous(), .85f);
		if (Crossed(SecondWing + WingImpact / .85f))
		{
			OnGrandBeat.Broadcast(2);
			PlaySoundAttached(DrumSound.Get());
		}
		if (Crossed(RoarStart))
		{
			PlayingMontage = RoarMotion.LoadSynchronous();
			Boss->PlayAnimMontage(PlayingMontage);
		}
		if (Crossed(RoarStart + RoarImpact))
		{
			OnGrandBeat.Broadcast(3);
			PlaySoundAttached(DrumSound.Get());
			for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				if (APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr)
				{
					if (HitPlayer(*Player, true, Center) == EknightHitOutcome::Parried)
					{
						bScreamReflected = true;
						const USkeletalMeshComponent* const Mesh = Boss->GetMesh();
						const FVector From = Player->GetActorLocation();
						const FVector To = Mesh->DoesSocketExist(MouthSocket) ? Mesh->GetSocketLocation(MouthSocket) : Boss->GetActorLocation();
						SpawnEffect(ReflectEffect, From, (To - From).Rotation());
						SpawnEffect(ReflectImpactEffect, To, (From - To).Rotation());
						PlaySound(ReflectSound.Get(), To);
					}
				}
			}
			if (bScreamReflected) BeginFall();
			else SetStage(EknightResonanceStage::RoarRecovery);
		}
		break;
	}
	case EknightResonanceStage::RoarRecovery:
		if (!PlayingMontage || StageTime >= PlayingMontage->GetPlayLength() - RoarImpact) BeginFall();
		break;
	case EknightResonanceStage::Fall:
		if (!Hover->IsFallingToGround())
		{
			bLanded = true;
			SpawnEffect(LandEffect, Boss->GetActorLocation());
			PlaySound(LandSound.Get(), Boss->GetActorLocation());
			Boss->FinishFinalUltimate();
			K2_EndAbility();
		}
		break;
	default: break;
	}
	UpdateEcho();
}

void UknightGameplayAbility_JanhyangResonance::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(Clock);
	StopPresentation();
	if (Boss.IsValid() && PlayingMontage) Boss->StopAnimMontage(PlayingMontage);
	if (Hover.IsValid() && Boss.IsValid() && Stage != EknightResonanceStage::Inactive)
	{
		const auto* Air = Boss->FindComponentByClass<UknightMonsterAirTurnComponent>();
		Hover->SetAirborne(Air && Air->IsAirborne(), 0.f);
	}
	PlayingMontage = nullptr;
	Hover.Reset();
	Boss.Reset();
	SetStage(EknightResonanceStage::Inactive);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

FVector UknightGameplayAbility_JanhyangResonance::GroundAt(const FVector& Location) const
{
	return FVector(Location.X, Location.Y, Center.Z);
}

void UknightGameplayAbility_JanhyangResonance::SetDarkness(bool bOn)
{
	if (bOn == bDarknessOn) return;
	UPrimitiveComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	AknightPlayerCameraManager::ForEachLocalCamera(GetAvatarActorFromActorInfo(), [Mesh, bOn](AknightPlayerCameraManager& Camera)
	{
		if (bOn)
		{
			Camera.StartDarkness(Mesh);
		}
		else
		{
			Camera.SetDarknessEcho(Mesh, FVector::ZeroVector, 0.f, 0.f, FLinearColor::Black);
			Camera.StopDarkness(Mesh);
		}
	});
	bDarknessOn = bOn;
}

void UknightGameplayAbility_JanhyangResonance::UpdateEcho()
{
	if (!bDarknessOn || !Boss.IsValid()) return;
	// The darkness shows one band: the ring about to reach the player, else the newest one, else a wall cue.
	const APawn* Player = Target();
	const FRing* Focus = nullptr;
	float Nearest = MAX_flt;
	for (const FRing& Ring : Rings)
	{
		const float Ahead = Player ? float(FVector::Dist2D(Ring.Origin, Player->GetActorLocation())) - Ring.Radius : 0.f;
		if (Ahead >= -300.f && Ahead < Nearest)
		{
			Nearest = Ahead;
			Focus = &Ring;
		}
	}
	if (!Focus && !Rings.IsEmpty()) Focus = &Rings.Last();
	FVector Origin = GroundAt(WaveOrigin);
	float Radius = 0.f;
	float Strength = 0.f;
	FLinearColor Tint = OutwardTint;
	if (Focus)
	{
		WaveOrigin = Focus->Origin;
		WaveRadius = Focus->Radius;
		Origin = GroundAt(Focus->Origin);
		Radius = Focus->Radius;
		Strength = 1.f;
		Tint = Focus->bEcho ? EchoTint : OutwardTint;
	}
	else if (!WallCues.IsEmpty())
	{
		// 암전에서 벽 예고만 보이도록 발원점의 작은 영역을 미리 드러낸다.
		Origin = GroundAt(WallCues.Last().Wall);
		Radius = 700.f;
		Strength = .75f;
		Tint = EchoTint;
	}
	UPrimitiveComponent* const Mesh = Boss->GetMesh();
	AknightPlayerCameraManager::ForEachLocalCamera(Boss.Get(), [&](AknightPlayerCameraManager& Camera)
	{
		Camera.SetDarknessEcho(Mesh, Origin, Radius, Strength, Tint);
	});
}

namespace
{
	UNiagaraComponent* StartEffect(UNiagaraComponent* Component, const FknightResonanceEffect& Effect)
	{
		if (Component && !Effect.OnlyEmitters.IsEmpty())
		{
			for (const FNiagaraEmitterHandle& Handle : Effect.System->GetEmitterHandles())
			{
				Component->SetEmitterEnable(Handle.GetName(), Effect.OnlyEmitters.Contains(Handle.GetName()));
			}
		}
		if (Component) Component->Activate(true);
		return Component;
	}
}

UNiagaraComponent* UknightGameplayAbility_JanhyangResonance::SpawnEffect(const FknightResonanceEffect& Effect, const FVector& Location, const FRotator& Rotation)
{
	UNiagaraSystem* const System = Effect.System.Get();
	if (!System || !GetWorld()) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, Location, Rotation,
		FVector(Effect.Scale), true, false, ENCPoolMethod::None, false), Effect);
	if (Component) Effects.Add(Component);
	return Component;
}

UNiagaraComponent* UknightGameplayAbility_JanhyangResonance::SpawnEffectAttached(const FknightResonanceEffect& Effect, FName Socket)
{
	UNiagaraSystem* const System = Effect.System.Get();
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!System || !Mesh) return nullptr;
	UNiagaraComponent* const Component = StartEffect(UNiagaraFunctionLibrary::SpawnSystemAttached(System, Mesh, Socket, FVector::ZeroVector,
		FRotator::ZeroRotator, FVector(Effect.Scale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None, false, false), Effect);
	if (Component) Effects.Add(Component);
	return Component;
}

void UknightGameplayAbility_JanhyangResonance::PlaySound(USoundBase* Sound, const FVector& Location)
{
	if (UAudioComponent* const Audio = Sound ? UGameplayStatics::SpawnSoundAtLocation(this, Sound, Location) : nullptr)
	{
		Sounds.Add(Audio);
	}
}

void UknightGameplayAbility_JanhyangResonance::PlaySoundAttached(USoundBase* Sound)
{
	if (UAudioComponent* const Audio = Sound && Boss.IsValid() ? UGameplayStatics::SpawnSoundAttached(Sound, Boss->GetMesh()) : nullptr)
	{
		Sounds.Add(Audio);
	}
}

void UknightGameplayAbility_JanhyangResonance::ReleaseWaveEffect(TWeakObjectPtr<UNiagaraComponent>& Effect)
{
	if (UNiagaraComponent* const Ring = Effect.Get())
	{
		// 외부 팩 효과 중에는 스스로 끝나지 않는 것이 있어 바로 끈다. 어둠 속 음파 띠가 대신 서서히 사라진다.
		Ring->DeactivateImmediate();
	}
	Effect.Reset();
}

void UknightGameplayAbility_JanhyangResonance::StopPresentation()
{
	SetDarkness(false);
	ClearRings();
	// 바닥에 내려앉아 정상으로 끝나면 남은 효과·소리는 끝까지 둔다. 그 밖에(레이드 실패, 보스 제거) 끊기면 모두 끈다.
	const bool bFinished = Stage == EknightResonanceStage::Fall && bLanded;
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Effects)
	{
		if (UNiagaraComponent* const Component = Effect.Get(); Component && !bFinished)
		{
			Component->DeactivateImmediate();
		}
	}
	for (const TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
	{
		if (UAudioComponent* const Audio = Sound.Get(); Audio && !bFinished)
		{
			Audio->FadeOut(SoundFadeOutTime, 0.f);
		}
	}
	Effects.Reset();
	Sounds.Reset();
	Charge.Reset();
}
