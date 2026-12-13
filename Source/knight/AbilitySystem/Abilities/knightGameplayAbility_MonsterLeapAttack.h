#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterRushEffects.h"
#include "knightGameplayAbility_MonsterLeapAttack.generated.h"

class UAbilityTask_Repeat;
class UAnimMontage;

/**
 * 달려오다 도약해 공중에서 무는 몬스터 공격(점프 돌진). 준비 → 달리기·도약·물기 → 급제동 세 몽타주를 이어 재생하고,
 * 이동은 몽타주 루트 모션이 맡는다.
 *
 * 1. 준비(WindupMontage, 없으면 건너뜀): 제자리에서 웅크리며 타깃 쪽으로 돈다. 이 몽타주가 빠지기 시작하면(블렌드 아웃) 본 몽타주를 섞어 시작한다.
 * 2. 본 몽타주(Montage): 달리기 → 도약 → 물기. 도약 거리는 LeapDistance로 고정하고, 남은 거리는 달리기로 맞춘다.
 *    타깃이 가까우면 달리기 앞부분을 건너뛰고 시작하고(시작 시각을 거리로 고른다), TrackTargetUntil까지는 타깃의 움직임을
 *    달리기 이동 배율(MinRunScale~MaxRunScale)로 먼저, 넘치는 만큼은 도약 배율(LeapDistance의 MinLeapFit~MaxLeapFit배)로 흡수한다.
 *    이동 배율은 높이까지 줄이므로 공중 구간(TakeoffTime ~ LandTime)의 높이는 LeapHeight에 맞게 따로 되돌린다.
 * 3. 착지(LandMontage, 없으면 본 몽타주 끝까지): LandTime에 급제동 몽타주를 섞어 시작한다. 미끄러지는 거리는 타깃을 PassDistance만큼
 *    지나쳐 서도록 이동 배율로 맞춘다.
 *
 * 판정은 HitStartTime ~ HitEndTime 동안 HitSocket 앞 구체에 닿은 대상을 한 번씩 때린다.
 * 디버그: knight.Monster.DrawAttacks 1 이면 판정 구체(빨강, 맞으면 자홍)와 BiteTime의 예상 입 위치(노랑)를 그린다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterLeapAttack : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterLeapAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 달리기 → 도약 → 물기(→ 착지)가 든 본 몽타주. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> Montage;

	/** 본 몽타주 앞에 재생하는 준비 동작(웅크림). 블렌드 아웃이 시작될 때 본 몽타주로 넘어간다. 없으면 바로 달린다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> WindupMontage;

	/** LandTime에 본 몽타주 대신 재생하는 착지·급제동 동작. 없으면 본 몽타주를 끝까지 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> LandMontage;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;

	/** 이 시각보다 늦게 시작하지 않는다(몽타주 초). 가까운 타깃이어도 도약 전에 조금은 달린다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float MaxStartTime = 2.f;

	/** 달리기 이동 배율과 도약 이동 배율이 바뀌는 시각(몽타주 초). 달리기가 끝나고 도약하기 직전. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float LeapStartTime = 2.2f;

	/** 이때(몽타주 초) 입 앞이 타깃 위치에 온다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float BiteTime = 3.f;

	/** BiteTime에 몬스터 중심에서 입 앞까지의 수평 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float BiteReach = 650.f;

	/** 이 시각(몽타주 초)까지 이동 배율과 방향이 타깃을 따라간다. 그 뒤로는 고정된다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float TrackTargetUntil = 2.3f;

	/** 도약(TakeoffTime ~ LandTime)의 수평 거리. 0이면 애니메이션 그대로. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float LeapDistance = 1400.f;

	/** 타깃의 움직임을 달리기로 다 못 맞출 때 도약 거리를 LeapDistance의 몇 배까지 늘이고 줄일지. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.1))
	float MinLeapFit = 0.85f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.1))
	float MaxLeapFit = 1.2f;

	/** 남은 거리를 맞추는 달리기 이동 배율의 범위(발이 미끄러져 보이지 않을 만큼). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.1))
	float MinRunScale = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0.1))
	float MaxRunScale = 1.25f;

	/** 도약의 최고 높이. 이동 배율과 상관없이 이 높이로 뛴다. 0이면 이동 배율을 그대로 따른다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="cm"))
	float LeapHeight = 300.f;

	/** 공중 구간(몽타주 초). 이 동안 비행 모드로 루트 모션의 Z를 따른다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float TakeoffTime = 2.2f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="s"))
	float LandTime = 3.3f;

	/** TrackTargetUntil까지 타깃 쪽으로 몸을 트는 속도(도/초, 가속 없음). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="deg"))
	float RunSteerRate = 90.f;

	/** 준비 동작 동안 타깃 쪽으로 도는 속도(도/초, 가속 없음). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Leap", meta=(ClampMin=0, Units="deg"))
	float WindupSteerRate = 240.f;

	/** 착지 뒤 미끄러져 멈췄을 때 타깃을 지나쳐 있을 거리(몬스터 중심 기준). LandMontage의 이동 배율로 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, Units="cm"))
	float PassDistance = 475.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0.05))
	float MinLandScale = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0.05))
	float MaxLandScale = 1.2f;

	/** 판정 구체가 따라가는 소켓(본). 없으면 액터 위치를 기준으로 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Hit")
	FName HitSocket = TEXT("jaw");

	/** HitSocket 위치에서 몬스터 방향 기준으로 더하는 오프셋(X가 정면). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Hit")
	FVector HitOffset = FVector(100.f, 0.f, 0.f);

	UPROPERTY(EditDefaultsOnly, Category="Attack|Hit", meta=(ClampMin=1, Units="cm"))
	float HitRadius = 250.f;

	/** 판정 구간(몽타주 초). 턱이 닫히는 동안. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Hit", meta=(ClampMin=0, Units="s"))
	float HitStartTime = 2.9f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Hit", meta=(ClampMin=0, Units="s"))
	float HitEndTime = 3.1f;

	/** 마지막 몽타주(LandMontage, 없으면 본 몽타주)가 끝난 뒤 어빌리티가 끝나기까지 서 있는 시간. 플레이어가 반격할 수 있는 구간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0, Units="s"))
	float RecoveryTime = 1.f;

	/** 시작부터 LandTime까지 켜는 바람 줄기와 흙먼지(공중에서는 흙먼지를 남기지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Effects")
	FknightMonsterRushEffects RushEffects;

private:
	enum class EPhase : uint8 { Windup, Run, Land, Recovery };

	UFUNCTION()
	void HandleTick(int32 ActionNumber);

	UFUNCTION()
	void HandleWindupFinished();

	UFUNCTION()
	void HandleMontageEnded();

	UFUNCTION()
	void HandleMontageInterrupted();

	UFUNCTION()
	void HandleRecoveryFinished();

	/** 본 몽타주를 StartTime부터 재생한다. */
	void StartRun();
	/** 착지 몽타주로 넘어간다. 미끄러지는 거리를 PassDistance에 맞춘다. */
	void StartLand();
	void StartRecovery();

	/** From부터 To까지(몽타주 초) 루트 모션의 수평 이동 거리(cm, 배율 적용 전). */
	float GetTravel(const UAnimMontage& InMontage, float From, float To) const;
	float GetTravel(float From, float To) const { return GetTravel(*Montage, From, To); }
	/** 달리기로 RunDistance를 가야 할 때(LeapStartTime까지) 본 몽타주의 시작 시각. */
	float FindStartTime(float RunDistance) const;
	/** 지금 위치(Position)에서 BiteTime에 입 앞이 타깃에 닿도록 달리기·도약 이동 배율을 정한다. */
	void UpdateMoveScales(const AActor& Target, float Position);
	void ApplyHits();
	void SetAirborne(bool bInAirborne);
	void SetHeightScale(float Scale) const;

	TWeakObjectPtr<UAbilityTask_Repeat> TickTask;
	TSet<TWeakObjectPtr<AActor>> HitActors;
	EPhase Phase = EPhase::Windup;
	float StartTime = 0.f;
	float MeshScale = 1.f;
	/** LeapDistance에 맞춘 기본 도약 이동 배율. */
	float NominalLeapScale = 1.f;
	/** 이동 배율 1일 때 도약의 최고 높이(cm). */
	float AnimLeapHeight = 0.f;
	float RunScale = 1.f;
	float LeapScale = 1.f;
	bool bAirborne = false;
	/** 다음 몽타주를 거는 중. 그때 끊기는 앞 몽타주의 알림으로 어빌리티가 끝나지 않게 한다. */
	bool bSwitchingMontage = false;
};
