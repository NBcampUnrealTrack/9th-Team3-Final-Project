#include "Menu/UI/KnightHoloPanel.h"

#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Fonts/FontMeasure.h"
#include "Layout/ArrangedChildren.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"

namespace KnightHoloHome
{
	// Camera for the lean, in flat panel units. Solved from the approved layout at 1920x1080: leaning 34 degrees, the
	// right edge sits 456 units from the hinge and shows 82% of the left edge's height (both edges centred on y).
	constexpr float VanishX = 537.f;
	constexpr float Focal = 1314.f;

	// Layout, flat units.
	constexpr float Margin = 41.f;      // frame to caption, numbers, ruler, footer
	constexpr float NameX = 89.f;       // where the entry labels start; the menu box is placed here
	constexpr float BracketX = 74.f;
}

void UKnightHoloPanel::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	Surface.Size = FVector2f(PanelWidth, PanelHeight);
	Surface.Angle = TiltAngle;
	Surface.Focal = KnightHoloHome::Focal;
	Surface.VanishX = KnightHoloHome::VanishX;
	Surface.bHingeRight = false;
	Surface.bFloorLine = true;
	Surface.Initialize(7);
}

void UKnightHoloPanel::SetItems(const TArray<UUserWidget*>& Numbered, UUserWidget* Secondary)
{
	Items.Reset();
	auto Add = [this](UUserWidget* Button, int32 Number, bool bSecondary)
	{
		if (!Button) return;
		FItem& Item = Items.AddDefaulted_GetRef();
		Item.Button = Button;
		Item.Label = Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Txt_Label")));
		Item.Number = Number;
		Item.bSecondary = bSecondary;
		if (UCommonTextBlock* const Common = Cast<UCommonTextBlock>(Item.Label.Get())) Common->SetStyle(nullptr);
	};
	for (int32 Index = 0; Index < Numbered.Num(); ++Index) Add(Numbered[Index], Index + 1, false);
	Add(Secondary, 0, true);
	LastHot = INDEX_NONE;
}

void UKnightHoloPanel::SetLockReason(const UUserWidget* Item, const FText& Reason)
{
	for (FItem& Entry : Items)
		if (Entry.Button.Get() == Item) Entry.LockReason = Reason;
}

FVector2f UKnightHoloPanel::Project(const FVector2f& Flat) const
{
	return Surface.Project(Flat);
}

void UKnightHoloPanel::ApplyLabelStyle(FItem& Item, int32 Style) const
{
	using namespace KnightHolo;
	UTextBlock* const Label = Item.Label.Get();
	if (!Label || Item.AppliedStyle == Style) return;
	Item.AppliedStyle = Style;
	// 0 idle, 1 selected, 2 unavailable. The selected entry turns bold and opens its letter spacing.
	const int32 Size = Item.bSecondary ? 16 : 24;
	Label->SetFont(Style == 1 ? FKnightHoloSurface::MakeFont(TEXT("Bold"), Size, Item.bSecondary ? 120 : 250) : FKnightHoloSurface::MakeFont(TEXT("Regular"), Size, Item.bSecondary ? 20 : 40));
	Label->SetColorAndOpacity(FSlateColor(Col(Ink, Style == 1 ? 1.f : Style == 2 ? 0.55f : 0.69f)));
}

