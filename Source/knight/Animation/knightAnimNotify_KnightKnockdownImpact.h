#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "knightAnimNotify_KnightKnockdownImpact.generated.h"

/** 나이트 다운 몽타주에서 몸이 바닥에 닿는 순간. */
UCLASS(meta=(DisplayName="Knight Knockdown Floor Impact"))
class KNIGHT_API UknightAnimNotify_KnightKnockdownImpact : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
