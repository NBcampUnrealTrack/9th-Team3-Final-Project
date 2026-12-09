#include "Settings/knightGameUserSettings.h"

#include "Engine/Engine.h"
#include "GenericPlatform/GenericApplication.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "RHI.h"
#include "Modules/ModuleManager.h"
#include "DLSSLibrary.h"
#include "knight.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
	void SetConsoleInt(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* const Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, ECVF_SetByGameSetting);
		}
	}

	void SetConsoleFloat(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* const Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Value, ECVF_SetByGameSetting);
		}
	}

	UDLSSMode ToVendorMode(EknightDLSSMode Mode)
	{
		switch (Mode)
		{
		case EknightDLSSMode::Quality: return UDLSSMode::Quality;
		case EknightDLSSMode::Balanced: return UDLSSMode::Balanced;
		case EknightDLSSMode::Performance: return UDLSSMode::Performance;
		default: return UDLSSMode::Off;
		}
	}

	bool IsGraphicsStateSaved(int32 Serial, bool bPending)
	{
		GConfig->Flush(false, GGameUserSettingsIni);
		const FString FilePath = FConfigCacheIni::GetDestIniFilename(*GGameUserSettingsIni, nullptr, *FPaths::GeneratedConfigDir());
		FString Contents;
		const bool bLoaded = FFileHelper::LoadFileToString(Contents, *FilePath);
		const bool bSerialSaved = Contents.Contains(FString::Printf(TEXT("PendingGraphicsSaveSerial=%d"), Serial));
		const bool bPendingSaved = Contents.Contains(bPending ? TEXT("bHasPendingGraphics=True") : TEXT("bHasPendingGraphics=False"));
		if (!bLoaded || !bSerialSaved || !bPendingSaved)
		{
			UE_LOG(Logknight, Warning, TEXT("Graphics save verification failed: file=%s loaded=%d serial=%d pending=%d"),
				*FilePath, bLoaded, bSerialSaved, bPendingSaved);
		}
		return bLoaded && bSerialSaved && bPendingSaved;
	}
}

bool FKnightGraphicsChoice::operator==(const FKnightGraphicsChoice& Other) const
{
	return WindowMode == Other.WindowMode && Resolution == Other.Resolution
		&& DisplayID == Other.DisplayID && DisplayIndex == Other.DisplayIndex
		&& FrameRateLimit == Other.FrameRateLimit && bVSync == Other.bVSync
		&& AntiAliasing == Other.AntiAliasing && Shadows == Other.Shadows
		&& Textures == Other.Textures && Effects == Other.Effects
		&& PostProcess == Other.PostProcess && ViewDistance == Other.ViewDistance
		&& SceneQuality == Other.SceneQuality
		&& FMath::IsNearlyEqual(RenderScale, Other.RenderScale)
		&& bMotionBlur == Other.bMotionBlur && DLSSMode == Other.DLSSMode;
}

