#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "knightGameplayAbility_MonsterBackHop.generated.h"

class UAnimMontage;
class AknightMonsterCharacterBase;

/**
 * 타깃을 바라본 채 뒤로 한 번 가볍게 뛰어 거리를 벌린다. 튜토리얼 분노 첫 돌진이 너무 가까울 때 게임모드가 직접 발동한다.
 *
 * - 몽타주는 제자리 점프(애니 루트 이동 없음)이고, 이동은 TakeoffTime부터 AirTime 동안 뒤로 미는 힘으로 한다.
 * - 웅크리는 지상 구간(0~TakeoffTime)은 기존 방향을 유지하고, 발이 뜬 뒤 AirTime 동안 공중에서 타깃 쪽으로 회전한다.
 * - 뒤가 막혀 있으면 비스듬한 방향을 차례로 캡슐로 쓸어 보고, 가장 멀리 갈 수 있는 쪽으로 그만큼만 뛴다.
 * - 공격이 아니다(Ability.Attack 없음). 피격 반응이 몽타주를 끊으면 함께 끝난다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterBackHop : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterBackHop(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 현재 위치에서 최소 MinClearDistance 이상 뒤로 뛸 공간이 있는지 검사한다. */
	bool CanHopWithClearance(const AknightMonsterCharacterBase& Monster, float MinClearDistance) const;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 제자리 뒤로 뛰기 몽타주(웅크림 → 박차기 → 체공 → 착지). */
	UPROPERTY(EditDefaultsOnly, Category="BackHop")
	TObjectPtr<UAnimMontage> Montage;

	/** 뒤로 이동할 거리(cm). 막혀 있으면 갈 수 있는 만큼만. */
	UPROPERTY(EditDefaultsOnly, Category="BackHop", meta=(ClampMin=0, Units="cm"))
	float HopDistance = 400.f;

	/** 몽타주에서 발이 땅을 떠나는 시각. */
	UPROPERTY(EditDefaultsOnly, Category="BackHop", meta=(ClampMin=0, Units="s"))
	float TakeoffTime = 0.4f;

	/** 발이 떠 있는 시간. 이 동안 뒤로 민다. */
	UPROPERTY(EditDefaultsOnly, Category="BackHop", meta=(ClampMin=0.05, Units="s"))
	float AirTime = 0.6f;

private:
	UFUNCTION()
	void StartPush();
	UFUNCTION()
	void HandleMontageEnded();

	void UpdateAirTurn();
	float GetDesiredAirTurnYaw(const AknightMonsterCharacterBase& Monster) const;
	FVector ChooseDirection(const AknightMonsterCharacterBase& Monster, float& OutDistance) const;

	FVector HopDirection = FVector::BackwardVector;
	float HopLength = 0.f;
	float StartYaw = 0.f;
	float AirTurnDelta = 0.f;
	double AirTurnStartTime = 0.0;
	bool bAirTurning = false;
	FTimerHandle AirTurnTimer;
	bool bIgnoringRootMotion = false;
	uint8 SavedRootMotionMode = 0;
};
