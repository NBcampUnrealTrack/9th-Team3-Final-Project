#pragma once

#include "CoreMinimal.h"

// 컴포넌트와 자동화 테스트가 함께 사용하는 접촉 이동 계산. 단위는 cm, s.
namespace knightMonsterPushOut
{
	inline bool TrySurfaceVelocity(const FTransform& Previous, const FTransform& Current,
		const FVector& Point, float DeltaTime, FVector& OutVelocity)
	{
		OutVelocity = FVector::ZeroVector;
		// 긴 프레임·순간이동·포즈 불연속을 접촉 속도로 해석하지 않는다.
		if (DeltaTime <= UE_SMALL_NUMBER || DeltaTime > 0.1f || Previous.ContainsNaN() || Current.ContainsNaN()
			|| FVector::DistSquared(Previous.GetLocation(), Current.GetLocation()) > FMath::Square(200.f)
			|| Previous.GetRotation().AngularDistance(Current.GetRotation()) > UE_HALF_PI
			|| !Previous.GetScale3D().Equals(Current.GetScale3D(), UE_KINDA_SMALL_NUMBER))
		{
			return false;
		}
		// 현재 접촉점과 같은 로컬 지점의 이전 위치를 비교해야 회전 속도도 포함된다.
		const FVector PreviousPoint = Previous.TransformPosition(Current.InverseTransformPosition(Point));
		OutVelocity = (Point - PreviousPoint) / DeltaTime;
		return !OutVelocity.ContainsNaN();
	}

	inline float ContactMoveDistance(float Distance, float ApproachSpeed, float DeltaTime,
		float MaxSpeed, float RecoveryTime, float MaxSoftPenetration)
	{
		if (Distance <= 0.f || DeltaTime <= 0.f || MaxSpeed <= 0.f)
		{
			return 0.f;
		}
		// 정지·멀어지는 표면, 깊은 겹침, 기능을 끈 경우는 1차 보정을 유지한다.
		float Speed = MaxSpeed;
		if (ApproachSpeed > 1.f && RecoveryTime > 0.f && Distance < MaxSoftPenetration)
		{
			Speed = FMath::Min(MaxSpeed, ApproachSpeed + Distance / RecoveryTime);
		}
		return FMath::Min(Distance, Speed * DeltaTime);
	}
}