UknightGameUserSettings* UknightGameUserSettings::Get()
{
	return GEngine ? Cast<UknightGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

void UknightGameUserSettings::LoadSettings(bool bForceReload)
{
	// GameEngine validates and can save defaults before the game instance or title exists.
	if (!bHadGraphicsOnDiskAtLaunch.IsSet() && !GIsEditor && !IsRunningCommandlet() && !IsRunningDedicatedServer())
	{
		const FString Path = FConfigCacheIni::GetDestIniFilename(*GGameUserSettingsIni, nullptr, *FPaths::GeneratedConfigDir());
		FConfigFile Disk;
		Disk.Read(Path);
		const FConfigSection* Quality = Disk.FindSection(TEXT("ScalabilityGroups"));
		bool bSavedQuality = false;
		if (Quality)
		{
			for (const auto& Entry : *Quality)
			{
				if (Entry.Key.ToString().StartsWith(TEXT("sg."))) { bSavedQuality = true; break; }
			}
		}
		const auto HasDisplaySettings = [&Disk](const FString& Name)
		{
			const FConfigSection* Section = Disk.FindSection(Name);
			return Section && (Section->Contains(TEXT("ResolutionSizeX")) || Section->Contains(TEXT("FullscreenMode"))
				|| Section->Contains(TEXT("bUseVSync")) || Section->Contains(TEXT("bMotionBlurEnabled"))
				|| Section->Contains(TEXT("FrameRateLimit")) || Section->Contains(TEXT("DLSSMode")));
		};
		bHadGraphicsOnDiskAtLaunch = bSavedQuality || HasDisplaySettings(GetClass()->GetPathName())
			|| HasDisplaySettings(TEXT("/Script/Engine.GameUserSettings"));
	}
	Super::LoadSettings(bForceReload);
	if (bHasPendingGraphics)
	{
		// An older unconfirmed display change did not snapshot the native render scale.
		FString SerializedChoice;
		if (GConfig->GetString(*GetClass()->GetPathName(), TEXT("PendingGraphics"), SerializedChoice, GGameUserSettingsIni)
			&& !SerializedChoice.Contains(TEXT("RenderScale=")))
		{
			PendingGraphics.RenderScale = ScalabilityQuality.ResolutionQuality;
		}
	}
}

bool UknightGameUserSettings::NeedsStartupBenchmark() const
{
	return bHadGraphicsOnDiskAtLaunch.IsSet() && !bHadGraphicsOnDiskAtLaunch.GetValue()
		&& !bKnightGraphicsInitialized && !bHasPendingGraphics;
}

void UknightGameUserSettings::SaveSettings()
{
	// The engine saves once during boot. If startup is interrupted before measurement,
	// those temporary defaults must not look like a returning player's graphics profile.
	if (!NeedsStartupBenchmark())
	{
		Super::SaveSettings();
	}
}

void UknightGameUserSettings::ApplyStartupBenchmark()
{
	if (!NeedsStartupBenchmark()) return;

	const double Start = FPlatformTime::Seconds();
	bool bMeasured = false;
	if (FApp::CanEverRender() && !GUsingNullRHI)
	{
		const Scalability::FQualityLevels Original = ScalabilityQuality;
		RunHardwareBenchmark();
		const Scalability::FQualityLevels Measured = ScalabilityQuality;
		ScalabilityQuality = Original;
		const auto IsScore = [](float Value) { return FMath::IsFinite(Value) && Value > 0.f; };
		bMeasured = IsScore(GetLastCPUBenchmarkResult()) && IsScore(GetLastGPUBenchmarkResult())
			&& Measured.CPUBenchmarkSteps.ContainsByPredicate(IsScore) && Measured.GPUBenchmarkSteps.ContainsByPredicate(IsScore)
			&& IsScore(Measured.ResolutionQuality);
		if (bMeasured)
		{
			SetAntiAliasingQuality(Measured.AntiAliasingQuality);
			SetViewDistanceQuality(Measured.ViewDistanceQuality);
			SetSceneQuality(Measured.GlobalIlluminationQuality);
			SetShadowQuality(Measured.ShadowQuality);
			SetTextureQuality(Measured.TextureQuality);
			SetVisualEffectQuality(Measured.EffectsQuality);
			SetPostProcessingQuality(Measured.PostProcessQuality);
			SetResolutionScaleValueEx(Measured.ResolutionQuality);
			ApplyNonResolutionSettings();
		}
	}
	const double Elapsed = FPlatformTime::Seconds() - Start;
	const bool bSaved = ApplyPendingGraphicsAtStartup();
	UE_LOG(Logknight, Display, TEXT("Startup graphics benchmark: measured=%d seconds=%.3f CPU=%.1f GPU=%.1f AA=%d view=%d shadows=%d textures=%d effects=%d post=%d scale=%.2f saved=%d"),
		bMeasured, Elapsed, GetLastCPUBenchmarkResult(), GetLastGPUBenchmarkResult(), GetAntiAliasingQuality(), GetViewDistanceQuality(),
		GetShadowQuality(), GetTextureQuality(), GetVisualEffectQuality(), GetPostProcessingQuality(), ScalabilityQuality.ResolutionQuality, bSaved);
}

void UknightGameUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	SetFrameRateLimit(60.f);
	Upscaler = EknightUpscaler::TSR;
	bMotionBlurEnabled = FKnightGraphicsChoice::DefaultMotionBlur;
	DLSSMode = EknightDLSSMode::Off;
	bHasPreDLSSScreenPercentage = false;
}

void UknightGameUserSettings::GetSupportedResolutions(TArray<FIntPoint>& OutResolutions)
{
	OutResolutions.Reset();
	TArray<FIntPoint> Fullscreen;
	TArray<FIntPoint> Windowed;
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(Fullscreen);
	UKismetSystemLibrary::GetConvenientWindowedResolutions(Windowed);
	for (const FIntPoint& Size : Fullscreen) if (Size.X > 0 && Size.Y > 0) OutResolutions.AddUnique(Size);
	for (const FIntPoint& Size : Windowed) if (Size.X > 0 && Size.Y > 0) OutResolutions.AddUnique(Size);
	OutResolutions.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });
}

