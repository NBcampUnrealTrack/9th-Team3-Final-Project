#include "Menu/UI/KnightHoloPanel.h"

#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Fonts/FontMeasure.h"
#include "Layout/ArrangedChildren.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Menu/UI/KnightButtonFillExtension.h"

namespace KnightHoloHome
{
	// Camera for the lean, in flat panel units. Solved from the approved layout at 1920x1080: leaning 34 degrees, the
	// right edge sits 456 units from the hinge and shows 82% of the left edge's height (both edges centred on y).
	constexpr float VanishX = 537.f;
	constexpr float Focal = 1314.f;

	// Sub panel opening and closing, seconds. Same ease as the hover scan fill.
	constexpr float RevealTime = 0.3f;
	constexpr float CloseTime = 0.16f;
	float Ease(float T) { T = FMath::Clamp(T, 0.f, 1.f); return 1.f - FMath::Pow(1.f - T, 3.f); }
	/** Progress of one beat that runs from Start to Start + Length of the whole motion (both 0..1). */
	float Beat(float T, float Start, float Length) { return Ease((T - Start) / Length); }
}

void UKnightHoloPanel::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	Surface.Size = Size;
	Surface.Angle = TiltAngle;
	Surface.Focal = KnightHoloHome::Focal;
	Surface.VanishX = KnightHoloHome::VanishX;
	Surface.bHingeRight = false;
	Surface.bFloorLine = true;
	Surface.Initialize(7);
}

void UKnightHoloPanel::ConfigureSubPanel(const FVector2f& InSize, int32 InGroupNumber)
{
	Size = InSize;
	// Same entry size and rhythm as the home panel; equal top and bottom air; a quieter caption for the narrow width.
	Layout.Margin = 24.f;
	Layout.NameX = 70.f;
	Layout.BracketX = 56.f;
	Layout.CaptionY = 24.f;
	Layout.RulerY = 50.f;
	Layout.ContentY = 72.f;
	Layout.CaptionSize = 10;
	Layout.CaptionTracking = 5.f;
	Layout.GroupNumber = InGroupNumber;
	Surface.Size = Size;
	Surface.bFloorLine = false;
	Surface.Initialize(11);
}

void UKnightHoloPanel::SetPlaneHost(UKnightHoloPanel* InHost, const FVector2f& Offset)
{
	PlaneHost = InHost;
	Surface.PlaneOffset = Offset;
	if (InHost) InHost->Guest = this;
}

void UKnightHoloPanel::PlayReveal()
{
	RevealClock = 0.f;
	LabelOpacity = 0.f;
}

void UKnightHoloPanel::PlayGuestClose()
{
	const UKnightHoloPanel* const Sub = Guest.Get();
	if (!Sub || !Sub->bHasLayout) return;
	GuestOffset = Sub->Surface.PlaneOffset;
	GuestSize = Sub->Size;
	GuestAnchorY = Sub->GetFirstItemMidY();
	GuestLeadY = GetItemMidY(PinnedItem.Get());
	if (GuestAnchorY < 0.f || GuestLeadY < 0.f) return;
	// Closed before it finished opening: fold back from where it got to.
	const float Shown = FMath::Clamp(Sub->RevealClock / KnightHoloHome::RevealTime, 0.f, 1.f);
	GuestCloseClock = KnightHoloHome::CloseTime * (1.f - Shown);
}

float UKnightHoloPanel::GetFirstItemMidY() const
{
	for (const FItem& Entry : Items)
		if (!Entry.bSecondary && Entry.FlatSize.Y > 0.f) return Entry.FlatPos.Y + Entry.FlatSize.Y * 0.5f;
	return -1.f;
}

