#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"

#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterGroundFire.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	constexpr float RingReach = 4000.f;
	constexpr float CoreReach = 550.f;
	constexpr float RingWarning = 0.7f;

	bool FindFloor(AknightMonsterCharacterBase& Boss, const FVector& At, FVector& Out)
	{
		// Start near the navigable surface so overhead arena geometry cannot mask the floor.
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Boss.GetWorld());
		FNavLocation Floor;
		const bool bProjected = Nav && Nav->ProjectPointToNavigation(At, Floor, FVector(220, 220, 650));
		const FVector Anchor = bProjected ? Floor.Location : At;
		FHitResult Hit;
		const FVector Up(0, 0, bProjected ? 80.f : 400.f);
		if (!Boss.GetWorld()->LineTraceSingleByObjectType(Hit, Anchor + Up, Anchor - FVector(0, 0, 850), FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionQueryParams(SCENE_QUERY_STAT(CoreOverloadFloor), false, &Boss)) || !Boss.GetCharacterMovement()->IsWalkable(Hit))
		{
			return false;
		}
		Out = Hit.ImpactPoint;
		return true;
	}
}

UknightGameplayAbility_JanyeolCoreOverload::UknightGameplayAbility_JanyeolCoreOverload(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	BodyDropMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_BodyDrop.AM_Janyeol_BodyDrop"));
	BreathMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_Breath.AM_Janyeol_Breath"));
	PushMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_Hit.AM_Janyeol_Hit"));
	ScorchMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_BreathScorch.M_Janyeol_BreathScorch"));
}

bool UknightGameplayAbility_JanyeolCoreOverload::CanContinue() const
{
	return Boss.IsValid() && Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active);
}

void UknightGameplayAbility_JanyeolCoreOverload::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !CanContinue())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	FVector Home = Boss->GetHomeLocation();
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Home))
		{
			Home.X = Bounds.GetCenter().X;
			Home.Y = Bounds.GetCenter().Y;
			break;
		}
	}
	if (!FindFloor(*Boss, Home, Center) && !FindFloor(*Boss, Boss->GetHomeLocation(), Center))
	{
		UE_LOG(LogknightAI, Error, TEXT("Core overload: no walkable arena center."));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Round = 0;
	LastTick = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	StartRound();
}

void UknightGameplayAbility_JanyeolCoreOverload::SetStage(EknightCoreOverloadStage NewStage)
{
	Stage = NewStage;
	StageTime = 0.f;
	OnStageChanged.Broadcast(Stage, Round, Ring);
}

void UknightGameplayAbility_JanyeolCoreOverload::StartRound()
{
	if (!CanContinue() || Round >= RoundCount)
	{
		K2_EndAbility();
		return;
	}
	++Round;
	Ring = 0;
	FireCount = 0;
	JumpStart = Boss->GetActorLocation();
	APawn* Player = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
	ApproachYaw = Player ? (Player->GetActorLocation() - Center).Rotation().Yaw : Boss->GetActorRotation().Yaw;
	Boss->SetActorRotation(FRotator(0.f, ApproachYaw, 0.f));
	bJumping = true;
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Boss->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	PlayingMontage = BodyDropMontage.LoadSynchronous();
	Boss->PlayAnimMontage(PlayingMontage);
	SetStage(EknightCoreOverloadStage::BodyDrop);
	if (IsActive() && (!Boss.IsValid() || !Boss->StartFinalUltimateRound(Round))) K2_EndAbility();
}

