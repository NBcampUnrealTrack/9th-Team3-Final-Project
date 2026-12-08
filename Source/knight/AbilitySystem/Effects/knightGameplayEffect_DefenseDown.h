#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayEffectComponent.h"
#include "GameplayModMagnitudeCalculation.h"
#include "knightGameplayEffect_DefenseDown.generated.h"

class UAbilitySystemComponent;

/**
 * 스택 수(1~3)에 따른 방어력 배율을 계산한다.
 * UE5 GAS의 기본 스택 곱연산(StackCount 거듭제곱) 대신, UknightGameplayEffect_DefenseDown의
 * DefenseReductionPerStack·MinDefenseMultiplier 설정에 맞춰 정확한 단계별 배율(예: 0.75 / 0.50 / 0.25)을 반환한다.
 */
UCLASS()
class KNIGHT_API UknightMMC_DefenseDown : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

/**
 * 스택 수가 바뀌거나(추가·단일 스택 만료) 갱신될 때마다 방어력 배율 MMC를 다시 계산해 어그리게이터에 반영한다.
 */
UCLASS()
class KNIGHT_API UknightDefenseDownStackRefreshComponent : public UGameplayEffectComponent
{
	GENERATED_BODY()

public:
	virtual bool OnActiveGameplayEffectAdded(FActiveGameplayEffectsContainer& ActiveGEContainer, FActiveGameplayEffect& ActiveGE) const override;
};

/**
 * 흑관 브레스 방어력 감소(방깎) 디버프(#865).
 * - 최대 3중첩(StackLimitCount = 3), 지속 10초, 추가 적용 시 지속시간 갱신, 만료 시 1중첩씩 단계 감소(3 -> 2 -> 1 -> 해제).
 * - Defense 스탯에 곱연산으로 적용되며 UknightCoreAttributeSet의 0 하한 클램프를 따른다.
 * - 사망(State.Dead) 시 즉시 해제되며 GameplayCue.DefenseDown 태그/큐를 유지한다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_DefenseDown : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_DefenseDown(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 직격 피격 직후 발밑 잔불 지대의 첫 틱이 연달아 2중첩을 쌓지 않도록 막는 최소 간격(초). */
	static constexpr float DirectToGroundFireGraceSeconds = 0.75f;

	/** 중첩당 방어력 감소 비율(0.25 = 스택당 -25%, 1/2/3스택 시 0.75/0.50/0.25배). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Defense Down", meta=(ClampMin=0.01, ClampMax=0.9))
	float DefenseReductionPerStack = 0.25f;

	/** 최대 중첩 시에도 보장되는 최소 방어력 배율(0.25 = 최소 25%). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Defense Down", meta=(ClampMin=0.05, ClampMax=1.0))
	float MinDefenseMultiplier = 0.25f;

	/** 대상 ASC에 현재 걸린 방깎 디버프의 중첩 수를 반환한다(없으면 0). */
	static int32 GetActiveStackCount(const UAbilitySystemComponent* ASC);

	/** 대상 ASC에 현재 걸린 방깎 디버프의 중첩 수와 남은 지속시간(초)을 함께 반환한다(없으면 0, 남은 시간 0.f). */
	static int32 GetActiveStackAndTimeRemaining(const UAbilitySystemComponent* ASC, float& OutTimeRemaining);

	/** 스택 수를 늘리지 않고 현재 활성 방깎 디버프의 남은 지속시간만 처음(10초)으로 되돌린다. */
	static bool RefreshActiveDurationOnly(UAbilitySystemComponent* TargetASC, float MinElapsedToRefresh = 0.f);

	/** 최근 DirectToGroundFireGraceSeconds 이내에 방깎 효과가 적용·갱신됐는지 여부. */
	static bool IsWithinRecentApplicationGrace(const UAbilitySystemComponent* TargetASC, float GraceSeconds = DirectToGroundFireGraceSeconds);
};
