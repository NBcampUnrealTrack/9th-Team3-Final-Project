#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "knightGameUserSettings.generated.h"

/** A current physical display. Index is only a UI hint; ID is the persisted identity. */
struct FKnightDisplayInfo
{
	FString ID;
	/** 화면에 보이는 이름("모니터 1 (주 모니터) · 이름"). 설정 값으로는 Index를 쓴다. */
	FText Label;
	int32 Index = INDEX_NONE;
	FIntPoint DesktopResolution = FIntPoint::ZeroValue;
	FIntPoint WorkAreaSize = FIntPoint::ZeroValue;
	int32 DPI = 0;
	bool bPrimary = false;
};

/** User-facing DLSS Super Resolution modes only. Off preserves the existing upscaler. */
UENUM(BlueprintType)
enum class EknightDLSSMode : uint8
{
	Off,
	Quality,
	Balanced,
	Performance
};

USTRUCT(BlueprintType)
struct FKnightGraphicsChoice
{
	GENERATED_BODY()

	static constexpr bool DefaultMotionBlur = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) TEnumAsByte<EWindowMode::Type> WindowMode = EWindowMode::WindowedFullscreen;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FIntPoint Resolution = FIntPoint(1920, 1080);
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayID;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 DisplayIndex = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 FrameRateLimit = 60;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bVSync = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AntiAliasing = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Shadows = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Textures = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Effects = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PostProcess = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ViewDistance = 3;
	/**
	 * 설정창에 행이 없는 나머지 품질 그룹(GI·반사·셰이딩·폴리지·지형)을 한 값으로 묶는다. 전체 품질 프리셋이 함께 바꾼다.
	 * 이 값이 없으면 '낮음'을 골라도 Lumen GI·반사가 '매우 높음'으로 남아 GPU를 크게 쓴다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SceneQuality = 3;
	/** Zero uses the project's native screen-percentage policy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RenderScale = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMotionBlur = DefaultMotionBlur;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EknightDLSSMode DLSSMode = EknightDLSSMode::Off;

	bool operator==(const FKnightGraphicsChoice& Other) const;
	bool operator!=(const FKnightGraphicsChoice& Other) const { return !(*this == Other); }
};

/** Anti-aliasing / upscaling method. Vendor upscalers (DLSS, FSR, XeSS) are added here when their plugins are. */
UENUM(BlueprintType)
enum class EknightUpscaler : uint8
{
	TSR UMETA(DisplayName="Temporal Super Resolution"),
	TAA UMETA(DisplayName="Temporal AA"),
	None UMETA(DisplayName="Off")
};

/**
 * Machine settings (GameUserSettings.ini): resolution, quality, frame rate from the engine, plus the upscaler
 * and motion blur. Everything that follows the player instead of the machine is in UknightSharedSettings.
 * Registered as GameUserSettingsClassName in DefaultEngine.ini.
 */
