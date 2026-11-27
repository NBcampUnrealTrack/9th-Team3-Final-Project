#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "knightGameplayAbility_MonsterCoverFlank.generated.h"

class AknightMonsterCrystal;

/**
 * 엄폐 견제(흑관). 타깃이 결정(AknightMonsterCrystal) 뒤에 숨어 있으면 그 결정 옆으로 걸어 들어가 엄폐를 무너뜨린다.
 * 결정 옆(폭발 반경 안)에 서기 때문에, 오염된 결정이면 플레이어가 터뜨려 분노를 풀고 탈진시킬 기회가 생긴다.
 * 공격 판정은 없고, 도착하면 끝나서 FollowUpAttacks(근접 공격)로 바로 친다.
 *
 * - 고르는 조건: Selection(거리·쿨다운) + 몬스터에서 타깃으로 가는 선을 서 있는 결정이 가로막고, 타깃이 그 결정에서 MaxHideDistance 안에 있다.
 *   연계(FollowUpAttacks)로는 이 조건을 보지 않으니 AI가 직접 고르게 둔다.
 * - 설 자리: 결정에서 타깃 쪽 축의 옆으로 (결정 엄폐 반경 + 몬스터 캡슐 반경 + SideMargin), 타깃 쪽으로 BehindOffset(결정-타깃 거리의 절반까지)만큼 간 곳.
 *   몬스터가 이미 있는 쪽 옆을 고른다(돌아가는 길이 짧다). 결정 폭발 반경의 ExplosionRadiusRatio 안으로 줄인다.
 * - 이동: 길 찾기 없이 설 자리 쪽으로 이동 입력을 준다(옆걸음 bWalkAround와 같은 방식, 이동 블렌드스페이스가 걸음을 재생한다).
 *   이동 컴포넌트가 막힌 바위를 우회하며, 이 어빌리티는 처음 고른 옆자리를 유지한다.
 * - 타깃이 출발점 기준 엄폐를 벗어나거나, 폭발 반경 안에서 옆으로 공격선이 열리면 끝낸다.
 *   고른 옆자리로 진전이 없거나 결정이 사라지거나 MaxMoveTime이 지나도 끝낸다.
 * - Ability.Attack.Ranged와 Ability.Attack.Approach를 붙여 원거리·근접 상태 모두에서 고르고, 원거리 견제 연속 횟수를 끊는다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterCoverFlank : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterCoverFlank(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const override;
	virtual bool CountsAsAttack() const override { return false; }

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 타깃이 가로막는 결정에서 이 거리 안에 있어야 숨었다고 본다. 결정 너머 멀리 있는 타깃은 우연히 가려진 것이다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0, Units="cm"))
	float MaxHideDistance = 1500.f;

	/** 결정 엄폐 반경과 몬스터 캡슐 반경에 더해 옆으로 더 비켜서는 거리. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0, Units="cm"))
	float SideMargin = 150.f;

	/** 결정 옆에서 타깃 쪽(결정 뒤)으로 더 들어가는 거리. 결정-타깃 거리의 절반을 넘지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0, Units="cm"))
	float BehindOffset = 500.f;

	/** 설 자리를 결정 폭발 반경의 이 비율 안으로 줄인다. 오염된 결정을 터뜨리면 몬스터가 휘말리게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0.1, ClampMax=1))
	float ExplosionRadiusRatio = 0.8f;

	/** 설 자리가 이보다 가까우면(이미 결정 옆) 고르지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0, Units="cm"))
	float MinMoveDistance = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=10, Units="cm"))
	float AcceptanceRadius = 150.f;

	/** 이 시간(몬스터 시간)이 지나면 다 못 가도 끝낸다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0.5, Units="s"))
	float MaxMoveTime = 8.f;

	/** 걷는 방향을 꺾는 최대 속도. 출발할 때 크게 꺾는 것은 이동 컴포넌트의 회전 몽타주(bTurnMontageBeforeMove)가 맡는다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0, Units="deg"))
	float TurnRate = 60.f;

	/** 설 자리까지 이 거리 안에서는 입력을 줄여 멈춰 선다. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=1, Units="cm"))
	float SlowDownDistance = 400.f;

	/** 처음 고른 엄폐가 아직 유효한지 확인하는 간격. */
	UPROPERTY(EditDefaultsOnly, Category="CoverFlank", meta=(ClampMin=0.1, Units="s"))
	float RepathInterval = 0.5f;

private:
	/** 몬스터에서 타깃으로 가는 선을 가로막는, 땅에 선 결정 중 타깃에 가장 가까운 것. 타깃이 MaxHideDistance 밖이면 없다. */
	AknightMonsterCrystal* FindHidingCrystal(const FVector& From, const AActor& Target) const;
	/** Crystal 옆 설 자리(높이는 몬스터 높이). */
	FVector ComputeFlankPoint(const AActor& Monster, const AActor& Target, const AknightMonsterCrystal& Crystal) const;

	UFUNCTION()
	void HandleTick(int32 ActionNumber);

	TWeakObjectPtr<AknightMonsterCrystal> FlankCrystal;
	FVector FlankStart = FVector::ZeroVector;
	FVector FlankGoal = FVector::ZeroVector;
	FVector WalkDirection = FVector::ZeroVector;
	float Elapsed = 0.f;
	float SinceCoverCheck = 0.f;
	float ProgressGoalDistance = 0.f;
	float LastProgressTime = 0.f;
};
