#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "FieldNotificationId.h"
#include "knightHUDLowHealth.generated.h"

class APawn;
class UAudioComponent;
class UImage;
class USoundBase;
class UknightVM_PlayerStatus;

/**
 * Red screen edges and scan lines while the Knight's health is low, beating like a heart. Turns on at the same ratio as the
 * HealthWarning voice (UknightUISettings::HealthWarningRatio), gets darker and beats faster toward 0, and fades out on heal.
 * 체력이 낮지 않아도 맞는 순간(붉게)과 회복하는 순간(초록)에 같은 테두리를 잠깐 비춘다 (#1206, DamageFlash*·HealFlash* 값).
 * Ticks only while shown.
 *
 * Widgets are found by name: Img_Vignette (stretched over the screen) and Img_Scanlines (tiled, one tile taller than the screen).
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDLowHealth : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_Vignette;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_Scanlines;

	/** Heartbeat period right at the threshold; matches the HUD health bar pulse. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0.1, Units="s"))
	float SlowBeatPeriod = 1.2f;

	/** Heartbeat period at 0 health. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0.1, Units="s"))
	float FastBeatPeriod = 0.6f;

	/** Resting opacity between beats, at the threshold and at 0 health. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, ClampMax=1))
	FVector2D BaseOpacity = FVector2D(0.35f, 0.75f);

	/** Opacity added on the main beat, at the threshold and at 0 health. The second beat is 60% of it. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, ClampMax=1))
	FVector2D BeatOpacity = FVector2D(0.25f, 0.4f);

	/** Scan line opacity relative to the edges. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, ClampMax=1))
	float ScanlineOpacity = 0.7f;

	/** Scan lines drift downward at this speed, in slate units per second. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0))
	float ScanlineSpeed = 18.f;

	/** Height of one scan line tile in the brush; the drift wraps at it. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=1))
	float ScanlineTile = 6.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, Units="s"))
	float FadeOutTime = 0.5f;

	/**
	 * 맞거나 회복할 때 같은 화면 테두리(Img_Vignette)를 잠깐 비춘다 (#1206 HP 바 시인성). 시선이 화면 가운데에 있어도 체력이 바뀐 걸 알게 한다.
	 * 피해: 테두리 원래 색(붉은색). 최대 체력의 DamageFlashFullFraction만큼 깎이면 DamageFlashOpacity.Y, 그보다 적으면 X까지 낮아진다.
	 *       최대 체력의 DamageFlashMinFraction보다 적은 피해는 비추지 않고, 짧은 간격으로 이어지는 피해(화상·브레스·장판)는
	 *       처음 한 번만 비춘다(간격·큰 타격 기준은 UknightUISettings의 DamageFlashQuietTime·DamageFlashStrongFraction).
	 * 회복: HealFlashColor로 HealFlashOpacity만큼.
	 * 둘 다 FlashHoldTime 동안 그대로 있다가 FlashFadeTime 동안 사라진다. 체력이 낮을 때의 박동 테두리와 겹치면 더 진한 쪽이 보인다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, ClampMax=1))
	FVector2D DamageFlashOpacity = FVector2D(0.25f, 0.62f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0.01, ClampMax=1))
	float DamageFlashFullFraction = 0.2f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, ClampMax=1))
	float DamageFlashMinFraction = 0.01f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange")
	FLinearColor HealFlashColor = FLinearColor(0.02f, 0.55f, 0.12f, 1.f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, ClampMax=1))
	float HealFlashOpacity = 0.42f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, Units="s"))
	float FlashHoldTime = 0.08f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0.05, Units="s"))
	float FlashFadeTime = 0.45f;

	/**
	 * 번쩍이는 동안 테두리 이미지를 이만큼 키워 가장자리를 화면 밖으로 밀어낸다. 1보다 클수록 테두리 띠가 얇아진다.
	 * 체력 낮음 박동 테두리는 원래 크기(1) 그대로다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=1, ClampMax=2))
	float FlashEdgeScale = 1.07f;

	/**
	 * 화상(GameplayCue.Burn)이 걸려 있는 동안은 큰 타격(UknightUISettings의 DamageFlashStrongFraction 이상)만 붉게 비춘다.
	 * 화상은 카메라의 상태이상 테두리(주황)로 이미 보이고 있어서, 화상 피해마다 붉은 번쩍이 덮으면 주황 테두리가 묻힌다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange")
	bool bOnlyStrongFlashWhileBurning = true;

	/** Alarm played once when health drops below the threshold. Empty = silent. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Sound")
	TObjectPtr<USoundBase> EnterSound;

	/** The alarm does not repeat if health dips below the threshold again within this time. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Sound", meta=(ClampMin=0, Units="s"))
	float EnterSoundCooldown = 8.f;

	/** Looping sound kept on while health is low, faded out with the edges. Must be a looping wave. Empty = silent. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Sound")
	TObjectPtr<USoundBase> LoopSound;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Sound", meta=(ClampMin=0))
	float LoopVolume = 1.f;

private:
	void StartLoopSound();
	void StopLoopSound(float FadeTime);

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> LoopAudio;

	double LastEnterSoundTime = -1.0e9;
	bool bSoundOn = false;

	void HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId);
	void Refresh();
	bool Tick(float DeltaTime);
	/** 지금 피해·회복 번쩍의 불투명도(0이면 없음). */
	float GetFlashOpacity() const;

	// 피해·회복 번쩍: 지난번 체력(절대값)·최대 체력·기체로 바뀐 양을 잰다. 기체·최대치가 바뀌거나 0이면 비추지 않는다.
	TWeakObjectPtr<APawn> FlashPawn;
	float LastHealth = 0.f;
	float LastMaxHealth = 0.f;
	float FlashPeak = 0.f;
	float FlashAge = 0.f;
	double LastDamageTime = -1.0e9;
	bool bHealFlash = false;
	/** Img_Vignette 브러시의 원래 색(붉은색). 회복 번쩍 동안만 HealFlashColor로 바꾼다. */
	FLinearColor VignetteTint = FLinearColor::Red;
	bool bVignetteHealTint = false;

	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	FTSTicker::FDelegateHandle Ticker;
	/** 0 at the threshold, 1 at 0 health. */
	float Severity = 0.f;
	/** 1 while low, falls to 0 over FadeOutTime after a heal. */
	float Shown = 0.f;
	bool bLow = false;
	float BeatTime = 0.f;
	float ScanOffset = 0.f;
};
