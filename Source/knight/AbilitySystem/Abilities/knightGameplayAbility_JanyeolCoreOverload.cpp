#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"

#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterGroundFire.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	constexpr float RingReach = 4000.f;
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
	// 연출: 고리는 판정 값을 그대로 받는 데칼, 예고는 잔열 바닥 불 공격(GA_Janyeol_GroundFire)의 경고 세트를 쓴다.
	CoreGlowEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_BreathCharge.NS_Janyeol_BreathCharge"));
	CorePulseSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_GroundFire_Beat.S_Janyeol_GroundFire_Beat"));
	CoreBurstEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireEruption.NS_Janyeol_GroundFireEruption"));
	CoreScreamSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Down_Howl.S_Janyeol_Down_Howl"));
	ShockwaveSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Slam_Heavy_01.S_Janyeol_Slam_Heavy_01"));
	ShockwaveShake = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/Effects/CS_Monster_GroundImpact.CS_Monster_GroundImpact_C"));
	HeatOverlayMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreHeat.M_Janyeol_CoreHeat"));
	HeatRoundColors = { FLinearColor(1.f, 0.04f, 0.01f), FLinearColor(1.f, 0.18f, 0.02f), FLinearColor(1.f, 0.28f, 0.04f) };
	HeatRoundIntensities = { 2.5f, 5.f, 10.f };
	ArmorShedBones = { TEXT("scapula_l"), TEXT("scapula_r"), TEXT("spine_02") };
	ArmorShedEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/VFX/NS_Janyeol_HitScale.NS_Janyeol_HitScale"));
	ArmorShedSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/SC_Janyeol_Part_Break.SC_Janyeol_Part_Break"));
	CoolSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Death_FireOut.S_Janyeol_Death_FireOut"));
	StripFireEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_BreathGround.NS_Janyeol_BreathGround"));
	RingMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreRing.M_Janyeol_CoreRing"));
	RingFlameEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireBurst.NS_Janyeol_GroundFireBurst"));
	RingWarningEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireWarningBeat.NS_Janyeol_GroundFireWarningBeat"));
	RingWarningSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_GroundFire_Beat.S_Janyeol_GroundFire_Beat"));
	FireWarningDecal = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_GroundFireCrack.M_Janyeol_GroundFireCrack"));
	FireWarningEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireWarning.NS_Janyeol_GroundFireWarning"));
	FireWarningSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_GroundFire_Rumble.S_Janyeol_GroundFire_Rumble"));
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
	RemoveHeat();
	Boss->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	LastTick = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	StartRound();
}

