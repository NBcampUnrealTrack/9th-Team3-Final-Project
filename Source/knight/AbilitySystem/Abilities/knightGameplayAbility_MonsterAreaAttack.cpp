#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DamageTick.h"
#include "AIController.h"
#include "System/knightGameplayTags.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterRingWave.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "Monster/knightMonsterDebug.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Tutorial/knightTutorialMonsterComponent.h"
#include "knight.h"
#include "knightPerfCounters.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/knightAnimNotify_SpawnGroundFX.h"
#include "Animation/knightAnimNotifyState_BreathSpray.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Combat/knightParryTellSubsystem.h"
#include "TimerManager.h"
#include "MotionWarpingComponent.h"
#include "RootMotionModifier_SkewWarp.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "knightMonsterAreaAttack"

namespace knightMonsterAreaAttack
{
	/** 루트 모션 몽타주의 돌진 이동 워프 목표 이름. */
	const FName LungeWarpName(TEXT("MonsterAreaLunge"));
	/** 판정이 유지되는 동안 오버랩을 다시 하는 간격(몬스터 시간). */
	constexpr float ActiveCheckInterval = 1.f / 20.f;
	/** 판정 시계를 진행하는 간격(실제 시간). 판정 시각은 최대 이만큼 늦을 수 있다. */
	constexpr float ClockInterval = 1.f / 60.f;
	/** 시계 반복 횟수 상한. 어빌리티가 끝나면 시계도 같이 끝난다. */
	constexpr int32 MaxClockTicks = 100000;
	/** 근거리 공중 분사를 허용하되 입이 수직으로 접히거나 위를 보지 않게 한다. */
	constexpr double GroundTrackMinPitch = -80.0;
	constexpr double GroundTrackMaxPitch = -5.0;
}

UknightGameplayAbility_MonsterAreaAttack::UknightGameplayAbility_MonsterAreaAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 구체는 몬스터 앞쪽 AreaOffset.X + AreaRadius까지 닿으므로 그 안에서 고르도록 한다.
	Selection.MaxRange = 600.f;
	Selection.MaxAngle = 45.f;
	TickDamageEffect = UknightGameplayEffect_DamageTick::StaticClass();
}

void UknightGameplayAbility_MonsterAreaAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	HitActors.Reset();
	BreathImpactGroundFX.Reset();
	BreathImpactPoints.Reset();
	SprayInnerBoundary = {};
	SprayStartPosition = SprayEndPosition = 0.f;
	SprayStartClock = -1.f;
	if (BreathImpactReach > 0.f && Montage)
	{
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			if (bAimSweepArc && bAimFromAreaSocket && Cast<UknightAnimNotifyState_BreathSpray>(Event.NotifyStateClass))
			{
				SprayStartPosition = Event.GetTriggerTime();
				SprayEndPosition = Event.GetEndTriggerTime();
			}
			auto* GroundFX = Cast<UknightAnimNotify_SpawnGroundFX>(Event.Notify);
			if (GroundFX && GroundFX->HasDamageZone())
			{
				BreathImpactGroundFX = GroundFX;
			}
		}
	}
	Knockback.Reset();
	bHitAreaEffectsPlayed = false;
	bWindupEffectStarted = false;
	AimYaw = 0.f;
	LastGroundFXYaw = 0.f;
	bAimSweeping = false;
	bHasAimSweepArcPoint = false;
	AimSweepArcRadius = 0.;
	bGroundTrackStarted = false;
	bGroundTrackPitchLocked = false;
	LastGroundTrackFXPoint = FVector::ZeroVector;
	NextTickDamageTime = 0.f;
	UAbilitySystemComponent* const SweepASC = GetAbilitySystemComponentFromActorInfo();
	bCounterSweepApplied = bCounterFollowup && bAimSweep && bAimSweepArc && CounterFollowupSweepLeadTime > 0.f
		&& SweepASC && SweepASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	if (bCounterSweepApplied)
	{
		SweepASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Aiming);
		SweepASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		if (ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
		{
			if (AAIController* const Controller = Cast<AAIController>(Character->GetController()))
			{
				Controller->StopMovement();
			}
			Character->GetCharacterMovement()->StopMovementImmediately();
		}
	}

	const FVector Center = GetAreaCenter();
	if (TelegraphCue.IsValid())
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			FGameplayCueParameters CueParams;
			CueParams.Location = Center;
			CueParams.RawMagnitude = AreaRadius;
			CueParams.Instigator = GetAvatarActorFromActorInfo();
			ASC->ExecuteGameplayCue(TelegraphCue, CueParams);
		}
	}
#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugSphere(GetWorld(), Center, AreaRadius, 16, FColor::Orange, false, WindupTime);
	}
#endif

	ImpactMontageInstanceId = INDEX_NONE;
	if (bTraceBeforeImpacts && Montage)
	{
		// 몽타주보다 먼저 듣기 시작해야 첫 프레임부터 열린 판정 구간의 타격도 받는다.
		UAbilityTask_WaitGameplayEvent* const HitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, knightGameplayTags::Event_Melee_Hit, nullptr, false, true);
		HitTask->EventReceived.AddDynamic(this, &ThisClass::HandleTraceHit);
		HitTask->ReadyForActivation();
	}
	if (Montage)
	{
		UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
		MontageTask->ReadyForActivation();
		if (bUseMontageImpactTiming)
		{
			const UAnimInstance* Anim = ActorInfo->GetAnimInstance();
			const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
			if (Instance)
			{
				ImpactMontageInstanceId = Instance->GetInstanceID();
			}
		}
	}

	Elapsed = 0.f;
	RecoveryStart = -1.f;
	NextImpact = 0;
	bLungeStarted = false;
	bWindupDone = false;
	const float FirstImpactTime = Impacts.IsEmpty() ? WindupTime : Impacts[0].Time;
	StartAttackWarning(bUseMontageImpactTiming && Montage
		? UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, 0.f, FirstImpactTime) : FirstImpactTime);
	// 월드 시간으로 기다리면 히트스톱 동안 몽타주만 멈추고 판정은 그대로 나간다. 몬스터 시간으로 직접 센다.
	UAbilityTask_Repeat* const ClockTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterAreaAttack::ClockInterval, knightMonsterAreaAttack::MaxClockTicks);
	ClockTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleClockTick);
	ClockTask->ReadyForActivation();
}

