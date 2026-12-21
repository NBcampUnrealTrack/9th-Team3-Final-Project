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
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/OnlineExternalUIInterface.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "OnlineSubsystem.h"

namespace
{
	// Native devices such as SDL can still deliver controller events while the overlay owns input.
	class FKnightOverlayInputBlocker final : public IInputProcessor
	{
	public:
		virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
		virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent&) override { return true; }
		virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent&) override { return true; }
		virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent&) override { return true; }
		virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent&) override { return true; }
		virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return true; }
		virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent&) override { return true; }
		virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return true; }
		virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return true; }
	};
}

void UKnightGameInstance::HandleSteamOverlay(bool bOpen)
{
	if (OverlayInputBlocker.IsValid() == bOpen) return;
	APlayerController* Controller = GetFirstLocalPlayerController();
	if (Controller) Controller->FlushPressedKeys();
	if (bOpen)
	{
		if (!FSlateApplication::IsInitialized()) return;
		OverlayInputBlocker = MakeShared<FKnightOverlayInputBlocker>();
		FSlateApplication::Get().RegisterInputPreProcessor(OverlayInputBlocker, FInputPreprocessorRegistrationKey{EInputPreProcessorType::PreGame, 0});
		if (Controller && !Controller->GetWorld()->IsPaused() && Controller->SetPause(true))
		{
			OverlayPausedController = Controller;
		}
	}
	else
	{
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(OverlayInputBlocker);
		OverlayInputBlocker.Reset();
		// Leave a pre-existing menu pause intact. Never resume a new world after travel.
		if (Controller && OverlayPausedController.Get() == Controller) Controller->SetPause(false);
		OverlayPausedController.Reset();
	}
}

void UKnightGameInstance::Init()
{
	Super::Init();
	if (!GIsEditor)
	{
		IOnlineSubsystem* Platform = IOnlineSubsystem::Get();
		const bool bSteam = Platform && Platform->GetSubsystemName() == TEXT("STEAM");
#if UE_BUILD_SHIPPING && PLATFORM_WINDOWS
		// OSS checks the subscription during initialization. Do not accept a fallback to NULL.
		const IOnlineIdentityPtr Identity = bSteam ? Platform->GetIdentityInterface() : nullptr;
		const FUniqueNetIdPtr User = Identity ? Identity->GetUniquePlayerId(0) : nullptr;
		if (!bSteam || Platform->GetAppId() != TEXT("5895680") || !User || !User->IsValid())
		{
			FPlatformMisc::RequestExit(false);
			return;
		}
#endif
		if (bSteam)
		{
			if (IOnlineExternalUIPtr ExternalUI = Platform->GetExternalUIInterface())
			{
				SteamOverlayHandle = ExternalUI->AddOnExternalUIChangeDelegate_Handle(
					FOnExternalUIChangeDelegate::CreateUObject(this, &ThisClass::HandleSteamOverlay));
			}
		}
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
	if (SteamOverlayHandle.IsValid())
	{
		if (IOnlineSubsystem* Platform = IOnlineSubsystem::Get())
		{
			if (IOnlineExternalUIPtr ExternalUI = Platform->GetExternalUIInterface())
				ExternalUI->ClearOnExternalUIChangeDelegate_Handle(SteamOverlayHandle);
		}
		SteamOverlayHandle.Reset();
	}
	HandleSteamOverlay(false);
	FCoreDelegates::OnEndFrame.Remove(BenchmarkFrameHandle);
	ReleaseStartupGraphicsScreen();
	Super::Shutdown();
}
