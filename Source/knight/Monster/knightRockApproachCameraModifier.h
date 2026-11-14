#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "knightRockApproachCameraModifier.generated.h"

/**
 * 던진 바위가 다가올 때의 접근 압박: 시야각이 살짝 넓어지고(화면 가장자리가 당겨짐) 낮게 떨린다.
 * 세기(Strength 0~1)는 바위가 매 프레임 거리로 정해 넣고, 다 쓰면 바위가 걷어 낸다.
 */
UCLASS()
class KNIGHT_API UknightRockApproachCameraModifier : public UCameraModifier
{
	GENERATED_BODY()

public:
	/** 0~1. 바위가 가까울수록 크다. */
	float Strength = 0.f;

	/** 세기 1일 때 더하는 시야각(도). */
	float FOVAmount = 5.f;

	/** 세기 1일 때 떨림 폭(도). */
	float ShakeAngle = 0.4f;

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
	float Time = 0.f;
	float Smoothed = 0.f;
};