void UknightGameplayAbility_MonsterAreaAttack::HandleClockTick(int32 ActionNumber)
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return;
	}
	const float Step = knightMonsterAreaAttack::ClockInterval * FMath::Max(Avatar->CustomTimeDilation, 0.f);
	float NextElapsed = Elapsed + Step * AppliedRecoveryPlayRate;
	if (bUseMontageImpactTiming && RecoveryStart < 0.f)
	{
		UAnimInstance* Anim = GetCurrentActorInfo()->GetAnimInstance();
		const FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(ImpactMontageInstanceId) : nullptr;
		if (!Instance || !Instance->IsActive())
		{
			EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, true);
			return;
		}
		NextElapsed = Instance->GetPosition();
	}
	// Give the tutorial its prompt just before the first real hit, even on a slow frame.
	const float FirstImpact = Impacts.IsEmpty() ? WindupTime : Impacts[0].Time;
	const float CueTime = FMath::Max(FirstImpact - 0.05f, UE_SMALL_NUMBER);
	if (Elapsed < CueTime && NextElapsed >= CueTime)
	{
		auto* Trainer = Avatar->FindComponentByClass<UknightTutorialMonsterComponent>();
		if (Trainer && Trainer->IsGuidedPractice())
		{
			Trainer->NotifyPausePoint(UknightTutorialMonsterComponent::BeforeAreaImpact);
			if (Trainer->IsFrozen())
			{
				Elapsed = CueTime;
				return;
			}
		}
	}
	const float PreviousElapsed = Elapsed;
	Elapsed = NextElapsed;
	OnClockAdvanced(PreviousElapsed);
	if (bCounterFollowup && RecoveryStart < 0.f)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			const float DamageEnd = Impacts.IsEmpty() ? WindupTime + ActiveTime : Impacts.Last().Time;
			Monster->UpdateFollowupAuraWindow(FMath::Max(0.f, DamageEnd - Elapsed) / FMath::Max(Avatar->CustomTimeDilation, 0.01f));
		}
	}

	// 판정보다 먼저 돌려서, 이번 판정이 지금 고개 방향으로 나가게 한다.
	const float SweepLead = bCounterSweepApplied ? CounterFollowupSweepLeadTime * Avatar->CustomTimeDilation : AimSweepLeadTime;
	if (bAimSweep && Impacts.IsEmpty() && RecoveryStart < 0.f && Elapsed >= WindupTime - SweepLead)
	{
		UpdateAimSweep(Step);
	}

	if (!bLungeStarted && LungeMaxDistance > 0.f && LungeEndTime > LungeStartTime && Elapsed >= LungeStartTime)
	{
		bLungeStarted = true;
		StartLunge();
	}

	if (!bWindupEffectStarted && !bWindupDone && RecoveryStart < 0.f && Elapsed >= WindupEffectStartTime)
	{
		bWindupEffectStarted = true;
		StartWindupEffect();
	}

	if (UMaterialInstanceDynamic* Glow = ActiveSprayLipOverlay.Get())
	{
		if (const auto* Mesh = Cast<USkeletalMeshComponent>(Glow->GetOuter()))
		{
			const float WindupFadeIn = FMath::SmoothStep(0.f, 0.11f, Elapsed - WindupEffectStartTime);
			const float SprayFadeOut = SprayStartClock < 0.f ? 1.f : 1.f - FMath::SmoothStep(0.f, 0.16f, Elapsed - SprayStartClock);
			Glow->SetVectorParameterValue(TEXT("LipPosition"), FLinearColor(Mesh->GetSocketLocation(WindupEffectSocket)));
			Glow->SetScalarParameterValue(TEXT("Strength"), SprayLipStrength * WindupFadeIn * SprayFadeOut);
		}
	}
	if (RecoveryStart < 0.f)
	{
		if (!Impacts.IsEmpty())
		{
			// 판정 간격이 시계 간격보다 짧아도 빠뜨리지 않게, 지난 판정을 모두 처리한다.
			while (Impacts.IsValidIndex(NextImpact) && Elapsed >= Impacts[NextImpact].Time)
			{
				ApplyImpact(Impacts[NextImpact]);
				++NextImpact;
			}
			if (!Impacts.IsValidIndex(NextImpact))
			{
				RecoveryStart = Elapsed;
			}
		}
		else if (Elapsed >= WindupTime)
		{
			if (!bWindupDone)
			{
				bWindupDone = true;
				if (SprayEndPosition <= SprayStartPosition)
				{
					OnImpact();
				}
				NextActiveCheck = WindupTime + knightMonsterAreaAttack::ActiveCheckInterval;
			}
			const float ActiveEnd = WindupTime + ActiveTime;
			while (SprayEndPosition <= SprayStartPosition && NextActiveCheck <= FMath::Min(Elapsed, ActiveEnd))
			{
				OnImpact();
				NextActiveCheck += knightMonsterAreaAttack::ActiveCheckInterval;
			}
			if (Elapsed >= ActiveEnd)
			{
				RecoveryStart = Elapsed;
				StopAimSweep();
			}
		}
		if (RecoveryStart >= 0.f && bUseMontageImpactTiming && EnragedRecoveryPlayRate < 1.f && IsActive()
			&& GetAbilitySystemComponentFromActorInfo()->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged))
		{
			UAnimInstance* Anim = GetCurrentActorInfo()->GetAnimInstance();
			if (FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(ImpactMontageInstanceId) : nullptr)
			{
				AppliedRecoveryPlayRate = FMath::Max(EnragedRecoveryPlayRate, 0.01f);
				Instance->SetPlayRate(Instance->GetPlayRate() * AppliedRecoveryPlayRate);
			}
		}
	}

	if (RecoveryStart >= 0.f && Elapsed >= RecoveryStart + RecoveryTime)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
	if (RecoveryStart >= 0.f)
	{
		FinishFollowupDamage();
	}
}

void UknightGameplayAbility_MonsterAreaAttack::ApplyImpact(const FknightMonsterAreaImpact& Impact)
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh || !Mesh->DoesSocketExist(Impact.Socket))
	{
		UE_LOG(LogknightAI, Warning, TEXT("%s: impact socket %s not found."), *GetName(), *Impact.Socket.ToString());
		return;
	}
	const FVector Center = Mesh->GetSocketLocation(Impact.Socket);
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const float Height = Center.Z - (Character->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight());
	if (Impact.MaxHeight > 0.f && Height > Impact.MaxHeight)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s impact at %s skipped, %.0f cm above ground."), *GetNameSafe(Character), *GetName(), *Impact.Socket.ToString(), Height);
		return;
	}
	HitArea(Center, Impact.Radius, bTraceBeforeImpacts);
}

void UknightGameplayAbility_MonsterAreaAttack::HandleTraceHit(FGameplayEventData Payload)
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	const FHitResult* const Hit = Payload.TargetData.Num() > 0 && Payload.TargetData.Get(0) ? Payload.TargetData.Get(0)->GetHitResult() : nullptr;
	AActor* const Target = Hit ? Hit->GetActor() : nullptr;
	// 충격파가 이미 지나갔거나(후딜) 이번 발동에서 이미 맞은 대상은 넘긴다. 엄폐는 범위 판정과 같은 규칙으로 막는다.
	if (!Avatar || !Target || RecoveryStart >= 0.f || HitActors.Contains(Target) || IsBlockedByRock(*Target)
		|| IsCoveredByCrystal(Avatar->GetActorLocation(), *Target))
	{
		return;
	}
	FknightMeleeHitParams Params = HitParams;
	PrepareChainParry(Params, Avatar->FindComponentByClass<UknightMeleeTraceComponent>());
	const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(Avatar, *Hit, Params);
	NoteChainParryOutcome(Outcome, Params);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s trace hit %s (outcome %d)."), *GetNameSafe(Avatar), *GetName(), *GetNameSafe(Target), static_cast<int32>(Outcome));
	// 회피 무적으로 흘린 대상은 남겨 둔다. 무적이 끝난 뒤 충격파 안에 있으면 충격파에 맞는다.
	if (Outcome == EknightHitOutcome::Parried || Outcome == EknightHitOutcome::Guarded || Outcome == EknightHitOutcome::Hit)
	{
		HitActors.Add(Target);
	}
	HandleGuardPush(*Target, Outcome);
}

void UknightGameplayAbility_MonsterAreaAttack::HandleKnockbackTick(int32 ActionNumber)
{
	Knockback.Tick(knightMonsterAreaAttack::ActiveCheckInterval);
}