void UknightGameUserSettings::GetConnectedDisplays(TArray<FKnightDisplayInfo>& OutDisplays)
{
	OutDisplays.Reset();
	FDisplayMetrics Metrics;
	FDisplayMetrics::RebuildDisplayMetrics(Metrics);
	for (int32 Index = 0; Index < Metrics.MonitorInfo.Num(); ++Index)
	{
		const FMonitorInfo& Monitor = Metrics.MonitorInfo[Index];
		FKnightDisplayInfo& Display = OutDisplays.AddDefaulted_GetRef();
		Display.ID = Monitor.ID;
		Display.Index = Index;
		Display.DesktopResolution = FIntPoint(Monitor.DisplayRect.Right - Monitor.DisplayRect.Left,
			Monitor.DisplayRect.Bottom - Monitor.DisplayRect.Top);
		Display.WorkAreaSize = FIntPoint(Monitor.WorkArea.Right - Monitor.WorkArea.Left,
			Monitor.WorkArea.Bottom - Monitor.WorkArea.Top);
		Display.DPI = Monitor.DPI;
		Display.bPrimary = Monitor.bIsPrimary;
		Display.Label = FText::Format(Monitor.bIsPrimary
				? NSLOCTEXT("KnightSettings", "PrimaryMonitorName", "모니터 {0} (주 모니터)")
				: NSLOCTEXT("KnightSettings", "MonitorName", "모니터 {0}"), FText::AsNumber(Index + 1));
		if (!Monitor.FriendlyName.IsEmpty())
		{
			// 모니터 제품 이름은 번역하지 않는다
			Display.Label = FText::Format(NSLOCTEXT("KnightSettings", "MonitorWithProduct", "{0} · {1}"),
				Display.Label, FText::AsCultureInvariant(Monitor.FriendlyName));
		}
	}
}

bool UknightGameUserSettings::ResolveDisplay(const FString& ID, int32 Index, FKnightDisplayInfo& OutDisplay)
{
	TArray<FKnightDisplayInfo> Displays;
	GetConnectedDisplays(Displays);
	if (Displays.IsEmpty()) return false;
	if (!ID.IsEmpty())
	{
		if (Displays.IsValidIndex(Index) && Displays[Index].ID == ID)
		{
			OutDisplay = Displays[Index];
			return true;
		}
		if (const FKnightDisplayInfo* Found = Displays.FindByPredicate([&ID](const FKnightDisplayInfo& Display) { return Display.ID == ID; }))
		{
			OutDisplay = *Found;
			return true;
		}
		// A former index may now name a different screen. Use the primary instead.
	}
	else if (Displays.IsValidIndex(Index))
	{
		OutDisplay = Displays[Index];
		return true;
	}
	const FKnightDisplayInfo* Primary = Displays.FindByPredicate([](const FKnightDisplayInfo& Display) { return Display.bPrimary; });
	OutDisplay = Primary ? *Primary : Displays[0];
	return true;
}