void UKnightHoloPanel::UpdateItems(const FGeometry& MyGeometry)
{
	const FVector2f PanelAbs = FVector2f(MyGeometry.GetAccumulatedLayoutTransform().GetTranslation());
	const float Scale = FMath::Max(MyGeometry.GetAccumulatedLayoutTransform().GetScale(), KINDA_SMALL_NUMBER);
	int32 Hovered = INDEX_NONE, Focused = INDEX_NONE;
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		FItem& Item = Items[Index];
		UUserWidget* const Button = Item.Button.Get();
		Item.bHot = false;
		Item.FlatSize = FVector2f::ZeroVector;
		const TSharedPtr<SWidget> Slate = Button ? Button->GetCachedWidget() : nullptr;
		const UWidget* const Parent = Button ? Button->GetParent() : nullptr;
		const TSharedPtr<SWidget> ParentSlate = Parent ? Parent->GetCachedWidget() : nullptr;
		if (!Slate || !ParentSlate) continue;
		// Ask the parent where it lays the button out instead of reading the button's own cached geometry: that one
		// is only refreshed when the button paints, and a button moved off screen by a stale transform never would.
		// Read the layout transform only: the arranged geometry also carries the button's own render transform, which
		// would feed the projection written here back into the next measurement.
		FArrangedChildren Arranged(EVisibility::All);
		ParentSlate->ArrangeChildren(Parent->GetCachedGeometry(), Arranged);
		for (int32 Child = 0; Child < Arranged.Num(); ++Child)
			if (Arranged[Child].Widget == Slate)
			{
				Item.FlatPos = (FVector2f(Arranged[Child].Geometry.GetAccumulatedLayoutTransform().GetTranslation()) - PanelAbs) / Scale;
				Item.FlatSize = Arranged[Child].Geometry.GetLocalSize();
				break;
			}
		const bool bUsable = Button->GetIsEnabled() && Item.LockReason.IsEmpty();
		if (bUsable && Button->IsHovered() && Hovered == INDEX_NONE) Hovered = Index;
		if (bUsable && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants()) && Focused == INDEX_NONE) Focused = Index;
	}
	const int32 Hot = Hovered != INDEX_NONE ? Hovered : Focused;
	if (Hot != INDEX_NONE) Items[Hot].bHot = true;

	// Moving through the entries without the cursor on the panel means keys or a pad: stand up for a while.
	if (Hot != LastHot && LastHot != INDEX_NONE && Hovered == INDEX_NONE) NavigationLeft = NavigationHold;
	LastHot = Hot;

	for (FItem& Item : Items)
	{
		UUserWidget* const Button = Item.Button.Get();
		if (!Button) continue;
		ApplyLabelStyle(Item, Item.bHot ? 1 : (!Button->GetIsEnabled() || !Item.LockReason.IsEmpty()) ? 2 : 0);
		const TSharedPtr<SWidget> Slate = Button->GetCachedWidget();
		if (Slate && Item.FlatSize.X > 0.f && Item.FlatSize.Y > 0.f)
		{
			Surface.ApplyTo(*Slate, Item.FlatPos, Item.FlatSize);
		}
	}
}

void UKnightHoloPanel::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const float Delta = FMath::Clamp(InDeltaTime, 0.f, 0.1f);

	// The hover zone is the flat footprint (it contains the leaning one) plus a little air.
	bool bCursorOver = false;
	if (FSlateApplication::IsInitialized())
	{
		const FVector2D Local = MyGeometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
		bCursorOver = Local.X > -24.f && Local.Y > -24.f && Local.X < PanelWidth + 24.f && Local.Y < PanelHeight + 24.f;
	}
	HoverExitLeft = bCursorOver ? HoverExitDelay : FMath::Max(0.f, HoverExitLeft - Delta);
	NavigationLeft = bCursorOver ? 0.f : FMath::Max(0.f, NavigationLeft - Delta);
	const float Target = HoverExitLeft > 0.f || NavigationLeft > 0.f ? FocusAngle : TiltAngle;
	Surface.Angle = FMath::Lerp(Surface.Angle, Target, 1.f - FMath::Exp(-TiltSpeed * Delta));

	UpdateItems(MyGeometry);

	// Selection corners: glide to the selected entry, fade when none is selected.
	const FItem* const Hot = Items.FindByPredicate([](const FItem& Item) { return Item.bHot; });
	if (Hot)
	{
		const FVector2f Min(KnightHoloHome::BracketX, Hot->FlatPos.Y - 6.f), Max(PanelWidth - KnightHoloHome::Margin, Hot->FlatPos.Y + Hot->FlatSize.Y + 6.f);
		const float Blend = BracketAlpha <= 0.01f ? 1.f : 1.f - FMath::Exp(-24.f * Delta);
		BracketMin = FMath::Lerp(BracketMin, Min, Blend);
		BracketMax = FMath::Lerp(BracketMax, Max, Blend);
	}
	BracketAlpha = FMath::FInterpConstantTo(BracketAlpha, Hot ? 1.f : 0.f, Delta, 8.f);

	Surface.Tick(Delta);
	bHasLayout = true;
}

