#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "knightHUDHint.generated.h"

class UCommonTextBlock;
class UknightTutorialBindings;
enum class EKnightCombatHint : uint8;

/** The tutorial uses the upper-right HUD for movement controls and a contextual repair reminder. */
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
	void RefreshTutorialHint();
	float GetRepairHintOpacity(double Now);
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> ObjectiveBindings;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> RepairBindings;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialBindings> CombatBindings;
	EKnightCombatHint DisplayedCombatHint{};
	FSlateFontInfo BindingFont;
	FTimerHandle TutorialTimer;
	double TunnelHintStart = -1.;
	double RepairStartTime = -1.0;
	double RepairEndTime = 0.0;
	FTSTicker::FDelegateHandle HideTicker;
};