void UknightGameUserSettings::GetSupportedResolutions(const FKnightGraphicsChoice& Choice, TArray<FIntPoint>& OutResolutions)
{
	OutResolutions.Reset();
	FKnightDisplayInfo Display;
	if (!ResolveDisplay(Choice.DisplayID, Choice.DisplayIndex, Display)) return;
	if (Choice.WindowMode == EWindowMode::WindowedFullscreen)
	{
		OutResolutions.Add(Display.DesktopResolution);
		return;
	}
	if (Choice.WindowMode == EWindowMode::Fullscreen)
	{
#if PLATFORM_WINDOWS
		// FMonitorInfo.Name is a hardware label on Windows, not the \\.\DISPLAYn
		// adapter path required by EnumDisplaySettings. Match its stable ID first.
		FString AdapterName;
		for (DWORD AdapterIndex = 0; AdapterName.IsEmpty(); ++AdapterIndex)
		{
			DISPLAY_DEVICE Adapter = {};
			Adapter.cb = sizeof(Adapter);
			if (!EnumDisplayDevices(nullptr, AdapterIndex, &Adapter, 0)) break;
			if (!(Adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
			for (DWORD MonitorIndex = 0; ; ++MonitorIndex)
			{
				DISPLAY_DEVICE Monitor = {};
				Monitor.cb = sizeof(Monitor);
				if (!EnumDisplayDevices(Adapter.DeviceName, MonitorIndex, &Monitor, 0)) break;
				if ((Monitor.StateFlags & DISPLAY_DEVICE_ACTIVE) && FString(Monitor.DeviceID) == Display.ID)
				{
					AdapterName = Adapter.DeviceName;
					break;
				}
			}
		}
		if (!AdapterName.IsEmpty())
		{
			for (DWORD ModeIndex = 0; ; ++ModeIndex)
			{
				DEVMODE Mode = {};
				Mode.dmSize = sizeof(Mode);
				if (!EnumDisplaySettings(*AdapterName, ModeIndex, &Mode)) break;
				const FIntPoint Size(static_cast<int32>(Mode.dmPelsWidth), static_cast<int32>(Mode.dmPelsHeight));
				if (Size.X >= 640 && Size.Y >= 480) OutResolutions.AddUnique(Size);
			}
		}
#endif
		if (OutResolutions.IsEmpty())
		{
			TArray<FIntPoint> General;
			GetSupportedResolutions(General);
			for (const FIntPoint& Size : General)
			{
				if (Size.X <= Display.DesktopResolution.X && Size.Y <= Display.DesktopResolution.Y)
					OutResolutions.AddUnique(Size);
			}
		}
	}
	else
	{
		TArray<FIntPoint> General;
		GetSupportedResolutions(General);
		for (const FIntPoint& Size : General)
		{
			int32 OuterWidth = Size.X;
			int32 OuterHeight = Size.Y;
#if PLATFORM_WINDOWS
			RECT WindowRect = {0, 0, Size.X, Size.Y};
			if (AdjustWindowRectExForDpi(&WindowRect, WS_OVERLAPPEDWINDOW, false, 0,
				Display.DPI > 0 ? Display.DPI : 96))
			{
				OuterWidth = WindowRect.right - WindowRect.left;
				OuterHeight = WindowRect.bottom - WindowRect.top;
			}
#endif
			if (OuterWidth <= Display.WorkAreaSize.X && OuterHeight <= Display.WorkAreaSize.Y)
				OutResolutions.AddUnique(Size);
		}
	}
	OutResolutions.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });
}

bool UknightGameUserSettings::ValidateGraphics(const FKnightGraphicsChoice& Choice, FText& Error)
{
	FKnightDisplayInfo Display;
	if (!ResolveDisplay(Choice.DisplayID, Choice.DisplayIndex, Display))
	{
		Error = NSLOCTEXT("KnightSettings", "NoMonitor", "사용 가능한 모니터가 없습니다.");
		return false;
	}
	if (!Choice.DisplayID.IsEmpty() && Choice.DisplayID != Display.ID)
	{
		Error = NSLOCTEXT("KnightSettings", "DisconnectedMonitor", "선택한 모니터가 연결되어 있지 않습니다.");
		return false;
	}
	if (Choice.WindowMode != EWindowMode::Fullscreen && Choice.WindowMode != EWindowMode::Windowed
		&& Choice.WindowMode != EWindowMode::WindowedFullscreen)
	{
		Error = NSLOCTEXT("KnightSettings", "InvalidMode", "화면 모드가 올바르지 않습니다.");
		return false;
	}
	if (Choice.FrameRateLimit != 30 && Choice.FrameRateLimit != 60 && Choice.FrameRateLimit != 90
		&& Choice.FrameRateLimit != 120 && Choice.FrameRateLimit != 144 && Choice.FrameRateLimit != 165
		&& Choice.FrameRateLimit != 240)
	{
		Error = NSLOCTEXT("KnightSettings", "InvalidFPS", "FPS 제한을 확인해 주세요.");
		return false;
	}
	for (int32 Quality : {Choice.AntiAliasing, Choice.Shadows, Choice.Textures, Choice.Effects, Choice.PostProcess, Choice.ViewDistance, Choice.SceneQuality})
	{
		if (Quality < 0 || Quality > 3)
		{
			Error = NSLOCTEXT("KnightSettings", "InvalidQuality", "그래픽 품질 값이 올바르지 않습니다.");
			return false;
		}
	}
	if (!FMath::IsFinite(Choice.RenderScale) || Choice.RenderScale < 0.f || Choice.RenderScale > Scalability::MaxResolutionScale)
	{
		Error = NSLOCTEXT("KnightSettings", "InvalidRenderScale", "렌더 스케일 값을 확인해 주세요.");
		return false;
	}
	if (Choice.WindowMode == EWindowMode::WindowedFullscreen && Choice.Resolution != Display.DesktopResolution)
	{
		Error = NSLOCTEXT("KnightSettings", "BorderlessDesktop", "테두리 없는 창모드는 데스크톱 해상도를 사용합니다.");
		return false;
	}
	TArray<FIntPoint> Resolutions;
	GetSupportedResolutions(Choice, Resolutions);
	if (Choice.Resolution.X < 640 || Choice.Resolution.Y < 480 || !Resolutions.Contains(Choice.Resolution))
	{
		Error = NSLOCTEXT("KnightSettings", "InvalidResolution", "지원하지 않는 해상도입니다.");
		return false;
	}
	if (Choice.DLSSMode != EknightDLSSMode::Off && !IsDLSSModeSupported(Choice.DLSSMode, Choice.Resolution))
	{
		Error = NSLOCTEXT("KnightSettings", "UnsupportedDLSSMode", "선택한 DLSS 모드는 현재 환경에서 지원하지 않습니다.");
		return false;
	}
	return true;
}

