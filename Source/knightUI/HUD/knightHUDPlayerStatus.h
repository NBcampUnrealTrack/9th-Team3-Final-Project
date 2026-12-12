#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "FieldNotificationId.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "knightHUDPlayerStatus.generated.h"

class APawn;
class UCommonTextBlock;
class UProgressBar;
class UknightVM_PlayerStatus;
class USoundBase;
class UTexture2D;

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

	/** 깎인 만큼 남는 고스트 막대 색. 어두운 주황이 모래 배경에 묻혀 밝은 빨강으로 바꿨다 (#1206). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors")
	FLinearColor GhostColor = FLinearColor(FColor(0xFF, 0x5A, 0x3C));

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

	/** 맞은 뒤 깎인 만큼(고스트 막대)이 그대로 머무는 시간(초). 체력이 줄어든 게 한눈에 보이도록 0.25에서 늘렸다 (#1108). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, Units="s"))
	float GhostHoldTime = 0.6f;

	/**
	 * 머문 뒤 고스트 막대가 실제 체력까지 빠지는 시간(초). 깎인 양과 상관없이 이 시간 동안 빠진다.
	 * 예전에는 바 전체 기준 속도라 작은 피격은 거의 바로 사라졌다 (#1108).
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.01, Units="s"))
	float GhostDrainTime = 0.5f;

	/** 고스트 막대 불투명도. 0.55에서 올려 깎인 부분이 더 잘 보이게 했다 (#1108, #1206에서 0.85 → 0.95). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Colors", meta=(ClampMin=0, ClampMax=1))
	float GhostOpacity = 0.95f;

	/**
	 * 맞는 순간 체력 바를 눈에 띄게 한다 (#1206 HP 바 시인성).
	 * 바 둘레에 붉은 빛(HitGlowColor)이 HitGlowWidth(px)만큼 번졌다가 HitGlowTime 동안 사라지고,
	 * 바 위에는 흰 번쩍(HitFlashOpacity)이 같이 사라진다. 그동안 체력 숫자도 HitGlowColor로 물들었다 돌아온다.
	 * 짧은 간격으로 이어지는 지속 피해는 처음 한 번만 빛낸다(UknightUISettings의 DamageFlashQuietTime·DamageFlashStrongFraction). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange")
	FLinearColor HitGlowColor = FLinearColor(FColor(0xFF, 0x48, 0x40));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0.05, Units="s"))
	float HitGlowTime = 0.45f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0))
	float HitGlowWidth = 6.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, ClampMax=1))
	float HitFlashOpacity = 0.35f;

	/**
	 * 바 오른쪽 끝 위에 바뀐 양("-35", "+40")을 ChangeReadoutTime(초) 동안 띄운다. 사라지기 전에 같은 쪽으로 또 바뀌면 더해서 보여 준다.
	 * 피해는 HitGlowColor, 회복은 HealReadoutColor. 글자 크기는 Txt_Health 글꼴 × ChangeReadoutFontScale. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0, Units="s"))
	float ChangeReadoutTime = 1.2f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange")
	FLinearColor HealReadoutColor = FLinearColor(.22f, .91f, .57f, 1.f);

	UPROPERTY(EditAnywhere, Category="Knight|HUD|HealthChange", meta=(ClampMin=0.2, ClampMax=2))
	float ChangeReadoutFontScale = 0.6f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0.1, Units="s"))
	float PulsePeriod = 1.2f;

	/** Lowest opacity reached by a pulsing bar. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Motion", meta=(ClampMin=0, ClampMax=1))
	float PulseMinOpacity = 0.45f;

	/**
	 * 행동 에너지 가불(#762): 행동 에너지가 0 이하이면 어떤 행동도 못 쓴다(모자란 만큼 음수로 빚을 진다).
	 * 이때 "입력이 씹혔다"로 오해하지 않게, 부스트 바 테두리를 왼쪽부터 빚진 만큼 붉게(StaminaDebtColor) 칠하고,
	 * 과열 글자(Txt_Overheat)를 띄우고(퍼센트 글자는 0%에서 멈춤), 그 테두리를 평소보다 빨리(StaminaDebtPulsePeriod) 깜박인다.
	 * 바 안을 칠하지 않는 까닭: 빚이 늘수록 막대가 길어지면 부스트를 썼는데 게이지가 차오르는 것처럼 보인다(#1206).
	 * 빚이 있는 동안에는 바 전체를 두르는 부족 경고 테두리(Img_BoostAlert)를 숨겨 빚 테두리 길이가 보이게 한다.
	 * 가불에 들어서는 순간 과열 경고음(StaminaDebtSound, 기본 SFX_Knight_Energy_Overheat)을 한 번 낸다. 0 근처를 오가도 StaminaDebtSoundCooldown(초) 안에는 다시 울리지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt")
	FLinearColor StaminaDebtColor = FLinearColor(FColor(0xE5, 0x48, 0x4D));

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0.1, Units="s"))
	float StaminaDebtPulsePeriod = 0.5f;

	/** 빚 테두리 두께(px). 바 바깥 가장자리에 그린다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0.5))
	float StaminaDebtBorderThickness = 2.f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt")
	TSoftObjectPtr<USoundBase> StaminaDebtSound;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0, ClampMax=2))
	float StaminaDebtVolume = 0.5f;

	UPROPERTY(EditAnywhere, Category="Knight|HUD|StaminaDebt", meta=(ClampMin=0, Units="s"))
	float StaminaDebtSoundCooldown = 1.5f;

	/** 방어력 감소(방깎) 아이콘 외곽선 색상(바이올렛 #A663F5). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownColor = FLinearColor(FColor(0xA6, 0x63, 0xF5));

	/** 방어력 감소 아이콘 하향 화살표 및 x1~x3 텍스트 색상(라일락-프로스트 #E4DCFA). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown")
	FLinearColor DefenseDownTextColor = FLinearColor(FColor(0xE4, 0xDC, 0xFA));

	/** 중첩이 상승할 때 재생되는 BootFlicker 점등 시간(초). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown", meta=(ClampMin=0.05, Units="s"))
	float DefenseDownBootFlickerTime = 0.20f;

	/** 마지막 1중첩(x1) 상태에서 완전 해제되기 직전 반투명 점멸을 시작하는 남은 시간(초). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown", meta=(ClampMin=0.1, Units="s"))
	float DefenseDownExpireBlinkThreshold = 2.5f;

	/** 해제 직전 반투명 점멸 주기(초). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|DefenseDown", meta=(ClampMin=0.1, Units="s"))
	float DefenseDownExpireBlinkPeriod = 0.55f;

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
	void EnsureDefenseDownIconTexture() const;

	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	TWeakObjectPtr<APawn> HealthPawn;

	float HealthPercent = 0.f;
	float MaxHealth = 0.f;
	float DisplayedHealth = 0.f;
	float DamageStartHealth = 0.f;
	float DamageElapsed = 0.f;
	float GhostPercent = 0.f;
	float GhostHoldLeft = 0.f;
	/** 이번 고스트 막대가 1초에 빠지는 비율. 맞을 때마다 (남은 고스트 양 / GhostDrainTime)으로 다시 잡는다. */
	float GhostDrainRate = 0.f;
	float RecoveryStartHealth = 0.f;
	float RecoveryTimeLeft = 0.f;
	float PulseTime = 0.f;
	// 맞은 순간 바 둘레 빛의 남은 시간, 바뀐 양 글자의 남은 시간과 그 양(체력 숫자와 같은 올림 기준, 피해는 음수).
	float HitGlowLeft = 0.f;
	double LastDamageTime = -1.0e9;
	float ChangeReadoutLeft = 0.f;
	int32 ChangeReadoutAmount = 0;
	bool bLowHealth = false;
	bool bOverheated = false;
	bool bLowBoost = false;

	// 행동 에너지 가불: 빚 비율(0~1, 최대치 대비), 깜박임 시간, 경고음 시각.
	bool bStaminaDebt = false;
	float StaminaDebtFraction = 0.f;
	float DebtPulseTime = 0.f;
	double LastDebtSoundTime = -1000.0;
	TWeakObjectPtr<APawn> DebtPawn;

	// 방어력 감소(방깎) 아이콘 및 x1~x3 상태
	int32 DefenseDownStacks = 0;
	bool bDefenseDownBootFlicker = false;
	bool bDefenseDownExpiring = false;
	float DefenseDownFlickerElapsed = 0.f;
	float DefenseDownExpireBlinkPhase = 0.f;
	FSlateFontInfo DefenseDownStackFont;

	UPROPERTY(Transient)
	mutable TObjectPtr<UTexture2D> DefenseDownIconTexture;
	mutable FSlateBrush DefenseDownIconBrush;

	FTSTicker::FDelegateHandle AnimTicker;
};
