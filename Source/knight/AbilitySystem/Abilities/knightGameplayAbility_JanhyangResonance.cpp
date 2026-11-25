#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"

#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	constexpr float WingImpact = .53f; // Low point of wing_ray1_04_L in the 1.25s combat idle.
	constexpr float WaveSpeed = 2000.f;
	constexpr float RoarImpact = .75f; // Shockwave notify in AM_Janhyang_Roar.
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
	bScreamReflected = false;
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Hover->SetAirborne(true, 1.6f);
	PlayMotion(WingMotion.LoadSynchronous());
	LastTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	SetStage(EknightResonanceStage::Ascend);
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
	++WaveNumber;
	WingRate = WaveNumber == 2 ? .85f : (WaveNumber == 3 ? 1.1f : 1.f);
	PlayMotion(WingMotion.LoadSynchronous(), WingRate);
	SetStage(EknightResonanceStage::Wingbeat);
}

void UknightGameplayAbility_JanhyangResonance::BeginWave(bool bEcho)
{
	if (!bEcho)
	{
		const APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const APawn* Player = PC ? PC->GetPawn() : nullptr;
		const FVector At = Player ? Player->GetActorLocation() : Center;
		const FVector Direction = (At - Center).GetSafeNormal2D(UE_SMALL_NUMBER, Boss->GetActorForwardVector());
		const FVector Beyond = At + Direction * Arena.GetSize().Size2D();
		// Trace outwards from the player so the echo comes from the boundary behind them.
		FCollisionQueryParams Query(SCENE_QUERY_STAT(ResonanceWall), false, Boss.Get());
		Query.AddIgnoredActor(Player);
		FHitResult Wall;
		if (GetWorld()->LineTraceSingleByChannel(Wall, At, Beyond, ECC_Pawn, Query)
			&& !Boss->GetCharacterMovement()->IsWalkable(Wall))
		{
			WallPoint = Wall.ImpactPoint;
		}
		else if (!UNavigationSystemV1::NavigationRaycast(Boss.Get(), At, Beyond, WallPoint))
		{
			// An open boundary may have neither a blocking collider nor a nav edge.
			FVector Normal;
			float Time;
			if (!FMath::LineExtentBoxIntersection(Arena, Beyond, Center, FVector::ZeroVector, WallPoint, Normal, Time))
			{
				WallPoint = Arena.GetClosestPointTo(Beyond);
			}
		}
	}
	WaveOrigin = bEcho ? WallPoint : Center;
	WaveRadius = 0.f;
	WaveReach = FVector::Dist2D(Center, WallPoint) * (bEcho ? 2.f : 1.f);
	Contacts.Reset();
	PreviousOffsets.Reset();
	SetStage(bEcho ? EknightResonanceStage::Echo : EknightResonanceStage::Outward);
}

EknightHitOutcome UknightGameplayAbility_JanhyangResonance::HitPlayer(APawn& Player, bool bScream)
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
	FHitResult Hit(&Player, Cast<UPrimitiveComponent>(Player.GetRootComponent()), At, (WaveOrigin - At).GetSafeNormal2D());
	Hit.TraceStart = WaveOrigin;
	Hit.TraceEnd = At;
	const auto Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Hit, Params, this);
	UE_LOG(LogknightAI, Verbose, TEXT("Resonance %s %d: %s"), *UEnum::GetValueAsString(Stage), WaveNumber, *UEnum::GetValueAsString(Outcome));
	return Outcome;
}

void UknightGameplayAbility_JanhyangResonance::AdvanceWave(float Delta)
{
	const float Before = WaveRadius;
	WaveRadius = FMath::Min(WaveReach, Before + WaveSpeed * Delta);
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		const FColor Color = Stage == EknightResonanceStage::Echo ? FColor::Cyan : FColor::Purple;
		DrawDebugCircle(GetWorld(), WaveOrigin + FVector(0, 0, 40), WaveRadius, 64, Color, false, 0.f, 0, 5.f,
			FVector::ForwardVector, FVector::RightVector, false);
	}
