#pragma once

#include "CoreMinimal.h"
#include "Camera/knightCameraModifier_Veil.h"
#include "knightCameraModifier_StatusEdge.generated.h"

/**
 * 상태이상(화상 등)에 걸려 있는 동안 화면 테두리 전체에 끼는 색. 바깥으로 갈수록 진해져서 캐릭터를 보지 않아도 걸린 것을 안다.
 *
 * 동작은 화면 얼룩(UknightCameraModifier_Veil)과 같고 머티리얼만 다르다(M_PP_StatusEdge).
 * 얼룩과 따로 돌기 때문에 가루 오라 얼룩과 상태이상 테두리가 같이 보일 수 있다.
 * 테두리 폭과 그라데이션 모양은 머티리얼의 EdgeStart(안쪽 시작 위치, 0 = 화면 가운데, 1 = 화면 끝)·EdgeCurve(클수록 끝에 몰림)로 조정한다.
 */
UCLASS()
class KNIGHT_API UknightCameraModifier_StatusEdge : public UknightCameraModifier_Veil
{
	GENERATED_BODY()

public:
	UknightCameraModifier_StatusEdge();
};
