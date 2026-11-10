#include "Combat/knightHitStopComponent.h"

#include "Combat/knightCombatLibrary.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

UknightHitStopComponent::UknightHitStopComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UknightHitStopComponent::ApplyHitStop(float Duration)
{
	AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	// 모션 전시 맵의 전시 나이트·허수아비는 멈추지 않는다(동작을 끊김 없이 보여 주려고).
	if (!Owner || !World || Duration <= 0.f || UknightCombatLibrary::IsShowcaseActor(Owner))
	{
		return;
	}

	FTimerManager& TimerManager = World->GetTimerManager();
	if (bActive)
	{
		// Extend only; a short hit never cuts a longer freeze short.
		if (TimerManager.GetTimerRemaining(HitStopTimer) >= Duration)
		{
			return;
		}
	}
	else
	{
		RestoreTimeDilation = Owner->CustomTimeDilation;
		Owner->CustomTimeDilation = HitStopTimeDilation;
		bActive = true;
	}
	// World timers run on world time, which the owner's CustomTimeDilation does not affect.
	TimerManager.SetTimer(HitStopTimer, this, &ThisClass::StopHitStop, Duration, false);
}

void UknightHitStopComponent::StopHitStop()
{
	if (!bActive)
	{
		return;
	}
	bActive = false;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitStopTimer);
	}
	if (AActor* const Owner = GetOwner())
	{
		Owner->CustomTimeDilation = RestoreTimeDilation;
	}
}

void UknightHitStopComponent::ReplaceRestoreTimeDilation(float ExpectedValue, float NewValue)
{
	if (bActive && FMath::IsNearlyEqual(RestoreTimeDilation, ExpectedValue))
	{
		RestoreTimeDilation = NewValue;
	}
}

void UknightHitStopComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopHitStop();
	Super::EndPlay(EndPlayReason);
}