void UknightGameplayAbility_MonsterAreaAttack::StartLunge()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const UCharacterMovementComponent* const Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
	if (!Target || !Movement)
	{
		return;
	}
	const FVector ToTarget = Target->GetActorLocation() - Monster->GetActorLocation();
	const float Distance = FMath::Clamp(static_cast<float>(ToTarget.Size2D()) - AreaOffset.X, 0.f, LungeMaxDistance);
	if (Distance < 1.f)
	{
		return;
	}
	// 정면이 아니라 타깃 쪽으로 던진다. 예고 동안 타깃이 옆으로 조금 움직여도 몸이 따라간다.
	const FVector Direction = ToTarget.GetSafeNormal2D();
	const float Duration = LungeEndTime - LungeStartTime;

	// 루트 모션 몽타주(흑관 _RM 애니)는 애니메이션 이동이 일정한 힘을 덮어써서 거의 나가지 않는다.
	// 그때는 돌진 구간의 애니메이션 이동을 목표 지점까지 늘린다(MotionWarping 이동 워프).
	UMotionWarpingComponent* const MotionWarping = Monster->FindComponentByClass<UMotionWarpingComponent>();
	const UAnimInstance* const AnimInstance = Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr;
	if (Montage && Montage->HasRootMotion() && MotionWarping && AnimInstance && AnimInstance->Montage_IsPlaying(Montage))
	{
		const float Position = AnimInstance->Montage_GetPosition(Montage);
		// 돌진 끝(실제 초)을 몽타주 위치로 바꾼다. 준비 감속(Knight Play Rate) 구간이 있으면 초와 위치가 다르다.
		const float WarpEnd = FMath::Min(FMath::Max(UknightAnimNotifyState_PlayRate::GetMontagePosition(*Montage, LungeEndTime), Position + 0.05f),
			Montage->GetPlayLength());
		URootMotionModifier_SkewWarp::AddRootMotionModifierSkewWarp(MotionWarping, Montage, Position, WarpEnd, knightMonsterAreaAttack::LungeWarpName,
			EWarpPointAnimProvider::None, FTransform::Identity, NAME_None, /*bInWarpTranslation*/ true, /*bInIgnoreZAxis*/ true, /*bInWarpRotation*/ false);
		MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(knightMonsterAreaAttack::LungeWarpName,
			Monster->GetActorLocation() + Direction * Distance, Monster->GetActorRotation());
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s lunges %.0f cm by warp (montage %.2f-%.2fs)."), *GetNameSafe(Monster), *GetName(), Distance, Position, WarpEnd);
		return;
	}
	UAbilityTask_ApplyRootMotionConstantForce* const LungeTask = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("AreaLunge"), Direction, Distance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	LungeTask->ReadyForActivation();
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s lunges %.0f cm over %.2f s."), *GetNameSafe(Monster), *GetName(), Distance, Duration);
}

bool UknightGameplayAbility_MonsterAreaAttack::AimSprayAtGround(const USkeletalMeshComponent* Mesh, const FVector& Start, FRotator& Facing) const
{
	const ACharacter* Character = Cast<ACharacter>(Mesh->GetOwner());
	if (!bHasAimSweepArcPoint || bCounterSweepApplied || !BreathImpactGroundFX.IsValid() || !Character || !Character->GetCharacterMovement())
	{
		return false;
	}

	// 입에서 진행하는 수평선과, 조준을 고정한 거리에 그린 원이 만나는 지점을 찾는다.
	const FVector Center = Character->GetActorLocation();
	const FVector Forward = FRotator(0.f, Facing.Yaw, 0.f).Vector();
	const FVector Offset = Start - Center;
	const double Along = FVector::DotProduct(Offset, Forward);
	// 원은 입보다 SprayMinGroundReach만큼 바깥에 둔다. 타깃이 머리 옆·몸 밑에 붙어 원이 입 안쪽에 생기면 교점이 없거나 입 바로 밑이라,
	// 불이 애니 각도 그대로 하늘로 나가거나 입 밑 바닥에 꽂혔다(흑관 근접 실측 +13~+52도, -73도).
	const double Radius = FMath::Max(AimSweepArcRadius, Offset.Size2D() + SprayMinGroundReach);
	const double Discriminant = FMath::Square(Along) + FMath::Square(Radius) - Offset.SizeSquared2D();
	if (Discriminant < 0.)
	{
		return false;
	}
	const double Travel = FMath::Min(FMath::Sqrt(Discriminant) - Along, static_cast<double>(BreathImpactReach));
	if (Travel <= 0.)
	{
		return false;
	}
	const FVector Probe = Start + Forward * Travel;
	FHitResult Floor;
	if (Mesh->GetWorld()->LineTraceSingleByObjectType(Floor, Probe, Probe - FVector::UpVector * BreathImpactReach,
		FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(knightSweepFloor), false, Character))
		&& Character->GetCharacterMovement()->IsWalkable(Floor))
	{
		Facing.Pitch = (Floor.ImpactPoint - Start).Rotation().Pitch;
		return true;
	}
	// 바닥을 못 찾아도(낭떠러지, 걸을 수 없는 면) 애니 각도로 두지 않고 몬스터 발 높이의 같은 자리를 겨눈다.
	const FVector Ground(Probe.X, Probe.Y, Center.Z - Character->GetSimpleCollisionHalfHeight());
	Facing.Pitch = (Ground - Start).Rotation().Pitch;
	return true;
}

void UknightGameplayAbility_MonsterAreaAttack::OnBreathBurst(USkeletalMeshComponent* Mesh, FTransform& Burst)
{
	if (SprayEndPosition > SprayStartPosition)
	{
		if (SprayStartClock < 0.f)
		{
			const UAnimInstance* Anim = Mesh->GetAnimInstance();
			const float Position = Anim ? Anim->Montage_GetPosition(Montage) : SprayStartPosition;
			SprayDuration = UknightAnimNotifyState_PlayRate::GetPlaySeconds(*Montage, FMath::Max(Position, SprayStartPosition), SprayEndPosition);
			SprayStartClock = Elapsed;
		}
		FRotator Facing = Burst.Rotator();
		Facing.Yaw = GetSpraySweepYaw();
		AimSprayAtGround(Mesh, Burst.GetLocation(), Facing);
		Burst.SetRotation(Facing.Quaternion());
		const FTransform Aim(FRotator(0.f, Facing.Yaw, 0.f), Burst.GetLocation());
		TGuardValue<const FTransform*> AimOverride(DirectBurstAim, &Aim);
		OnImpact();
		UE_LOG(LogknightAI, VeryVerbose, TEXT("%s: spray burst yaw %.2f at %s."), *GetName(), Facing.Yaw, *Burst.GetLocation().ToCompactString());
	}
	else if (bTrackGroundPoint && bGroundTrackStarted)
	{
		// 첫 불길이 나갈 때까지 미리 맞춘 입의 하향 각도를 이후 분출에서도 유지한다.
		// 불이 다가오는 방식(GroundTrackLeadIn)은 떨어지는 자리가 움직이므로 고정하지 않는다.
		if (bAimSweeping && GroundTrackLeadIn <= 0.f)
		{
			bGroundTrackPitchLocked = true;
		}
		// 불길은 비행 중에도 실제 입 위치에서 현재 피해 중심으로 향한다.
		const FVector ToGround = GroundTrackPoint - Burst.GetLocation();
		if (!ToGround.IsNearlyZero())
		{
			Burst.SetRotation(ToGround.Rotation().Quaternion());
		}
	}
	const auto* GroundFX = BreathImpactGroundFX.Get();
	if (!GroundFX || bCounterSweepApplied)
	{
		return;
	}
	const ACharacter* const Character = Cast<ACharacter>(Mesh->GetOwner());
	if (!Character || !Character->GetCharacterMovement())
	{
		return;
	}
	const FVector Direction = Burst.GetUnitAxis(EAxis::X);
	const FVector Start = Burst.GetLocation();
	FHitResult Hit;
	UWorld* const World = Mesh->GetWorld();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightBreathImpact), false, Character);
	if (!World->LineTraceSingleByObjectType(Hit, Start, Start + Direction * BreathImpactReach, FCollisionObjectQueryParams(ECC_WorldStatic), Params)
		|| !Character->GetCharacterMovement()->IsWalkable(Hit))
	{
		return;
	}
	const FVector Point = Hit.ImpactPoint;
	const float SpacingSquared = FMath::Square(FMath::Max(1.f, 1.6f * GroundFX->GetZoneHalfWidth()));
	for (const FVector& Previous : BreathImpactPoints)
	{
		if (FVector::DistSquared(Previous, Point) <= SpacingSquared)
		{
			return;
		}
	}
	BreathImpactPoints.Add(Point);
	const FRotator Facing(0.f, Direction.Rotation().Yaw, 0.f);
	// 이미 방출된 불꽃은 고개가 돌아가거나 몽타주가 끝나도 기존 방향으로 날아간다.
	FTimerHandle Timer;
	World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Mesh,
		[Mesh, Notify = BreathImpactGroundFX, Point, Facing, DisabledEmitters = BreathImpactDisabledEmitters, InnerBoundary = SprayInnerBoundary]()
	{
		if (const auto* FX = Notify.Get())
		{
			FX->SpawnAtGroundHit(Mesh, Point, Facing, DisabledEmitters, InnerBoundary);
		}
	}), FMath::Max(Hit.Distance / BreathImpactSpeed, UE_KINDA_SMALL_NUMBER), false);
}