void UKnightHoloPanel::PaintLead(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FKnightHoloSurface& On,
	const FVector2f& From, const FVector2f& To, float Amount, float Fade) const
{
	using namespace KnightHolo;
	if (Amount <= 0.f) return;
	// From the host's square: across, then a short diagonal into the first entry.
	const FVector2f Knee(FMath::Lerp(From.X, To.X, 0.6f), From.Y);
	const float First = FVector2f::Distance(From, Knee), Total = First + FVector2f::Distance(Knee, To);
	const float Run = Total * FMath::Min(Amount, 1.f);
	TArray<FVector2f, TInlineAllocator<3>> Points{ From };
	if (Run <= First) Points.Add(FMath::Lerp(From, Knee, First > 0.f ? Run / First : 1.f));
	else { Points.Add(Knee); Points.Add(FMath::Lerp(Knee, To, (Run - First) / FMath::Max(Total - First, KINDA_SMALL_NUMBER))); }
	On.DrawPolyline(Out, Layer, Geo, Points, Col(Accent, 0.78f * Fade));
	On.DrawRect(Out, Layer, Geo, From - FVector2f(3.5f, 3.5f), From + FVector2f(3.5f, 3.5f), Col(Accent, Fade));
	if (Amount < 0.995f)
	{
		// Bright head while it travels.
		const FVector2f Head = Points.Last();
		On.DrawRect(Out, Layer, Geo, Head - FVector2f(2.f, 2.f), Head + FVector2f(2.f, 2.f), Col(FColor(220, 245, 255), 0.95f * Fade));
	}
}

