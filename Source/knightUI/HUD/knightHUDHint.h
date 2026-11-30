#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "knightHUDHint.generated.h"

class UCommonTextBlock;
class UBorder;
class UTextBlock;
class USizeBox;
class UknightTutorialBindings;
enum class EKnightCombatHint : uint8;

/** The tutorial uses the upper-right HUD for persistent controls and the current combat cue. */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class KNIGHTUI_API UknightHUDHint : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows the hint. Duration 0 keeps it until HideHint. */
	UFUNCTION(BlueprintCallable, Category="Knight|HUD")
	void ShowHint(const FText& Key, const FText& Body, float Duration = 0.f);

	UFUNCTION(BlueprintCallable, Category="Knight|HUD")
	void HideHint();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_HintKey;

	UPROPERTY(BlueprintReadOnly, Category="Knight|HUD", meta=(BindWidgetOptional))
	TObjectPtr<UCommonTextBlock> Txt_HintBody;

private:
	void PrepareTutorialHint();
	void RefreshGuideSize();
	UPROPERTY(Transient) TObjectPtr<USizeBox> GuideWidth;
	void RefreshTutorialHint();
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> ObjectiveBindings;
	UPROPERTY(Transient) TObjectPtr<UBorder> CombatPanel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CombatTitle;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> CombatBindings;
	EKnightCombatHint DisplayedCombatHint{};
	TOptional<bool> bShowingTunnelBindings;
	FSlateFontInfo BindingFont;
	FTimerHandle TutorialTimer;
	FTSTicker::FDelegateHandle HideTicker;
};
