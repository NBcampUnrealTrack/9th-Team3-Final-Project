#include "Menu/UI/KnightMenuGuideOverlay.h"

#include "Blueprint/WidgetTree.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "KnightMenuGuide"

namespace
{
	// Same cyan family as the operation map.
	const FLinearColor HoloCyan(FColor(0x77, 0xC5, 0xFF));
	const FLinearColor HoloFrost(FColor(0xA8, 0xC8, 0xF0));
	const FLinearColor HoloWhite(FColor(0xF4, 0xF8, 0xFC));
	const FLinearColor PanelFill(FColor(8, 16, 26));
	constexpr float TargetPadding = 8.f;
	constexpr float GlideSeconds = .25f;
	constexpr float PulseSeconds = 1.2f;

	FLinearColor GuideAlpha(const FLinearColor& Color, float Alpha) { return FLinearColor(Color.R, Color.G, Color.B, Color.A * Alpha); }

	FSlateRect LerpRect(const FSlateRect& A, const FSlateRect& B, float T)
	{
		return FSlateRect(FMath::Lerp(A.Left, B.Left, T), FMath::Lerp(A.Top, B.Top, T), FMath::Lerp(A.Right, B.Right, T), FMath::Lerp(A.Bottom, B.Bottom, T));
	}

	void Brackets(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FSlateRect& Rect, float Length, const FLinearColor& Color, float Thickness)
	{
		const FVector2f A(Rect.Left, Rect.Top), B(Rect.Right, Rect.Bottom);
		for (const FVector2f& Corner : { A, FVector2f(B.X, A.Y), B, FVector2f(A.X, B.Y) })
		{
			const FVector2f In(Corner.X == A.X ? 1.f : -1.f, Corner.Y == A.Y ? 1.f : -1.f);
			TArray<FVector2f> Points = { Corner + FVector2f(In.X * Length, 0.f), Corner, Corner + FVector2f(0.f, In.Y * Length) };
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
		}
	}

	void Outline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FSlateRect& Rect, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Points = { FVector2f(Rect.Left, Rect.Top), FVector2f(Rect.Right, Rect.Top), FVector2f(Rect.Right, Rect.Bottom),
			FVector2f(Rect.Left, Rect.Bottom), FVector2f(Rect.Left, Rect.Top) };
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
	}
}

void UKnightMenuGuideOverlay::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	if (!WidgetTree) return;
	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("GuideRoot"));
	WidgetTree->RootWidget = Root;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		// Visible, so a click outside the target lands here and goes no further.
		UBackgroundBlur* const Shade = WidgetTree->ConstructWidget<UBackgroundBlur>();
		Shade->SetBlurStrength(6.f);
		Shade->SetVisibility(ESlateVisibility::Visible);
		UBorder* const Dim = WidgetTree->ConstructWidget<UBorder>();
		Dim->SetBrushColor(FLinearColor(0.f, 0.005f, 0.015f, .55f));
		Dim->SetVisibility(ESlateVisibility::HitTestInvisible);
		Shade->SetContent(Dim);
		UCanvasPanelSlot* const ShadeSlot = Root->AddChildToCanvas(Shade);
		ShadeSlot->SetAnchors(FAnchors(0.f, 0.f));
		ShadeSlot->SetAlignment(FVector2D::ZeroVector);
		Shades.Add(Shade);
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	ClearTarget();
}

void UKnightMenuGuideOverlay::SetTarget(const FSlateRect& AbsoluteRect, int32 InStep, int32 InStepCount, const FText& InMessage,
	const FText& InConfirmHint, const FText& InSkipHint)
{
	if (InStep != Step && bHasDrawn)
	{
		GlideFrom = DrawnRect;
		GlideTime = 0.f;
	}
	Step = InStep;
	StepCount = InStepCount;
	Message = InMessage;
	ConfirmHint = InConfirmHint;
	SkipHint = InSkipHint;
	TargetAbsolute = AbsoluteRect;
	bHasTarget = AbsoluteRect.IsValid() && AbsoluteRect.GetArea() > 1.f;
}

void UKnightMenuGuideOverlay::ClearTarget()
{
	bHasTarget = false;
	for (UBackgroundBlur* Shade : Shades) if (Shade) Shade->SetVisibility(ESlateVisibility::Collapsed);
}

void UKnightMenuGuideOverlay::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	Clock += FMath::Max(0.f, InDeltaTime);
	GlideTime = FMath::Min(1.f, GlideTime + InDeltaTime / GlideSeconds);
	Layout(MyGeometry);
}

