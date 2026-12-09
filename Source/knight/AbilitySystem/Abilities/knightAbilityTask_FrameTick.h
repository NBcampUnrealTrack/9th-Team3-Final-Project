#pragma once

#include "Abilities/Tasks/AbilityTask.h"
#include "CoreMinimal.h"

#include "knightAbilityTask_FrameTick.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightFrameTickDelegate, float, DeltaTime);

/**
 * 어빌리티가 끝날 때까지 매 프레임 OnTick(DeltaTime)을 부른다.
 * 이동 입력과 회전은 고정 주기 타이머(UAbilityTask_Repeat 1/60초)로 주면 안 된다. 화면이 60프레임을 넘으면 타이머가
 * 한 프레임 건너 한 번 불려 입력이 없는 프레임마다 이동 컴포넌트가 제동을 걸고, 몸이 프레임 단위로 좌우로 떤다.
 * DeltaTime은 컴포넌트 틱 시간이라 몬스터의 CustomTimeDilation(히트스톱)이 이미 곱해져 있다.
 */
UCLASS()
class KNIGHT_API UknightAbilityTask_FrameTick : public UAbilityTask
{
	GENERATED_BODY()

public:
	UknightAbilityTask_FrameTick(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(BlueprintAssignable)
	FknightFrameTickDelegate OnTick;

	static UknightAbilityTask_FrameTick* FrameTick(UGameplayAbility* OwningAbility, FName TaskInstanceName = NAME_None);

	virtual void TickTask(float DeltaTime) override;
};
