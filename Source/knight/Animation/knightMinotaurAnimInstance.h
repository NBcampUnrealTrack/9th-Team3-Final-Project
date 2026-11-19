#pragma once

#include "Animation/knightAnimInstance.h"
#include "knightMinotaurAnimInstance.generated.h"

UCLASS()
class KNIGHT_API UknightMinotaurAnimInstance : public UknightAnimInstance
{
	GENERATED_BODY()

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** 철산의 몸 기준 이동 방향(도). 전방 0, 오른쪽 90, 왼쪽 -90. */
	UPROPERTY(BlueprintReadOnly, Category="Knight|Locomotion")
	float GroundDirection = 0.f;
};