void UKnightMenuGuideOverlay::Layout(const FGeometry& MyGeometry)
{
	if (!bHasTarget)
	{
		for (UBackgroundBlur* Shade : Shades) if (Shade) Shade->SetVisibility(ESlateVisibility::Collapsed);
		bHasDrawn = false;
		return;
	}
	const FVector2D Size = MyGeometry.GetLocalSize();
	const FVector2D TopLeft = MyGeometry.AbsoluteToLocal(FVector2D(TargetAbsolute.Left, TargetAbsolute.Top)) - FVector2D(TargetPadding);
	const FVector2D BottomRight = MyGeometry.AbsoluteToLocal(FVector2D(TargetAbsolute.Right, TargetAbsolute.Bottom)) + FVector2D(TargetPadding);
	const FSlateRect Target(FMath::Clamp(TopLeft.X, 0.0, Size.X), FMath::Clamp(TopLeft.Y, 0.0, Size.Y),
		FMath::Clamp(BottomRight.X, 0.0, Size.X), FMath::Clamp(BottomRight.Y, 0.0, Size.Y));
	if (!bHasDrawn) { GlideFrom = Target; GlideTime = 1.f; }
	const float T = 1.f - FMath::Square(1.f - GlideTime);
	DrawnRect = LerpRect(GlideFrom, Target, T);
	bHasDrawn = true;

	// Four panels around the hole: the target itself stays sharp and clickable.
	const FSlateRect& R = DrawnRect;
	const FVector4 Boxes[4] = {
		FVector4(0, 0, Size.X, R.Top),
		FVector4(0, R.Bottom, Size.X, Size.Y - R.Bottom),
		FVector4(0, R.Top, R.Left, R.Bottom - R.Top),
		FVector4(R.Right, R.Top, Size.X - R.Right, R.Bottom - R.Top) };
	for (int32 Index = 0; Index < Shades.Num(); ++Index)
	{
		UBackgroundBlur* const Shade = Shades[Index];
		if (!Shade) continue;
		const FVector4& Box = Boxes[Index];
		const bool bEmpty = Box.Z <= .5 || Box.W <= .5;
		Shade->SetVisibility(bEmpty ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		if (UCanvasPanelSlot* const ShadeSlot = Cast<UCanvasPanelSlot>(Shade->Slot))
		{
			ShadeSlot->SetPosition(FVector2D(Box.X, Box.Y));
			ShadeSlot->SetSize(FVector2D(Box.Z, Box.W));
		}
	}
}

int32 UKnightMenuGuideOverlay::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!bHasTarget || !bHasDrawn || !Font || !FSlateApplication::IsInitialized()) return LayerId;
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	const FSlateRect& R = DrawnRect;

	// Holo frame: steady outline, breathing brackets and halo, a slight flicker, and a scan line sweeping the target.
	const float Pulse = .5f - .5f * FMath::Cos(2.f * PI * Clock / PulseSeconds);
	const float Flicker = .92f + .08f * FMath::Sin(Clock * 37.f) * FMath::Sin(Clock * 11.f);
	Outline(OutDrawElements, ++LayerId, AllottedGeometry, R, GuideAlpha(HoloCyan, .45f * Opacity * Flicker), 1.f);
	const float Grow = 3.f + 4.f * Pulse;
	Outline(OutDrawElements, LayerId, AllottedGeometry, FSlateRect(R.Left - Grow, R.Top - Grow, R.Right + Grow, R.Bottom + Grow),
		GuideAlpha(HoloCyan, (.12f + .22f * Pulse) * Opacity), 2.f);
	Brackets(OutDrawElements, ++LayerId, AllottedGeometry, R, FMath::Min(20.f, (R.Right - R.Left) * .3f), GuideAlpha(HoloWhite, (.65f + .35f * Pulse) * Opacity * Flicker), 2.5f);
	const float ScanY = R.Top + (R.Bottom - R.Top) * FMath::Fmod(Clock / 1.6f, 1.f);
	TArray<FVector2f> Scan = { FVector2f(R.Left + 2.f, ScanY), FVector2f(R.Right - 2.f, ScanY) };
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Scan, ESlateDrawEffect::None, GuideAlpha(HoloCyan, .28f * Opacity), true, 1.f);

	// Speech panel: right of the target, else left, else below / above.
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FSlateFontInfo StepFont(Font, 12, TEXT("Regular"));
	const FSlateFontInfo MessageFont(Font, 18, TEXT("Medium"));
	const FSlateFontInfo HintFont(Font, 13, TEXT("Regular"));
	const FText StepText = FText::Format(LOCTEXT("StepCounter", "{0} / {1}"), FText::AsNumber(Step + 1), FText::AsNumber(StepCount));
	const FVector2D StepSize = Measure->Measure(StepText, StepFont);
	const FVector2D MessageSize = Measure->Measure(Message, MessageFont);
	const FVector2D ConfirmSize = ConfirmHint.IsEmpty() ? FVector2D::ZeroVector : Measure->Measure(ConfirmHint, HintFont);
	const FVector2D SkipSize = Measure->Measure(SkipHint, HintFont);
	constexpr float Pad = 14.f, Gap = 18.f, RingSize = 14.f;
	const float HintRowWidth = static_cast<float>(ConfirmSize.X + (ConfirmHint.IsEmpty() ? 0.f : 18.f) + RingSize + 6.f + SkipSize.X);
	const FVector2D Box(FMath::Max3(StepSize.X, MessageSize.X, static_cast<double>(HintRowWidth)) + Pad * 2.f,
		StepSize.Y + MessageSize.Y + FMath::Max(ConfirmSize.Y, SkipSize.Y) + Pad * 2.f + 12.f);
	FVector2D At;
	if (R.Right + Gap + Box.X < Size.X - 16.f) At = FVector2D(R.Right + Gap, (R.Top + R.Bottom - Box.Y) * .5f);
	else if (R.Left - Gap - Box.X > 16.f) At = FVector2D(R.Left - Gap - Box.X, (R.Top + R.Bottom - Box.Y) * .5f);
	else if (R.Bottom + Gap + Box.Y < Size.Y - 16.f) At = FVector2D((R.Left + R.Right - Box.X) * .5f, R.Bottom + Gap);
	else At = FVector2D((R.Left + R.Right - Box.X) * .5f, R.Top - Gap - Box.Y);
	At.X = FMath::Clamp(At.X, 16.0, FMath::Max(16.0, Size.X - 16.0 - Box.X));
	At.Y = FMath::Clamp(At.Y, 16.0, FMath::Max(16.0, Size.Y - 16.0 - Box.Y));
	const FSlateRect Panel(At.X, At.Y, At.X + Box.X, At.Y + Box.Y);
	const FSlateBrush* const White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(Box), FSlateLayoutTransform(FVector2f(At))),
		White, ESlateDrawEffect::None, GuideAlpha(PanelFill, .94f * Opacity));
	Outline(OutDrawElements, ++LayerId, AllottedGeometry, Panel, GuideAlpha(HoloFrost, .5f * Opacity), 1.f);
	Brackets(OutDrawElements, LayerId, AllottedGeometry, Panel, 10.f, GuideAlpha(HoloCyan, Opacity), 2.f);

	float Y = At.Y + Pad;
	FSlateDrawElement::MakeText(OutDrawElements, ++LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(StepSize), FSlateLayoutTransform(FVector2f(At.X + Pad, Y))),
		StepText, StepFont, ESlateDrawEffect::None, GuideAlpha(HoloCyan, Opacity));
	Y += StepSize.Y + 4.f;
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(MessageSize), FSlateLayoutTransform(FVector2f(At.X + Pad, Y))),
		Message, MessageFont, ESlateDrawEffect::None, GuideAlpha(HoloWhite, Opacity));
	Y += MessageSize.Y + 8.f;
	float X = At.X + Pad;
	if (!ConfirmHint.IsEmpty())
	{
		FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(ConfirmSize), FSlateLayoutTransform(FVector2f(X, Y))),
			ConfirmHint, HintFont, ESlateDrawEffect::None, GuideAlpha(HoloFrost, Opacity));
		X += ConfirmSize.X + 18.f;
	}
	// Skip ring: faint full circle, bright arc for the held fraction.
	const FVector2f Ring(X + RingSize * .5f, Y + static_cast<float>(SkipSize.Y) * .5f);
	auto Arc = [&](float Fraction, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Points;
		const int32 Segments = FMath::Max(2, FMath::CeilToInt(24 * Fraction));
		for (int32 I = 0; I <= Segments; ++I)
		{
			const float Angle = -PI * .5f + 2.f * PI * Fraction * I / Segments;
			Points.Add(Ring + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * (RingSize * .5f));
		}
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
	};
	Arc(1.f, GuideAlpha(HoloFrost, .35f * Opacity), 1.f);
	if (SkipProgress > 0.f) Arc(FMath::Clamp(SkipProgress, 0.f, 1.f), GuideAlpha(HoloWhite, Opacity), 2.f);
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(FVector2f(SkipSize), FSlateLayoutTransform(FVector2f(X + RingSize + 6.f, Y))),
		SkipHint, HintFont, ESlateDrawEffect::None, GuideAlpha(HoloFrost, .8f * Opacity));
	return LayerId;
}

#undef LOCTEXT_NAMESPACE
