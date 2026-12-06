#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Monster/knightMonsterDefinition.h"
#include "knightMonsterDownContactComponent.generated.h"

class UNiagaraComponent;

/**
 * 누워 있는 동안 몸이 바닥에 닿은 자리에 흙먼지·잔불을 낮게 깔아 둔다. 설정은 몬스터 정의의 DownContact.
 * 다운 애니메이션 커브(DownRagdoll.CurveName)가 Threshold를 넘는 동안 켜고, 일어나며 내려가면 끈다(입자는 남은 수명만큼 사라진다).
 * 몽타주 루프 섹션에 노티파이로 걸면 섹션이 돌 때마다 다시 시작해 끊기므로, 커브로 켜고 끈다.
 * 효과는 몸에 붙이지 않고 StartBone→EndBone 선 아래 바닥에 둔다. 매 틱 그 선을 따라 옮기고 돌려, 바닥에 눌린 몸통 경계를 가린다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterDownContactComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterDownContactComponent();

	/** 몬스터 BeginPlay에서 정의가 준비된 뒤 부른다. 설정이 없으면 틱을 켜지 않는다. */
	void Initialize();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** 몸 선 아래 바닥 자리와 몸 방향. 뼈를 못 찾으면 false. */
	bool FindContactTransform(const USkeletalMeshComponent& Mesh, FVector& OutLocation, FRotator& OutRotation) const;

	void StopEffects();

	FknightMonsterDownContact Settings;
	FName CurveName;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> ActiveEffects;
};
