#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"
#include "knightGameplayAbility_MonsterLeapSlam.generated.h"

/**
 * 웅크려 힘을 모은 뒤 제자리 근처로 높이 뛰어올라, 꼭대기에서 타깃 위치로 대각선으로 내리꽂는 공격.
 *
 * 몽타주 구간: 웅크리기(Crouch) → [돌진(Dash)] → 도약(Rise) → 체공(Air, 반복) → 착지(Land, Knight Melee Area 노티파이로 범위 판정).
 * DashSection을 채우면 웅크린 뒤 타깃 쪽으로 달려 거리를 줄이고 뛰어오른다(철산 Attack04: 돌진 13m + 도약 8.5m).
 * 몸은 이 어빌리티가 직접 옮긴다(애니메이션은 제자리 점프). 오르는 동안은 감속, 내리꽂을 때는 가속해 속도감을 낸다.
 * 내리꽂을 자리는 꼭대기에 닿는 순간의 타깃 위치로 정하므로, 그 뒤에 구르면 피할 수 있다.
 * 이동은 몬스터 시간(CustomTimeDilation)을 따르므로 튜토리얼 일시정지(Freeze) 동안 멈춘다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterLeapSlam : public UknightGameplayAbility_MonsterMeleeAttack
{
	GENERATED_BODY()

public:
	float GetDiveDuration() const { return DiveTime; }
	virtual float GetRollLessonDuration() const override { return DiveTime; }
	virtual bool PredictGuardContact(const ACharacter& Defender) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 체공(Air) 구간이 반복되므로 몽타주 위치로는 못 잰다. 웅크리기·도약·체공·내리꽂기 시간 + 착지 구간 시작부터 첫 판정까지. */
	virtual float GetWarningTimeToHit() const override;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap")
	FName RiseSection = TEXT("Rise");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap")
	FName AirSection = TEXT("Air");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap")
	FName LandSection = TEXT("Land");

	/** 비우면 웅크린 뒤 바로 뛰어오른다. 채우면 이 구간을 재생하며 타깃 쪽으로 달린 뒤 뛰어오른다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap")
	FName DashSection = NAME_None;

	/** 돌진 시간. 몽타주 Dash 구간 길이와 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.05, Units="s"))
	float DashTime = 1.f;

	/** 타깃까지 갈 거리 중 돌진이 맡는 비율. 나머지는 도약(꼭대기 전진 + 내리꽂기)이 맡는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, ClampMax=1))
	float DashShare = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float MaxDashDistance = 1300.f;

	/** 웅크리기가 끝나 뛰어오르는 몬스터 시각(발동부터 초). 몽타주 Crouch 구간 길이(재생 속도 구간 반영)와 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float CrouchSeconds = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.05, Units="s"))
	float RiseTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float ApexHeight = 650.f;

	/** 꼭대기는 제자리에서 타깃 쪽으로 이만큼 나간 곳이다(타깃까지 남은 거리의 40%를 넘지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(Units="cm"))
	float ApexForward = 120.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float HangTime = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.05, Units="s"))
	float DiveTime = 0.3f;

	/** 꼭대기에서 내리꽂을 수 있는 최대 수평 거리. 타깃이 더 멀면 그 방향으로 이만큼만 간다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float MaxDiveDistance = 1500.f;

	/** 내리꽂는 자리를 타깃 앞쪽으로 당긴다(타깃 몸 위에 내려앉지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float LandShortOfTarget = 120.f;

private:
	enum class EPhase : uint8 { Crouch, Dash, Rise, Hang, Dive, Landed };

	UFUNCTION()
	void FinishCrouch();

	void StartDash();

	UFUNCTION()
	void StartRise();

	UFUNCTION()
	void Step(int32 ActionNumber);

	void JumpToSection(FName Section) const;
	void Land();
	FVector FindFloor(const FVector& Around) const;

	EPhase Phase = EPhase::Crouch;
	float PhaseTime = 0.f;
	double LastStepTime = 0.0;
	FVector StartLocation = FVector::ZeroVector;
	FVector ApexLocation = FVector::ZeroVector;
	FVector LandLocation = FVector::ZeroVector;
};
