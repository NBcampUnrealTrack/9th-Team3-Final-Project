#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Monster/knightMonsterDefinition.h"
#include "knightMonsterFootDustComponent.generated.h"

/**
 * 걸을 때 발을 딛는 순간 발밑에 작은 흙먼지를 낸다. 설정은 몬스터 정의의 FootDust.
 * 발마다 발 고정 커브(FootLock_<발 뼈>)가 Threshold를 넘어서는 순간을 딛는 순간으로 보고, 발 아래 바닥에 먼지를 스폰한다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterFootDustComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterFootDustComponent();

	/** 몬스터 BeginPlay에서 정의가 준비된 뒤 부른다. 설정이 없으면 틱을 켜지 않는다. */
	void Initialize();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FFoot
	{
		FName Bone;
		FName Curve;
		/** 지난 프레임 커브 값. 처음에는 음수(아직 읽지 않음)라 첫 프레임에 먼지가 나지 않는다. */
		float LastValue = -1.f;
		double LastDustTime = -1000.0;
	};

	bool CanSpawnNow() const;
	void SpawnDust(const FFoot& Foot) const;

	FknightMonsterFootDust Settings;
	TArray<FFoot> Feet;
};
