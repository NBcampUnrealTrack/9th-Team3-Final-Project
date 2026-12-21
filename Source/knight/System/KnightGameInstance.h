#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "KnightGameInstance.generated.h"

class ULoadingProcessTask;
class IInputProcessor;

/** Process lifetime entry point. State remains in the save, progression, flow and raid subsystems. */
UCLASS()
class KNIGHT_API UKnightGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;
	virtual void OnStart() override;
	virtual void Shutdown() override;
	bool IsCheckingGraphics() const { return bCheckingGraphics; }

private:
	void HandleSteamOverlay(bool bOpen);
	FDelegateHandle SteamOverlayHandle;
	TSharedPtr<IInputProcessor> OverlayInputBlocker;
	TWeakObjectPtr<APlayerController> OverlayPausedController;
	void FinishStartupGraphicsOnFrame();
	void ReleaseStartupGraphicsScreen();
	bool bCheckingGraphics = false;
	uint64 BenchmarkStartFrame = 0;
	FDelegateHandle BenchmarkFrameHandle;
	UPROPERTY(Transient)
	TObjectPtr<ULoadingProcessTask> GraphicsLoadingTask;
};
