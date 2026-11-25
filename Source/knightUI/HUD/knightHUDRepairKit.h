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

	UPROPERTY()
	FSlateFontInfo PerfectGuardFont;
};
