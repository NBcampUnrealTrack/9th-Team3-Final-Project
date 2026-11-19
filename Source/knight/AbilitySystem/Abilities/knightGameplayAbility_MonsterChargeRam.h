#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"
#include "knightGameplayAbility_MonsterChargeRam.generated.h"

class UAbilityTask_ApplyRootMotionConstantForce;
class UAbilityTask_WaitDelay;

/**
 * 뿔을 겨누고 발을 구른 뒤 곧게 돌진하는 공격(황소 돌진).
 *
 * 몽타주 구간: 발 구르기(Paw, 반복) → 돌진(Dash, 반복, 판정 노티파이) → 부딪힘(Impact) 또는 급정거(Brake).
 * 1. 발 구르기: PawSeconds 동안 타깃 쪽으로 몸을 돌리며 고개를 숙여 뿔을 겨눈다(돌진 방향 예고).
 * 2. 돌진: 시작할 때 방향을 한 번 정하고 꺾지 않는다. 타깃 거리 + OvershootDistance만큼 DashSpeed로 달린다(달리기 애니를 빠르게 재생).
 * 3. 돌진 중 판정에 닿으면 바로 Impact(들이받아 올리기), 끝까지 못 맞히면 지나쳐서 Brake(급정거)로 멈춘다.
 * 판정, 가드, 패링은 부모(근접 공격)와 같다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterChargeRam : public UknightGameplayAbility_MonsterMeleeAttack
{
	GENERATED_BODY()

public:
	virtual bool PredictGuardContact(const ACharacter& Defender) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName DashSection = TEXT("Dash");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName ImpactSection = TEXT("Impact");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName BrakeSection = TEXT("Brake");

	/** 발 구르기(겨누기) 시간. 몽타주 첫 구간(Paw)이 반복되는 동안이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="s"))
	float PawSeconds = 1.5f;

	/** 발 구르는 동안 타깃 쪽으로 도는 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="deg"))
	float PawTurnRate = 200.f;

	/** 뿔을 겨눌 때 고개를 숙이는 각도(Look At 노드 pitch, 음수가 아래). 0이면 고개를 건드리지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(Units="deg"))
	float HeadDownPitch = -25.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=1, Units="cm/s"))
	float DashSpeed = 1300.f;

	/** 돌진하는 동안 몽타주(달리기) 재생 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0.1))
	float DashPlayRate = 1.7f;

	/** 타깃 너머로 더 달리는 거리. 피하면 지나쳐 간다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float OvershootDistance = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float MinDashDistance = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float MaxDashDistance = 1500.f;

	/** 부딪힌 뒤 더 밀고 들어가는 거리와 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float ImpactPushDistance = 60.f;

	/** 급정거하며 미끄러지는 거리와 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float BrakeDistance = 180.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0.01, Units="s"))
	float BrakeTime = 0.4f;

private:
	UFUNCTION()
	void UpdatePaw(int32 ActionNumber);

	UFUNCTION()
	void StartDash();

	UFUNCTION()
	void HandleContact(FGameplayEventData Payload);

	UFUNCTION()
	void StartBrake();

	void JumpToSection(FName Section, float Rate) const;
	UAbilityTask_ApplyRootMotionConstantForce* ApplyForce(FName Name, float Distance, float Duration);
	void SetHeadDown(bool bDown) const;

	FVector ChargeDirection = FVector::ForwardVector;
	bool bDashing = false;
	bool bFinished = false;

	UPROPERTY()
	TObjectPtr<UAbilityTask_ApplyRootMotionConstantForce> DashForce;

	UPROPERTY()
	TObjectPtr<UAbilityTask_WaitDelay> DashTimer;
};