void UknightGameplayAbility_JanyeolCoreOverload::SetStage(EknightCoreOverloadStage NewStage)
{
	Stage = NewStage;
	StageTime = 0.f;
	// 고리 예고: 고리가 나가기 직전 잔열 발밑에서 박동(빛·불티)과 소리. 고리가 나가면 끈다.
	if (IsValid(RingWarningComponent))
	{
		RingWarningComponent->Deactivate();
		RingWarningComponent = nullptr;
	}
	if (NewStage == EknightCoreOverloadStage::RingWarning && GetWorld())
	{
		if (UNiagaraSystem* const Effect = RingWarningEffect.LoadSynchronous())
		{
			RingWarningComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect, Center, FRotator::ZeroRotator,
				FVector::OneVector, false, true, ENCPoolMethod::None);
			if (RingWarningComponent)
			{
				RingWarningComponent->SetAutoDestroy(true);
			}
		}
		if (USoundBase* const Sound = RingWarningSound.LoadSynchronous())
		{
			UGameplayStatics::PlaySoundAtLocation(GetWorld(), Sound, Center);
		}
	}
	if (NewStage != EknightCoreOverloadStage::Ring && NewStage != EknightCoreOverloadStage::CoreExposed)
	{
		HideRingVisual(false);
	}
	// 노심 노출: 찌를 수 있는 동안 가슴이 빛나며 박동한다. 3회차는 장갑이 다 벗겨져 회차 내내 드러나 있다.
	if (NewStage == EknightCoreOverloadStage::CoreExposed || (Round >= RoundCount && NewStage != EknightCoreOverloadStage::Inactive))
	{
		StartCoreGlow();
	}
	else
	{
		StopCoreGlow(false);
	}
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
	SetRoundHeat(Round);
	Ring = 0;
	FireCount = 0;
	ClearFireWarnings();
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
	TickCorePresentation(Delta);
	TickHeat(Delta);
	// 불줄기 이펙트: 사그라들기 전에 같은 자리에 새것을 띄우고 이전 것은 끈다(지대가 남아 있는 동안 계속 보이게).
	if (StripFireRefresh > 0.f && !StripFireTransforms.IsEmpty())
	{
		StripFireAge += Delta;
		if (StripFireAge >= StripFireRefresh)
		{
			StripFireAge = 0.f;
			for (UNiagaraComponent* const Fire : StripFires)
			{
				if (IsValid(Fire)) Fire->Deactivate();
			}
			StripFires.Reset();
			for (const FTransform& Transform : StripFireTransforms)
			{
				if (UNiagaraComponent* const Component = SpawnStripFire(Transform))
				{
					StripFires.Add(Component);
				}
			}
		}
	}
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
		UpdateFireWarnings();
		SpreadFire(FMath::Clamp((StageTime - 1.65f) / 1.8f, 0.f, 1.f));
		if (StageTime >= 4.8f) PrepareRing();
		break;
	case EknightCoreOverloadStage::RingWarning:
		if (StageTime >= RingWarning) SetStage(EknightCoreOverloadStage::Ring);
		break;
	case EknightCoreOverloadStage::Ring:
	case EknightCoreOverloadStage::CoreExposed:
		if (RingRadius < RingReach) AdvanceRing(Delta);
		UpdateRingVisual();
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
		const FRotator Direction = FireStripDirection(FireCount, Count);
		// 불이 깔리면 그 줄의 예고(붉은 점·경고 이펙트)는 끈다.
		ClearFireWarnings(FireCount);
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
		// 피해 지대는 판정·그을림만 그리므로, 평소 브레스처럼 같은 자리에 불길 이펙트를 띄운다(지대를 지울 때 함께 끈다).
		const FTransform FireTransform(Direction, Ground);
		StripFireTransforms.Add(FireTransform);
		if (UNiagaraComponent* const Component = SpawnStripFire(FireTransform))
		{
			StripFires.Add(Component);
		}
		StripFireAge = 0.f;
	}
}

UNiagaraComponent* UknightGameplayAbility_JanyeolCoreOverload::SpawnStripFire(const FTransform& Transform)
{
	UNiagaraSystem* const Effect = StripFireEffect.LoadSynchronous();
	UNiagaraComponent* const Component = Effect && GetWorld()
		? UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect, Transform.GetLocation(), Transform.Rotator(),
			FVector::OneVector, false, true, ENCPoolMethod::None)
		: nullptr;
	if (Component)
	{
		Component->SetAutoDestroy(true);
	}
	return Component;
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
		// The third core stab starts execution directly. Its cut finishes through the raid request ID.
		const bool bStarted = Boss->BeginFinalExecution(true);
		if (IsActive()) K2_EndAbility();
		return bStarted;
	}
	ClearFire();
	StartShockwave();
	if (Round == 1)
	{
		ShedArmor();
	}
	PlayingMontage = PushMontage.LoadSynchronous();
	Boss->PlayAnimMontage(PlayingMontage);
	Push.StartAway(*Boss, *Player, 3000.f, .85f);
	SetStage(EknightCoreOverloadStage::Push);
	return true;
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearFire()
{
	ClearFireWarnings();
	HideRingVisual(false);
	for (const auto& Zone : FireZones)
	{
		if (Zone.IsValid()) Zone->Destroy();
	}
	FireZones.Reset();
	for (UNiagaraComponent* const Fire : StripFires)
	{
		if (IsValid(Fire)) Fire->Deactivate();
	}
	StripFires.Reset();
	StripFireTransforms.Reset();
}

void UknightGameplayAbility_JanyeolCoreOverload::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	GetWorld()->GetTimerManager().ClearTimer(Clock);
	ClearFire();
	HideRingVisual(true);
	StopCoreGlow(true);
	if (ShockwaveDecal)
	{
		ShockwaveDecal->DestroyComponent();
		ShockwaveDecal = nullptr;
		ShockwaveMaterialInstance = nullptr;
	}
	ShockwaveTime = -1.f;
	Push.Reset();
	// 처형으로 넘어갔으면 열기를 남겨 두고 식음(HandleFinalUltimateChanged)을 기다린다.
	if (!Boss.IsValid() || Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Executing)
	{
		RemoveHeat();
	}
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