bool UknightGameUserSettings::IsRestorableGraphics(const FKnightGraphicsChoice& Choice)
{
	const bool bMode = Choice.WindowMode == EWindowMode::Fullscreen || Choice.WindowMode == EWindowMode::Windowed
		|| Choice.WindowMode == EWindowMode::WindowedFullscreen;
	return bMode && Choice.Resolution.X >= 640 && Choice.Resolution.Y >= 480;
}

FKnightGraphicsChoice UknightGameUserSettings::GetActiveGraphics() const
{
	FKnightGraphicsChoice Result;
	Result.WindowMode = GetFullscreenMode();
	Result.Resolution = GetScreenResolution();
	Result.DisplayID = GetDisplayID();
	Result.DisplayIndex = GetDisplayIndex();
	FKnightDisplayInfo Display;
	if (ResolveDisplay(Result.DisplayID, Result.DisplayIndex, Display))
	{
		Result.DisplayID = Display.ID;
		Result.DisplayIndex = Display.Index;
	}
	// Borderless always covers the desktop; the stored size can be stale (engine defaults keep the windowed size).
	if (Result.WindowMode == EWindowMode::WindowedFullscreen)
	{
		if (Display.DesktopResolution.X > 0 && Display.DesktopResolution.Y > 0) Result.Resolution = Display.DesktopResolution;
	}
	Result.FrameRateLimit = GetFrameRateLimit() > 0.f ? FMath::RoundToInt(GetFrameRateLimit()) : 60;
	Result.bVSync = IsVSyncEnabled();
	Result.AntiAliasing = GetAntiAliasingQuality();
	Result.Shadows = GetShadowQuality();
	Result.Textures = GetTextureQuality();
	Result.Effects = GetVisualEffectQuality();
	Result.PostProcess = GetPostProcessingQuality();
	Result.ViewDistance = GetViewDistanceQuality();
	// 다섯 그룹은 늘 같은 값으로 정하므로 GI 값을 대표로 읽는다.
	Result.SceneQuality = GetGlobalIlluminationQuality();
	Result.RenderScale = ScalabilityQuality.ResolutionQuality;
	Result.bMotionBlur = bMotionBlurEnabled;
	Result.DLSSMode = DLSSMode;
	return Result;
}

bool UknightGameUserSettings::ApplyGraphicsNow(const FKnightGraphicsChoice& Choice, const FKnightGraphicsChoice* RevertTo, FText& Error, bool bRestoring)
{
	if (bRestoring ? !IsRestorableGraphics(Choice) : !ValidateGraphics(Choice, Error))
	{
		if (bRestoring) Error = NSLOCTEXT("KnightSettings", "RestoreInvalid", "이전 화면 설정을 복구하지 못했습니다.");
		return false;
	}
	if (RevertTo)
	{
		PendingGraphics = *RevertTo;
	}
	bHasPendingGraphics = RevertTo != nullptr;
	bKnightGraphicsInitialized = true;
	PendingGraphicsSaveSerial = PendingGraphicsSaveSerial == MAX_int32 ? 1 : PendingGraphicsSaveSerial + 1;
	SetGraphics(Choice);
	// ApplySettings also saves GameUserSettings.ini.
	ApplySettings(false);
	if (!bHasPendingGraphics)
	{
		ConfirmVideoMode();
		SaveSettings();
	}
	if (!IsGraphicsStateSaved(PendingGraphicsSaveSerial, bHasPendingGraphics))
	{
		Error = NSLOCTEXT("KnightSettings", "GraphicsSaveFailed", "그래픽 설정을 저장하지 못했습니다. 저장 위치를 확인해 주세요.");
		return false;
	}
	return true;
}

