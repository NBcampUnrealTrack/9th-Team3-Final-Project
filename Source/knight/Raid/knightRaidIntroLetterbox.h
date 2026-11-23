#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightRaidIntroLetterbox.generated.h"

class UFont;

/** Opaque bars slide in/out; game projection and aspect ratio remain untouched. No input surface. */
UCLASS()
class KNIGHT_API UknightRaidIntroLetterbox : public UUserWidget
{
	GENERATED_BODY()
public:
	float Amount = 0.f;
	void SetSkipProgress(float Progress);
protected:
	virtual void NativeConstruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
private:
	UPROPERTY(Transient)
	TObjectPtr<UFont> PromptFont;

	float SkipProgress = -1.f;
};