FRotator UknightGameplayAbility_JanyeolCoreOverload::FireStripDirection(int32 Index, int32 Count) const
{
	return FRotator(0.f, ApproachYaw + 80.f + 200.f * Index / FMath::Max(Count - 1, 1), 0.f);
}

float UknightGameplayAbility_JanyeolCoreOverload::FireStripTime(int32 Index, int32 Count)
{
	// SpreadFire: 1.65초부터 1.8초 동안 Progress가 0 → 1, Index번째 줄은 Progress >= Index / (Count - 1)에서 깔린다.
	return 1.65f + 1.8f * Index / FMath::Max(Count - 1, 1);
}

void UknightGameplayAbility_JanyeolCoreOverload::UpdateFireWarnings()
{
	const int32 Count = Round + 2;
	while (FireWarnings.Num() < Count && StageTime >= FireStripTime(FireWarnings.Num(), Count) - FireWarningLead)
	{
		const int32 Index = FireWarnings.Num();
		FFireWarning& Warning = FireWarnings.AddDefaulted_GetRef();
		if (Index < FireCount || !Boss.IsValid())
		{
			continue;
		}
		const FRotator Direction = FireStripDirection(Index, Count);
		// 불줄기(SpreadFire: 가운데에서 1250cm, 길이 ±740cm)를 따라 붉은 균열 점 세 개.
		if (UMaterialInterface* const Decal = FireWarningDecal.LoadSynchronous())
		{
			for (const float Along : { 750.f, 1250.f, 1750.f })
			{
				FVector Ground;
				if (FindFloor(*Boss, Center + Direction.Vector() * Along, Ground))
				{
					Warning.Decals.Add(UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Decal,
						FVector(220.f, FireWarningDotRadius, FireWarningDotRadius), Ground, FRotator(-90.f, Direction.Yaw, 0.f), 0.f));
				}
			}
		}
		FVector Middle;
		if (FindFloor(*Boss, Center + Direction.Vector() * 1250.f, Middle))
		{
			if (UNiagaraSystem* const Effect = FireWarningEffect.LoadSynchronous())
			{
				UNiagaraComponent* const Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect, Middle, Direction,
					FVector::OneVector, false, true, ENCPoolMethod::None);
				if (Component)
				{
					Component->SetAutoDestroy(true);
				}
				Warning.Effect = Component;
			}
			if (USoundBase* const Sound = FireWarningSound.LoadSynchronous())
			{
				UGameplayStatics::PlaySoundAtLocation(GetWorld(), Sound, Middle);
			}
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearFireWarnings(int32 Index)
{
	auto Clear = [](FFireWarning& Warning)
	{
		for (const TWeakObjectPtr<UDecalComponent>& Decal : Warning.Decals)
		{
			if (Decal.IsValid())
			{
				Decal->DestroyComponent();
			}
		}
		Warning.Decals.Reset();
		if (Warning.Effect.IsValid())
		{
			Warning.Effect->Deactivate();
		}
		Warning.Effect.Reset();
	};
	if (Index == INDEX_NONE)
	{
		for (FFireWarning& Warning : FireWarnings)
		{
			Clear(Warning);
		}
		FireWarnings.Reset();
	}
	else if (FireWarnings.IsValidIndex(Index))
	{
		Clear(FireWarnings[Index]);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::UpdateRingVisual()
{
	const bool bVisible = (Stage == EknightCoreOverloadStage::Ring || Stage == EknightCoreOverloadStage::CoreExposed)
		&& RingRadius > 1.f && RingRadius < RingReach && GetWorld();
	if (!bVisible)
	{
		HideRingVisual(false);
		return;
	}
	if (!RingDecal)
	{
		UMaterialInterface* const Material = RingMaterial.LoadSynchronous();
		if (!Material)
		{
			return;
		}
		// 데칼 상자는 경기장 전체(RingReach)를 덮고, 고리 모양은 재질이 월드 좌표로 그린다.
		RingDecal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Material,
			FVector(800.f, RingReach + 300.f, RingReach + 300.f), Center, FRotator(-90.f, 0.f, 0.f), 0.f);
		RingMaterialInstance = RingDecal ? RingDecal->CreateDynamicMaterialInstance() : nullptr;
	}
	if (RingDecal)
	{
		RingDecal->SetVisibility(true);
	}
	if (RingMaterialInstance)
	{
		RingMaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
		RingMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), RingRadius);
		RingMaterialInstance->SetScalarParameterValue(TEXT("HalfWidth"), RingHalfWidth);
		RingMaterialInstance->SetScalarParameterValue(TEXT("GapYaw"), GapYaw);
		RingMaterialInstance->SetScalarParameterValue(TEXT("GapHalfAngle"), GapHalfAngle);
		RingMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), 1.f);
	}

	// 고리 위 불꽃: 틈 구간을 빼고 고르게 세운다. 고리가 커지면 개수를 늘리고(최대 RingFlameMaxCount), 남는 것은 끈다.
	UNiagaraSystem* const Flame = RingFlameEffect.LoadSynchronous();
	if (!Flame || RingFlameMaxCount <= 0)
	{
		return;
	}
	const float Arc = 360.f - 2.f * GapHalfAngle;
	const int32 Count = FMath::Clamp(FMath::CeilToInt(2.f * PI * RingRadius * Arc / 360.f / FMath::Max(RingFlameSpacing, 1.f)), 1, RingFlameMaxCount);
	while (RingFlames.Num() < Count)
	{
		UNiagaraComponent* const Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Flame, Center, FRotator::ZeroRotator,
			FVector::OneVector, false, false, ENCPoolMethod::None);
		if (!Component)
		{
			break;
		}
		RingFlames.Add(Component);
	}
	for (int32 Index = 0; Index < RingFlames.Num(); ++Index)
	{
		UNiagaraComponent* const Component = RingFlames[Index];
		if (!IsValid(Component))
		{
			continue;
		}
		if (Index >= Count)
		{
			if (Component->IsActive())
			{
				Component->Deactivate();
			}
			continue;
		}
		const float Angle = GapYaw + GapHalfAngle + Arc * (Index + 0.5f) / Count;
		const FRotator Facing(0.f, Angle, 0.f);
		Component->SetWorldLocationAndRotation(Center + Facing.Vector() * RingRadius, Facing);
		if (!Component->IsActive())
		{
			Component->Activate(true);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::HideRingVisual(bool bDestroy)
{
	if (RingDecal)
	{
		if (bDestroy)
		{
			RingDecal->DestroyComponent();
			RingDecal = nullptr;
			RingMaterialInstance = nullptr;
		}
		else
		{
			RingDecal->SetVisibility(false);
		}
	}
	for (UNiagaraComponent* const Component : RingFlames)
	{
		if (!IsValid(Component))
		{
			continue;
		}
		if (bDestroy)
		{
			Component->DestroyComponent();
		}
		else if (Component->IsActive())
		{
			Component->Deactivate();
		}
	}
	if (bDestroy)
	{
		RingFlames.Reset();
		if (IsValid(RingWarningComponent))
		{
			RingWarningComponent->Deactivate();
		}
		RingWarningComponent = nullptr;
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StartCoreGlow()
{
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const bool bWasOn = IsValid(CoreLight) && CoreLight->IsVisible();
	if (!IsValid(CoreGlow))
	{
		if (UNiagaraSystem* const Effect = CoreGlowEffect.LoadSynchronous())
		{
			CoreGlow = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Mesh, CoreBone, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::SnapToTarget, false, true, ENCPoolMethod::None);
		}
	}
	else if (!CoreGlow->IsActive())
	{
		CoreGlow->Activate(true);
	}
	if (!IsValid(CoreLight))
	{
		CoreLight = NewObject<UPointLightComponent>(Boss.Get());
		CoreLight->SetupAttachment(Mesh, CoreBone);
		CoreLight->SetIntensityUnits(ELightUnits::Candelas);
		CoreLight->SetLightColor(CoreLightColor);
		CoreLight->SetAttenuationRadius(CoreLightRadius);
		CoreLight->SetCastShadows(false);
		CoreLight->RegisterComponent();
	}
	CoreLight->SetVisibility(true);
	if (!bWasOn)
	{
		CorePulseTime = 0.f;
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StopCoreGlow(bool bDestroy)
{
	if (IsValid(CoreGlow))
	{
		if (bDestroy)
		{
			CoreGlow->DestroyComponent();
			CoreGlow = nullptr;
		}
		else if (CoreGlow->IsActive())
		{
			CoreGlow->Deactivate();
		}
	}
	if (IsValid(CoreLight))
	{
		if (bDestroy)
		{
			CoreLight->DestroyComponent();
			CoreLight = nullptr;
		}
		else
		{
			CoreLight->SetVisibility(false);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StartShockwave()
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	const FVector Chest = Boss->GetMesh() ? Boss->GetMesh()->GetSocketLocation(CoreBone) : Boss->GetActorLocation();
	// 노심에서 불티가 터지며 비명, 동시에 충격파가 바닥을 훑고 퍼진다(피해 없음).
	if (UNiagaraSystem* const Effect = CoreBurstEffect.LoadSynchronous())
	{
		if (UNiagaraComponent* const Burst = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Chest, FRotator::ZeroRotator,
			FVector::OneVector, false, true, ENCPoolMethod::None))
		{
			// 반복 이펙트라 한 번 터진 뒤 끈다.
			Burst->SetAutoDestroy(true);
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Burst, [Burst]() { Burst->Deactivate(); }), 1.2f, false);
		}
	}
	if (USoundBase* const Scream = CoreScreamSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Scream, Chest, CoreScreamVolume);
	}
	if (USoundBase* const Sound = ShockwaveSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Center, ShockwaveVolume);
	}
	if (UClass* const Shake = ShockwaveShake.LoadSynchronous())
	{
		UGameplayStatics::PlayWorldCameraShake(World, Shake, Center, 0.f, ShockwaveRadius * 1.6f);
	}
	if (!ShockwaveDecal)
	{
		if (UMaterialInterface* const Material = RingMaterial.LoadSynchronous())
		{
			ShockwaveDecal = UGameplayStatics::SpawnDecalAtLocation(World, Material,
				FVector(800.f, ShockwaveRadius + ShockwaveHalfWidth + 200.f, ShockwaveRadius + ShockwaveHalfWidth + 200.f), Center,
				FRotator(-90.f, 0.f, 0.f), 0.f);
			ShockwaveMaterialInstance = ShockwaveDecal ? ShockwaveDecal->CreateDynamicMaterialInstance() : nullptr;
		}
	}
	if (ShockwaveMaterialInstance)
	{
		ShockwaveMaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
		ShockwaveMaterialInstance->SetVectorParameterValue(TEXT("Color"), ShockwaveColor);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("HalfWidth"), ShockwaveHalfWidth);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("GapHalfAngle"), 0.f);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("Intensity"), ShockwaveIntensity);
	}
	ShockwaveTime = 0.f;
}

