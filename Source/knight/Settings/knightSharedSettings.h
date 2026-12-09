#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "knightSharedSettings.generated.h"

UENUM(BlueprintType)
enum class EKnightCombatGuideSize : uint8
{
	Normal, Large, ExtraLarge
};

UENUM(BlueprintType)
enum class EKnightButtonIconMode : uint8
{
	Auto, Xbox, PlayStation, SwitchPro, Keyboard
};

/**
 * 세이브 슬롯과 분리된 로컬 플레이어 환경설정: 카메라 감도와 반전, 카메라 흔들림,
 * 자막, 조작 방식, 오디오 볼륨. 클라우드 동기화 여부는 배포 환경의 저장 정책에 따른다.
 * 키 배치는 여기에 저장하지 않는다: Enhanced Input 사용자 설정(Project Settings > Enhanced Input >
 * Enable User Settings)을 쓰며, 플레이어별로 키 변경을 저장한다.
 */
UCLASS()
class KNIGHT_API UknightSharedSettings : public ULocalPlayerSaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 KeyboardDefaultsVersion = 2;
	static constexpr int32 CurrentVersion = KeyboardDefaultsVersion;
	virtual int32 GetLatestDataVersion() const override { return CurrentVersion; }

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Camera", meta=(ClampMin=0.1, ClampMax=5))
	float MouseSensitivity = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Camera")
	bool bMouseAcceleration = false;

	/** Offset from each camera mode's designed FOV, so lock-on and cinematics retain their relative view. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Display", meta=(ClampMin=-20, ClampMax=30))
	float FieldOfViewOffset = 0.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Display", meta=(ClampMin=0.8, ClampMax=1.2))
	float Brightness = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Display", meta=(ClampMin=0.8, ClampMax=1.2))
	float Gamma = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Camera", meta=(ClampMin=0.1, ClampMax=5))
	float GamepadSensitivity = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Camera")
	bool bInvertLookY = false;

	/** 모든 카메라 흔들림에 곱하는 배율 (0이면 흔들림 끔). */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Camera", meta=(ClampMin=0, ClampMax=1))
	float CameraShakeScale = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Gamepad")
	bool bVibrationEnabled = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Gamepad", meta=(ClampMin=0, ClampMax=1))
	float VibrationScale = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Gamepad")
	EKnightButtonIconMode ButtonIcons = EKnightButtonIconMode::Auto;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Accessibility")
	bool bSubtitlesEnabled = true;

	/** 락온 박스 옆 데미지 계기(UknightHUDImpactReadout)를 보인다. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Display")
	bool bDamageReadoutEnabled = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Accessibility")
	EKnightCombatGuideSize CombatGuideTextSize = EKnightCombatGuideSize::Normal;

	/** Knight Audio의 Sound Class 카테고리에 런타임 Sound Mix로 적용된다. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio", meta=(ClampMin=0, ClampMax=1))
	float MasterVolume = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio", meta=(ClampMin=0, ClampMax=1))
	float MusicVolume = 0.8f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio", meta=(ClampMin=0, ClampMax=1))
	float SFXVolume = 1.f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio", meta=(ClampMin=0, ClampMax=1))
	float VoiceVolume = 1.f;

	/** 게임 창이 비활성(다른 창으로 전환)일 때 소리를 끈다. 엔진 기본(UnfocusedVolumeMultiplier=0)과 같게 기본 켬 (#763). */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio")
	bool bMuteWhenUnfocused = true;

	/** AI voice only. Screen text and subtitles follow the game's text culture. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Knight|Settings|Audio")
	FString DubbingCulture = TEXT("ko");
};