void UknightGameplayAbility_JanyeolCoreOverload::Step()
{
	if (!CanContinue())
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTick) * Boss->CustomTimeDilation;
	LastTick = Now;
	if (Delta <= 0.f) return;
	StageTime += Delta;
	switch (Stage)
	{
	case EknightCoreOverloadStage::BodyDrop:
	{
		UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
		if (bJumping)
		{
			// The landing impact notify in the existing BodyDrop montage is at 0.66 montage seconds.
			const float Position = Anim && PlayingMontage && Anim->Montage_IsPlaying(PlayingMontage)
				? Anim->Montage_GetPosition(PlayingMontage) : StageTime;
			const float Alpha = FMath::Clamp(Position / 0.66f, 0.f, 1.f);
			FVector Point = FMath::Lerp(JumpStart, Center + FVector::UpVector * (Boss->GetSimpleCollisionHalfHeight() + 2.f), Alpha);
			Point.Z += 4.f * Alpha * (1.f - Alpha) * 620.f;
			Boss->SetActorLocation(Point, true);
			if (Alpha >= 1.f)
			{
				bJumping = false;
				Boss->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			}
		}
		if (!bJumping && (!Anim || !Anim->Montage_IsPlaying(PlayingMontage)))
		{
			PlayingMontage = BreathMontage.LoadSynchronous();
			Boss->PlayAnimMontage(PlayingMontage);
			SetStage(EknightCoreOverloadStage::Breath);
		}
		break;
	}
	case EknightCoreOverloadStage::Breath:
		SpreadFire(FMath::Clamp((StageTime - 1.65f) / 1.8f, 0.f, 1.f));
		if (StageTime >= 4.8f) PrepareRing();
		break;
	case EknightCoreOverloadStage::RingWarning:
		if (StageTime >= RingWarning) SetStage(EknightCoreOverloadStage::Ring);
		break;
	case EknightCoreOverloadStage::Ring:
	case EknightCoreOverloadStage::CoreExposed:
		if (RingRadius < RingReach) AdvanceRing(Delta);
		break;
	case EknightCoreOverloadStage::Push:
		Push.Tick(Delta);
		if (!Push.IsActive()) StartRound();
		break;
	default:
		break;
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::SpreadFire(float Progress)
{
	// Sweep the far side of the core. The side facing the approaching player stays open.
	const int32 Count = Round + 2;
	const float Yaw = ApproachYaw + 80.f * FMath::Clamp(StageTime / 1.65f, 0.f, 1.f) + 200.f * Progress;
	Boss->SetActorRotation(FRotator(0.f, Yaw, 0.f));
	while (StageTime >= 1.65f && FireCount < Count && Progress >= float(FireCount) / (Count - 1))
	{
		const FRotator Direction(0.f, ApproachYaw + 80.f + 200.f * FireCount / (Count - 1), 0.f);
		++FireCount;
		FVector Ground;
		if (!FindFloor(*Boss, Center + Direction.Vector() * 1250.f, Ground)
			&& !FindFloor(*Boss, Center + Direction.Vector() * 1000.f, Ground))
		{
			UE_LOG(LogknightAI, Warning, TEXT("Core overload round %d: no walkable ground for strip %d at yaw %.1f."), Round, FireCount, Direction.Yaw);
			continue;
		}
		FknightGroundFireZone Zone;
		Zone.bEnabled = true;
		Zone.Effect = UknightGameplayEffect_Burn::StaticClass();
		Zone.Extent = FVector(740.f, 125.f, 160.f);
		Zone.Duration = 0.f; // The fire persists until a stab or an interruption ends this round.
		Zone.ScorchMaterial = ScorchMaterial.LoadSynchronous();
		Zone.FissureColor = FLinearColor(1.f, .12f, .015f);
		FireZones.Add(AknightMonsterGroundFire::SpawnZone(GetWorld(), Boss.Get(), Ground, Direction, Zone, false));
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::PrepareRing()
{
	++Ring;
	RingRadius = 0.f;
	GapYaw = ApproachYaw - (Round == 1 ? 0.f : 24.f * (Ring - 1));
	RingContacts.Reset();
	PreviousDistances.Reset();
	SetStage(EknightCoreOverloadStage::RingWarning);
}

void UknightGameplayAbility_JanyeolCoreOverload::AdvanceRing(float Delta)
{
	const float OldRadius = RingRadius;
	RingRadius = FMath::Min(RingReach, RingRadius + Delta * (Round == 3 ? 1750.f : 1250.f));
	GapYaw += Delta * (Round == 1 ? 0.f : 18.f);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Player || RingContacts.Contains(Player)) continue;
		const FVector Offset = Player->GetActorLocation() - Center;
		const float Distance = Offset.Size2D();
		const float Before = PreviousDistances.FindRef(Player, Distance) - OldRadius;
		PreviousDistances.Add(Player, Distance);
		const float After = Distance - RingRadius;
		const float Width = RingHalfWidth + Player->GetSimpleCollisionRadius();
		if (FMath::Min(Before, After) > Width || FMath::Max(Before, After) < -Width
			|| FMath::Abs(FMath::FindDeltaAngleDegrees(GapYaw, float(Offset.Rotation().Yaw))) <= GapHalfAngle) continue;
		RingContacts.Add(Player); // A successful roll also consumes this crossing.
		FknightMeleeHitParams Hit;
		Hit.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
		Hit.BaseDamage = 16.f;
		Hit.MotionValue = 0.f;
		Hit.PoiseDamage = 0.f;
		Hit.bCanBeParried = false;
		Hit.HitStopDuration = 0.f;
		FHitResult Contact(Player, Cast<UPrimitiveComponent>(Player->GetRootComponent()), Player->GetActorLocation(), -Offset.GetSafeNormal2D());
		const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Contact, Hit, this);
		UE_LOG(LogknightAI, Verbose, TEXT("Core overload round %d ring %d: %s"), Round, Ring, *UEnum::GetValueAsString(Outcome));
	}
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		const FVector Origin = Center + FVector(0, 0, 40);
		const float Arc = 360.f - 2.f * GapHalfAngle;
		for (int32 Index = 0; Index < 48; ++Index)
		{
			const float Angle = GapYaw + GapHalfAngle + Arc * Index / 48.f;
			DrawDebugLine(GetWorld(), Origin + FRotator(0, Angle, 0).Vector() * RingRadius,
				Origin + FRotator(0, Angle + Arc / 48.f, 0).Vector() * RingRadius, FColor::Orange, false, 0.f, 0, 5.f);
		}
	}
