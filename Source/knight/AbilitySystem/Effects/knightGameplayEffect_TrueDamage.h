#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "knightGameplayEffect_TrueDamage.generated.h"

/**
 * 가드·방어력·회피 무적을 보지 않는 즉시 피해. 피해량은 SetByCaller.Damage로 넘긴다.
 * 막을 방법이 패턴 자체를 끊는 것뿐인 전역 공격(흑관 결정 거두기 방출)에 쓴다.
 */
UCLASS()
class KNIGHT_API UknightGameplayEffect_TrueDamage : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UknightGameplayEffect_TrueDamage(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
