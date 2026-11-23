#include "Combat/knightTimeDilationSubsystem.h"

#include "Engine/World.h"
#include "Raid/knightRaidGameState.h"
#include "Kismet/GameplayStatics.h"

void UknightTimeDilationSubsystem::RequestSlowMotion(const UObject* WorldContext, float Dilation, float RealDuration)
{
	const UWorld* const World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (UknightTimeDilationSubsystem* const Subsystem = World ? World->GetSubsystem<UknightTimeDilationSubsystem>() : nullptr)
	{
		Subsystem->AddRequest(Dilation, RealDuration);
	}
}

void UknightTimeDilationSubsystem::AddRequest(float Dilation, float RealDuration)
{
	const UWorld* const World = GetWorld();
	if (!World || RealDuration <= 0.f || Dilation >= 1.f)
	{
		return;
	}
	FRequest& Request = Requests.AddDefaulted_GetRef();
	Request.Dilation = FMath::Clamp(Dilation, 0.01f, 1.f);
	Request.EndRealTime = World->GetRealTimeSeconds() + RealDuration;
	Refresh();
}

void UknightTimeDilationSubsystem::Tick(float DeltaTime)
{
	if (bApplied)
	{
		Refresh();
	}
}

TStatId UknightTimeDilationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UknightTimeDilationSubsystem, STATGROUP_Tickables);
}

void UknightTimeDilationSubsystem::Deinitialize()
{
	Requests.Reset();
	if (bApplied)
	{
		bApplied = false;
		if (UWorld* const World = GetWorld())
		{
			UGameplayStatics::SetGlobalTimeDilation(World, BaseDilation);
		}
	}
	Super::Deinitialize();
}

bool UknightTimeDilationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UknightTimeDilationSubsystem::Refresh()
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	// A kill camera owns world speed from hit stop through return. Discard overlapping
	// skill impact requests without writing their cached pre-kill speed back.
	const auto* State = World->GetGameState<AknightRaidGameState>();
	if (State && State->IsFinishPresentationPlaying())
	{
		Requests.Reset();
		bApplied = false;
		return;
	}
	const double Now = World->GetRealTimeSeconds();
	Requests.RemoveAllSwap([Now](const FRequest& Request) { return Request.EndRealTime <= Now; });

	if (Requests.IsEmpty())
	{
		if (bApplied)
		{
			bApplied = false;
			UGameplayStatics::SetGlobalTimeDilation(World, BaseDilation);
		}
		return;
	}
	if (!bApplied)
	{
		BaseDilation = UGameplayStatics::GetGlobalTimeDilation(World);
		bApplied = true;
	}
	float Slowest = 1.f;
	for (const FRequest& Request : Requests)
	{
		Slowest = FMath::Min(Slowest, Request.Dilation);
	}
	UGameplayStatics::SetGlobalTimeDilation(World, FMath::Min(Slowest, BaseDilation));
}
