#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "knightGameplayEffect_DamageTick.generated.h"

/**
 * 틱 피해 한 번. UknightGameplayEffect_Damage와 같은 피해 계산(UknightDamageExecution, SetByCaller Damage·MotionValue·PoiseDamage)을
 * 걸리는 순간 한 번만 실행하지만, 즉시 효과가 아니라 짧은 지속 효과라서 피격 반응(움찔)·경직을 일으키지 않는다(UknightHitReactionComponent).
 * 불길 안에 서 있는 동안 주기적으로 거는 범위 공격(UknightGameplayAbility_MonsterAreaAttack::bTickDamage)에 쓴다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_DamageTick : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_DamageTick(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
