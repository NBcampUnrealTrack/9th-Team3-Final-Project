#pragma once
#include "Blueprint/UserWidget.h"
#include "knightRaidIntroLetterbox.generated.h"

class UBorder;
class UCanvasPanelSlot;
class UProgressBar;

UCLASS()
class KNIGHT_API UknightRaidIntroLetterbox : public UUserWidget
{
	GENERATED_BODY()
public:
	float Amount = 0.f;
	void SetSkipProgress(float Progress);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& Geometry, float Delta) override;

private:
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Top;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Bottom;
	UPROPERTY(Transient) TObjectPtr<UBorder> Prompt;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> Progress;
};
