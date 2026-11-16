#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightCollisionDebugSubsystem.generated.h"

/**
 * knight.Combat.DrawCollisions 1 이면 매 프레임 모든 캐릭터(플레이어, 몬스터)와 기믹 바위의 충돌 범위를 그린다.
 * - 청록: 이동 캡슐(벽·바위에 막히는 유일한 몸)
 * - 주황: 그 밖의 충돌 도형 컴포넌트(몬스터 BodyBlocker 상자 등)
 * - 초록: 메시 물리 바디(피격·래그돌). 날개·꼬리처럼 캡슐 밖으로 나온 몸이 어디까지인지 본다.
 * - 보라: 바위의 엄폐 반경 원기둥과 메시 범위
 * 개발 빌드 전용이다.
 */
UCLASS()
class KNIGHT_API UknightCollisionDebugSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual bool IsTickable() const override;
};