void UknightGameUserSettings::ConfirmGraphics()
{
	if (!bHasPendingGraphics) return;
	bHasPendingGraphics = false;
	ConfirmVideoMode();
	SaveSettings();
}

void UknightGameUserSettings::SetGraphics(const FKnightGraphicsChoice& Choice)
{
	SetDisplayProperties(Choice.DisplayID, Choice.DisplayIndex);
	SetFullscreenMode(Choice.WindowMode);
	SetScreenResolution(Choice.Resolution);
	SetFrameRateLimit(Choice.FrameRateLimit);
	SetVSyncEnabled(Choice.bVSync);
	SetAntiAliasingQuality(Choice.AntiAliasing);
	SetShadowQuality(Choice.Shadows);
	SetTextureQuality(Choice.Textures);
	SetVisualEffectQuality(Choice.Effects);
	SetPostProcessingQuality(Choice.PostProcess);
	SetViewDistanceQuality(Choice.ViewDistance);
	SetSceneQuality(Choice.SceneQuality);
	if (Choice.RenderScale > 0.f)
	{
		SetResolutionScaleValueEx(Choice.RenderScale);
	}
	else
	{
		if (ScalabilityQuality.ResolutionQuality > 0.f)
		{
			// Choosing Auto while also turning DLSS off supersedes its saved native percentage.
			if (bHasPreDLSSScreenPercentage) PreDLSSScreenPercentage = 0.f;
			if (IConsoleVariable* Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
				Scale->Unset(ECVF_SetByScalability);
		}
		ScalabilityQuality.ResolutionQuality = 0.f;
	}
	bMotionBlurEnabled = Choice.bMotionBlur;
	DLSSMode = Choice.DLSSMode;
}

void UknightGameUserSettings::SetSceneQuality(int32 Quality)
{
	SetGlobalIlluminationQuality(Quality);
	SetReflectionQuality(Quality);
	SetShadingQuality(Quality);
	SetFoliageQuality(Quality);
	SetLandscapeQuality(Quality);
}

bool UknightGameUserSettings::ApplyPendingGraphicsAtStartup()
{
	if (!bHasPendingGraphics)
	{
		RestoreDisconnectedDisplay();
		if (!bKnightGraphicsInitialized && GetFrameRateLimit() <= 0.f)
		{
			SetFrameRateLimit(60.f);
			ApplySettings(false);
		}
		bKnightGraphicsInitialized = true;
		SaveSettings();
		return IsGraphicsStateSaved(PendingGraphicsSaveSerial, false);
	}
	// Pending values are the display the game ran with before an unkept change, so only the loose check applies.
	if (!IsRestorableGraphics(PendingGraphics))
	{
		UE_LOG(Logknight, Warning, TEXT("Pending graphics are not restorable; keeping the current ones."));
		bHasPendingGraphics = false;
		SaveSettings();
		return false;
	}
	FKnightGraphicsChoice Desired = PendingGraphics;
	FKnightDisplayInfo PendingDisplay;
	if (ResolveDisplay(Desired.DisplayID, Desired.DisplayIndex, PendingDisplay))
	{
		Desired.DisplayID = PendingDisplay.ID;
		Desired.DisplayIndex = PendingDisplay.Index;
		if (Desired.WindowMode == EWindowMode::WindowedFullscreen) Desired.Resolution = PendingDisplay.DesktopResolution;
	}
	SetGraphics(Desired);
	// Engine init has already loaded the unconfirmed scalability CVars. ApplySettings
	// skips these until init is complete, while SaveSettings serializes the live CVars.
	if (bEnableScalabilitySettings && !GEngine->IsInitialized())
	{
		Scalability::SetQualityLevels(ScalabilityQuality);
	}
	// The startup window is created with command-line overrides. Use that same mode
	// for the swap chain while retaining the restored display preferences on disk.
	ApplySettings(true);
	bNeedsStartupDisplayRefresh = true;
	const FKnightGraphicsChoice Applied = GetActiveGraphics();
	if (Applied != Desired)
	{
		UE_LOG(Logknight, Warning, TEXT("Pending graphics could not be applied at startup."));
		return false;
	}
	bHasPendingGraphics = false;
	bKnightGraphicsInitialized = true;
	ConfirmVideoMode();
	SaveSettings();
	if (!IsGraphicsStateSaved(PendingGraphicsSaveSerial, false))
	{
		bHasPendingGraphics = true;
		UE_LOG(Logknight, Warning, TEXT("Applied graphics could not be confirmed on disk."));
		return false;
	}
	bGraphicsRevertedNotice = true;
	return true;
}

void UknightGameUserSettings::RestoreDisconnectedDisplay()
{
	const FString SavedID = GetDisplayID();
	if (SavedID.IsEmpty()) return;
	FKnightDisplayInfo Display;
	if (!ResolveDisplay(SavedID, GetDisplayIndex(), Display) || Display.ID == SavedID) return;
	UE_LOG(Logknight, Warning, TEXT("Saved display %s is disconnected; using primary display %s."), *SavedID, *Display.ID);
	FKnightGraphicsChoice Choice = GetActiveGraphics();
	Choice.DisplayID = Display.ID;
	Choice.DisplayIndex = Display.Index;
	if (Choice.WindowMode == EWindowMode::WindowedFullscreen) Choice.Resolution = Display.DesktopResolution;
	else
	{
		TArray<FIntPoint> Sizes;
		GetSupportedResolutions(Choice, Sizes);
		if (!Sizes.Contains(Choice.Resolution) && !Sizes.IsEmpty())
			Choice.Resolution = Sizes.Contains(Display.DesktopResolution) ? Display.DesktopResolution : Sizes.Last();
	}
	SetGraphics(Choice);
	ApplySettings(false);
	ConfirmVideoMode();
	SaveSettings();
	bNeedsStartupDisplayRefresh = true;
}

bool UknightGameUserSettings::ConsumeStartupDisplayRefresh()
{
	const bool bRefresh = bNeedsStartupDisplayRefresh;
	bNeedsStartupDisplayRefresh = false;
	return bRefresh;
}

bool UknightGameUserSettings::ConsumeGraphicsRevertedNotice()
{
	const bool bResult = bGraphicsRevertedNotice;
	bGraphicsRevertedNotice = false;
	return bResult;
}

void UknightGameUserSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();

	// r.AntiAliasingMethod: 0 none, 2 TAA, 4 TSR.
	switch (Upscaler)
	{
	case EknightUpscaler::TSR:
		SetConsoleInt(TEXT("r.AntiAliasingMethod"), 4);
		break;
	case EknightUpscaler::TAA:
		SetConsoleInt(TEXT("r.AntiAliasingMethod"), 2);
		break;
	default:
		SetConsoleInt(TEXT("r.AntiAliasingMethod"), 0);
		break;
	}
	ApplyDLSSRendering();
	ApplyMotionBlurSettings();
}

