#pragma once

#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "Raid/knightRaidTypes.h"
#include "knightHUDUltimatePrompt.generated.h"

class UBorder;
class UTextBlock;
class UknightInputGlyph;
class UknightHUDMessageLog;

UCLASS()
class KNIGHTUI_API UknightHUDUltimatePrompt : public UUserWidget
{
	GENERATED_BODY()

public:
	EknightUltimateInteraction GetDisplayedInteraction() const { return Displayed; }
	FKey GetActivePromptKey() const;
	void SetMessageLog(UknightHUDMessageLog* InLog);
	FBox2D GetVisibleBounds(const FGeometry& RelativeTo) const;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;

private:
	void RefreshGuideSize();
	void FitAboveMessages(const FGeometry& Geometry);
	TWeakObjectPtr<UknightHUDMessageLog> MessageLog;
	UFUNCTION()
	void RefreshInputKeys();

	UPROPERTY(Transient) TObjectPtr<UBorder> Panel;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Label;
	UPROPERTY(Transient) TObjectPtr<UknightInputGlyph> Glyph;
	TWeakObjectPtr<APawn> LastPawn;
	FKey KeyboardKey;
	FKey GamepadKey;
	EknightUltimateInteraction Displayed = EknightUltimateInteraction::None;
};
