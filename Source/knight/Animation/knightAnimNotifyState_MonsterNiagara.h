#pragma once

#include "CoreMinimal.h"
#include "AnimNotifyState_TimedNiagaraEffect.h"
#include "knightAnimNotifyState_MonsterNiagara.generated.h"

class AActor;
class UNiagaraSystem;

/**
 * Timed Niagara Effect와 같지만, 몬스터가 분노(State.Monster.Enraged) 중이면 EnragedTemplate을 대신 띄운다(흑관 흑염 브레스의 보라 불).
 * EnragedTemplate이 비어 있으면 늘 Template을 쓴다. 판단은 노티파이가 시작할 때 한 번 한다.
 */
UCLASS(meta=(DisplayName="Knight Monster Niagara"))
class KNIGHT_API UknightAnimNotifyState_MonsterNiagara : public UAnimNotifyState_TimedNiagaraEffect
{
	GENERATED_BODY()

public:
	virtual FString GetNotifyName_Implementation() const override;

	/** 몬스터가 분노 중인지(State.Monster.Enraged). 바닥 이펙트 노티파이도 같은 기준을 쓴다. */
	static bool IsOwnerEnraged(const AActor* Owner);

protected:
	virtual UFXSystemComponent* SpawnEffect(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=NiagaraSystem)
	TObjectPtr<UNiagaraSystem> EnragedTemplate;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 이펙트를 스폰한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="NiagaraSystem|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 MinEffectsQuality = 0;
};
