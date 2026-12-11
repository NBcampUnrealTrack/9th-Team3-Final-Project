#include "Environment/knightBoundaryWarningWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "KnightBoundary"

namespace
{
	// Objective panel palette: pale steel for labels and rules, near-white for the main line, amber only for the warning marks.
	const FLinearColor BwSteel(FColor(185, 201, 222));
	const FLinearColor BwInk(FColor(244, 246, 248));
	const FLinearColor BwAmber(FColor(232, 165, 74));
	constexpr float BwRimWidth = 2.f;
	constexpr float BwRulerInset = 12.f;
	constexpr float BwTickGap = 14.f;
	constexpr float BwTickMinor = 6.f;
	constexpr float BwTickMajor = 11.f;
	constexpr float BwFocusSpan = 170.f;
	constexpr float BwLabelInset = 44.f;

	FLinearColor BwAlpha(FLinearColor Color, float A) { Color.A *= A; return Color; }
}

void UknightBoundaryWarningWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

float UknightBoundaryWarningWidget::Now() const
{
	const UWorld* const World = GetWorld();
	return World ? World->GetRealTimeSeconds() : 0.f;
}

void UknightBoundaryWarningWidget::Touch(const FVector& InWallDirection, const FVector& InContact, bool bNewContact, bool bShowCaption)
{
	const float Time = Now();
	FVector Flat(InWallDirection.X, InWallDirection.Y, 0.);
	if (Flat.Normalize()) WallDirection = Flat;
	Contact = InContact;
	// A touch while the edge is already up keeps it; a new contact restarts the entrance.
	if (bNewContact || Time - LastTouchTime > ShowTime + FadeTime) StartTime = Time;
	LastTouchTime = Time;
	if (bShowCaption) CaptionStart = Time;
}

FVector2D UknightBoundaryWarningWidget::ScreenDirection() const
{
	const APlayerController* const PC = GetOwningPlayer();
	FRotator View = FRotator::ZeroRotator;
	if (PC && PC->PlayerCameraManager) View = PC->PlayerCameraManager->GetCameraRotation();
	else if (PC) View = PC->GetControlRotation();
	// Camera yaw only: a wall ahead is the top edge, behind the bottom, to the right the right edge.
	const FVector Local = FRotator(0.f, View.Yaw, 0.f).UnrotateVector(WallDirection);
	const FVector2D Screen(Local.Y, -Local.X);
	return Screen.IsNearlyZero() ? FVector2D(0., -1.) : Screen.GetSafeNormal();
}

bool UknightBoundaryWarningWidget::ProjectContact(FVector2D& Out) const
{
	APlayerController* const PC = GetOwningPlayer();
	return PC && UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Contact, Out, false);
}

