#include "Raid/knightRaidIntroLetterbox.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

int32 UknightRaidIntroLetterbox::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
	FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	const float Height = FMath::Max(0.f, float(Size.Y - Size.X / 2.39f) * 0.5f) * FMath::Clamp(Amount, 0.f, 1.f);
	for (float Y : { 0.f, float(Size.Y) - Height })
	{
		FSlateDrawElement::MakeBox(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2D(Size.X, Height), FSlateLayoutTransform(FVector2D(0,Y))),
			FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor::Black);
	}
	return Layer + 1;
}