#endif
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Player || Contacts.Contains(Player)) continue;
		const float Dist = FVector::Dist2D(WaveOrigin, Player->GetActorLocation());
		const float Offset = Dist - WaveRadius;
		const float Previous = PreviousOffsets.FindRef(Player, Dist - Before);
		PreviousOffsets.Add(Player, Offset);
		const float Width = 50.f + Player->GetSimpleCollisionRadius();
		if (FMath::Min(Offset, Previous) <= Width && FMath::Max(Offset, Previous) >= -Width)
		{
			Contacts.Add(Player);
			HitPlayer(*Player, false);
		}
	}
	if (WaveRadius < WaveReach) return;
	if (Stage == EknightResonanceStage::Outward && WaveNumber >= 2)
	{
		SetStage(EknightResonanceStage::WallWarning);
	}
	else if (WaveNumber < 3) PrepareWingbeat();
	else BeginGrandResonance();
}

void UknightGameplayAbility_JanhyangResonance::BeginGrandResonance()
{
	WaveOrigin = Center;
	PlayMotion(WingMotion.LoadSynchronous());
	SetStage(EknightResonanceStage::GrandResonance);
}

void UknightGameplayAbility_JanhyangResonance::BeginFall()
{
	// The same gravity support used on airborne death, without starting the defeat flow.
	Hover->FallToGround(-Boss->GetCharacterMovement()->GetGravityZ());
	if (auto* Air = Boss->FindComponentByClass<UknightMonsterAirTurnComponent>()) Air->EndAirTurnNow(0.f);
	Hover->SetAirborne(false, 0.f);
	PlayMotion(FallMotion.LoadSynchronous());
	SetStage(EknightResonanceStage::Fall);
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
	switch (Stage)
	{
	case EknightResonanceStage::Ascend:
	{
		const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Min(StageTime / 1.6f, 1.f));
		FVector At = FMath::Lerp(Start, Center, Alpha);
		At.Z = Boss->GetActorLocation().Z; // The walking capsule follows the floor while the mesh flies.
		Boss->SetActorLocation(At, true);
		if (StageTime >= 1.6f) PrepareWingbeat();
		break;
	}
	case EknightResonanceStage::Wingbeat:
		if (StageTime * WingRate >= WingImpact) BeginWave(false);
		break;
	case EknightResonanceStage::Outward:
	case EknightResonanceStage::Echo:
		AdvanceWave(Delta);
		break;
	case EknightResonanceStage::WallWarning:
		if (StageTime >= .85f) BeginWave(true);
		break;
	case EknightResonanceStage::GrandResonance:
	{
		// Align the first two drum cues with the low points of the wing clips and the third with the roar.
		constexpr float SecondWing = 1.25f;
		constexpr float RoarStart = SecondWing + 1.25f / .85f;
		const auto Crossed = [this, Before](float Time) { return Before < Time && StageTime >= Time; };
		if (Crossed(WingImpact)) OnGrandBeat.Broadcast(1);
		if (Crossed(SecondWing)) PlayMotion(WingMotion.LoadSynchronous(), .85f);
		if (Crossed(SecondWing + WingImpact / .85f)) OnGrandBeat.Broadcast(2);
		if (Crossed(RoarStart))
		{
			PlayingMontage = RoarMotion.LoadSynchronous();
			Boss->PlayAnimMontage(PlayingMontage);
		}
		if (Crossed(RoarStart + RoarImpact))
		{
			OnGrandBeat.Broadcast(3);
			for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				if (APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr)
				{
					if (HitPlayer(*Player, true) == EknightHitOutcome::Parried) bScreamReflected = true;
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
			Boss->FinishFinalUltimate();
			K2_EndAbility();
		}
		break;
	default: break;
	}
}

void UknightGameplayAbility_JanhyangResonance::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(Clock);
	if (Boss.IsValid() && PlayingMontage) Boss->StopAnimMontage(PlayingMontage);
	if (Hover.IsValid() && Boss.IsValid() && Stage != EknightResonanceStage::Inactive)
	{
		const auto* Air = Boss->FindComponentByClass<UknightMonsterAirTurnComponent>();
		Hover->SetAirborne(Air && Air->IsAirborne(), 0.f);
	}
	Contacts.Reset();
	PreviousOffsets.Reset();
	PlayingMontage = nullptr;
	Hover.Reset();
	Boss.Reset();
	SetStage(EknightResonanceStage::Inactive);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