float UKnightHoloPanel::GetItemMidY(const UUserWidget* Item) const
{
	for (const FItem& Entry : Items)
		if (Entry.Button.Get() == Item && Entry.FlatSize.Y > 0.f) return Entry.FlatPos.Y + Entry.FlatSize.Y * 0.5f;
	return -1.f;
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
		// The button keeps the shared fill timing (and what the menu checks read); the scan fill is painted here.
		UKnightButtonFillExtension::SetOwnerDrawn(Cast<UCommonButtonBase>(Button));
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
	// 0 idle, 1 selected, 2 unavailable. Selection is light, not weight: the same face and spacing in every state, so a
	// word never changes width (long English labels used to jump), only brighter ink with a soft accent halo.
	const int32 FontSize = Item.bSecondary ? 16 : Layout.LabelSize;
	FSlateFontInfo Font = FKnightHoloSurface::MakeFont(TEXT("Regular"), FontSize, Item.bSecondary ? 20 : 40);
	if (Style == 1)
	{
		Font.OutlineSettings.OutlineSize = 2;
		Font.OutlineSettings.OutlineColor = Col(Accent, 0.22f);
	}
	Label->SetFont(Font);
	Label->SetColorAndOpacity(FSlateColor(Style == 1 ? FLinearColor(FColor(236, 250, 255)) : Col(Ink, Style == 2 ? 0.55f : 0.69f)));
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
	int32 Hot = Hovered != INDEX_NONE ? Hovered : Focused;
	if (Hot == INDEX_NONE && PinnedItem.IsValid())
		Hot = Items.IndexOfByPredicate([this](const FItem& Item) { return Item.Button.Get() == PinnedItem.Get() && Item.LockReason.IsEmpty(); });
	if (Hot != INDEX_NONE) Items[Hot].bHot = true;

	// Moving through the entries without the cursor on the panel means keys or a pad: stand up for a while.
	if (Hot != LastHot && LastHot != INDEX_NONE && Hovered == INDEX_NONE) NavigationLeft = NavigationHold;
	LastHot = Hot;

	for (FItem& Item : Items)
	{
		UUserWidget* const Button = Item.Button.Get();
		if (!Button) continue;
		ApplyLabelStyle(Item, Item.bHot ? 1 : (!Button->GetIsEnabled() || !Item.LockReason.IsEmpty()) ? 2 : 0);
		if (UTextBlock* const Label = Item.Label.Get())
			if (!FMath::IsNearlyEqual(Label->GetRenderOpacity(), LabelOpacity)) Label->SetRenderOpacity(LabelOpacity);
		UKnightButtonFillExtension* const FillTiming = Button->GetExtension<UKnightButtonFillExtension>();
		if (FillTiming) FillTiming->SetOwnerHot(Item.bHot);
		Item.Fill = FillTiming && Item.LockReason.IsEmpty() ? FillTiming->GetProgress() : 0.f;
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
		bCursorOver = Local.X > -24.f && Local.Y > -24.f && Local.X < Size.X + 24.f && Local.Y < Size.Y + 24.f;
	}
	HoverExitLeft = bCursorOver ? HoverExitDelay : FMath::Max(0.f, HoverExitLeft - Delta);
	NavigationLeft = bCursorOver ? 0.f : FMath::Max(0.f, NavigationLeft - Delta);
	if (const UKnightHoloPanel* const Host = PlaneHost.Get())
	{
		// A piece of the host's glass: its live camera, in the host's units (PlaneOffset shifts into ours).
		Surface.Angle = Host->Surface.Angle;
		Surface.Focal = Host->Surface.Focal;
		Surface.VanishX = Host->Surface.VanishX;
		Surface.EyeY = Host->Surface.EyeY >= 0.f ? Host->Surface.EyeY : Host->Size.Y * 0.5f;
		Surface.bHingeRight = Host->Surface.bHingeRight;
	}
	else
	{
		const float Target = HoverExitLeft > 0.f || NavigationLeft > 0.f || PinnedItem.IsValid() ? FocusAngle : TiltAngle;
		Surface.Angle = FMath::Lerp(Surface.Angle, Target, 1.f - FMath::Exp(-TiltSpeed * Delta));
	}

	// Opening: the frame unfolds from the first entry's line, the labels come in last.
	RevealClock = FMath::Min(RevealClock + Delta, KnightHoloHome::RevealTime);
	const float Reveal = RevealClock / KnightHoloHome::RevealTime;
	LabelOpacity = KnightHoloHome::Beat(Reveal, 0.7f, 0.3f);
	if (Reveal < 1.f)
	{
		const float Anchor = GetFirstItemMidY() >= 0.f ? GetFirstItemMidY() : Layout.ContentY + 30.f;
		const float Unfold = KnightHoloHome::Beat(Reveal, 0.22f, 0.38f);
		Surface.BandTop = FMath::Lerp(Anchor, 0.f, Unfold);
		Surface.BandBottom = FMath::Lerp(Anchor, Size.Y, Unfold);
	}
	else
	{
		Surface.BandTop = 0.f;
		Surface.BandBottom = -1.f;
	}
	if (GuestCloseClock >= 0.f)
	{
		GuestCloseClock += Delta;
		if (GuestCloseClock >= KnightHoloHome::CloseTime) GuestCloseClock = -1.f;
	}

	UpdateItems(MyGeometry);

	// Selection corners: glide to the selected entry, fade when none is selected.
	const FItem* const Hot = Items.FindByPredicate([](const FItem& Item) { return Item.bHot; });
	if (Hot)
	{
		const FVector2f Min(Layout.BracketX, Hot->FlatPos.Y - 6.f), Max(Size.X - Layout.Margin, Hot->FlatPos.Y + Hot->FlatSize.Y + 6.f);
		const float Blend = BracketAlpha <= 0.01f ? 1.f : 1.f - FMath::Exp(-24.f * Delta);
		BracketMin = FMath::Lerp(BracketMin, Min, Blend);
		BracketMax = FMath::Lerp(BracketMax, Max, Blend);
	}
	BracketAlpha = FMath::FInterpConstantTo(BracketAlpha, Hot ? 1.f : 0.f, Delta, 8.f);

	bHotIsPinned = Hot && PinnedItem.IsValid() && Hot->Button.Get() == PinnedItem.Get();
	Surface.Tick(Delta);
	bHasLayout = true;
}