int32 UknightBoundaryWarningWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const float Time = Now();
	const float SinceStart = Time - StartTime;
	const float Hold = FMath::Max(StartTime + ShowTime, LastTouchTime + .15f);
	// Short instrument flicker on entry, then steady.
	const float Flicker = SinceStart < .15f ? (FMath::Frac(SinceStart * 26.f) < .5f ? 1.f : .3f) : 1.f;
	const float Edge = FMath::Clamp(SinceStart / .06f, 0.f, 1.f) * FMath::Clamp(1.f - (Time - Hold) / FadeTime, 0.f, 1.f)
		* Flicker * InWidgetStyle.GetColorAndOpacityTint().A;
	const float SinceCaption = Time - CaptionStart;
	const float Label = FMath::Clamp(SinceCaption / .1f, 0.f, 1.f) * FMath::Clamp((CaptionTime - SinceCaption) / .4f, 0.f, 1.f)
		* (SinceCaption < .15f ? (FMath::Frac(SinceCaption * 26.f) < .5f ? 1.f : .3f) : 1.f) * InWidgetStyle.GetColorAndOpacityTint().A;
	if (Edge <= 0.f && Label <= 0.f) return LayerId;

	// One edge only, the one the wall faces most: a single clean read instead of corners lighting up.
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	const FVector2D Dir = ScreenDirection();
	int32 EdgeIndex = FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y) ? (Dir.X > 0. ? 1 : 0) : (Dir.Y > 0. ? 3 : 2);
	const bool bSameEntry = ShownEdge != INDEX_NONE && ShownStart == StartTime;
	if (bSameEntry && EdgeIndex != ShownEdge)
	{
		// Hold the shown edge while it still faces the wall and the other axis has not clearly taken over.
		const bool bShownVertical = ShownEdge < 2;
		const double Held = FMath::Abs(bShownVertical ? Dir.X : Dir.Y), Other = FMath::Abs(bShownVertical ? Dir.Y : Dir.X);
		const bool bStillFacing = bShownVertical ? (ShownEdge == 1) == (Dir.X > 0.) : (ShownEdge == 3) == (Dir.Y > 0.);
		if (bStillFacing && Other < Held * 1.4) EdgeIndex = ShownEdge;
	}
	const bool bVertical = EdgeIndex < 2;		// left / right edge
	const bool bFar = EdgeIndex == 1 || EdgeIndex == 3;	// right / bottom edge
	const float Length = bVertical ? Size.Y : Size.X;
	// Point on the screen: (along the edge, depth in from the edge).
	auto At = [&](float Along, float Depth)
	{
		if (bVertical) return FVector2f(bFar ? Size.X - Depth : Depth, Along);
		return FVector2f(Along, bFar ? Size.Y - Depth : Depth);
	};
	// The amber mark sits at the contact height (or the middle when the contact is off screen).
	float Mark = Length * .5f;
	FVector2D Projected;
	if (ProjectContact(Projected)) Mark = static_cast<float>(bVertical ? Projected.Y : Projected.X);
	Mark = FMath::Clamp(Mark, BwFocusSpan, Length - BwFocusSpan);
	// New entry or edge change: snap. Otherwise ease toward the contact so the ruler mark and label glide instead of jumping.
	const float Delta = FMath::Clamp(Time - LastPaintTime, 0.f, .1f);
	if (!bSameEntry || EdgeIndex != ShownEdge) ShownMark = Mark;
	else ShownMark = FMath::FInterpTo(ShownMark, Mark, Delta, 5.f);
	ShownEdge = EdgeIndex;
	ShownStart = StartTime;
	LastPaintTime = Time;
	Mark = ShownMark;
	const FSlateBrush* const White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	auto Line = [&](int32 Layer, FVector2f A, FVector2f B, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Points = { A, B };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
	};

	if (Edge > 0.f)
	{
		// Rim: the whole edge, thin, so the blocked side reads at a glance.
		Line(LayerId + 1, At(0.f, BwRimWidth * .5f), At(Length, BwRimWidth * .5f), BwAlpha(BwAmber, .85f * Edge), BwRimWidth);
		// Ruler: faint ticks along the edge, brighter and longer near the mark; every fifth is a major tick.
		const int32 First = FMath::FloorToInt((Mark - BwFocusSpan) / BwTickGap), Last = FMath::CeilToInt((Mark + BwFocusSpan) / BwTickGap);
		for (int32 Index = First; Index <= Last; ++Index)
		{
			const float Along = Index * BwTickGap;
			const float Near = FMath::Clamp(1.f - FMath::Abs(Along - Mark) / BwFocusSpan, 0.f, 1.f);
			if (Near <= 0.f) continue;
			const float Tick = (Index % 5 == 0 ? BwTickMajor : BwTickMinor) * (.6f + .4f * Near);
			Line(LayerId + 1, At(Along, BwRulerInset), At(Along, BwRulerInset + Tick), BwAlpha(BwSteel, (.15f + .55f * Near) * Edge), 1.f);
		}
		// Contact mark across the ruler.
		Line(LayerId + 2, At(Mark, BwRimWidth), At(Mark, BwRulerInset + BwTickMajor + 6.f), BwAlpha(BwAmber, Edge), 2.f);
	}

	if (Label > 0.f && Font && FSlateApplication::IsInitialized())
	{
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		FSlateFontInfo CodeFont(Font, 11, TEXT("SemiBold"));
		CodeFont.LetterSpacing = 300;
		const FSlateFontInfo CaptionFont(Font, 20, TEXT("Medium"));
		const FText Code = INVTEXT("AREA LIMIT");
		const FText Caption = LOCTEXT("BoundaryCaption", "작전 구역 경계");
		const FVector2f CodeSize(Measure->Measure(Code, CodeFont)), CaptionSize(Measure->Measure(Caption, CaptionFont));
		const float Width = FMath::Max(CodeSize.X, CaptionSize.X);
		const float Height = CodeSize.Y + CaptionSize.Y + 8.f;
		// Block beside the mark, inside the ruler. Right edge: right-aligned; left: left-aligned; top / bottom: centred.
		FVector2f Origin;
		if (bVertical)
		{
			const float X = bFar ? Size.X - BwLabelInset - Width : BwLabelInset;
			Origin = FVector2f(X, Mark - Height * .5f);
		}
		else
		{
			const float Y = bFar ? Size.Y - BwLabelInset - Height : BwLabelInset;
			Origin = FVector2f(Mark - Width * .5f, Y);
		}
		const bool bAlignRight = bVertical && bFar;
		auto Place = [&](const FVector2f& TextSize) { return bAlignRight ? Origin.X + Width - TextSize.X : (bVertical ? Origin.X : Origin.X + (Width - TextSize.X) * .5f); };
		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 3,
			AllottedGeometry.ToPaintGeometry(CodeSize, FSlateLayoutTransform(FVector2f(Place(CodeSize), Origin.Y))),
			Code, CodeFont, ESlateDrawEffect::None, BwAlpha(BwSteel, Label));
		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 3,
			AllottedGeometry.ToPaintGeometry(CaptionSize, FSlateLayoutTransform(FVector2f(Place(CaptionSize), Origin.Y + CodeSize.Y))),
			Caption, CaptionFont, ESlateDrawEffect::None, BwAlpha(BwInk, Label));
		// Underline and a short amber accent on the wall side, like the objective panel's rule.
		const float RuleY = Origin.Y + Height;
		Line(LayerId + 3, FVector2f(Origin.X, RuleY), FVector2f(Origin.X + Width, RuleY), BwAlpha(BwSteel, .6f * Label), 1.f);
		constexpr float Accent = 26.f;
		const float AccentX = bAlignRight ? Origin.X + Width - Accent : (bVertical ? Origin.X : Origin.X + (Width - Accent) * .5f);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 4,
			AllottedGeometry.ToPaintGeometry(FVector2f(Accent, 2.f), FSlateLayoutTransform(FVector2f(AccentX, RuleY - .5f))),
			White, ESlateDrawEffect::None, BwAlpha(BwAmber, Label));
	}
	return LayerId + 5;
}

#undef LOCTEXT_NAMESPACE