void UknightGameplayAbility_JanyeolCoreOverload::TickCorePresentation(float Delta)
{
	// 노심 박동: 박동마다 밝게 켜졌다가 사그라들고, 그때마다 박동 소리.
	if (IsValid(CoreLight) && CoreLight->IsVisible())
	{
		const float Period = FMath::Max(CorePulsePeriod, 0.1f);
		const float Before = CorePulseTime;
		CorePulseTime += Delta;
		const float Phase = FMath::Fmod(CorePulseTime, Period) / Period;
		const float Fall = FMath::Pow(1.f - Phase, 3.f);
		CoreLight->SetIntensity(CoreLightIntensity * (0.35f + 0.65f * Fall));
		if (Before <= 0.f || FMath::FloorToInt(Before / Period) != FMath::FloorToInt(CorePulseTime / Period))
		{
			if (USoundBase* const Sound = CorePulseSound.LoadSynchronous())
			{
				UGameplayStatics::PlaySoundAtLocation(GetWorld(), Sound, CoreLight->GetComponentLocation(), CorePulseVolume);
			}
		}
	}
	// 충격파: 빠르게 퍼지다 느려지며(제곱근) 흐려진다.
	if (ShockwaveTime >= 0.f && ShockwaveMaterialInstance)
	{
		ShockwaveTime += Delta;
		const float Alpha = FMath::Clamp(ShockwaveTime / FMath::Max(ShockwaveDuration, 0.05f), 0.f, 1.f);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), ShockwaveRadius * FMath::Sqrt(Alpha));
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), 1.f - Alpha * Alpha);
		if (ShockwaveDecal)
		{
			ShockwaveDecal->SetVisibility(Alpha < 1.f);
		}
		if (Alpha >= 1.f)
		{
			ShockwaveTime = -1.f;
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::SetRoundHeat(int32 InRound)
{
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	if (!HeatMaterialInstance || HeatMesh.Get() != Mesh)
	{
		UMaterialInterface* const Material = HeatOverlayMaterial.LoadSynchronous();
		if (!Material)
		{
			return;
		}
		PreviousOverlay = Mesh->GetOverlayMaterial();
		HeatMaterialInstance = UMaterialInstanceDynamic::Create(Material, this);
		HeatMesh = Mesh;
		HeatColorTo = HeatRoundColors.IsEmpty() ? FLinearColor::Red : HeatRoundColors[0];
		HeatIntensityTo = 0.f;
		HeatAmountTo = 0.f;
		HeatBlend = 1.f;
	}
	if (Mesh->GetOverlayMaterial() != HeatMaterialInstance)
	{
		Mesh->SetOverlayMaterial(HeatMaterialInstance);
	}
	// 지금 보이는 값에서 새 회차 값으로 HeatBlendTime초에 걸쳐 바꾼다.
	const float Shown = FMath::SmoothStep(0.f, 1.f, HeatBlend);
	HeatColorFrom = FMath::Lerp(HeatColorFrom, HeatColorTo, Shown);
	HeatIntensityFrom = FMath::Lerp(HeatIntensityFrom, HeatIntensityTo, Shown);
	HeatAmountFrom = FMath::Lerp(HeatAmountFrom, HeatAmountTo, Shown);
	const int32 Index = FMath::Max(InRound - 1, 0);
	if (HeatRoundColors.IsValidIndex(Index)) HeatColorTo = HeatRoundColors[Index];
	if (HeatRoundIntensities.IsValidIndex(Index)) HeatIntensityTo = HeatRoundIntensities[Index];
	HeatAmountTo = 1.f;
	HeatBlend = 0.f;
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CharAmount"), 0.f);
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CoolRadius"), 100000.f);
	CoolTime = -1.f;
	TickHeat(0.f);
}

void UknightGameplayAbility_JanyeolCoreOverload::TickHeat(float Delta)
{
	if (!HeatMaterialInstance || (HeatBlend >= 1.f && Delta > 0.f))
	{
		return;
	}
	HeatBlend = FMath::Min(1.f, HeatBlend + Delta / FMath::Max(HeatBlendTime, 0.05f));
	const float Shown = FMath::SmoothStep(0.f, 1.f, HeatBlend);
	HeatMaterialInstance->SetVectorParameterValue(TEXT("HeatColor"), FMath::Lerp(HeatColorFrom, HeatColorTo, Shown));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("HeatIntensity"), FMath::Lerp(HeatIntensityFrom, HeatIntensityTo, Shown));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("HeatAmount"), FMath::Lerp(HeatAmountFrom, HeatAmountTo, Shown));
}

