#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "knightAnimNotify_TutorialPausePoint.generated.h"

/**
 * 튜토리얼 안내를 위해 멈추기 좋은 순간(퍼펙트 가드 타이밍, 점프 낙하 직전).
 * 몬스터의 UknightTutorialMonsterComponent::OnPausePoint로 알리기만 하고, 멈출지는 튜토리얼 진행이 정한다.
 */
UCLASS(meta=(DisplayName="Knight Tutorial Pause Point"))
class KNIGHT_API UknightAnimNotify_TutorialPausePoint : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** 진행 쪽이 구분할 이름(PerfectGuard, Dodge 등). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Tutorial")
	FName Point = TEXT("PerfectGuard");
};