void UknightGameUserSettings::ApplyMotionBlurSettings()
{
	// Quality만 켜면 맵의 포스트프로세스·FPS에 따라 번짐이 커지므로 양과 화면 비율 상한을 함께 제한한다.
	SetConsoleInt(TEXT("r.MotionBlurQuality"), bMotionBlurEnabled ? 4 : 0);
	SetConsoleFloat(TEXT("r.MotionBlur.Amount"), bMotionBlurEnabled ? 0.35f : 0.f);
	SetConsoleFloat(TEXT("r.MotionBlur.Max"), 2.5f);
	SetConsoleInt(TEXT("r.MotionBlur.TargetFPS"), 60);
}

bool UknightGameUserSettings::IsDLSSModeSupported(EknightDLSSMode Mode, FIntPoint OutputResolution)
{
	if (Mode == EknightDLSSMode::Off)
	{
		return true;
	}
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("DLSS"))
		|| UDLSSLibrary::QueryDLSSSupport() != UDLSSSupport::Supported)
	{
		return false;
	}
	const UDLSSMode VendorMode = ToVendorMode(Mode);
	if (VendorMode == UDLSSMode::Off || !UDLSSLibrary::IsDLSSModeSupported(VendorMode))
	{
		return false;
	}
	bool bSupported = false;
	bool bFixed = false;
	float Optimal = 0.f, Min = 0.f, Max = 0.f, Sharpness = 0.f;
	UDLSSLibrary::GetDLSSModeInformation(VendorMode, FVector2D(OutputResolution.X, OutputResolution.Y),
		bSupported, Optimal, bFixed, Min, Max, Sharpness);
	return bSupported && Optimal > 0.f && Optimal < 100.f;
}

