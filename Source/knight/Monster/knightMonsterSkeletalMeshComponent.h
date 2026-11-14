#pragma once

#include "CoreMinimal.h"
#include "Components/SkeletalMeshComponent.h"
#include "knightMonsterSkeletalMeshComponent.generated.h"

/**
 * 몬스터용 스켈레탈 메시 컴포넌트.
 * Chaos 클로스 로컬 공간 시뮬레이션 바운드는 이미 컴포넌트 스케일이 반영되어 있는데,
 * 엔진 기본 CalcBounds가 여기에 컴포넌트 스케일을 한 번 더 곱해 거대 몬스터(스케일 > 1)의 Bounds가
 * 수백 m로 부풀어 오르는 문제를 막기 위해 클로스 바운드의 이중 스케일을 보정한다.
 */
UCLASS()
class KNIGHT_API UknightMonsterSkeletalMeshComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};