void UknightGameplayAbility_JanyeolCoreOverload::RemoveHeat()
{
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (Mesh && HeatMaterialInstance && Mesh->GetOverlayMaterial() == HeatMaterialInstance)
	{
		Mesh->SetOverlayMaterial(PreviousOverlay.Get());
	}
	if (AknightMonsterCharacterBase* const Monster = Mesh ? Cast<AknightMonsterCharacterBase>(Mesh->GetOwner()) : nullptr)
	{
		Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CoolClock);
	}
	if (IsValid(EmberLight))
	{
		EmberLight->DestroyComponent();
	}
	EmberLight = nullptr;
	HeatMaterialInstance = nullptr;
	HeatMesh.Reset();
	PreviousOverlay.Reset();
	HeatColorFrom = HeatColorTo = FLinearColor::Black;
	HeatIntensityFrom = HeatIntensityTo = HeatAmountFrom = HeatAmountTo = 0.f;
	HeatBlend = 1.f;
	CoolTime = -1.f;
}

void UknightGameplayAbility_JanyeolCoreOverload::ShedArmor()
{
	UWorld* const World = GetWorld();
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!World || !Mesh)
	{
		return;
	}
	if (UNiagaraSystem* const Effect = ArmorShedEffect.LoadSynchronous())
	{
		for (const FName Bone : ArmorShedBones)
		{
			if (Mesh->GetBoneIndex(Bone) == INDEX_NONE)
			{
				continue;
			}
			if (UNiagaraComponent* const Shed = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Mesh->GetSocketLocation(Bone),
				Boss->GetActorRotation(), FVector(ArmorShedEffectScale), true, true, ENCPoolMethod::None))
			{
				// 반복 이펙트여도 한 번 터진 뒤 끈다.
				FTimerHandle Handle;
				World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Shed, [Shed]() { Shed->Deactivate(); }), 1.2f, false);
			}
		}
	}
	if (USoundBase* const Sound = ArmorShedSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Mesh->GetSocketLocation(CoreBone), ArmorShedVolume);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 InRound)
{
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (!Mesh || !HeatMaterialInstance || !Monster || Mesh->GetOwner() != Monster)
	{
		return;
	}
	if (Phase == EknightFinalUltimatePhase::Active || Phase == EknightFinalUltimatePhase::Executing)
	{
		return;
	}
	if (Phase != EknightFinalUltimatePhase::Finished)
	{
		// 처형 없이 궁극기가 끝났다(전투 초기화 등): 열기를 걷는다.
		RemoveHeat();
		return;
	}
	// 처형 끝: 몸 끝에서 노심 쪽으로 식어 검게 굳고, 노심 자리에 불씨 하나만 남았다가 꺼진다.
	Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	HeatBlend = 1.f;
	TickHeat(0.f);
	if (USoundBase* const Sound = CoolSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Mesh->GetSocketLocation(CoreBone));
	}
	if (!IsValid(EmberLight))
	{
		EmberLight = NewObject<UPointLightComponent>(Monster);
		EmberLight->SetupAttachment(Mesh, CoreBone);
		EmberLight->SetIntensityUnits(ELightUnits::Candelas);
		EmberLight->SetLightColor(HeatRoundColors.IsEmpty() ? FLinearColor::Red : HeatRoundColors[0]);
		EmberLight->SetAttenuationRadius(600.f);
		EmberLight->SetCastShadows(false);
		EmberLight->RegisterComponent();
	}
	EmberLight->SetIntensity(EmberIntensity);
	CoolTime = 0.f;
	CoolLastTick = World->GetTimeSeconds();
	World->GetTimerManager().SetTimer(CoolClock, this, &ThisClass::TickCooling, 1.f / 60.f, true);
	TickCooling();
}

