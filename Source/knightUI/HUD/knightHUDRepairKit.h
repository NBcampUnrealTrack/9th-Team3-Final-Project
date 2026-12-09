#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "FieldNotificationId.h"
#include "Fonts/SlateFontInfo.h"
#include "knightHUDRepairKit.generated.h"

class APawn;
class UCommonTextBlock;
class UProgressBar;
class UImage;
class UknightGameplayAbility_WeaponSkill;
class UknightInputGlyph;
class UTexture2D;
class UknightVM_PlayerStatus;
class USoundBase;

/** Combat action slots. Kit stock and charge come from the HUD view model; the skill follows the granted ability for the current stance. */
UCLASS(Abstract, Blueprintable)
class KNIGHTUI_API UknightHUDRepairKit : public UUserWidget
{
	GENERATED_BODY()

public:
	UknightHUDRepairKit(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_RepairGauge;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_RepairKitCount;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_RepairCase;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_RepairFrame;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_SkillFrame;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Img_SkillBlade;

	/** Keyed by the same primary item IDs used in the equipped loadout and save slots. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|HUD|Weapon Skills")
	TMap<FPrimaryAssetId, TObjectPtr<UTexture2D>> WeaponSkillIcons;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UProgressBar> Bar_SkillCooldown;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UknightInputGlyph> Glyph_RepairKit;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UknightInputGlyph> Glyph_WeaponSkill;

	/** Intensity of inactive slot artwork. The backing stays dark on bright maps. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD", meta=(ClampMin=0, ClampMax=1))
	float EmptyOpacity = 0.35f;

	/**
	 * 수리 키트를 얻었을 때(개수가 늘어남) 연출: 키트 칸이 잠깐 커졌다 돌아오며 테두리가 번쩍이고, 칸 위로 "+1"이 떠올랐다 사라진다.
	 * 소리(KitGainSound)는 기본으로 비워 둔다: 획득 소리는 기체 쪽 AknightCharacter::RepairKitGainSound 하나만 낸다(두 소리가 겹치지 않게).
	 * 출격·부활로 기체가 바뀐 직후 채워지는 것은 연출하지 않는다. 소리·크기는 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|RepairKit")
	TSoftObjectPtr<USoundBase> KitGainSound;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|RepairKit", meta=(ClampMin=0, ClampMax=2))
	float KitGainVolume = 0.8f;
	/** 칸이 커지는 최대 배율(1.25면 25% 커짐). */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|RepairKit", meta=(ClampMin=1, ClampMax=2))
	float KitGainPulseScale = 1.25f;

	/**
	 * 게이지(수리 키트 충전·무기 스킬 쿨타임) 모양. 아이콘 뒤에 깔리는 색 층이며, 시작할 때 위젯 블루프린트 값을 덮어쓴다.
	 * GaugeFillColor: 차오른 부분 색(지금 무채색 계열에서 조금 밝게). GaugeTopLineColor·GaugeTopLineThickness: 차오른 높이에 긋는 선(게이지보다 조금 밝은 남회색, 흰색은 너무 튀고 진한 남색은 묻힘).
	 * GaugeInset: 칸 테두리 안쪽으로 띄우는 여백(px). 색이 테두리를 덮지 않게. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge")
	FLinearColor GaugeFillColor = FLinearColor(.14f, .15f, .165f, .85f);
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge")
	FLinearColor GaugeTopLineColor = FLinearColor(.3f, .36f, .48f, .95f);
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=6))
	float GaugeTopLineThickness = 2.f;
	/**
	 * 윗선은 게이지 색 그림(깎인 모서리가 있는 모양)을 틀로 써서 그림이 있는 곳에만 그린다(테두리 쪽 모서리 바깥은 안 그림).
	 * 틀은 게이지 영역보다 사방으로 GaugeTopLineOverhang(px)만큼 크다. GaugeInset보다 충분히 작아야 테두리를 덮지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=10))
	float GaugeTopLineOverhang = 2.f;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=20))
	float GaugeInset = 6.f;

	/**
	 * 무기 스킬 칸 상태 구분. 쓸 수 있음 = 테두리·아이콘 그대로, 차는 중 = 아래 값(테두리 조금 어둡게, 아이콘은 어두운 그림자처럼) + 게이지·윗선,
	 * 못 씀 = 테두리 어둡게(0.42), 아이콘 EmptyOpacity. 차는 중 아이콘을 어둡게 하는 것은 밝은 게이지 위에서도 모양이 보이게 하려는 것. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills", meta=(ClampMin=0, ClampMax=1))
	float SkillCoolingFrameBrightness = .7f;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills", meta=(ClampMin=0, ClampMax=1))
	float SkillCoolingIconOpacity = .9f;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills")
	FLinearColor SkillCoolingIconTint = FLinearColor(.25f, .25f, .25f, 1.f);

	/** 무기 스킬 쿨타임이 다 차서 다시 쓸 수 있게 됐을 때 연출: 칸이 잠깐 커지고 흰 테두리·칸 안이 번쩍이며 소리(기본 SFX_Knight_WeaponSkill_Ready)가 난다. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills")
	TSoftObjectPtr<USoundBase> SkillReadySound;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills", meta=(ClampMin=0, ClampMax=2))
	float SkillReadyVolume = .6f;
	/** 칸이 커지는 최대 배율. */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Weapon Skills", meta=(ClampMin=1, ClampMax=2))
	float SkillReadyPulseScale = 1.2f;

private:
	friend struct FKnightRaidHUDFeedbackCheck;

	void HandleViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId);
	void Refresh();
	void RefreshSkill();
	float UpdateSkillFill();

