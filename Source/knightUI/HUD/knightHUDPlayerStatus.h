#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "FieldNotificationId.h"
#include "knightHUDPlayerStatus.generated.h"

class APawn;
class UCommonTextBlock;
class UProgressBar;
class UknightVM_PlayerStatus;
class USoundBase;

/**
 * Player panel of the HUD, laid out over the whole screen: at the bottom left, health (large number over a bar with a delayed
 * "ghost" bar) and under it the boost gauge with the overheat warning and a red blinking frame when it runs low.
 *
 * Reads the PlayerStatus view model owned by UknightUISubsystem. Widgets are found by name (see the BindWidgetOptional
 * properties), so the layout can be redesigned in the Widget Blueprint as long as the names stay.
 * Animations (ghost drain, low-health and overheat pulses) tick only while they run.
 */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDPlayerStatus : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_Health;

	/** Behind Bar_Health; shows recent damage before draining down to the real value. */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_HealthGhost;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_Boost;

	/** Current health, "72" */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_Health;

	/** "/100" */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_HealthMax;

	/** Frame around the boost bar; blinks while the gauge is at or below LowBoostThreshold. */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UWidget> Img_BoostAlert;

	/** "84%" */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_Boost;

	/** Shown only while overheated, so the state never depends on color alone. */
	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_Overheat;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor HealthColor = FLinearColor(FColor(0xF4, 0xF8, 0xFC));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor LowHealthColor = FLinearColor(FColor(0xE5, 0x48, 0x4D));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor GhostColor = FLinearColor(FColor(0xC2, 0x54, 0x1A));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor BoostColor = FLinearColor(FColor(0xA8, 0xC8, 0xF0));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor OverheatColor = FLinearColor(FColor(0xFF, 0x7A, 0x1A));

	/** Health fraction at or below which the health bar turns red and its warning frame pulses. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, ClampMax=1))
	float LowHealthThreshold = 0.3f;

	/** Boost fraction at or below which the frame around the boost bar blinks red. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, ClampMax=1))
	float LowBoostThreshold = 0.2f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float GhostHoldTime = 0.25f;

	/** Time for the ghost bar to drain the whole bar; smaller hits drain proportionally faster. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.01, Units="s"))
	float GhostDrainTime = 0.4f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.1, Units="s"))
	float PulsePeriod = 1.2f;

	/** Lowest opacity reached by a pulsing bar. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, ClampMax=1))
	float PulseMinOpacity = 0.45f;

	/**
	 * 행동 에너지 가불(#762): 행동 에너지가 0 이하이면 어떤 행동도 못 쓴다(모자란 만큼 음수로 빚을 진다).
	 * 이때 "입력이 씹혔다"로 오해하지 않게, 부스트 바 안에 빚진 만큼 붉은 막대(StaminaDebtColor)를 왼쪽부터 그리고,
	 * 퍼센트 글자를 음수(-12%)로 붉게, 과열 글자(Txt_Overheat)를 띄우고, 붉은 테두리를 평소보다 빨리(StaminaDebtPulsePeriod) 깜박인다.
	 * 가불에 들어서는 순간 경고음(StaminaDebtSound)을 한 번 낸다. 0 근처를 오가도 StaminaDebtSoundCooldown(초) 안에는 다시 울리지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt")
	FLinearColor StaminaDebtColor = FLinearColor(FColor(0xE5, 0x48, 0x4D));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0.1, Units="s"))
	float StaminaDebtPulsePeriod = 0.5f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt")
	TSoftObjectPtr<USoundBase> StaminaDebtSound;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0, ClampMax=2))
	float StaminaDebtVolume = 0.5f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0, Units="s"))
	float StaminaDebtSoundCooldown = 1.5f;

public:
	UknightHUDPlayerStatus(const FObjectInitializer& ObjectInitializer);

private:
	friend struct FKnightRaidHUDFeedbackCheck;

	void HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId);
	void Refresh(bool bSnapHealth);
	void UpdateTicker();
	bool TickAnimation(float DeltaTime);
	void ApplyAnimation(float DeltaTime);
	bool NeedsTick() const;

	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	TWeakObjectPtr<APawn> HealthPawn;

	float HealthPercent = 0.f;
	float MaxHealth = 0.f;
	float DisplayedHealth = 0.f;
	float DamageStartHealth = 0.f;
	float DamageElapsed = 0.f;
	float GhostPercent = 0.f;
	float GhostHoldLeft = 0.f;
	float RecoveryStartHealth = 0.f;
	float RecoveryTimeLeft = 0.f;
	float PulseTime = 0.f;
	bool bLowHealth = false;
	bool bOverheated = false;
	bool bLowBoost = false;

	// 행동 에너지 가불: 빚 비율(0~1, 최대치 대비), 깜박임 시간, 경고음 시각, 퍼센트 글자 원래 색.
	bool bStaminaDebt = false;
	float StaminaDebtFraction = 0.f;
	float DebtPulseTime = 0.f;
	double LastDebtSoundTime = -1000.0;
	TWeakObjectPtr<APawn> DebtPawn;
	FSlateColor BoostTextColor;
	bool bBoostTextColorSaved = false;

	FTSTicker::FDelegateHandle AnimTicker;
};
