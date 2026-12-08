#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBackHop.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

UknightGameplayAbility_MonsterBackHop::UknightGameplayAbility_MonsterBackHop(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Monster_Reacting);
}

bool UknightGameplayAbility_MonsterBackHop::CanHopWithClearance(const AknightMonsterCharacterBase& Monster, const float MinClearDistance) const
{
	float ClearDistance = 0.f;
	ChooseDirection(Monster, ClearDistance);
	return ClearDistance >= MinClearDistance;
}

FVector UknightGameplayAbility_MonsterBackHop::ChooseDirection(const AknightMonsterCharacterBase& Monster, float& OutDistance) const
{
	const UWorld* const World = Monster.GetWorld();
	const UCapsuleComponent* const Capsule = Monster.GetCapsuleComponent();
	const FVector Here = Monster.GetActorLocation();
	const AActor* const Target = Monster.GetTargetingComponent() ? Monster.GetTargetingComponent()->GetCurrentTarget() : nullptr;
	const FVector Away = Target ? (Here - Target->GetActorLocation()).GetSafeNormal2D() : -Monster.GetActorForwardVector().GetSafeNormal2D();
	if (!World || !Capsule || Away.IsNearlyZero())
	{
		OutDistance = 0.f;
		return Away.IsNearlyZero() ? -Monster.GetActorForwardVector().GetSafeNormal2D() : Away;
	}

	// 터널 벽에 등을 대고 있으면 똑바로 뒤가 막힌다. 비스듬한 쪽을 차례로 보고 가장 멀리 갈 수 있는 곳으로 뛴다.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MonsterBackHop), false, &Monster);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight() * .8f);
	static constexpr float Angles[] = { 0.f, 35.f, -35.f, 70.f, -70.f };
	FVector Best = Away;
	OutDistance = 0.f;
	for (const float Angle : Angles)
	{
		const FVector Direction = Away.RotateAngleAxis(Angle, FVector::UpVector);
		FHitResult Hit;
		// 바닥에 걸리지 않게 살짝 들어 올려 쓴다.
		const FVector Start = Here + FVector(0, 0, 20);
		const bool bBlocked = World->SweepSingleByProfile(Hit, Start, Start + Direction * HopDistance, FQuat::Identity,
			Capsule->GetCollisionProfileName(), Shape, Query);
		const float Clear = bBlocked ? FMath::Max(0.f, Hit.Distance - 10.f) : HopDistance;
		if (Clear > OutDistance + 1.f)
		{
			OutDistance = Clear;
			Best = Direction;
		}
		if (Clear >= HopDistance * .8f)
		{
			break;
		}
	}
	return Best;
}

float UknightGameplayAbility_MonsterBackHop::GetDesiredAirTurnYaw(const AknightMonsterCharacterBase& Monster) const
{
	if (const AActor* const Target = Monster.GetTargetingComponent() ? Monster.GetTargetingComponent()->GetCurrentTarget() : nullptr)
	{
		const FVector ToTarget = (Target->GetActorLocation() - Monster.GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			return ToTarget.Rotation().Yaw;
		}
	}
	return (-HopDirection).GetSafeNormal2D().Rotation().Yaw;
}

