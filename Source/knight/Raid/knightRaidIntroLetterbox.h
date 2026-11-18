#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightRaidIntroLetterbox.generated.h"

/** Opaque bars slide in/out; game projection and aspect ratio remain untouched. No input surface. */
UCLASS()
class KNIGHT_API UknightRaidIntroLetterbox : public UUserWidget
{
	GENERATED_BODY()
public:
	float Amount = 0.f;
protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
};