UCLASS()
class KNIGHT_API UknightGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static UknightGameUserSettings* Get();

	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;
	virtual void SaveSettings() override;
	virtual void ApplyNonResolutionSettings() override;
	bool NeedsStartupBenchmark() const;
	void ApplyStartupBenchmark();

	/**
	 * Called only from GameInstance::Init, once per real game process. Restores the pending graphics, which are the
	 * previous display settings when the game closed before a display change was kept.
	 */
	bool ApplyPendingGraphicsAtStartup();
	/**
	 * Applies and saves Choice right away. With RevertTo, RevertTo is also saved as pending until ConfirmGraphics, so
	 * a display change that leaves a black screen is undone on the next launch even when the game is killed.
	 * bRestoring skips the option checks: going back to values the game already ran with must not be refused.
	 */
	bool ApplyGraphicsNow(const FKnightGraphicsChoice& Choice, const FKnightGraphicsChoice* RevertTo, FText& Error, bool bRestoring = false);
	/** Keeps the graphics applied by ApplyGraphicsNow and drops the pending revert. */
	void ConfirmGraphics();
	FKnightGraphicsChoice GetActiveGraphics() const;
	bool HasPendingGraphics() const { return bHasPendingGraphics; }
	/** True once after startup restored the previous display settings. */
	bool ConsumeGraphicsRevertedNotice();
	static bool ValidateGraphics(const FKnightGraphicsChoice& Choice, FText& Error);
	/** Loose check for restoring earlier values: a real window mode and a size the window can take. */
	static bool IsRestorableGraphics(const FKnightGraphicsChoice& Choice);
	static void GetSupportedResolutions(TArray<FIntPoint>& OutResolutions);
	static void GetSupportedResolutions(const FKnightGraphicsChoice& Choice, TArray<FIntPoint>& OutResolutions);
	static void GetConnectedDisplays(TArray<FKnightDisplayInfo>& OutDisplays);
	/** ID wins over the transient enumeration index. A missing saved ID returns the primary display. */
	static bool ResolveDisplay(const FString& ID, int32 Index, FKnightDisplayInfo& OutDisplay);
	/** Replaces a disconnected saved display with the primary without resetting other settings. */
	void RestoreDisconnectedDisplay();
	/** Startup display correction may precede viewport creation; consume it after OnStart. */
	bool ConsumeStartupDisplayRefresh();
	/** Reapply saved DLSS after the rendering plugin's PostEngineInit modules are available. */
	void ApplyDLSSAtStartup();
	/** Apply the independent motion-blur settings after scalability and at session startup. */
	void ApplyMotionBlurSettings();
	static bool IsDLSSModeSupported(EknightDLSSMode Mode, FIntPoint OutputResolution);

	UFUNCTION(BlueprintCallable, Category="Knight|Settings")
	void SetUpscaler(EknightUpscaler NewUpscaler) { Upscaler = NewUpscaler; }

	UFUNCTION(BlueprintPure, Category="Knight|Settings")
	EknightUpscaler GetUpscaler() const { return Upscaler; }

	UFUNCTION(BlueprintCallable, Category="Knight|Settings")
	void SetMotionBlurEnabled(bool bEnabled) { bMotionBlurEnabled = bEnabled; }

	UFUNCTION(BlueprintPure, Category="Knight|Settings")
	bool IsMotionBlurEnabled() const { return bMotionBlurEnabled; }

private:
	/** Sets the engine values without applying them. */
	void SetGraphics(const FKnightGraphicsChoice& Choice);
	/** GI·반사·셰이딩·폴리지·지형 품질을 한꺼번에 정한다(적용은 하지 않음). */
	void SetSceneQuality(int32 Quality);
	void ApplyDLSSRendering();

	UPROPERTY(Config)
	FKnightGraphicsChoice PendingGraphics;

	UPROPERTY(Config)
	bool bHasPendingGraphics = false;

	UPROPERTY(Config)
	bool bKnightGraphicsInitialized = false;

	UPROPERTY(Config)
	int32 PendingGraphicsSaveSerial = 0;

	bool bGraphicsRevertedNotice = false;
	TOptional<bool> bHadGraphicsOnDiskAtLaunch;
	bool bNeedsStartupDisplayRefresh = false;

	UPROPERTY(Config)
	EknightUpscaler Upscaler = EknightUpscaler::TSR;

	UPROPERTY(Config)
	bool bMotionBlurEnabled = FKnightGraphicsChoice::DefaultMotionBlur;

	UPROPERTY(Config)
	EknightDLSSMode DLSSMode = EknightDLSSMode::Off;

	/** Stored outside the three save slots, so turning DLSS off after a restart restores the prior render scale. */
	UPROPERTY(Config)
	bool bHasPreDLSSScreenPercentage = false;

	UPROPERTY(Config)
	float PreDLSSScreenPercentage = 100.f;

	UPROPERTY(Config)
	int32 PreDLSSTemporalAAUpscaler = 1;

	UPROPERTY(Config)
	int32 PreDLSSTemporalAAUpsampling = 1;

	bool bDLSSRuntimeActive = false;
};