int32 UKnightHoloPanel::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace KnightHolo;
	using namespace KnightHoloHome;
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!bHasLayout) return LayerId;
	const float Fade = InWidgetStyle.GetColorAndOpacityTint().A;
	auto C = [Fade](const FColor& Color, float Alpha) { return Col(Color, Alpha * Fade); };
	const float W = PanelWidth, H = PanelHeight;
	FSlateWindowElementList& Out = OutDrawElements;
	const FGeometry& Geo = AllottedGeometry;

	// Glass and its live grain, then the frame and the floor emitter.
	Surface.PaintGlass(Out, LayerId + 1, Geo, Fade);
	LayerId += 2;
	const int32 LineLayer = ++LayerId;
	Surface.PaintFrame(Out, LineLayer, Geo, Fade);

	// Ruler under the caption.
	const float RulerY = 70.f;
	const FVector2f Ruler[] = { {Margin, RulerY}, {W - Margin, RulerY} };
	Surface.DrawPolyline(Out, LineLayer, Geo, Ruler, C(Line, 0.31f));
	for (int32 Index = 0; Margin + Index * 12.f <= W - Margin; ++Index)
	{
		const float X = Margin + Index * 12.f;
		const FVector2f Tick[] = { {X, RulerY}, {X, RulerY + (Index % 5 == 0 ? 7.f : 3.5f)} };
		Surface.DrawPolyline(Out, LineLayer, Geo, Tick, C(Line, 0.31f));
	}

	// Divider above the quiet entry.
	for (const FItem& Item : Items)
		if (Item.bSecondary && Item.FlatSize.Y > 0.f)
		{
			const FVector2f Divider[] = { {NameX, Item.FlatPos.Y - 14.f}, {W - Margin, Item.FlatPos.Y - 14.f} };
			Surface.DrawPolyline(Out, LineLayer, Geo, Divider, C(Line, 0.18f));
		}

	// Selection corners and the small square at the right end.
	if (BracketAlpha > 0.01f)
	{
		const FLinearColor Sel = C(Accent, BracketAlpha);
		const float L = 11.f;
		const FVector2f A = BracketMin, B = BracketMax;
		const FVector2f Corners[4][3] = {
			{ {A.X, A.Y + L}, {A.X, A.Y}, {A.X + L, A.Y} }, { {B.X - L, A.Y}, {B.X, A.Y}, {B.X, A.Y + L} },
			{ {A.X, B.Y - L}, {A.X, B.Y}, {A.X + L, B.Y} }, { {B.X - L, B.Y}, {B.X, B.Y}, {B.X, B.Y - L} } };
		for (const auto& Corner : Corners) Surface.DrawPolyline(Out, LineLayer, Geo, Corner, Sel);
		const float MidY = (A.Y + B.Y) * 0.5f;
		Surface.DrawRect(Out, LineLayer, Geo, FVector2f(B.X - 21.f, MidY - 3.5f), FVector2f(B.X - 14.f, MidY + 3.5f), Sel);
	}

	// Labels: caption, entry numbers, lock boxes with their unlock condition, footer readout.
	const int32 TextLayer = ++LayerId;
	Surface.DrawText(Out, TextLayer, Geo, FVector2f(Margin, 34.f), Caption, FKnightHoloSurface::MakeFont(TEXT("Bold"), 13), C(Line, 0.92f), 8.f);
	const FSlateFontInfo NumberFont = FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 10);
	const FSlateFontInfo BadgeFont = FKnightHoloSurface::MakeFont(TEXT("Bold"), 12);
	const FSlateFontInfo ReasonFont = FKnightHoloSurface::MakeFont(TEXT("Regular"), 14);
	for (const FItem& Item : Items)
	{
		if (Item.FlatSize.Y <= 0.f) continue;
		const float MidY = Item.FlatPos.Y + Item.FlatSize.Y * 0.5f;
		if (Item.Number > 0)
			Surface.DrawText(Out, TextLayer, Geo, FVector2f(Margin, MidY - 8.f), FText::AsCultureInvariant(FString::Printf(TEXT("%02d"), Item.Number)),
				NumberFont, Item.bHot ? C(Accent, 0.9f) : C(Line, 0.43f), 1.f);
		if (!Item.LockReason.IsEmpty())
		{
			const float BoxX = Item.FlatPos.X + Item.FlatSize.X + 18.f;
			const float TextW = FSlateApplication::IsInitialized()
				? FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(LockedLabel, BadgeFont).X : 26.f;
			const FVector2f Min(BoxX, MidY - 13.f), Max(BoxX + TextW + 12.f, MidY + 13.f);
			const FVector2f Box[] = { Min, {Max.X, Min.Y}, Max, {Min.X, Max.Y}, Min };
			Surface.DrawPolyline(Out, LineLayer, Geo, Box, C(Ink, 0.59f));
			Surface.DrawText(Out, TextLayer, Geo, FVector2f(BoxX + 6.f, MidY - 10.f), LockedLabel, BadgeFont, C(Ink, 0.82f));
			Surface.DrawText(Out, TextLayer, Geo, FVector2f(Max.X + 12.f, MidY - 11.f), Item.LockReason, ReasonFont, C(Reason, 0.94f));
		}
	}
	if (!Footer.IsEmpty())
	{
		Surface.DrawText(Out, TextLayer, Geo, FVector2f(Margin, H - 50.f), Footer, FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 10), C(Line, 0.51f), 1.5f);
		for (int32 Index = 0; Index < 12; ++Index)
		{
			const float X = W - Margin - (12 - Index) * 8.4f;
			Surface.DrawRect(Out, LineLayer, Geo, FVector2f(X, H - 43.f), FVector2f(X + 3.6f, H - 36.f), C(Line, Index < 9 ? 0.59f : 0.2f));
		}
	}

	// Edge glitch: a frame or two of bright runs.
	Surface.PaintGlitches(Out, TextLayer, Geo, Fade);
	return LayerId;
}