#endif
	const bool bLastRing = Ring == (Round == 1 ? 2 : 3);
	if (bLastRing && Stage == EknightCoreOverloadStage::Ring && RingRadius > CoreReach + RingHalfWidth + 100.f)
	{
		SetStage(EknightCoreOverloadStage::CoreExposed);
	}
	else if (!bLastRing && RingRadius >= RingReach)
	{
		PrepareRing();
	}
}

bool UknightGameplayAbility_JanyeolCoreOverload::CanStabCore(APawn* Player, int32 ExpectedRound) const
{
	return Stage == EknightCoreOverloadStage::CoreExposed && Round == ExpectedRound && CanContinue()
		&& IsValid(Player) && Player->IsPlayerControlled() && Player->GetWorld() == GetWorld()
		&& FVector::DistSquared2D(Player->GetActorLocation(), Boss->GetActorLocation()) <= FMath::Square(CoreReach)
		&& FMath::Abs(Player->GetActorLocation().Z - Boss->GetActorLocation().Z) <= Boss->GetSimpleCollisionHalfHeight() + Player->GetSimpleCollisionHalfHeight();
}

bool UknightGameplayAbility_JanyeolCoreOverload::ConfirmCoreStab(APawn* Player, int32 ExpectedRound)
{
	return CanStabCore(Player, ExpectedRound) && ApplyCoreStab(Player, ExpectedRound);
}

bool UknightGameplayAbility_JanyeolCoreOverload::ApplyCoreStab(APawn* Player, int32 ExpectedRound)
{
	if (!IsValid(Player) || !CanContinue() || Stage != EknightCoreOverloadStage::CoreExposed || Round != ExpectedRound) return false;
	if (Round == RoundCount)
	{
		// The third core stab starts execution directly. The sequence owner calls CompleteFinalExecution.
		const bool bStarted = Boss->BeginFinalExecution(true);
		if (IsActive()) K2_EndAbility();
		return bStarted;
	}
	ClearFire();
	PlayingMontage = PushMontage.LoadSynchronous();
	Boss->PlayAnimMontage(PlayingMontage);
	Push.StartAway(*Boss, *Player, 3000.f, .85f);
	SetStage(EknightCoreOverloadStage::Push);
	return true;
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearFire()
{
	for (const auto& Zone : FireZones)
	{
		if (Zone.IsValid()) Zone->Destroy();
	}
	FireZones.Reset();
}

void UknightGameplayAbility_JanyeolCoreOverload::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	GetWorld()->GetTimerManager().ClearTimer(Clock);
	ClearFire();
	Push.Reset();
	if (Boss.IsValid())
	{
		if (PlayingMontage) Boss->StopAnimMontage(PlayingMontage);
		if (bJumping) Boss->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
	bJumping = false;
	PlayingMontage = nullptr;
	Boss.Reset();
	SetStage(EknightCoreOverloadStage::Inactive);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
