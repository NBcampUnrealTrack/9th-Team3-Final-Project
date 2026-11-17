#pragma once

#include "CoreMinimal.h"
#include "Camera/knightCameraModifier_Veil.h"
#include "knightCameraModifier_EdgeFlash.generated.h"

/**
 * 화면 테두리가 한 번 짧게 번쩍인다(패링 성공). 상태이상 테두리(UknightCameraModifier_StatusEdge)와 같은 머티리얼을 쓰지만
 * 따로 돌아서 화상 테두리 색을 덮어쓰지 않는다. Hold를 한 번 부르면 바로 켜졌다가 곧 걷힌다.
 */
UCLASS()
class KNIGHT_API UknightCameraModifier_EdgeFlash : public UknightCameraModifier_Veil
{
	GENERATED_BODY()

public:
	UknightCameraModifier_EdgeFlash();
};