void UknightGameplayAbility_JanyeolCoreOverload::TickCooling()
{
	UWorld* const World = GetWorld();
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (!World || !Mesh || !HeatMaterialInstance || CoolTime < 0.f)
	{
		if (World) World->GetTimerManager().ClearTimer(CoolClock);
		return;
	}
	const double Now = World->GetTimeSeconds();
	CoolTime += float(Now - CoolLastTick);
	CoolLastTick = Now;
	const float Alpha = FMath::Clamp(CoolTime / FMath::Max(CoolDuration, 0.1f), 0.f, 1.f);
	HeatMaterialInstance->SetVectorParameterValue(TEXT("CorePosition"), FLinearColor(Mesh->GetSocketLocation(CoreBone)));
	// 처음엔 끝부분이 빠르게 식고 노심 가까이는 천천히 식는다.
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CoolRadius"), CoolStartRadius * FMath::Pow(1.f - Alpha, 1.5f));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CharAmount"), CoolCharAmount);
	if (IsValid(EmberLight))
	{
		// 불씨: 식는 동안은 깜빡이며 남아 있다가, 다 식으면 EmberFadeTime초에 걸쳐 꺼진다.
		const float Fade = Alpha < 1.f ? 1.f : 1.f - FMath::Clamp((CoolTime - CoolDuration) / FMath::Max(EmberFadeTime, 0.1f), 0.f, 1.f);
		const float Flicker = 0.8f + 0.2f * FMath::Sin(CoolTime * 9.f) * FMath::Sin(CoolTime * 5.3f);
		EmberLight->SetIntensity(EmberIntensity * Fade * Flicker);
		if (Fade <= 0.f)
		{
			EmberLight->DestroyComponent();
			EmberLight = nullptr;
		}
	}
	if (Alpha >= 1.f && !IsValid(EmberLight))
	{
		World->GetTimerManager().ClearTimer(CoolClock);
	}
}