	UFUNCTION()
	void RefreshInputPrompts();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> DefaultSkillIcon;
	FTimerHandle SkillTimer;
	TWeakObjectPtr<UknightGameplayAbility_WeaponSkill> DisplayedSkill;
	void StartGuardFlash(bool bPerfect);
	bool TickGuardFlash(float DeltaTime);

	TWeakObjectPtr<UknightVM_PlayerStatus> ViewModel;
	TWeakObjectPtr<APawn> FlashPawn;
	FDelegateHandle GuardFeedbackHandle;
	FTSTicker::FDelegateHandle FlashTicker;
	float FlashTimeLeft = 0.f;
	bool bPerfectFlash = false;

	// 수리 키트 획득 연출
	void StartKitGain(int32 Amount);
	bool TickKitGain(float DeltaTime);
	int32 LastKitCount = INDEX_NONE;
	TWeakObjectPtr<APawn> LastKitPawn;
	double LastKitPawnTime = 0.0;
	float KitGainAge = -1.f;
	int32 KitGainAmount = 0;
	FTSTicker::FDelegateHandle KitGainTicker;

	// 게이지 모양(여백·색)을 위젯에 넣고, 차오른 높이에 윗선을 그린다.
	void ApplyGaugeStyle(UProgressBar* Bar) const;
	void PaintGaugeTopLine(const UProgressBar* Bar, const FGeometry& Geometry, FSlateWindowElementList& Out, int32 Layer, float Tint) const;

	// 무기 스킬 준비 완료 연출. 쿨타임을 거친 뒤 쓸 수 있게 되면 한 번 켠다.
	void StartSkillReady();
	bool TickSkillReady(float DeltaTime);
	bool bSkillWasCooling = false;
	bool bShowFinisherSweep = false;
	float FinisherSweepPhase = 0.f;
	TWeakObjectPtr<APawn> SkillPawn;
	float SkillReadyAge = -1.f;
	FTSTicker::FDelegateHandle SkillReadyTicker;
	FLinearColor SkillIconBaseColor = FLinearColor::White;
	float PaintedRepairPercent = -1.f;
	float PaintedSkillPercent = -1.f;

	UPROPERTY()
	FSlateFontInfo PerfectGuardFont;
};
