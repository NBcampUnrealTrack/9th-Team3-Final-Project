#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterProjectileAttack.h"

#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterSonicProjectile.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "Sound/SoundBase.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightMonsterProjectile
{
	constexpr float TickInterval = 1.f / 30.f;
	constexpr int32 MaxTicks = 100000;
}

UknightGameplayAbility_MonsterProjectileAttack::UknightGameplayAbility_MonsterProjectileAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Selection.MinRange = 800.f;
	Selection.MaxRange = 3000.f;
	Selection.MaxAngle = 180.f;
	HitParams.bParryBuildsPoise = false;
}

void UknightGameplayAbility_MonsterProjectileAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bEnraged = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	bStartedEnraged = bEnraged;
	bAimLocked = false;
	bAimHoldApplied = false;
	bAimingTagApplied = !AimLockLeadTimes.IsEmpty() || !EnragedAimLockLeadTimes.IsEmpty();
	if (bAimingTagApplied)
	{
		GetAbilitySystemComponentFromActorInfo()->AddLooseGameplayTag(knightGameplayTags::State_Monster_Aiming);
	}
	ShotsLeft = FMath::Max(1, bEnraged ? EnragedShotCount : ShotCount);
	ProjectilesPerShot = bEnraged ? FMath::Max(1, EnragedProjectilesPerShot) : 1;
	ShotEffect = bEnraged && EnragedProjectileEffect ? EnragedProjectileEffect.Get() : ProjectileEffect.Get();
	Elapsed = 0.f;
	bRecovering = false;
	bAuraSuspended = false;
	bRecoveryHoldApplied = false;
	RecoveryEndsAt = 0.0;
	NextShotTime = FireTime;
	EndTime = FireTime + (ShotsLeft - 1) * ShotInterval + RecoveryTime;
	ShotIndex = 0;
	if (!ShotTimes.IsEmpty())
	{
		ShotsLeft = ShotTimes.Num();
		NextShotTime = ShotTimes[0];
		EndTime = ShotTimes.Last() + RecoveryTime;
	}
	// 몸을 다 돌린 뒤에 발사 모션을 시작하면 돌기 전 대기 동안은 시간을 세지 않는다(HandleTick).
	bWaitingForTurn = bStartAfterTurn && IsStartTurning();
	if (!bWaitingForTurn)
	{
		BeginShots();
	}
	UAbilityTask_Repeat* const Task = UAbilityTask_Repeat::RepeatAction(this, knightMonsterProjectile::TickInterval, knightMonsterProjectile::MaxTicks);
	Task->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask = Task;
	Task->ReadyForActivation();
}

void UknightGameplayAbility_MonsterProjectileAttack::BeginShots()
{
	bWaitingForTurn = false;
	if (AuraResumeAfterLastShot > 0.f)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			Monster->SuspendEnragedAura((EndTime - RecoveryTime) / FMath::Max(Monster->CustomTimeDilation, 0.01f)
				+ AuraResumeAfterLastShot, 1.f);
			bAuraSuspended = true;
		}
	}
	// 예고(Warning 또는 분노 중 패링 불가)는 첫 발까지.
	StartAttackWarning(NextShotTime);

	if (Montage)
	{
		UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
		MontageTask->ReadyForActivation();
	}
}