int32 UKnightHoloPanel::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace KnightHolo;
	const float Margin = Layout.Margin, NameX = Layout.NameX, BracketX = Layout.BracketX;
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!bHasLayout) return LayerId;
	const float Fade = InWidgetStyle.GetColorAndOpacityTint().A;
	// Everything inside the frame arrives with the labels while the panel opens.
	auto C = [Fade, Show = LabelOpacity](const FColor& Color, float Alpha) { return Col(Color, Alpha * Fade * Show); };
	const float Reveal = RevealClock / KnightHoloHome::RevealTime;
	const float Unfold = KnightHoloHome::Beat(Reveal, 0.22f, 0.38f);
	const float W = Size.X, H = Size.Y;
	FSlateWindowElementList& Out = OutDrawElements;
	const FGeometry& Geo = AllottedGeometry;

	// Glass and its live grain, then the frame and the floor emitter.
	if (Unfold > 0.01f) Surface.PaintGlass(Out, LayerId + 1, Geo, Fade * (0.4f + 0.6f * Unfold));
	LayerId += 2;
	const int32 FillLayer = ++LayerId;
	const int32 LineLayer = ++LayerId;
	if (Unfold > 0.f) Surface.PaintFrame(Out, LineLayer, Geo, Fade);
	// One scan down the opened glass: a bright line with a short trail above it.
	const float Sweep = FMath::Clamp((Reveal - 0.5f) / 0.32f, 0.f, 1.f);
	if (Sweep > 0.f && Sweep < 1.f)
	{
		const float ScanY = H * KnightHoloHome::Ease(Sweep);
		for (int32 Trail = 1; Trail <= 6; ++Trail)
		{
			const FVector2f Row[] = { {0.f, ScanY - Trail * 3.f}, {W, ScanY - Trail * 3.f} };
			if (Row[0].Y > 0.f) Surface.DrawPolyline(Out, LineLayer, Geo, Row, Col(Accent, 0.16f * (1.f - Trail / 7.f) * Fade));
		}
		const FVector2f Head[] = { {0.f, ScanY}, {W, ScanY} };
		Surface.DrawPolyline(Out, LineLayer, Geo, Head, Col(FColor(220, 245, 255), 0.9f * Fade), 2.f);
	}

	// Hover scan fill behind the selected entry: a faint field that thins out to the right, 3-unit scanlines and a
	// bright scan head with a short glow trailing it while it travels. Spans the selection corners' box.
	for (const FItem& Item : Items)
	{
		if (Item.Fill <= 0.001f || Item.FlatSize.Y <= 0.f) continue;
		const float P = FMath::Min(Item.Fill, 1.f);
		const FVector2f Min(BracketX, Item.FlatPos.Y - 6.f), Max(W - Margin, Item.FlatPos.Y + Item.FlatSize.Y + 6.f);
		const float Edge = FMath::Lerp(Min.X, Max.X, P);
		Surface.DrawGradientRect(Out, FillLayer, Geo, Min, FVector2f(Edge, Max.Y), C(Accent, 0.133f), C(Accent, 0.133f * (1.f - 0.55f * P)));
		for (float Y = Min.Y + 1.f; Y < Max.Y; Y += 3.f)
		{
			const FVector2f Scan[] = { {Min.X, Y}, {Edge, Y} };
			Surface.DrawPolyline(Out, FillLayer, Geo, Scan, C(Accent, 0.118f));
		}
		if (P < 0.995f)
		{
			Surface.DrawGradientRect(Out, FillLayer, Geo, FVector2f(FMath::Max(Min.X, Edge - 26.f), Min.Y), FVector2f(Edge, Max.Y), C(Accent, 0.f), C(Accent, 0.275f));
			const FVector2f Head[] = { {Edge, Min.Y}, {Edge, Max.Y} };
			Surface.DrawPolyline(Out, FillLayer, Geo, Head, C(FColor(220, 245, 255), 0.92f), 2.f);
		}
		Surface.DrawRect(Out, FillLayer, Geo, Min, FVector2f(Min.X + 3.f, Max.Y), C(Accent, 0.86f * FMath::Min(1.f, P * 4.f)));
	}

	// Ruler under the caption.
	const float RulerY = Layout.RulerY;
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
		if (!bHotIsPinned) Surface.DrawRect(Out, LineLayer, Geo, FVector2f(B.X - 21.f, MidY - 3.5f), FVector2f(B.X - 14.f, MidY + 3.5f), Sel);
	}

	// Labels: caption, entry numbers, lock boxes with their unlock condition, footer readout.
	const int32 TextLayer = ++LayerId;
	Surface.DrawText(Out, TextLayer, Geo, FVector2f(Margin, Layout.CaptionY), Caption, FKnightHoloSurface::MakeFont(TEXT("Bold"), Layout.CaptionSize), C(Line, 0.92f), Layout.CaptionTracking);
	const FSlateFontInfo NumberFont = FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 10);
	const FSlateFontInfo BadgeFont = FKnightHoloSurface::MakeFont(TEXT("Bold"), 12);
	const FSlateFontInfo ReasonFont = FKnightHoloSurface::MakeFont(TEXT("Regular"), 14);
	for (const FItem& Item : Items)
	{
		if (Item.FlatSize.Y <= 0.f) continue;
		const float MidY = Item.FlatPos.Y + Item.FlatSize.Y * 0.5f;
		if (Item.Number > 0)
			Surface.DrawText(Out, TextLayer, Geo, FVector2f(Margin, MidY - 8.f), FText::AsCultureInvariant(Layout.GroupNumber > 0
				? FString::Printf(TEXT("%d-%d"), Layout.GroupNumber, Item.Number) : FString::Printf(TEXT("%02d"), Item.Number)),
				NumberFont, Item.bHot ? C(Accent, 1.f) : C(Line, 0.43f), 1.f);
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

	// Lead on the shared glass, from the host's pinned entry (its square becomes the lead's start) to our first entry.
	// It is the first thing drawn when the panel opens.
	const UKnightHoloPanel* const Host = PlaneHost.Get();
	const float HostMid = Host && Host->bHotIsPinned ? Host->GetItemMidY(Host->PinnedItem.Get()) : -1.f;
	if (HostMid >= 0.f && GetFirstItemMidY() >= 0.f)
	{
		const FVector2f From = FVector2f(Host->Size.X - Host->Layout.Margin - 17.5f, HostMid) - Surface.PlaneOffset;
		PaintLead(Out, LineLayer, Geo, Surface, From, FVector2f(0.f, GetFirstItemMidY()), KnightHoloHome::Beat(Reveal, 0.f, 0.3f), Fade);
	}

	// The sub panel just closed: its frame folds back to the first entry's line, then the lead pulls back in.
	if (GuestCloseClock >= 0.f)
	{
		const float Left = 1.f - GuestCloseClock / KnightHoloHome::CloseTime;
		const float Fold = KnightHoloHome::Beat(Left, 0.35f, 0.65f);
		const float AnchorY = GuestOffset.Y + GuestAnchorY;
		if (Fold > 0.f)
		{
			const float Top = FMath::Lerp(AnchorY, GuestOffset.Y, Fold), Bottom = FMath::Lerp(AnchorY, GuestOffset.Y + GuestSize.Y, Fold);
			const float X0 = GuestOffset.X, X1 = GuestOffset.X + GuestSize.X;
			const FVector2f Ghost[] = { {X0, Top}, {X1, Top}, {X1, Bottom}, {X0, Bottom}, {X0, Top} };
			Surface.DrawRect(Out, FillLayer, Geo, FVector2f(X0, Top), FVector2f(X1, Bottom), Col(Line, 0.05f * Fade));
			Surface.DrawPolyline(Out, LineLayer, Geo, Ghost, Col(Line, 0.59f * Fade));
		}
		PaintLead(Out, LineLayer, Geo, Surface, FVector2f(W - Margin - 17.5f, GuestLeadY), FVector2f(GuestOffset.X, AnchorY),
			KnightHoloHome::Beat(Left, 0.f, 0.45f), Fade);
	}

	// Edge glitch: a frame or two of bright runs.
	if (Reveal >= 1.f) Surface.PaintGlitches(Out, TextLayer, Geo, Fade);
	return LayerId;
}
