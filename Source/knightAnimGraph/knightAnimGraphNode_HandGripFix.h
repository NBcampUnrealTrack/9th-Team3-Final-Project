#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_SkeletalControlBase.h"
#include "Animation/knightAnimNode_HandGripFix.h"
#include "knightAnimGraphNode_HandGripFix.generated.h"

/** 애님 그래프의 "Knight Hand Grip Fix" 노드. 실제 동작은 FAnimNode_knightHandGripFix에 있다. */
UCLASS()
class UAnimGraphNode_knightHandGripFix : public UAnimGraphNode_SkeletalControlBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Settings")
	FAnimNode_knightHandGripFix Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;

protected:
	virtual FText GetControllerDescription() const override;
	virtual const FAnimNode_SkeletalControlBase* GetNode() const override { return &Node; }
};