void UknightGameplayAbility_MonsterProjectileAttack::HandleTick(int32 ActionNumber)
{
	if (bWaitingForTurn)
	{
		if (IsStartTurning())
		{
			return;
		}
		BeginShots();
	}
	Elapsed += GetMonsterTimeStep(knightMonsterProjectile::TickInterval);
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (ShotsLeft > 0 && Target && !bAimLocked)
	{
		if (UknightMonsterMovementComponent* const Movement = Monster->GetMonsterMovementComponent())
		{
			Movement->TurnTowards(Target->GetActorLocation(), GetMonsterTimeStep(knightMonsterProjectile::TickInterval), AimTurnRate, 2.f);
		}
		const TArray<float>& Leads = bStartedEnraged ? EnragedAimLockLeadTimes : AimLockLeadTimes;
		if (Leads.IsValidIndex(ShotIndex) && Leads[ShotIndex] > 0.f
			&& Elapsed >= NextShotTime - Leads[ShotIndex] * FMath::Max(Monster->CustomTimeDilation, 0.01f))
		{
			LockedAim = Target->GetActorLocation();
			bAimLocked = true;
			Monster->GetAbilitySystemComponent()->AddLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
			bAimHoldApplied = true;
			if (AAIController* const Controller = Cast<AAIController>(Monster->GetController()))
			{
				Controller->StopMovement();
			}
			Monster->GetMonsterMovementComponent()->StopMovementImmediately();
			StartAttackWarning(FMath::Max(0.f, NextShotTime - Elapsed));
			UE_LOG(LogknightAI, Log, TEXT("%s: breath aim locked shot %d, lead %.3f s."), *Monster->GetName(), ShotIndex + 1,
				(NextShotTime - Elapsed) / FMath::Max(Monster->CustomTimeDilation, 0.01f));
		}
	}
	while (ShotsLeft > 0 && Elapsed >= NextShotTime)
	{
		Fire();
		ReleaseAimHold();
		bAimLocked = false;
		--ShotsLeft;
		++ShotIndex;
		NextShotTime = ShotTimes.IsValidIndex(ShotIndex) ? ShotTimes[ShotIndex] : NextShotTime + ShotInterval;
	}
	if (ShotsLeft == 0 && !bRecovering)
	{
		bRecovering = true;
		RecoveryEndsAt = GetWorld()->GetTimeSeconds() + RecoveryTime;
		if (bHoldPositionDuringRecovery && Monster)
		{
			Monster->GetAbilitySystemComponent()->AddLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
			bRecoveryHoldApplied = true;
			if (AAIController* const Controller = Cast<AAIController>(Monster->GetController()))
			{
				Controller->StopMovement();
			}
			Monster->GetMonsterMovementComponent()->StopMovementImmediately();
		}
		if (RecoveryMontage)
		{
			const float Rate = bWorldTimeRecovery && Monster ? 1.f / FMath::Max(Monster->CustomTimeDilation, 0.01f) : 1.f;
			UAbilityTask_PlayMontageAndWait* const Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
				this, TEXT("Recovery"), RecoveryMontage, Rate);
			Task->ReadyForActivation();
		}
		if ((bSuspendAuraDuringRecovery || AuraResumeAfterLastShot > 0.f) && Monster)
		{
			const float Duration = AuraResumeAfterLastShot > 0.f ? AuraResumeAfterLastShot
				: (bWorldTimeRecovery ? RecoveryTime : RecoveryTime / FMath::Max(Monster->CustomTimeDilation, 0.01f));
			Monster->SuspendEnragedAura(Duration, AuraResumeAfterLastShot > 0.f ? 1.f : 0.9f);
			bAuraSuspended = true;
		}
	}
	const bool bFinished = bWorldTimeRecovery && bRecovering
		? GetWorld()->GetTimeSeconds() >= RecoveryEndsAt : Elapsed >= EndTime;
	if (bFinished)
	{
		if (TickTask.IsValid())
		{
			TickTask->EndTask();
		}
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterProjectileAttack::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	ReleaseAimHold();
	if (bAimingTagApplied)
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Aiming);
		}
		bAimingTagApplied = false;
	}
	if (bRecoveryHoldApplied)
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		}
		bRecoveryHoldApplied = false;
	}
	if (bAuraSuspended)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			if (bWasCancelled || AuraResumeAfterLastShot <= 0.f)
			{
				Monster->ResumeEnragedAura();
			}
		}
		bAuraSuspended = false;
	}
	if (!bWasCancelled && bRecovering && NextAttackMinimumPreparation > 0.f)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
		{
			Monster->SetNextAttackMinimumPreparation(NextAttackMinimumPreparation);
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterProjectileAttack::ReleaseAimHold()
{
	if (bAimHoldApplied)
	{
		if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
		{
			ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_HoldPosition);
		}
		bAimHoldApplied = false;
	}
}