void UknightGameplayAbility_MonsterAreaAttack::OnImpact()
{
	KNIGHT_PERF_SCOPE("Monster.AreaAttackImpact");
	const FVector Center = GetImpactCenter();
	// 반경이 0이면 범위 판정 없이 몽타주의 판정 구간만 쓰는 공격이다(발톱 차기). 연출은 그대로 낸다.
	if (AreaRadius > 0.f)
	{
		HitArea(Center, AreaRadius, bTraceBeforeImpacts);
	}
	if (!bHitAreaEffectsPlayed)
	{
		bHitAreaEffectsPlayed = true;
		if (!SprayLipOverlay)
		{
			StopWindupEffect();
		}
		else if (!WindupEffectComponent.IsValid())
		{
			StartWindupEffect();
		}
		PlayHitAreaEffects(Center);
	}
}

void UknightGameplayAbility_MonsterAreaAttack::StartWindupEffect()
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	if (SprayLipOverlay)
	{
		const APawn* Viewer = UGameplayStatics::GetPlayerPawn(Character, 0);
		const float Distance = Viewer ? FVector::Dist2D(Character->GetActorLocation(), Viewer->GetActorLocation()) : UE_BIG_NUMBER;
		SprayLipStrength = 1.f - FMath::SmoothStep(1400.f, 2100.f, Distance);
		if ((SprayLipStrength <= 0.f && !bHitAreaEffectsPlayed) || Character->GetNetMode() == NM_DedicatedServer)
		{
			return;
		}
		if (SprayLipStrength > 0.f && !Mesh->GetOverlayMaterial())
		{
			UMaterialInstanceDynamic* Glow = UMaterialInstanceDynamic::Create(SprayLipOverlay, Mesh);
			Glow->SetVectorParameterValue(TEXT("LipPosition"), FLinearColor(Mesh->GetSocketLocation(WindupEffectSocket)));
			Glow->SetScalarParameterValue(TEXT("Strength"), 0.f);
			Mesh->SetOverlayMaterial(Glow);
			ActiveSprayLipOverlay = Glow;
		}
	}
	if (WindupEffect)
	{
		WindupEffectComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(WindupEffect, Mesh, WindupEffectSocket, FVector::ZeroVector, FRotator::ZeroRotator,
			FVector(WindupEffectScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None);
	}
	if (WindupSound)
	{
		WindupSoundComponent = UGameplayStatics::SpawnSoundAttached(WindupSound, Mesh, WindupEffectSocket);
	}
}

void UknightGameplayAbility_MonsterAreaAttack::StopWindupEffect()
{
	// 새 입자만 멈추고 남은 입자는 사라지게 둔다.
	if (UNiagaraComponent* const Effect = WindupEffectComponent.Get())
	{
		Effect->Deactivate();
	}
	WindupEffectComponent.Reset();
	if (UMaterialInstanceDynamic* Glow = ActiveSprayLipOverlay.Get())
	{
		USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Glow->GetOuter());
		if (Mesh && Mesh->GetOverlayMaterial() == Glow)
		{
			Mesh->SetOverlayMaterial(nullptr);
		}
		ActiveSprayLipOverlay.Reset();
	}
	if (UAudioComponent* const Sound = WindupSoundComponent.Get())
	{
		Sound->FadeOut(0.1f, 0.f);
	}
	WindupSoundComponent.Reset();
}

void UknightGameplayAbility_MonsterAreaAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (AppliedRecoveryPlayRate != 1.f)
	{
		UAnimInstance* Anim = ActorInfo->GetAnimInstance();
		if (FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(ImpactMontageInstanceId) : nullptr)
		{
			Instance->SetPlayRate(Instance->GetPlayRate() / AppliedRecoveryPlayRate);
		}
		AppliedRecoveryPlayRate = 1.f;
	}
	if (bCounterSweepApplied)
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Aiming);
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		}
		bCounterSweepApplied = false;
	}
	StopWindupEffect();
	StopAimSweep();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterAreaAttack::PlayHitAreaEffects(const FVector& Center) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Character || !World || (HitAreaEffects.IsEmpty() && !HitAreaSound && !HitRingWave.IsSet()))
	{
		return;
	}
	// 몬스터 발밑 높이(이동 캡슐 바닥)에 놓는다. 낮게 떠 있는 날짐승도 바닥에서 퍼져 나가게.
	const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
	const FVector Ground(Center.X, Center.Y, Capsule ? Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight() : Center.Z);
	// 판정과 같은 방향(입 소켓으로 조준하면 소켓이 실제로 보는 방향).
	const FRotator Facing(0.f, GetAimTransform(*Character).Rotator().Yaw, 0.f);
	for (UNiagaraSystem* const Effect : HitAreaEffects)
	{
		if (Effect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Ground, Facing, FVector(HitAreaEffectScale), true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (HitAreaSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, HitAreaSound, Ground);
	}
	AknightMonsterRingWave::Spawn(*World, Ground, HitRingWave, HitRingWave.Radius > 0.f ? HitRingWave.Radius : AreaRadius);
}

void UknightGameplayAbility_MonsterAreaAttack::HitArea(const FVector& Center, float Radius, bool bUnparryable)
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!Avatar || !World)
	{
		return;
	}

	// 파동이 범위 전체를 휩쓰는 공격과 부채꼴 브레스: 막아 준 결정뿐 아니라 판정 범위 안의 결정이 모두 오염된다.
	if (CanContaminateCrystals())
	{
		if (const UknightMonsterCrystalSubsystem* const Crystals = World->GetSubsystem<UknightMonsterCrystalSubsystem>())
		{
			AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Avatar);
			for (const TWeakObjectPtr<AknightMonsterCrystal>& Entry : Crystals->GetCrystals())
			{
				AknightMonsterCrystal* const Crystal = Entry.Get();
				if (Crystal && Crystal->IsCover()
					&& FVector::Dist2D(Crystal->GetActorLocation(), Center) <= Radius + Crystal->GetCoverRadius()
					&& IsInsideCone(*Avatar, Crystal->GetActorLocation(), Crystal->GetCoverRadius()))
				{
					Crystal->Contaminate(Monster);
				}
			}
		}
	}
	if (bTickDamage)
	{
		ApplyTickDamage(Center, Radius);
#if ENABLE_DRAW_DEBUG
		if (knightMonsterDebug::ShouldDrawAttacks())
		{
			DrawDebugSphere(World, Center, Radius, 16, FColor::Orange, false, knightMonsterAreaAttack::ActiveCheckInterval, 0, 3.f);
		}
#endif
		return;
	}
	FknightMeleeHitParams Params = HitParams;
	if (ConeHalfAngle > 0.f)
	{
		Params.bParryBuildsPoise = false;
	}
	if (bUnparryable)
	{
		Params.bCanBeParried = false;
	}
	const FVector CoverOrigin = ConeHalfAngle > 0.f ? GetAimTransform(*Avatar).TransformPosition(ConeOrigin) : Center;
	const int32 NewHits = UknightCombatLibrary::ApplyAreaMeleeHits(Avatar, Center, FCollisionShape::MakeSphere(Radius), Params, HitActors,
		[this, Avatar, &CoverOrigin](const AActor& Target)
		{
			if (DirectBurstAim && SprayInnerBoundary.Contains(Target.GetActorLocation()))
			{
				return false;
			}
			// 몸 앞에 판정 중심을 둔 근접 범위(덮치기, 붙잡기)는 중심이 바위 너머에 놓일 수 있어 몸 기준으로도 막는다.
			return IsInsideCone(*Avatar, Target.GetActorLocation()) && !IsCoveredByCrystal(CoverOrigin, Target)
				&& !(bCrystalCover && ConeHalfAngle <= 0.f && IsBlockedByRock(Target));
		},
		[this, Avatar](AActor& Target, EknightHitOutcome Outcome)
		{
			// 가드로 막혔으면 가드 밀림(GuardReaction)과 이 공격의 가드 넉백 중 더 먼 쪽 하나만 쓴다.
			const bool bGuardPushed = HandleGuardPush(Target, Outcome, KnockbackSpeed * GuardKnockbackScale * KnockbackTime);
			if (KnockbackSpeed > 0.f && !bGuardPushed && (Outcome == EknightHitOutcome::Hit || Outcome == EknightHitOutcome::Guarded))
			{
				const float Speed = KnockbackSpeed * (Outcome == EknightHitOutcome::Guarded ? GuardKnockbackScale : 1.f);
				if (bKnockbackAway)
				{
					Knockback.StartAway(*Avatar, Target, Speed, KnockbackTime);
				}
				else
				{
					Knockback.Start(*Avatar, Target, Speed, KnockbackTime);
				}
				const int32 Ticks = FMath::CeilToInt(KnockbackTime / knightMonsterAreaAttack::ActiveCheckInterval);
				UAbilityTask_Repeat* const KnockbackTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterAreaAttack::ActiveCheckInterval, Ticks);
				KnockbackTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleKnockbackTick);
				KnockbackTask->ReadyForActivation();
			}
			if (Outcome == EknightHitOutcome::Hit && HitDeafenTime > 0.f)
			{
				const APawn* const Pawn = Cast<APawn>(&Target);
				const APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
				if (AknightPlayerCameraManager* const Camera = PC && PC->IsLocalController() ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
				{
					Camera->StartDeafen(HitDeafenTime);
				}
			}
			if (Outcome != EknightHitOutcome::Hit || !HitTargetEffect)
			{
				return;
			}
			UAbilitySystemComponent* const SourceASC = GetAbilitySystemComponentFromActorInfo();
			UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Target);
			if (SourceASC && TargetASC)
			{
				const FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(HitTargetEffect, GetAbilityLevel());
				SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
			}
		});
	CheckNearMiss(Center, Radius, HitActors);