void UknightGameUserSettings::ApplyDLSSRendering()
{
	// The vendor module initializes at PostEngineInit. GameInstance::OnStart retries saved settings after that point.
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("DLSS")))
	{
		return;
	}
	IConsoleVariable* const ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	IConsoleVariable* const TemporalUpscaler = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TemporalAA.Upscaler"));
	IConsoleVariable* const TemporalUpsampling = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TemporalAA.Upsampling"));
	const UDLSSMode VendorMode = ToVendorMode(DLSSMode);
	bool bModeSupported = IsDLSSModeSupported(DLSSMode, GetScreenResolution());
	float Optimal = 0.f;
	if (DLSSMode != EknightDLSSMode::Off && bModeSupported)
	{
		bool bFixed = false;
		float Min = 0.f, Max = 0.f, Sharpness = 0.f;
		UDLSSLibrary::GetDLSSModeInformation(VendorMode,
			FVector2D(GetScreenResolution().X, GetScreenResolution().Y), bModeSupported, Optimal,
			bFixed, Min, Max, Sharpness);
	}
	if (DLSSMode != EknightDLSSMode::Off && bModeSupported && ScreenPercentage && Optimal > 0.f)
	{
		if (!bHasPreDLSSScreenPercentage)
		{
			PreDLSSScreenPercentage = ScreenPercentage->GetFloat();
			PreDLSSTemporalAAUpscaler = TemporalUpscaler ? TemporalUpscaler->GetInt() : 1;
			PreDLSSTemporalAAUpsampling = TemporalUpsampling ? TemporalUpsampling->GetInt() : 1;
			bHasPreDLSSScreenPercentage = true;
		}
		// DLSS replaces the temporal upscaler but requires the engine's temporal-AA pipeline.
		SetConsoleInt(TEXT("r.AntiAliasingMethod"), 4);
		if (GEngine) GEngine->SetDynamicResolutionUserSetting(false);
		UDLSSLibrary::EnableDLSSRR(false);
		SetConsoleFloat(TEXT("r.ScreenPercentage"), Optimal);
		if (FMath::IsNearlyEqual(ScreenPercentage->GetFloat(), Optimal, 0.1f))
		{
			UDLSSLibrary::EnableDLSS(true);
			bDLSSRuntimeActive = UDLSSLibrary::IsDLSSEnabled();
			if (bDLSSRuntimeActive)
			{
				return;
			}
		}
		UE_LOG(Logknight, Warning, TEXT("DLSS mode %d could not be applied; restoring the existing upscaler."), int32(DLSSMode));
	}
	else if (DLSSMode != EknightDLSSMode::Off)
	{
		UE_LOG(Logknight, Log, TEXT("Saved DLSS mode %d is unavailable in this rendering environment; using the existing upscaler."), int32(DLSSMode));
	}

	UDLSSLibrary::EnableDLSS(false);
	bDLSSRuntimeActive = false;
	if (bHasPreDLSSScreenPercentage)
	{
		// Release DLSS ownership so the current (and subsequent) native scalability choice can take effect.
		if (ScreenPercentage)
		{
			ScreenPercentage->Unset(ECVF_SetByGameSetting);
			if (ScalabilityQuality.ResolutionQuality > 0.f)
				ScreenPercentage->Set(ScalabilityQuality.ResolutionQuality, ECVF_SetByScalability);
			else if (PreDLSSScreenPercentage > 0.f)
				ScreenPercentage->Set(PreDLSSScreenPercentage, ECVF_SetByScalability);
		}
		SetConsoleInt(TEXT("r.TemporalAA.Upscaler"), PreDLSSTemporalAAUpscaler);
		SetConsoleInt(TEXT("r.TemporalAA.Upsampling"), PreDLSSTemporalAAUpsampling);
		if (DLSSMode == EknightDLSSMode::Off)
		{
			bHasPreDLSSScreenPercentage = false;
		}
	}
	if (GEngine) GEngine->SetDynamicResolutionUserSetting(IsDynamicResolutionEnabled());
	// Preserve the pre-existing user choice, including TSR/TAA. Off never means no anti-aliasing.
	SetConsoleInt(TEXT("r.AntiAliasingMethod"), Upscaler == EknightUpscaler::TSR ? 4
		: Upscaler == EknightUpscaler::TAA ? 2 : 0);
}

void UknightGameUserSettings::ApplyDLSSAtStartup()
{
	const bool bHadBaseline = bHasPreDLSSScreenPercentage;
	ApplyDLSSRendering();
	if (bHadBaseline != bHasPreDLSSScreenPercentage)
	{
		SaveSettings();
	}
}
