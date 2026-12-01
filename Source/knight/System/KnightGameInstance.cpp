#include "System/KnightGameInstance.h"

#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidSubsystem.h"
#include "Settings/knightGameUserSettings.h"
#include "knight.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "LoadingProcessTask.h"
#include "Misc/CoreDelegates.h"
#include "RenderingThread.h"
#include "UnrealEngine.h"

void UKnightGameInstance::Init()
{
	Super::Init();
	if (!GIsEditor)
	{
		// Development packages keep file logs, but should not cover the game HUD with
		// Print String, on-screen debug messages, or engine warning overlays.
		GAreScreenMessagesEnabled = false;

		if (UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get())
		{
			bCheckingGraphics = Graphics->NeedsStartupBenchmark();
			if (!bCheckingGraphics)
			{
				const bool bHadPendingGraphics = Graphics->HasPendingGraphics();
				const bool bApplied = Graphics->ApplyPendingGraphicsAtStartup();
				UE_LOG(Logknight, Log, TEXT("Game settings startup: pending=%d applied=%d"), bHadPendingGraphics, bApplied);
			}
		}
	}
	GetSubsystem<UknightSaveSubsystem>();
	GetSubsystem<UknightRaidSubsystem>();
	GetSubsystem<UknightProgressionSubsystem>();
	GetSubsystem<UKnightGameFlowSubsystem>();
}

void UKnightGameInstance::OnStart()
{
	Super::OnStart();
	// 시작·PIE 진입 시 저장된 모션 블러 강도와 상한을 즉시 맞춘다.
	if (UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get())
	{
		Graphics->ApplyMotionBlurSettings();
	}
	// Init can restore a missing monitor before the game viewport exists. OnStart runs
	// after the first world and viewport have been created, so the window can move now.
	if (!GIsEditor)
	{
		if (bCheckingGraphics)
		{
			GraphicsLoadingTask = ULoadingProcessTask::CreateLoadingScreenProcessTask(this, TEXT("First-run graphics benchmark"));
			// Let CommonLoadingScreen submit a complete frame before the synchronous GPU measurement.
			BenchmarkStartFrame = GFrameCounter + 2;
			BenchmarkFrameHandle = FCoreDelegates::OnEndFrame.AddUObject(this, &ThisClass::FinishStartupGraphicsOnFrame);
		}
		if (UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
			Graphics && Graphics->ConsumeStartupDisplayRefresh())
		{
			GSystemResolution.ForceRefresh();
			IConsoleManager::Get().CallAllConsoleVariableSinks();
		}
		if (UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get())
		{
			Graphics->ApplyDLSSAtStartup();
		}
	}
}

void UKnightGameInstance::FinishStartupGraphicsOnFrame()
{
	if (GFrameCounter < BenchmarkStartFrame) return;
	FCoreDelegates::OnEndFrame.Remove(BenchmarkFrameHandle);
	BenchmarkFrameHandle.Reset();
	FlushRenderingCommands();
	if (UknightGameUserSettings* Graphics = UknightGameUserSettings::Get())
	{
		Graphics->ApplyStartupBenchmark();
	}
	ReleaseStartupGraphicsScreen();
}

void UKnightGameInstance::ReleaseStartupGraphicsScreen()
{
	bCheckingGraphics = false;
	if (GraphicsLoadingTask)
	{
		GraphicsLoadingTask->Unregister();
		GraphicsLoadingTask = nullptr;
	}
}

void UKnightGameInstance::Shutdown()
{
	FCoreDelegates::OnEndFrame.Remove(BenchmarkFrameHandle);
	ReleaseStartupGraphicsScreen();
	Super::Shutdown();
}