#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugSphere(World, Center, Radius, 16, NewHits == 0 ? FColor::Red : FColor::Magenta, false,
			ActiveTime > 0.f ? knightMonsterAreaAttack::ActiveCheckInterval : 0.5f, 0, 3.f);
		if (ConeHalfAngle > 0.f)
		{
			const FTransform Aim = GetAimTransform(*Avatar);
			const FVector Origin = Aim.TransformPosition(ConeOrigin);
			const float Length = FVector::Dist(Origin, Center) + Radius;
			DrawDebugCone(World, Origin, Aim.GetUnitAxis(EAxis::X), Length, FMath::DegreesToRadians(ConeHalfAngle),
				FMath::DegreesToRadians(5.f), 12, FColor::Yellow, false, ActiveTime > 0.f ? knightMonsterAreaAttack::ActiveCheckInterval : 0.5f);
		}
	}
#endif
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s hit %d target(s)."), *GetNameSafe(Avatar), *GetName(), NewHits);
	if (ConeHalfAngle > 0.f)
	{
		// 원뿔 판정이 타깃에서 얼마나 비껴 나갔는지(브레스 조준 확인용).
		const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Avatar);
		const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
		if (const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr)
		{
			const FTransform Aim = GetAimTransform(*Avatar);
			const float TargetYaw = (Target->GetActorLocation() - Aim.TransformPosition(ConeOrigin)).GetSafeNormal2D().Rotation().Yaw;
			UE_LOG(LogknightAI, Verbose, TEXT("%s: %s cone aim %.0f, target %.0f (off %.0f, body %.0f)."), *GetNameSafe(Avatar), *GetName(),
				Aim.Rotator().Yaw, TargetYaw, FMath::FindDeltaAngleDegrees(Aim.Rotator().Yaw, TargetYaw),
				FMath::FindDeltaAngleDegrees(Avatar->GetActorRotation().Yaw, TargetYaw));
		}
	}
}

bool UknightGameplayAbility_MonsterAreaAttack::IsInsideCone(const AActor& Avatar, const FVector& Point, float TargetRadius) const
{
	const float HalfAngle = bCounterSweepApplied ? FMath::Min(ConeHalfAngle, CounterFollowupConeHalfAngle) : ConeHalfAngle;
	if (ConeHalfAngle <= 0.f || bTrackGroundPoint)
	{
		return true;
	}
	// 높이는 보지 않는다. 브레스가 아래로 기울어도 같은 좌우 폭으로 판정한다.
	const FTransform Aim = GetAimTransform(Avatar);
	const FVector Origin = Aim.TransformPosition(ConeOrigin);
	const FVector Delta = Point - Origin;
	const float Dist2D = Delta.Size2D();
	if (ConeTravelSpeed > 0.f && Dist2D - TargetRadius > ConeTravelSpeed * FMath::Max(Elapsed - WindupTime, 0.f))
	{
		return false;
	}
	if (Dist2D <= TargetRadius + UE_KINDA_SMALL_NUMBER)
	{
		return true;
	}
	const FVector ToPoint = Delta.GetSafeNormal2D();
	const FVector Forward = Aim.GetUnitAxis(EAxis::X).GetSafeNormal2D();
	const float ExtraAngle = TargetRadius > 0.f ? FMath::RadiansToDegrees(FMath::Asin(FMath::Min(1.f, TargetRadius / Dist2D))) : 0.f;
	if (bCounterSweepApplied && !DirectBurstAim)
	{
		// 소켓이 애니메이션 때문에 앞서거나 되돌아가도, 정해진 한 번의 쓸기 구간 안에서만 판정한다.
		const float Alpha = ActiveTime > 0.f ? FMath::Clamp((Elapsed - WindupTime) / ActiveTime, 0.f, 1.f) : 1.f;
		const float SweepYaw = GetAimSweepArcCenter(Avatar) + FMath::Lerp(AimSweepArcFrom, AimSweepArcTo, Alpha);
		if (FMath::Abs(FMath::FindDeltaAngleDegrees(SweepYaw, ToPoint.Rotation().Yaw)) > HalfAngle + ExtraAngle)
		{
			return false;
		}
	}
	return !ToPoint.IsNearlyZero() && FVector::DotProduct(ToPoint, Forward) >= FMath::Cos(FMath::DegreesToRadians(FMath::Min(180.f, HalfAngle + ExtraAngle)));
}

FVector UknightGameplayAbility_MonsterAreaAttack::GetImpactCenter() const
{
	return GetAreaCenter();
}

FVector UknightGameplayAbility_MonsterAreaAttack::GetAreaCenter() const
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		return FVector::ZeroVector;
	}
	if (bTrackGroundPoint && bGroundTrackStarted)
	{
		return GroundTrackPoint;
	}
	const ACharacter* const Character = Cast<ACharacter>(Avatar);
	const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!AreaSocket.IsNone() && Mesh && Mesh->DoesSocketExist(AreaSocket))
	{
		return Mesh->GetSocketLocation(AreaSocket) + GetAimTransform(*Avatar).GetRotation().RotateVector(AreaOffset);
	}
	return GetAimTransform(*Avatar).TransformPosition(AreaOffset);
}

FTransform UknightGameplayAbility_MonsterAreaAttack::GetAimTransform(const AActor& Avatar) const
{
	if (DirectBurstAim)
	{
		return *DirectBurstAim;
	}
	FTransform Transform = Avatar.GetActorTransform();
	if (bAimFromAreaSocket && !AreaSocket.IsNone())
	{
		const ACharacter* const Character = Cast<ACharacter>(&Avatar);
		const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
		if (Mesh && Mesh->DoesSocketExist(AreaSocket))
		{
			// 높이는 보지 않으므로 소켓 축을 바닥에 눕혀 좌우 방향만 쓴다. 위·아래를 곧게 보면 몸 정면을 그대로 둔다.
			const FTransform Socket = Mesh->GetSocketTransform(AreaSocket);
			const FVector Forward = Socket.GetUnitAxis(AimSocketAxis).GetSafeNormal2D();
			if (!Forward.IsNearlyZero())
			{
				Transform.SetRotation(Forward.ToOrientationQuat());
			}
			Transform.SetLocation(Socket.GetLocation());
			return Transform;
		}
	}
	if (!FMath::IsNearlyZero(AimYaw))
	{
		Transform.SetRotation(Transform.GetRotation() * FQuat(FVector::UpVector, FMath::DegreesToRadians(AimYaw)));
		if (ConeTravelSpeed > 0.f)
		{
			// 조준각은 입에서 잰 각도다. 불줄기와 판정 중심도 몸 중심이 아니라 입 주위로 회전시킨다.
			Transform.AddToTranslation(Avatar.GetActorTransform().TransformPosition(ConeOrigin) - Transform.TransformPosition(ConeOrigin));
		}
	}
	return Transform;
}