void UknightGameplayAbility_MonsterBackHop::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	auto* Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster || !Montage || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	HopDirection = ChooseDirection(*Monster, HopLength);
	// 웅크리는 지상 구간 동안은 서 있던 발 방향을 그대로 유지하고, 발이 뜬 뒤 StartPush에서 공중 회전을 시작한다.
	StartYaw = Monster->GetActorRotation().Yaw;
	AirTurnDelta = 0.f;
	AirTurnStartTime = 0.0;
	bAirTurning = false;

	// 몽타주는 제자리 점프다. 이동은 힘으로만 한다.
	if (UAnimInstance* const AnimInstance = Monster->GetMesh() ? Monster->GetMesh()->GetAnimInstance() : nullptr)
	{
		SavedRootMotionMode = static_cast<uint8>(AnimInstance->RootMotionMode.GetValue());
		AnimInstance->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
		bIgnoringRootMotion = true;
	}

	UAbilityTask_PlayMontageAndWait* const Play = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage);
	Play->OnCompleted.AddDynamic(this, &ThisClass::HandleMontageEnded);
	Play->OnBlendOut.AddDynamic(this, &ThisClass::HandleMontageEnded);
	Play->OnInterrupted.AddDynamic(this, &ThisClass::HandleMontageEnded);
	Play->OnCancelled.AddDynamic(this, &ThisClass::HandleMontageEnded);
	Play->ReadyForActivation();

	UAbilityTask_WaitDelay* const Takeoff = UAbilityTask_WaitDelay::WaitDelay(this, TakeoffTime);
	Takeoff->OnFinish.AddDynamic(this, &ThisClass::StartPush);
	Takeoff->ReadyForActivation();
	UE_LOG(LogknightAI, Log, TEXT("%s: back hop %.0f cm toward %s (start yaw %.1f)."),
		*Monster->GetName(), HopLength, *HopDirection.ToCompactString(), StartYaw);
}

void UknightGameplayAbility_MonsterBackHop::StartPush()
{
	if (HopLength > 1.f)
	{
		UAbilityTask_ApplyRootMotionConstantForce* const Push = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
			this, TEXT("BackHop"), HopDirection, HopLength / AirTime, AirTime, false, nullptr,
			ERootMotionFinishVelocityMode::SetVelocity, FVector::ZeroVector, 0.f, false);
		Push->ReadyForActivation();
	}

	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!Monster || !World)
	{
		return;
	}

	StartYaw = Monster->GetActorRotation().Yaw;
	AirTurnDelta = FRotator::NormalizeAxis(GetDesiredAirTurnYaw(*Monster) - StartYaw);
	AirTurnStartTime = World->GetTimeSeconds();
	bAirTurning = true;
	World->GetTimerManager().SetTimer(AirTurnTimer, this, &ThisClass::UpdateAirTurn, 1.f / 60.f, true);
}

void UknightGameplayAbility_MonsterBackHop::UpdateAirTurn()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	const UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
	if (!Monster || !World || !bAirTurning || Monster->IsDead()
		|| (ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Reacting)))
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(AirTurnTimer);
		}
		bAirTurning = false;
		return;
	}

	const float LiveDesiredYaw = GetDesiredAirTurnYaw(*Monster);
	const float LiveAdjust = FRotator::NormalizeAxis(LiveDesiredYaw - (StartYaw + AirTurnDelta));
	AirTurnDelta = FMath::Clamp(AirTurnDelta + LiveAdjust, -220.f, 220.f);

	const float Alpha = FMath::Clamp(static_cast<float>((World->GetTimeSeconds() - AirTurnStartTime) / FMath::Max(AirTime, 0.05f)), 0.f, 1.f);
	const float SmoothAlpha = FMath::SmoothStep(0.f, 1.f, Alpha);
	const float CurrentYaw = FRotator::NormalizeAxis(StartYaw + AirTurnDelta * SmoothAlpha);
	Monster->SetActorRotation(FRotator(0.f, CurrentYaw, 0.f));

	if (Alpha >= 1.f)
	{
		World->GetTimerManager().ClearTimer(AirTurnTimer);
		bAirTurning = false;
	}
}

void UknightGameplayAbility_MonsterBackHop::HandleMontageEnded()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UknightGameplayAbility_MonsterBackHop::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AirTurnTimer);
	}
	if (!bWasCancelled && bAirTurning)
	{
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
			Monster && !Monster->IsDead())
		{
			Monster->SetActorRotation(FRotator(0.f, FRotator::NormalizeAxis(StartYaw + AirTurnDelta), 0.f));
		}
	}
	bAirTurning = false;

	if (bIgnoringRootMotion)
	{
		bIgnoringRootMotion = false;
		const auto* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
		if (UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr)
		{
			AnimInstance->SetRootMotionMode(static_cast<ERootMotionMode::Type>(SavedRootMotionMode));
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
