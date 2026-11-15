#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Monster/knightMonsterChargeGather.h"
#include "knightAnimNotifyState_ChargeGather.generated.h"

/**
 * 구간 동안 몬스터가 사방에서 힘을 끌어모으는 연출(AknightMonsterChargeGather)을 띄운다. 흑관 궁극기 차지용.
 * 진행률은 몽타주 재생 위치로 잰다(재생 속도 노티파이·히트스톱으로 시간이 늘어도 구간 끝에서 1이 된다).
 * 구간이 끝나면(방출) 남은 것이 빨려 든 뒤 정리되고, 어두워진 조명·몸 재질은 원래대로 돌아온다.
 */
UCLASS(meta=(DisplayName="Knight Charge Gather"))
class KNIGHT_API UknightAnimNotifyState_ChargeGather : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 모이는 중심(가슴). */
	UPROPERTY(EditAnywhere, Category="Charge Gather")
	FName SocketName = TEXT("chest");

	UPROPERTY(EditAnywhere, Category="Charge Gather")
	FknightChargeGatherSettings Settings;

private:
	struct FActive
	{
		TWeakObjectPtr<AknightMonsterChargeGather> Actor;
		float Elapsed = 0.f;
		float Duration = 0.f;
	};
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FActive> Actives;
};