bool UknightGameplayAbility_MonsterAreaAttack::CanContaminateCrystals() const
{
	return (bCrystalCover && bContaminateCrystalsInRadius) || ConeHalfAngle > 0.f || bTrackGroundPoint;
}

bool UknightGameplayAbility_MonsterAreaAttack::IsCoveredByCrystal(const FVector& Center, const AActor& Target) const
{
	const UWorld* const World = GetWorld();
	const UknightMonsterCrystalSubsystem* const Crystals = (bCrystalCover || ConeHalfAngle > 0.f || bTrackGroundPoint) && World
		? World->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	TArray<AknightMonsterCrystal*> Covering;
	if (!Crystals)
	{
		return false;
	}
	if (bTrackGroundPoint)
	{
		// 위에서 내리꽂는 불길은 불이 결정 앞에서 멈춰 보이는 것과 같은 기준(높이 포함)으로 막는다.
		// 위에서 본 선만 보면 용 가까이 있는 결정도 막아 주는데, 그 자리에서는 불길이 결정 위로 넘어가 대상을 덮는다.
		const FVector ToTarget = Target.GetActorLocation() - Center;
		float Distance = 0.f;
		FVector Normal = FVector::ZeroVector;
		if (AknightMonsterCrystal* const Crystal = Crystals->FindFirstCrystalAlong(Center, ToTarget.GetSafeNormal(), ToTarget.Size(),
			UknightMonsterCrystalSubsystem::FlameHeightMargin, Distance, Normal))
		{
			Covering.Add(Crystal);
		}
	}
	else
	{
		Crystals->FindCoveringCrystals(Center, Target.GetActorLocation(), Covering);
	}
	if (Covering.IsEmpty())
	{
		return false;
	}
	if (CanContaminateCrystals())
	{
		AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
		for (AknightMonsterCrystal* const Crystal : Covering)
		{
			Crystal->Contaminate(Monster);
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s is behind %d crystal(s)."), *GetNameSafe(this), *Target.GetName(), Covering.Num());
	return true;
}

void UknightGameplayAbility_MonsterAreaAttack::UpdateAimSweep(float DeltaTime)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Monster)
	{
		return;
	}
	if (bTrackGroundPoint)
	{
		if (Target)
		{
			UpdateGroundTrack(*Monster, *Target, DeltaTime);
		}
	}
	else if (bAimSweepArc)
	{
		UpdateAimSweepArc(*Monster, Target, DeltaTime);
	}
	else if (Target && bAimFromAreaSocket)
	{
		// 소켓으로 조준하면 애니가 고개를 돌린 만큼도 판정 방향에 들어간다. 소켓이 실제로 보는 방향과 타깃 방향의 차이를 좁힌다.
		const FTransform Aim = GetAimTransform(*Monster);
		const FVector ToTarget = (Target->GetActorLocation() - Aim.TransformPosition(ConeOrigin)).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			const float Error = FMath::FindDeltaAngleDegrees(Aim.Rotator().Yaw, ToTarget.Rotation().Yaw);
			const float MaxStep = AimSweepRate * DeltaTime;
			AimYaw = FMath::Clamp(AimYaw + FMath::Clamp(Error, -MaxStep, MaxStep), -AimSweepMaxYaw, AimSweepMaxYaw);
		}
	}
	else if (Target)
	{
		// 입(원뿔 꼭짓점)에서 본 타깃 방향. 몸 정면 기준 좌우 각도로 바꿔 한계 안에서 천천히 따라간다.
		const FVector Mouth = Monster->GetActorTransform().TransformPosition(ConeOrigin);
		const FVector ToTarget = Monster->GetActorQuat().UnrotateVector(Target->GetActorLocation() - Mouth);
		if (!ToTarget.IsNearlyZero())
		{
			const float Desired = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Y, ToTarget.X)), -AimSweepMaxYaw, AimSweepMaxYaw);
			// FixedTurn은 결과를 0~360도로 돌려준다. 왼쪽(-20도)이 340도가 되어 고개 노드의 좌우 한계(±MaxYaw)에서 오른쪽 끝으로 잘렸다.
			// 좌우 각도는 늘 -AimSweepMaxYaw~+AimSweepMaxYaw 안이므로 부호를 지키는 일정 속도 보간을 쓴다.
			AimYaw = FMath::FInterpConstantTo(AimYaw, Desired, DeltaTime, AimSweepRate);
		}
	}
	bAimSweeping = true;
	Monster->SetHeadAimYaw(AimYaw);
	// 미리 돌리는 동안(AimSweepLeadTime)은 아직 불이 나가지 않으므로 바닥 이펙트를 남기지 않는다.
	if (!bTrackGroundPoint && AimSweepGroundFX && Elapsed >= WindupTime && FMath::Abs(AimYaw - LastGroundFXYaw) >= AimSweepGroundFXStep)
	{
		LastGroundFXYaw = AimYaw;
		SpawnAimGroundFX();
	}
}

FVector UknightGameplayAbility_MonsterAreaAttack::GetGroundUnder(const AActor& Target) const
{
	const ACharacter* const Character = Cast<ACharacter>(&Target);
	const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	const FVector Location = Target.GetActorLocation();
	FVector Ground = Capsule ? Location - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight()) : Location;
	if (UWorld* const World = GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightGroundTrack), false, GetAvatarActorFromActorInfo());
		Params.AddIgnoredActor(&Target);
		if (World->LineTraceSingleByObjectType(Hit, Location + FVector(0.f, 0.f, 200.f), Location - FVector(0.f, 0.f, 5000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			Ground = Hit.ImpactPoint;
		}
	}
	return Ground;
}

