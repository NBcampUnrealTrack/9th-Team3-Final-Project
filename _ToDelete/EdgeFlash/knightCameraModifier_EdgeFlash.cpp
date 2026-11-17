#include "Camera/knightCameraModifier_EdgeFlash.h"

UknightCameraModifier_EdgeFlash::UknightCameraModifier_EdgeFlash()
{
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_StatusEdge.M_PP_StatusEdge")));
	// 한 번 번쩍이고 걷힌다(조정 값). 시간은 게임 시간이라 패링 슬로 동안은 그만큼 길게 보인다.
	HoldTime = 0.05f;
	FadeInTime = 0.03f;
	FadeOutTime = 0.25f;
}
