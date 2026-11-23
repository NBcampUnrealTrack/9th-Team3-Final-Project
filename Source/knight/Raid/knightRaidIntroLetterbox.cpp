#include "Raid/knightRaidIntroLetterbox.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "KnightRaidIntroLetterbox"

void UknightRaidIntroLetterbox::NativeConstruct()
{
	Super::NativeConstruct();
	PromptFont = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
}

void UknightRaidIntroLetterbox::SetSkipProgress(float Progress)
{
	if (SkipProgress == Progress) return;
	SkipProgress = Progress;
	if (TSharedPtr<SWidget> SlateWidget = GetCachedWidget()) SlateWidget->Invalidate(EInvalidateWidgetReason::Paint);
}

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
	if (SkipProgress < 0.f) return Layer + 1;

	const FText Prompt = LOCTEXT("HoldEscape", "ESC 길게 눌러 건너뛰기");
	const FSlateFontInfo Font = PromptFont ? FSlateFontInfo(PromptFont.Get(), 18, TEXT("Regular"))
		: FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 18);
	const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Prompt, Font);
	const FVector2D Origin(Size.X - TextSize.X - 38., Size.Y - TextSize.Y - 43.);
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush("WhiteBrush");
	auto DrawBox = [&](const FVector2D& Position, const FVector2D& Extent, const FLinearColor& Color, int32 DrawLayer)
	{
		FSlateDrawElement::MakeBox(Out, DrawLayer, Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(Position)),
			Brush, ESlateDrawEffect::None, Color);
	};
	DrawBox(Origin - FVector2D(12, 7), TextSize + FVector2D(24, 25), FLinearColor(0.f, 0.f, 0.f, .7f), Layer + 2);
	FSlateDrawElement::MakeText(Out, Layer + 3, Geometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(Origin)),
		Prompt, Font, ESlateDrawEffect::None, FLinearColor::White);
	const FVector2D TrackOrigin = Origin + FVector2D(0., TextSize.Y + 7.);
	DrawBox(TrackOrigin, FVector2D(TextSize.X, 3.), FLinearColor(.18f, .19f, .2f), Layer + 3);
	if (SkipProgress > 0.f)
	{
		DrawBox(TrackOrigin, FVector2D(TextSize.X * SkipProgress, 3.), FLinearColor(1.f, .55f, .16f), Layer + 4);
	}
	return Layer + 4;
}

#undef LOCTEXT_NAMESPACE