void UknightGameplayAbility_MonsterAreaAttack::UpdateGroundTrack(AknightMonsterCharacterBase& Monster, const AActor& Target, float DeltaTime)
{
	const FVector Feet = GetGroundUnder(Target);
	if (!bGroundTrackStarted || Elapsed < WindupTime)
	{
		// 불을 뿜기 전까지는 타깃 발밑(GroundTrackLeadIn이면 그만큼 몬스터 쪽)에 붙어 있다. 첫 불길은 그 자리에 떨어진다.
		GroundTrackPoint = Feet;
		if (GroundTrackLeadIn > 0.f)
		{
			const FVector Origin = Monster.GetActorLocation();
			const FVector ToFeet = FVector(Feet.X - Origin.X, Feet.Y - Origin.Y, 0.f);
			const float Distance = ToFeet.Size();
			const float StartDistance = FMath::Max(Distance - GroundTrackLeadIn, FMath::Min(Distance, GroundTrackMinStartDistance));
			if (Distance > UE_KINDA_SMALL_NUMBER)
			{
				GroundTrackPoint = FVector(Origin.X, Origin.Y, Feet.Z) + ToFeet / Distance * StartDistance;
			}
		}
		bGroundTrackStarted = true;
	}
	else
	{
		// 뿜는 동안에는 정해진 속도로만 따라간다. 달리기·구르기로 벗어날 수 있다.
		FVector Delta = Feet - GroundTrackPoint;
		Delta.Z = 0.f;
		const float Step = GroundTrackSpeed * DeltaTime;
		GroundTrackPoint += Delta.Size() <= Step ? Delta : Delta.GetSafeNormal() * Step;
		GroundTrackPoint.Z = Feet.Z;
	}

	// 이미 돌아간 입의 방향을 다시 읽어 보정량을 누적하지 않는다.
	const FTransform Aim = GetAimTransform(Monster);
	const FVector ToPoint = GroundTrackPoint - Aim.GetLocation();
	if (!ToPoint.IsNearlyZero())
	{
		const FRotator Direction = ToPoint.Rotation();
		if (!bGroundTrackPitchLocked)
		{
			GroundTrackPitch = FMath::Clamp(Direction.Pitch, knightMonsterAreaAttack::GroundTrackMinPitch, knightMonsterAreaAttack::GroundTrackMaxPitch);
		}
		if (ToPoint.SizeSquared2D() > UE_SMALL_NUMBER)
		{
			const float RelativeYaw = FRotator::NormalizeAxis(Direction.Yaw - Monster.GetActorRotation().Yaw);
			const float DesiredYaw = FMath::Clamp(RelativeYaw, -AimSweepMaxYaw, AimSweepMaxYaw);
			AimYaw = FMath::FInterpConstantTo(AimYaw, DesiredYaw, DeltaTime, AimSweepRate);
			// 고개로 닿지 않는 쪽(날고 있는 몸 밑이나 옆)이면 몸을 돌린다. 고개 한계의 절반 안에 들어오면 나머지는 고개가 맡는다.
			// 돌리지 않으면 불이 한계 각도에 걸려 타깃 옆 3~7 m에 떨어졌다(흑관 근접 실측).
			// 이동 컴포넌트의 TurnTowards는 제자리 기술 잠금 태그에 막히므로 공격이 직접 돌린다.
			if (GroundTrackBodyTurnRate > 0.f && FMath::Abs(RelativeYaw) > AimSweepMaxYaw * 0.5f)
			{
				const float Turn = FMath::Clamp(RelativeYaw - FMath::Sign(RelativeYaw) * AimSweepMaxYaw * 0.5f,
					-GroundTrackBodyTurnRate * DeltaTime, GroundTrackBodyTurnRate * DeltaTime);
				Monster.SetActorRotation(FRotator(0.f, Monster.GetActorRotation().Yaw + Turn, 0.f));
				// 몸이 돈 만큼 고개 각도에서 빼서, 고개가 같은 방향을 두 번 돌지 않게 한다.
				AimYaw = FMath::Clamp(AimYaw - Turn, -AimSweepMaxYaw, AimSweepMaxYaw);
			}
		}
	}

	UWorld* const World = GetWorld();
	if (AimSweepGroundFX && World && Elapsed >= WindupTime
		&& (LastGroundTrackFXPoint.IsZero() || FVector::Dist2D(GroundTrackPoint, LastGroundTrackFXPoint) >= GroundTrackFXStep))
	{
		LastGroundTrackFXPoint = GroundTrackPoint;
		const bool bCoolOnEnd = !GroundTrackFlameEmitters.IsEmpty();
		UNiagaraComponent* FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, AimSweepGroundFX, GroundTrackPoint,
			FRotator(0.f, Aim.Rotator().Yaw, 0.f), FVector(1.f), true, true, bCoolOnEnd ? ENCPoolMethod::None : ENCPoolMethod::AutoRelease);
		if (FX && bCoolOnEnd)
		{
			GroundTrackEffects.Add(FX);
		}
	}
}

void UknightGameplayAbility_MonsterAreaAttack::ApplyTickDamage(const FVector& Center, float Radius)
{
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	UAbilitySystemComponent* const SourceASC = GetAbilitySystemComponentFromActorInfo();
	if (!Avatar || !World || !SourceASC || !TickDamageEffect || Elapsed < NextTickDamageTime)
	{
		return;
	}
	NextTickDamageTime = Elapsed + TickDamageInterval;

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightTickDamage), false, Avatar);
	World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);
	// ActiveTime 내내 맞으면 한 번 맞히는 공격과 같은 피해가 되도록 나눠 준다.
	const float Share = TickDamageInterval / FMath::Max(ActiveTime, TickDamageInterval);
	const FVector CoverOrigin = GetAimTransform(*Avatar).TransformPosition(ConeOrigin);
	TSet<const AActor*> Done;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		APawn* const Pawn = Cast<APawn>(Overlap.GetActor());
		if (!Pawn || Done.Contains(Pawn) || !Pawn->IsPlayerControlled())
		{
			continue;
		}
		Done.Add(Pawn);
		UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		if (!TargetASC || TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead) || IsCoveredByCrystal(CoverOrigin, *Pawn))
		{
			continue;
		}
		FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
		Context.AddInstigator(Avatar, Avatar);
		Context.SetAbility(this);
		const FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(TickDamageEffect, GetAbilityLevel(), Context);
		if (!Spec.IsValid())
		{
			continue;
		}
		Spec.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, HitParams.BaseDamage * Share);
		Spec.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_MotionValue, HitParams.MotionValue);
		Spec.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, 0.f);
		SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data, TargetASC);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s tick damage on %s (%.1f base)."), *Avatar->GetName(), *GetName(), *Pawn->GetName(), HitParams.BaseDamage * Share);
	}
}

float UknightGameplayAbility_MonsterAreaAttack::GetAimSweepArcCenter(const AActor& Avatar) const
{
	if (!bHasAimSweepArcPoint)
	{
		return AimSweepArcCenter;
	}
	const FVector ToPoint = (AimSweepArcPoint - GetAimTransform(Avatar).TransformPosition(ConeOrigin)).GetSafeNormal2D();
	return ToPoint.IsNearlyZero() ? AimSweepArcCenter : ToPoint.Rotation().Yaw;
}

bool UknightGameplayAbility_MonsterAreaAttack::GetSprayHeadAim(const USkeletalMeshComponent& Mesh, FName& Socket, EAxis::Type& Axis,
	float& WorldYaw, TOptional<float>& WorldPitch) const
{
	if (!bAimSweeping)
	{
		return false;
	}
	if (bTrackGroundPoint)
	{
		const AActor* const Owner = Mesh.GetOwner();
		if (!bGroundTrackStarted || !bAimFromAreaSocket || !Owner || !Mesh.DoesSocketExist(AreaSocket))
		{
			return false;
		}
		Socket = AreaSocket;
		Axis = AimSocketAxis;
		WorldYaw = FRotator::NormalizeAxis(Owner->GetActorRotation().Yaw + AimYaw);
		WorldPitch = GroundTrackPitch;
		return true;
	}
	if (SprayEndPosition <= SprayStartPosition)
	{
		return false;
	}
	Socket = AreaSocket;
	Axis = AimSocketAxis;
	WorldYaw = GetSpraySweepYaw();
	FRotator Facing(0.f, WorldYaw, 0.f);
	if (AimSprayAtGround(&Mesh, Mesh.GetSocketLocation(Socket), Facing))
	{
		WorldPitch = Facing.Pitch;
	}
	return true;
}

float UknightGameplayAbility_MonsterAreaAttack::GetSpraySweepYaw() const
{
	const float Alpha = SprayStartClock >= 0.f && SprayDuration > UE_SMALL_NUMBER ? (Elapsed - SprayStartClock) / SprayDuration : 0.f;
	return AimSweepArcCenter + FMath::Lerp(AimSweepArcFrom, AimSweepArcTo, FMath::Clamp(Alpha, 0.f, 1.f));
}

