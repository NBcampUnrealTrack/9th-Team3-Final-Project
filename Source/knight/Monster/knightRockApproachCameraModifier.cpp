#include "Monster/knightRockApproachCameraModifier.h"

bool UknightRockApproachCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	Super::ModifyCamera(DeltaTime, InOutPOV);
	Time += DeltaTime;
	// 세기가 튀지 않게 빠르게 따라가되, 오를 때가 내릴 때보다 빠르다(다가올 때 확 조이고 지나간 뒤 천천히 풀림).
	const float Rate = Strength > Smoothed ? 18.f : 5.f;
	Smoothed = FMath::FInterpTo(Smoothed, FMath::Clamp(Strength, 0.f, 1.f), DeltaTime, Rate);
	if (Smoothed <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const float Eased = Smoothed * Smoothed * (3.f - 2.f * Smoothed);
	InOutPOV.FOV += FOVAmount * Eased;
	// 낮은 떨림: 서로 다른 주기의 사인을 섞어 규칙적으로 보이지 않게 한다.
	const float Shake = ShakeAngle * Eased;
	InOutPOV.Rotation.Pitch += Shake * (FMath::Sin(Time * 31.f) * 0.6f + FMath::Sin(Time * 53.f + 1.3f) * 0.4f);
	InOutPOV.Rotation.Yaw += Shake * (FMath::Sin(Time * 37.f + 0.7f) * 0.6f + FMath::Sin(Time * 47.f + 2.1f) * 0.4f);
	InOutPOV.Rotation.Roll += Shake * 0.5f * FMath::Sin(Time * 29.f + 0.4f);
	return false;
}