FknightMeleeHitParams UknightGameplayAbility_MonsterProjectileAttack::ResolveShotHitParams(bool bEnraged) const
{
	FknightMeleeHitParams Resolved = HitParams;
	if (bEnraged && EnragedMaxFlinchDuration > 0.f)
	{
		Resolved.MaxFlinchDuration = EnragedMaxFlinchDuration;
	}
	return Resolved;
}

void UknightGameplayAbility_MonsterProjectileAttack::Fire()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Monster || !World)
	{
		return;
	}
	USkeletalMeshComponent* const Mesh = Monster->GetMesh();
	const FVector Anchor = Mesh && Mesh->DoesSocketExist(MuzzleSocket) ? Mesh->GetSocketLocation(MuzzleSocket) : Monster->GetActorLocation();
	const FVector Muzzle = Anchor + Monster->GetActorQuat().RotateVector(MuzzleOffset);

	// 쏘는 순간의 타깃 몸통(캡슐 중심)을 겨눈다. 타깃이 없으면 정면 아래로 쏜다.
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	const FVector Aim = bAimLocked ? LockedAim : (Target ? Target->GetActorLocation()
		: Muzzle + Monster->GetActorForwardVector() * 1000.f - FVector(0.f, 0.f, 500.f));
	FVector ToAim = Aim - Muzzle;
	if ((Target || bAimLocked) && AimMaxYaw < 180.f)
	{
		// 몸이 타깃을 다 따라가지 못했으면 몸 정면에서 AimMaxYaw까지만 꺾는다. 높낮이는 그대로 겨눈다.
		const float AimYaw = FMath::FindDeltaAngleDegrees(Monster->GetActorRotation().Yaw, ToAim.Rotation().Yaw);
		ToAim = ToAim.RotateAngleAxis(FMath::Clamp(AimYaw, -AimMaxYaw, AimMaxYaw) - AimYaw, FVector::UpVector);
	}

	FActorSpawnParameters Params;
	Params.Owner = Monster;
	Params.Instigator = Monster;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FknightMeleeHitParams ShotHitParams = ResolveShotHitParams(bStartedEnraged);
	for (int32 Index = 0; Index < ProjectilesPerShot; ++Index)
	{
		// 가운데가 타깃을 겨누고 나머지는 수평으로 EnragedSpreadAngle 안에 고르게 벌린다.
		const float Yaw = ProjectilesPerShot > 1 ? EnragedSpreadAngle * (static_cast<float>(Index) / (ProjectilesPerShot - 1) - 0.5f) : 0.f;
		const FVector Direction = ToAim.RotateAngleAxis(Yaw, FVector::UpVector);
		AknightMonsterSonicProjectile* const Projectile = World->SpawnActor<AknightMonsterSonicProjectile>(Muzzle, Direction.Rotation(), Params);
		if (Projectile)
		{
			Projectile->SetDeafenTime(DeafenTime);
			Projectile->SetHitTargetEffect(HitTargetEffect);
			Projectile->SetImpactEffects(ImpactEffects);
			Projectile->SetGuardReaction(GuardReaction);
			const bool bOuterProjectile = bStartedEnraged && ProjectilesPerShot > 2 && (Index == 0 || Index == ProjectilesPerShot - 1);
			const float Radius = bOuterProjectile && EnragedOuterProjectileRadius > 0.f
				? FMath::Min(EnragedOuterProjectileRadius, ProjectileRadius) : ProjectileRadius;
			Projectile->Launch(Monster, ShotHitParams, Direction, ProjectileSpeed, Radius, MaxDistance, ShotEffect, ReflectionPoise, MuzzleSocket);
		}
	}
	if (FireSound && Mesh)
	{
		UGameplayStatics::SpawnSoundAttached(FireSound, Mesh, MuzzleSocket);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: %s fires (%.0f cm to target, %.0f deg off it)."), *GetNameSafe(Monster), *GetName(), FVector::Dist(Muzzle, Aim),
		FMath::Abs(FMath::FindDeltaAngleDegrees((Aim - Muzzle).Rotation().Yaw, ToAim.Rotation().Yaw)));
}