void UknightGameplayAbility_MonsterAreaAttack::UpdateAimSweepArc(AknightMonsterCharacterBase& Monster, const AActor* Target, float DeltaTime)
{
	if (!bAimSweeping)
	{
		// 시작할 때 타깃이 있던 자리를 호의 가운데로 잡는다. 자리를 정해 두므로 그 뒤에 피한 타깃은 따라가지 않는다.
		const FVector ToTarget = Target ? (Target->GetActorLocation() - Monster.GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
		AimSweepArcCenter = ToTarget.IsNearlyZero() ? Monster.GetActorRotation().Yaw : ToTarget.Rotation().Yaw;
		bHasAimSweepArcPoint = Target != nullptr;
		AimSweepArcPoint = Target ? Target->GetActorLocation() : FVector::ZeroVector;
		const USkeletalMeshComponent* const Mesh = Monster.GetMesh();
		const FVector Mouth = Mesh && !AreaSocket.IsNone() && Mesh->DoesSocketExist(AreaSocket) ? Mesh->GetSocketLocation(AreaSocket)
			: Monster.GetActorTransform().TransformPosition(ConeOrigin);
		AimSweepArcRadius = FMath::Max(FVector::Dist2D(Monster.GetActorLocation(), AimSweepArcPoint),
			FVector::Dist2D(Monster.GetActorLocation(), Mouth) + SprayMinGroundReach);
		if (Target && SprayInnerSafeInset > 0.f && SprayEndPosition > SprayStartPosition && !bCounterSweepApplied)
		{
			// 몬스터가 움직여도 이미 나간 불길과 직격이 같은 경계를 쓰도록 조준 시점에 고정한다.
			const FVector Origin = Monster.GetActorLocation();
			SprayInnerBoundary = {Origin, FMath::Max(0.0, AimSweepArcRadius - SprayInnerSafeInset)};
		}
		if (bCounterSweepApplied)
		{
			StopStartTurn();
			UE_LOG(LogknightAI, Log, TEXT("%s: counter sweep locked, lead %.3f s, arc %.1f -> %.1f, half width %.1f."),
				*Monster.GetName(), (WindupTime - Elapsed) / FMath::Max(Monster.CustomTimeDilation, 0.01f),
				AimSweepArcFrom, AimSweepArcTo, CounterFollowupConeHalfAngle);
		}
	}
	const float Alpha = ActiveTime > 0.f ? FMath::Clamp((Elapsed - WindupTime) / ActiveTime, 0.f, 1.f) : 1.f;
	if (SprayEndPosition > SprayStartPosition)
	{
		// 목 회전은 애니 노드에서 현재 프레임의 입 방향을 기준으로 계산한다.
		return;
	}
	const float WantYaw = GetAimSweepArcCenter(Monster) + FMath::Lerp(AimSweepArcFrom, AimSweepArcTo, Alpha);
	// 지금 실제로 보는 방향(소켓, 없으면 몸 정면 + 고개 각도)과의 차이만큼 고개를 더 돌린다. 애니가 몸을 돌려도 따라잡는다.
	float CurrentYaw = Monster.GetActorRotation().Yaw + AimYaw;
	if (bAimFromAreaSocket)
	{
		CurrentYaw = GetAimTransform(Monster).Rotator().Yaw;
	}
	const float Error = FMath::FindDeltaAngleDegrees(CurrentYaw, WantYaw);
	AimYaw = FMath::Clamp(AimYaw + Error * FMath::Min(1.f, 8.f * DeltaTime), -AimSweepMaxYaw, AimSweepMaxYaw);
}

void UknightGameplayAbility_MonsterAreaAttack::RegisterAimGroundEffect(UNiagaraComponent* FX)
{
	if (FX)
	{
		GroundTrackEffects.Add(FX);
	}
}

void UknightGameplayAbility_MonsterAreaAttack::StopAimSweep()
{
	for (const TWeakObjectPtr<UNiagaraComponent>& Entry : GroundTrackEffects)
	{
		if (UNiagaraComponent* FX = Entry.Get())
		{
			for (FName Flame : GroundTrackFlameEmitters)
			{
				FX->SetEmitterEnable(Flame, false);
			}
			for (FName Flame : AimSweepFlameEmitters)
			{
				FX->SetEmitterEnable(Flame, false);
			}
			// 이미 떠오른 불꽃도 원래 소멸 곡선을 따라 빠르게 식힌다.
			FX->SetCustomTimeDilation(3.f);
		}
	}
	GroundTrackEffects.Reset();
	if (!bAimSweeping)
	{
		return;
	}
	bAimSweeping = false;
	if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		Monster->ClearHeadAimYaw();
	}
}

void UknightGameplayAbility_MonsterAreaAttack::SpawnAimGroundFX()
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!Avatar || !World)
	{
		return;
	}
	// 몸이 아니라 고개 방향 앞 바닥(판정과 같은 방향). 바닥을 못 찾으면(낭떠러지) 남기지 않는다.
	const FRotator Facing(0.f, GetAimTransform(*Avatar).Rotator().Yaw, 0.f);
	const FVector Source = Avatar->GetActorLocation() + Facing.Vector() * AimSweepGroundFXDistance;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightAimGroundFX), false, Avatar);
	if (World->LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, 3000.f), Source - FVector(0.f, 0.f, 3000.f),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		const bool bCoolOnEnd = !AimSweepFlameEmitters.IsEmpty();
		UNiagaraComponent* const FX = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, AimSweepGroundFX, Hit.ImpactPoint, Facing,
			FVector(1.f), true, true, bCoolOnEnd ? ENCPoolMethod::None : ENCPoolMethod::AutoRelease);
		if (FX && bCoolOnEnd)
		{
			GroundTrackEffects.Add(FX);
		}
	}
}

#if WITH_EDITOR
EDataValidationResult UknightGameplayAbility_MonsterAreaAttack::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);
	if (bUseMontageImpactTiming && (!Montage || (Impacts.IsEmpty() ? WindupTime + ActiveTime : Impacts.Last().Time) > Montage->GetPlayLength()))
	{
		Context.AddError(LOCTEXT("InvalidMontageImpactTime", "Montage impact timing needs a montage that covers the damage window."));
		Result = EDataValidationResult::Invalid;
	}
	for (int32 Index = 0; Index < Impacts.Num(); ++Index)
	{
		if (Impacts[Index].Socket.IsNone())
		{
			Context.AddError(FText::Format(LOCTEXT("EmptyImpactSocket", "Impacts[{0}] has no socket."), Index));
			Result = EDataValidationResult::Invalid;
		}
		if (Index > 0 && Impacts[Index].Time < Impacts[Index - 1].Time)
		{
			Context.AddError(FText::Format(LOCTEXT("ImpactOrder", "Impacts[{0}] comes before Impacts[{1}]. Keep impacts in time order."), Index, Index - 1));
			Result = EDataValidationResult::Invalid;
		}
	}
	if (LungeMaxDistance > 0.f && LungeEndTime <= LungeStartTime)
	{
		Context.AddError(LOCTEXT("LungeTime", "LungeEndTime must be after LungeStartTime."));
		Result = EDataValidationResult::Invalid;
	}
	return Result;
}
#endif

#undef LOCTEXT_NAMESPACE

float UknightGameplayAbility_MonsterAreaAttack::GetRootMotionFitTime() const
{
	// 판정은 WindupTime(실제 초)에 난다. 그때의 몽타주 위치에서 남은 루트모션을 맞춘다.
	return Montage ? UknightAnimNotifyState_PlayRate::GetMontagePosition(*Montage, WindupTime) : WindupTime;
}

bool UknightGameplayAbility_MonsterAreaAttack::GetParryTell(FknightParryTellTarget& Out) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh || RecoveryStart >= 0.f)
	{
		return false;
	}
	if (bTraceBeforeImpacts)
	{
		// 패링할 수 있는 건 내려오는 팔뿐이다. 판정 구간이 지나면(충격파만 남으면) 예고를 끈다.
		return Montage && UknightGameplayAbility_MonsterMeleeAttack::GetTraceParryTell(*Character, *Montage, 1.f, Out);
	}
	if (Impacts.IsEmpty())
	{
		const FName Socket = !Warning.Socket.IsNone() ? Warning.Socket : AreaSocket;
		if (Socket.IsNone() || Elapsed >= WindupTime)
		{
			return false;
		}
		Out.Parts.Add({ Mesh, Socket });
		Out.SecondsToHit = WindupTime - Elapsed;
		return true;
	}
	// 같은 순간에 닿는 판정(두 앞발)은 함께 달아오른다.
	const FknightMonsterAreaImpact* const Next = Impacts.FindByPredicate([this](const FknightMonsterAreaImpact& Impact) { return Impact.Time > Elapsed; });
	if (!Next)
	{
		return false;
	}
	for (const FknightMonsterAreaImpact& Impact : Impacts)
	{
		if (!Impact.Socket.IsNone() && FMath::IsNearlyEqual(Impact.Time, Next->Time, 0.05f)
			&& !Out.Parts.ContainsByPredicate([&](const FknightParryTellPart& Part) { return Part.Socket == Impact.Socket; }))
		{
			Out.Parts.Add({ Mesh, Impact.Socket });
		}
	}
	Out.SecondsToHit = Next->Time - Elapsed;
	return !Out.Parts.IsEmpty();
}
