#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterChargeRam.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightChargeRam
{
	constexpr float AimInterval = 1.f / 30.f;
}

void UknightGameplayAbility_MonsterChargeRam::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	bDashing = false;
	bFinished = false;
	DashForce = nullptr;
	DashTimer = nullptr;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive())
	{
		return;
	}
	SetHeadDown(true);

	// 발을 구르는 동안 타깃을 따라 몸을 돌린다. 돌진 방향이 이 동안 보인다.
	UAbilityTask_Repeat* const Aim = UAbilityTask_Repeat::RepeatAction(this, knightChargeRam::AimInterval, FMath::CeilToInt(PawSeconds / knightChargeRam::AimInterval));
	Aim->OnPerformAction.AddDynamic(this, &ThisClass::UpdatePaw);
	Aim->ReadyForActivation();

	UAbilityTask_WaitDelay* const Paw = UAbilityTask_WaitDelay::WaitDelay(this, PawSeconds);
	Paw->OnFinish.AddDynamic(this, &ThisClass::StartDash);
	Paw->ReadyForActivation();

	// 부모도 같은 이벤트로 피해를 준다. 여기서는 돌진을 멈추는 데만 쓴다.
	UAbilityTask_WaitGameplayEvent* const Contact = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, knightGameplayTags::Event_Melee_Hit, nullptr, false, true);
	Contact->EventReceived.AddDynamic(this, &ThisClass::HandleContact);
	Contact->ReadyForActivation();
}

void UknightGameplayAbility_MonsterChargeRam::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	SetHeadDown(false);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterChargeRam::UpdatePaw(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Target || bDashing)
	{
		return;
	}
	const float Desired = static_cast<float>((Target->GetActorLocation() - Monster->GetActorLocation()).Rotation().Yaw);
	const float Current = static_cast<float>(Monster->GetActorRotation().Yaw);
	const float Step = PawTurnRate * knightChargeRam::AimInterval * FMath::Max(Monster->CustomTimeDilation, 0.f);
	const float Delta = FMath::Clamp(FMath::FindDeltaAngleDegrees(Current, Desired), -Step, Step);
	Monster->SetActorRotation(FRotator(0.f, Current + Delta, 0.f));
}

void UknightGameplayAbility_MonsterChargeRam::StartDash()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Monster || bFinished)
	{
		return;
	}
	// 출발할 때 한 번만 방향을 정한다. 달리는 중에 꺾으면 옆으로 피해도 따라와서 피할 타이밍이 사라진다.
	const FVector ToTarget = Target ? Target->GetActorLocation() - Monster->GetActorLocation() : Monster->GetActorForwardVector() * MinDashDistance;
	ChargeDirection = ToTarget.GetSafeNormal2D();
	if (ChargeDirection.IsNearlyZero())
	{
		ChargeDirection = Monster->GetActorForwardVector().GetSafeNormal2D();
	}
	Monster->SetActorRotation(ChargeDirection.Rotation());

	const float Distance = FMath::Clamp(static_cast<float>(ToTarget.Size2D()) + OvershootDistance, MinDashDistance, MaxDashDistance);
	const float Duration = Distance / DashSpeed;
	bDashing = true;
	JumpToSection(DashSection, DashPlayRate);
	DashForce = ApplyForce(TEXT("ChargeDash"), Distance, Duration);
	DashTimer = UAbilityTask_WaitDelay::WaitDelay(this, Duration);
	DashTimer->OnFinish.AddDynamic(this, &ThisClass::StartBrake);
	DashTimer->ReadyForActivation();
	UE_LOG(LogknightAI, Log, TEXT("%s: %s dash %.0f cm over %.2f s."), *Monster->GetName(), *GetName(), Distance, Duration);
}

void UknightGameplayAbility_MonsterChargeRam::HandleContact(FGameplayEventData Payload)
{
	if (!bDashing || bFinished)
	{
		return;
	}
	bFinished = true;
	bDashing = false;
	if (DashForce)
	{
		DashForce->EndTask();
		DashForce = nullptr;
	}
	if (DashTimer)
	{
		DashTimer->EndTask();
		DashTimer = nullptr;
	}
	JumpToSection(ImpactSection, 1.f);
	if (ImpactPushDistance > 0.f)
	{
		ApplyForce(TEXT("ChargeImpact"), ImpactPushDistance, 0.15f);
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: %s rammed the target."), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetName());
}

void UknightGameplayAbility_MonsterChargeRam::StartBrake()
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	bDashing = false;
	DashForce = nullptr;
	DashTimer = nullptr;
	SetHeadDown(false);
	JumpToSection(BrakeSection, 1.f);
	if (BrakeDistance > 0.f)
	{
		ApplyForce(TEXT("ChargeBrake"), BrakeDistance, BrakeTime);
	}
}

void UknightGameplayAbility_MonsterChargeRam::JumpToSection(FName Section, float Rate) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UAnimInstance* const AnimInstance = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance && Montage && AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_JumpToSection(Section, Montage);
		AnimInstance->Montage_SetPlayRate(Montage, PlayRate * Rate);
		// 돌진은 끝날 때까지 반복하고, 부딪힘·급정거는 한 번 재생하고 끝낸다(몽타주에는 반복 구간을 하나만 둘 수 있다).
		AnimInstance->Montage_SetNextSection(Section, Section == DashSection ? DashSection : NAME_None, Montage);
	}
}

UAbilityTask_ApplyRootMotionConstantForce* UknightGameplayAbility_MonsterChargeRam::ApplyForce(FName Name, float Distance, float Duration)
{
	UAbilityTask_ApplyRootMotionConstantForce* const Task = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, Name, ChargeDirection, Distance / Duration, Duration, false, nullptr,
		ERootMotionFinishVelocityMode::ClampVelocity, FVector::ZeroVector, 0.f, false);
	Task->ReadyForActivation();
	return Task;
}

void UknightGameplayAbility_MonsterChargeRam::SetHeadDown(bool bDown) const
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster || FMath::IsNearlyZero(HeadDownPitch))
	{
		return;
	}
	if (bDown)
	{
		Monster->SetHeadAimYaw(0.f, HeadDownPitch);
	}
	else
	{
		Monster->ClearHeadAimYaw();
	}
}
