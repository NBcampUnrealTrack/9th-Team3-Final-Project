#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Monster/knightMonsterDefinition.h"
#include "knightMonsterDownRagdollComponent.generated.h"

class UPhysicsAsset;

/**
 * 다운 동안 날개·꼬리를 래그돌로 늘어뜨린다. 설정은 몬스터 정의의 DownRagdoll.
 * 다운 애니메이션 커브(CreatureDownPhysics)가 0보다 커지면 메시 피직스 에셋을 래그돌용으로 바꾸고 RootBones 아래 바디만 시뮬레이션한다.
 * 커브 값을 물리 블렌드 가중치로 써서 쓰러지며 서서히 처지고, 일어나며 서서히 애니로 돌아온다. 커브가 0이 되면 원래대로 되돌린다.
 *
 * 애님 그래프 안의 물리 노드(RigidBodyWithControl)는 몬스터 메시 배율(8~12배)에서 날개·꼬리가 요동치고 바닥 충돌이 되지 않아,
 * 메시 자체 물리(물리 씬)를 쓴다. 배율과 바닥 충돌을 엔진이 그대로 처리한다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterDownRagdollComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterDownRagdollComponent();

	/** 몬스터 BeginPlay에서 정의가 준비된 뒤 부른다. 설정이 없으면 틱을 켜지 않는다. */
	void Initialize();

	/** 래그돌이 켜져 있는지(커브가 0보다 큰 동안). */
	bool IsRagdollActive() const { return bActive; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void StartRagdoll(USkeletalMeshComponent& Mesh);
	void StopRagdoll(USkeletalMeshComponent& Mesh);
	/** 정의의 Joints대로 관절 한계·당김·바디 감쇠를 바꾼다. 당김이 있으면 관절 목표를 애니메이션 자세로 갱신하게 한다. */
	void ApplyJointSettings(USkeletalMeshComponent& Mesh);

	FknightMonsterDownRagdoll Settings;
	bool bActive = false;

	/** 켜기 전 메시 상태. 끌 때 되돌린다. */
	UPROPERTY(Transient)
	TObjectPtr<UPhysicsAsset> OriginalPhysicsAsset;
	ECollisionEnabled::Type OriginalCollision = ECollisionEnabled::QueryOnly;
	ECollisionResponse OriginalPhysicsBodyResponse = ECR_Block;
	bool OriginalUpdateJointsFromAnimation = false;
};
