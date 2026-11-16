#include "Camera/knightCameraModifier_StatusEdge.h"

UknightCameraModifier_StatusEdge::UknightCameraModifier_StatusEdge()
{
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_StatusEdge.M_PP_StatusEdge")));
	// 상태이상이 풀리면 곧 걷히게 얼룩보다 짧게 잡는다(조정 값).
	// HoldTime은 테두리를 다시 잡는 간격(상태이상 설정의 ScreenPulseInterval, 기본 0.5초)보다 길어야 걸려 있는 동안 끊기지 않는다.
	HoldTime = 0.6f;
	FadeOutTime = 0.25f;
}
