#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "knightGameplayAbility_MonsterMeleeAttack.generated.h"

class UAnimMontage;

/**
 * 몽타주가 타이밍을 잡는 몬스터 공격(할퀴기, 물기, 연타, 꼬리 휘두르기). 몽타주의 Knight Melee Trace 노티파이 구간
 * 동안 몬스터의 UknightMeleeTraceComponent가 보낸 Event.Melee.Hit를 UknightCombatLibrary::ApplyMeleeHit으로
 * 처리하므로, 가드, 패링, 회피, 부위 배율이 플레이어 무기 타격과 같은 규칙을 따른다.
 *
 * 판정 구간이 여러 개면 노티파이를 여러 개 놓는다. 연타의 마무리처럼 착지 순간 넓게 덮는 타격은 Knight Melee Area 노티파이로
 * 같은 몽타주 안에 섞을 수 있다(같은 HitParams). 몽타주가 끝나면 어빌리티도 끝난다.
 * 한 번의 오버랩으로 충분한 공격(내려찍기 착지 등)은 UknightGameplayAbility_MonsterAreaAttack을 쓴다.
 *
 * LungeMaxDistance를 주면 LungeStartTime ~ LungeEndTime 동안 타깃 쪽으로 미끄러진다. 걸어오던 몬스터가 멈춰 서지 않고
 * 바로 휘두르게 하는 용도라, 사거리(Selection.MaxRange)를 판정 거리 + 돌진 거리로 잡는다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterMeleeAttack : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	virtual bool PredictGuardContact(const ACharacter& Defender) const override;
	bool PredictGuardSwing(const ACharacter& Defender, float& SecondsToImpact) const;
	/** 지금 재생 중인 몽타주에서 다음 판정 구간(Knight Melee Trace) 시작까지 남은 시간과, 그 구간들의 끝 소켓(주먹, 앞발 끝 등). */
	virtual bool GetParryTell(FknightParryTellTarget& Out) const override;
	/** GetParryTell의 본체. InMontage가 지금 재생 중일 때만 채운다. 몽타주에 판정 구간을 둔 범위 공격도 같이 쓴다. */
	static bool GetTraceParryTell(const ACharacter& Character, const UAnimMontage& InMontage, float InPlayRate, FknightParryTellTarget& Out);
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 판정 구간(Knight Melee Trace 노티파이)이 들어 있는 공격 몽타주. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, Category="Attack", meta=(ClampMin=0.01))
	float PlayRate = 1.f;

	/** InMontage에서 FromTime 이후 첫 판정 노티파이(Melee Trace 시작 또는 Melee Area)의 몽타주 위치. 없으면 -1. */
	static float FindFirstHitTime(const UAnimMontage& InMontage, float FromTime);

	/**
	 * 예고(Warning) 길이: 발동부터 첫 판정까지의 몬스터 시간(초). 0 이하면 예고하지 않는다.
	 * 기본은 몽타주의 첫 판정 노티파이 위치. 몸을 코드로 옮기거나 구간이 반복되는 공격은 다시 계산한다.
	 */
	virtual float GetWarningTimeToHit() const;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;
	virtual FknightMeleeHitParams* GetEditableHitParams() override { return &HitParams; }
	virtual const UAnimMontage* GetRootMotionMontage() const override { return Montage; }
	virtual float GetRootMotionFitTime() const override { return Montage ? FindFirstHitTime(*Montage, 0.f) : -1.f; }

	/** 0보다 크면 타깃 쪽으로 최대 이만큼 돌진한다. 거리는 타깃까지 남은 거리에서 LungeReach를 뺀 만큼(돌진 시작 때 정한다). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="cm"))
	float LungeMaxDistance = 0.f;

	/** 돌진을 멈출 타깃과의 거리(몬스터 중심 기준). 판정이 닿는 거리보다 조금 짧게 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="cm", EditCondition="LungeMaxDistance > 0"))
	float LungeReach = 600.f;

	/** 발동부터 실제 초. Play Rate 구간이 있으면 줄어든 시간으로 적는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="LungeMaxDistance > 0"))
	float LungeStartTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="LungeMaxDistance > 0"))
	float LungeEndTime = 0.5f;

	/**
	 * 켜면 돌진 시작 때 타깃 쪽으로 꺾지 않고 몸이 보는 방향으로만 돌진한다(머리 들이받기). 시작 회전으로 노린 자리를 그대로 들이받으므로
	 * 예비 동작 중에 옆으로 비킨 타깃은 빗나간다(투우). 거리는 타깃을 몸 앞 방향으로 본 거리에서 LungeReach를 뺀 만큼이다.
	 * 끄면 돌진 시작 때 타깃이 있는 쪽으로 미끄러진다(몸 방향과 달라도).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(EditCondition="LungeMaxDistance > 0"))
	bool bLungeAlongFacing = false;

	/**
	 * 0보다 크면 RecoilStartTime ~ RecoilEndTime(발동부터 실제 초) 동안 타깃 반대쪽으로 이만큼 물러난다.
	 * 돌진 전에 몸을 뒤로 끌어 모으는 예비 동작이라, 뒤이은 돌진(Lunge)이 더 크게 보이고 피할 타이밍이 읽힌다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="cm"))
	float RecoilDistance = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="RecoilDistance > 0"))
	float RecoilStartTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="RecoilDistance > 0"))
	float RecoilEndTime = 0.3f;

	/**
	 * 켜면 HeadAimStartTime ~ HeadAimEndTime(몽타주 시간) 동안 목을 꺾어 HeadAimBone(입)이 타깃 쪽을 향하게 한다(흑관 물기).
	 * 애니의 머리 움직임은 그대로 두고 Look At 노드가 그 위에 yaw·pitch를 더한다. 매 프레임 입과 타깃의 방향 차이만큼 조금씩 고친다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim")
	bool bAimHeadAtTarget = false;

	/** 타깃을 향하게 할 뼈 또는 소켓(입). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(EditCondition="bAimHeadAtTarget"))
	FName HeadAimBone = TEXT("jaw");

	/** 방향을 재는 기준 뼈(목 뿌리). 이 뼈에서 입과 타깃을 본 방향 차이를 없앤다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(EditCondition="bAimHeadAtTarget"))
	FName HeadAimPivotBone = TEXT("neck_01");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(ClampMin=0, Units="s", EditCondition="bAimHeadAtTarget"))
	float HeadAimStartTime = 0.f;

	/** 이 몽타주 시각에 조준점을 고정한다. 음수면 끝까지 타깃을 따라간다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(Units="s", EditCondition="bAimHeadAtTarget"))
	float HeadAimLockTime = -1.f;

	/** 이 시각에 끈다. Look At 노드가 마지막 방향을 유지한 채 BlendTime 동안 풀린다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(ClampMin=0, Units="s", EditCondition="bAimHeadAtTarget"))
	float HeadAimEndTime = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(ClampMin=0, ClampMax=90, Units="deg", EditCondition="bAimHeadAtTarget"))
	float HeadAimMaxYaw = 45.f;

	/** 위아래 한계. 평소 고개 추적 한계(Look At 노드의 MaxPitch)와 따로 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(ClampMin=0, ClampMax=90, Units="deg", EditCondition="bAimHeadAtTarget"))
	float HeadAimMaxPitch = 40.f;

	/** 타깃 중심에서 위아래로 옮긴 곳을 문다(cm). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(Units="cm", EditCondition="bAimHeadAtTarget"))
	float HeadAimTargetHeight = 0.f;

	/**
	 * 0보다 크면 입 끝(HeadAimBone + HeadAimTipOffset)이 바닥에서 이 높이(cm)보다 내려가지 않게 목을 다시 든다.
	 * 목을 아래로 꺾다가 주둥이가 땅에 박히지 않게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(ClampMin=0, Units="cm", EditCondition="bAimHeadAtTarget"))
	float HeadAimGroundClearance = 0.f;

	/** 입 끝 위치. HeadAimBone의 로컬 공간(메시 스케일 전 단위)이다. 흑관은 jaw에서 (0, 0, 22)가 주둥이 끝. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Head Aim", meta=(EditCondition="bAimHeadAtTarget"))
	FVector HeadAimTipOffset = FVector::ZeroVector;

	UFUNCTION()
	virtual void HandleMeleeHit(FGameplayEventData Payload);

private:
	UFUNCTION()
	void HandleMontageFinished();

	UFUNCTION()
	void StartLunge();

	UFUNCTION()
	void StartRecoil();

	UFUNCTION()
	void UpdateHeadAim(int32 ActionNumber);

	void StopHeadAim();

	float AimYaw = 0.f;
	float AimPitch = 0.f;
	TOptional<FVector> LockedHeadAimPoint;
	bool bHeadAiming = false;
};
