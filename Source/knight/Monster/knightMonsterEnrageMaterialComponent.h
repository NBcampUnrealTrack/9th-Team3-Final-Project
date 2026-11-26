#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Monster/knightMonsterDefinition.h"
#include "knightMonsterEnrageMaterialComponent.generated.h"

class UMaterialInstanceDynamic;
class UNiagaraComponent;

/**
 * 분노(State.Monster.Enraged)에 맞춰 몸 머티리얼을 번지듯 바꾼다. 설정은 몬스터 정의의 EnrageMaterial.
 * 진입: 분노 포효가 TriggerTime에 닿으면 시작점에서 반경을 키워 분노 색을 번지게 한다. 이때 EnterEffect를 한 번 내고 LoopEffect를 켠다.
 * 해제: 원래 색을 같은 방식으로 번지게 한다(SpreadInvert = 1). 진입 중에 풀리면 반경을 되감는다. 어느 쪽이든 LoopEffect를 끈다.
 * 번짐의 시작점은 분노가 이어지는 동안 몸(OriginSocket)을 따라간다.
 * 비늘 단위 전환용으로 기본 자세(스키닝 전) 좌표의 시작점·최대 거리·진행도도 함께 넘긴다(SpreadOriginLocal, SpreadMaxLocal, SpreadProgress).
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterEnrageMaterialComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterEnrageMaterialComponent();

	/** 몬스터 BeginPlay에서 정의와 능력 시스템이 준비된 뒤 부른다. 설정이 없으면 아무것도 하지 않는다. */
	void Initialize();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EPhase : uint8
	{
		Normal,
		Pending,
		Entering,
		Enraged,
		Reverting,
		Exiting
	};

	void HandleEnragedChanged(const FGameplayTag Tag, int32 NewCount);
	void SetPhase(EPhase NewPhase);
	void Apply();
	void StartEffects(bool bEnter);
	void StopLoopEffect();
	void CacheLocalSpread(const USkeletalMeshComponent& Mesh);

	FknightMonsterEnrageMaterial Settings;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> LoopComponent;

	FDelegateHandle EnragedHandle;
	EPhase Phase = EPhase::Normal;
	/** 0 ~ 1. 진입은 0 → 1(분노 색이 번짐), 해제는 반전한 채 0 → 1(원래 색이 번짐). */
	float Progress = 0.f;
	float PendingElapsed = 0.f;
	/** 기본 자세 좌표(메시 로컬, 배율 적용 전)의 번짐 시작점과, 거기서 가장 먼 뼈까지의 거리. */
	FVector OriginLocal = FVector::ZeroVector;
	float MaxLocalDistance = 0.f;
};
