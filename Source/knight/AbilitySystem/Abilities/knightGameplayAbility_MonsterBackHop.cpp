#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBackHop.h"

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
#include "knight.h"

UknightGameplayAbility_MonsterBackHop::UknightGameplayAbility_MonsterBackHop(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Monster_Reacting);
}

FVector UknightGameplayAbility_MonsterBackHop::ChooseDirection(float& OutDistance) const
{
	const auto* Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const AActor* Target = Monster && Monster->GetTargetingComponent() ? Monster->GetTargetingComponent()->GetCurrentTarget() : nullptr;
	const FVector Here = Monster->GetActorLocation();
	const FVector Away = Target ? (Here - Target->GetActorLocation()).GetSafeNormal2D() : -Monster->GetActorForwardVector().GetSafeNormal2D();

	// 터널 벽에 등을 대고 있으면 똑바로 뒤가 막힌다. 비스듬한 쪽을 차례로 보고 가장 멀리 갈 수 있는 곳으로 뛴다.
	const UCapsuleComponent* Capsule = Monster->GetCapsuleComponent();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MonsterBackHop), false, Monster);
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
		const bool bBlocked = Monster->GetWorld()->SweepSingleByProfile(Hit, Start, Start + Direction * HopDistance, FQuat::Identity,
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

	HopDirection = ChooseDirection(HopLength);
	// 뛰는 내내 타깃을 바라본다(뒤로 뛰는 방향의 반대).
	Monster->SetActorRotation((-HopDirection).Rotation());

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
	UE_LOG(LogknightAI, Log, TEXT("%s: back hop %.0f cm toward %s."), *Monster->GetName(), HopLength, *HopDirection.ToCompactString());
}

void UknightGameplayAbility_MonsterBackHop::StartPush()
{
	if (HopLength <= 1.f)
	{
		return;
	}
	UAbilityTask_ApplyRootMotionConstantForce* const Push = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, TEXT("BackHop"), HopDirection, HopLength / AirTime, AirTime, false, nullptr,
		ERootMotionFinishVelocityMode::SetVelocity, FVector::ZeroVector, 0.f, false);
	Push->ReadyForActivation();
}

void UknightGameplayAbility_MonsterBackHop::HandleMontageEnded()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UknightGameplayAbility_MonsterBackHop::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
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
