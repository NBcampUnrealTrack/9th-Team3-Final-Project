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
	 * 수리 키트를 얻었을 때(개수가 늘어남) 연출: 키트 칸이 잠깐 커졌다 돌아오며 테두리가 번쩍이고, 칸 위로 "+1"이 떠올랐다 사라지며 소리가 난다.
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
	 * GaugeFillColor: 차오른 부분 색(지금 무채색 계열에서 조금 밝게). GaugeTopLineColor·GaugeTopLineThickness: 차오른 높이에 긋는 밝은 선.
	 * GaugeInset: 칸 테두리 안쪽으로 띄우는 여백(px). 색이 테두리를 덮지 않게. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge")
	FLinearColor GaugeFillColor = FLinearColor(.14f, .15f, .165f, .85f);
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge")
	FLinearColor GaugeTopLineColor = FLinearColor(1.f, 1.f, 1.f, .85f);
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=6))
	float GaugeTopLineThickness = 2.f;
	/**
	 * 윗선 양 끝을 칸 테두리 안쪽 선에 맞추기 위한 테두리 그림(T_UI_HUDActionFrame) 치수, 칸 크기에 대한 비율.
	 * GaugeFrameBorder: 바깥에서 테두리 안쪽 선까지. GaugeFrameBevel: 깎인 모서리(왼쪽 위·오른쪽 아래) 안쪽 사선이 변과 만나는 거리.
	 * 테두리 그림이 바뀌면 함께 고친다.
	 */
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=.5))
	float GaugeFrameBorder = .027f;
	UPROPERTY(EditAnywhere, Category="Knight|HUD|Gauge", meta=(ClampMin=0, ClampMax=.5))
	float GaugeFrameBevel = .156f;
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

	/** 무기 스킬 쿨타임이 다 차서 다시 쓸 수 있게 됐을 때 연출: 칸이 잠깐 커지고 흰 테두리·칸 안이 번쩍이며 소리가 난다. 바뀔 수 있는 값. */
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
	TWeakObjectPtr<APawn> SkillPawn;
	float SkillReadyAge = -1.f;
	FTSTicker::FDelegateHandle SkillReadyTicker;
	FLinearColor SkillIconBaseColor = FLinearColor::White;
	float PaintedRepairPercent = -1.f;
	float PaintedSkillPercent = -1.f;

	UPROPERTY()
	FSlateFontInfo PerfectGuardFont;
};
