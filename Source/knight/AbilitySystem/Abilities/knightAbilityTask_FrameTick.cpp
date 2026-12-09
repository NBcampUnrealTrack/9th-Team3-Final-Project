#include "AbilitySystem/Abilities/knightAbilityTask_FrameTick.h"

UknightAbilityTask_FrameTick::UknightAbilityTask_FrameTick(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTickingTask = true;
}

UknightAbilityTask_FrameTick* UknightAbilityTask_FrameTick::FrameTick(UGameplayAbility* OwningAbility, const FName TaskInstanceName)
{
	return NewAbilityTask<UknightAbilityTask_FrameTick>(OwningAbility, TaskInstanceName);
}

void UknightAbilityTask_FrameTick::TickTask(const float DeltaTime)
{
	Super::TickTask(DeltaTime);
	if (ShouldBroadcastAbilityTaskDelegates())
	{
		OnTick.Broadcast(DeltaTime);
	}
}
