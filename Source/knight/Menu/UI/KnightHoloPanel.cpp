#include "Menu/UI/KnightHoloPanel.h"

#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Layout/ArrangedChildren.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"

namespace KnightHolo
{
	// Camera for the lean, in flat panel units. Solved from the approved layout at 1920x1080: leaning 34 degrees, the
	// right edge sits 456 units from the hinge and shows 82% of the left edge's height (both edges centred on y).
	constexpr float VanishX = 537.f;
	constexpr float Focal = 1314.f;

	// Layout, flat units.
	constexpr float Margin = 41.f;      // frame to caption, numbers, ruler, footer
	constexpr float NameX = 89.f;       // where the entry labels start; the menu box is placed here
	constexpr float BracketX = 74.f;
	constexpr float CornerCut = 22.f;
	constexpr float CornerTick = 26.f;
	constexpr float EdgeBand = 26.f;    // pixel break-up thins out over this distance from the edge
	constexpr int32 GrainPad = 64;      // extra grain texels to shift into

	// Shipped blue UI family.
	const FColor Line(96, 156, 200);
	const FColor Ink(226, 236, 248);
	const FColor Accent(120, 218, 255);
	const FColor Glass(8, 16, 26);
	const FColor Reason(170, 205, 240);

	FLinearColor Col(const FColor& Color, float Alpha) { return FLinearColor(Color).CopyWithNewOpacity(Alpha); }

	/** Straight-alpha "over" in 8-bit sRGB, enough for a few hundred specks. */
	void Over(FColor& Dst, const FColor& Src, float Alpha)
	{
		const float DstA = Dst.A / 255.f;
		const float OutA = Alpha + DstA * (1.f - Alpha);
		if (OutA <= 0.f) return;
		auto Mix = [&](uint8 S, uint8 D) { return (uint8)FMath::Clamp(FMath::RoundToInt((S * Alpha + D * DstA * (1.f - Alpha)) / OutA), 0, 255); };
		Dst = FColor(Mix(Src.R, Dst.R), Mix(Src.G, Dst.G), Mix(Src.B, Dst.B), (uint8)FMath::RoundToInt(OutA * 255.f));
	}

	UTexture2D* MakeTexture(int32 Width, int32 Height, const TArray<FColor>& Pixels, TextureFilter Filter)
	{
		UTexture2D* const Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.IsEmpty()) return nullptr;
		Texture->Filter = Filter;
		Texture->SRGB = true;
		Texture->AddressX = Texture->AddressY = TA_Clamp;
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num() * sizeof(FColor));
		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}

	float Gauss(FRandomStream& Random, float Sigma)
	{
		const float U = FMath::Max(Random.GetFraction(), 1e-6f), V = Random.GetFraction();
		return FMath::Sqrt(-2.f * FMath::Loge(U)) * FMath::Cos(UE_TWO_PI * V) * Sigma;
	}
}

void UKnightHoloPanel::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	SetVisibility(ESlateVisibility::HitTestInvisible);
	Angle = TiltAngle;
	Random.Initialize(7);
	BuildTextures();
}

void UKnightHoloPanel::BuildTextures()
{
	using namespace KnightHolo;
	const int32 W = (int32)PanelWidth, H = (int32)PanelHeight;

	// Glass: navy at 47%, a brighter row every 4 units, specks and a few short runs hugging the edges.
	TArray<FColor> Pixels;
	Pixels.Init(FColor(Glass.R, Glass.G, Glass.B, 120), W * H);
	for (int32 Y = 0; Y < H; Y += 4)
		for (int32 X = 0; X < W; ++X)
		{
			FColor& P = Pixels[Y * W + X];
			P = FColor(P.R + 6, P.G + 6, P.B + 6, P.A + 10);
		}
	auto Fill = [&](int32 X0, int32 Y0, int32 SizeX, int32 SizeY, float Alpha)
	{
		for (int32 Y = FMath::Max(Y0, 0); Y < FMath::Min(Y0 + SizeY, H); ++Y)
			for (int32 X = FMath::Max(X0, 0); X < FMath::Min(X0 + SizeX, W); ++X)
				Over(Pixels[Y * W + X], Line, Alpha);
	};
	for (int32 Index = 0, Count = FMath::RoundToInt((W + H) * 0.9f); Index < Count; ++Index)
	{
		const float T = FMath::Pow(Random.GetFraction(), 2.2f) * EdgeBand;   // mostly right at the edge
		const float U = Random.GetFraction();
		static constexpr int32 Sizes[] = { 1, 1, 2, 2, 3 };
		const int32 Size = Sizes[Random.RandHelper(5)];
		FVector2f At;
		switch (Random.RandHelper(4))
		{
		case 0: At = FVector2f(U * W, T); break;
		case 1: At = FVector2f(W - 1 - T, U * H); break;
		case 2: At = FVector2f(U * W, H - 1 - T); break;
		default: At = FVector2f(T, U * H); break;
		}
		Fill((int32)At.X, (int32)At.Y, Size, Size, 90.f / 255.f * (1.f - T / EdgeBand) * Random.FRandRange(0.3f, 1.f));
	}
	for (int32 Index = 0; Index < 5; ++Index)
	{
		const int32 Y = (int32)(Random.FRandRange(0.08f, 0.92f) * H);
		const int32 Height = Random.RandHelper(3) == 2 ? 2 : 1;
		const int32 Length = (int32)Random.FRandRange(17.f, 55.f);
		const int32 X0 = Random.GetFraction() < 0.5f ? (int32)Random.FRandRange(2.f, 10.f) : W - Length - (int32)Random.FRandRange(2.f, 10.f);
		Fill(X0, Y, Length, Height, Random.FRandRange(40.f, 90.f) / 255.f);
	}
	GlassTexture = MakeTexture(W, H, Pixels, TF_Bilinear);

	// Grain: 2x2-unit blocks; positive makes the glass denser, negative lets a little light through.
	const int32 GW = W / 2 + GrainPad, GH = H / 2 + GrainPad;
	TArray<FColor> Grain;
	Grain.SetNumUninitialized(GW * GH);
	for (FColor& P : Grain)
	{
		const float N = Gauss(Random, 9.f) / 255.f;
		P = N >= 0.f ? FColor(Glass.R, Glass.G, Glass.B, (uint8)FMath::Min(255, FMath::RoundToInt(N * 255.f)))
			: FColor(Ink.R, Ink.G, Ink.B, (uint8)FMath::Min(255, FMath::RoundToInt(-N * 0.4f * 255.f)));
	}
	GrainTexture = MakeTexture(GW, GH, Grain, TF_Nearest);

	GlassBrush.SetResourceObject(GlassTexture);
	GlassBrush.ImageSize = FVector2D(W, H);
	GrainBrush.SetResourceObject(GrainTexture);
	GrainBrush.ImageSize = FVector2D(GW, GH);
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
	using namespace KnightHolo;
	const float Radians = FMath::DegreesToRadians(Angle);
	const float X = Flat.X * FMath::Cos(Radians);
	const float K = Focal / (Focal + Flat.X * FMath::Sin(Radians));
	const float CenterY = PanelHeight * 0.5f;
	return FVector2f(VanishX + (X - VanishX) * K, CenterY + (Flat.Y - CenterY) * K);
}

FMatrix2x2f UKnightHoloPanel::Jacobian(const FVector2f& Flat) const
{
	const FVector2f DU = Project(Flat + FVector2f(0.5f, 0.f)) - Project(Flat - FVector2f(0.5f, 0.f));
	const FVector2f DV = Project(Flat + FVector2f(0.f, 0.5f)) - Project(Flat - FVector2f(0.f, 0.5f));
	return FMatrix2x2f(DU.X, DU.Y, DV.X, DV.Y);
}

FSlateRenderTransform UKnightHoloPanel::TransformFor(const FVector2f& FlatPos, const FVector2f& Size) const
{
	// Slate maps a child point q to q*M + T before the layout offset. Pick T so the rectangle's centre lands exactly
	// on the projection and its edges follow the local slope there.
	const FVector2f Half = Size * 0.5f;
	const FMatrix2x2f M = Jacobian(FlatPos + Half);
	return FSlateRenderTransform(M, Project(FlatPos + Half) - M.TransformPoint(Half) - FlatPos);
}

FSlateFontInfo UKnightHoloPanel::MakeFont(FName Typeface, int32 Size, int32 LetterSpacing) const
{
	FSlateFontInfo Info = Font ? FSlateFontInfo(Font, Size, Typeface) : FCoreStyle::GetDefaultFontStyle(Typeface, Size);
	Info.LetterSpacing = LetterSpacing;
	return Info;
}

void UKnightHoloPanel::ApplyLabelStyle(FItem& Item, int32 Style) const
{
	using namespace KnightHolo;
	UTextBlock* const Label = Item.Label.Get();
	if (!Label || Item.AppliedStyle == Style) return;
	Item.AppliedStyle = Style;
	// 0 idle, 1 selected, 2 unavailable. The selected entry turns bold and opens its letter spacing.
	const int32 Size = Item.bSecondary ? 16 : 24;
	Label->SetFont(Style == 1 ? MakeFont(TEXT("Bold"), Size, Item.bSecondary ? 120 : 250) : MakeFont(TEXT("Regular"), Size, Item.bSecondary ? 20 : 40));
	Label->SetColorAndOpacity(FSlateColor(Col(Ink, Style == 1 ? 1.f : Style == 2 ? 0.55f : 0.69f)));
}

void UKnightHoloPanel::UpdateItems(const FGeometry& MyGeometry)
{
	const FVector2f PanelAbs = MyGeometry.GetAbsolutePosition();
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
		// GetAbsolutePosition is layout-only, so the transform written here does not feed back.
		FArrangedChildren Arranged(EVisibility::All);
		ParentSlate->ArrangeChildren(Parent->GetCachedGeometry(), Arranged);
		for (int32 Child = 0; Child < Arranged.Num(); ++Child)
			if (Arranged[Child].Widget == Slate)
			{
				Item.FlatPos = (Arranged[Child].Geometry.GetAbsolutePosition() - PanelAbs) / Scale;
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
			// Straight on the Slate widget: UWidget's transform is Scale/Shear/Angle only. Reapplied every tick in
			// case UMG resynchronises it; Slate ignores an unchanged value.
			Slate->SetRenderTransformPivot(FVector2D::ZeroVector);
			Slate->SetRenderTransform(TransformFor(Item.FlatPos, Item.FlatSize));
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
	Angle = FMath::Lerp(Angle, Target, 1.f - FMath::Exp(-TiltSpeed * Delta));

	UpdateItems(MyGeometry);

	// Selection corners: glide to the selected entry, fade when none is selected.
	const FItem* const Hot = Items.FindByPredicate([](const FItem& Item) { return Item.bHot; });
	if (Hot)
	{
		const FVector2f Min(KnightHolo::BracketX, Hot->FlatPos.Y - 6.f), Max(PanelWidth - KnightHolo::Margin, Hot->FlatPos.Y + Hot->FlatSize.Y + 6.f);
		const float Blend = BracketAlpha <= 0.01f ? 1.f : 1.f - FMath::Exp(-24.f * Delta);
		BracketMin = FMath::Lerp(BracketMin, Min, Blend);
		BracketMax = FMath::Lerp(BracketMax, Max, Blend);
	}
	BracketAlpha = FMath::FInterpConstantTo(BracketAlpha, Hot ? 1.f : 0.f, Delta, 8.f);

	// Live-display texture: grain shifts every 0.1 s, an edge glitch flickers for a frame or two every few seconds.
	GrainClock += Delta;
	if (GrainClock >= 0.1f)
	{
		GrainClock = 0.f;
		GrainOffset = FVector2f(Random.RandHelper(KnightHolo::GrainPad), Random.RandHelper(KnightHolo::GrainPad));
	}
	GlitchLeft = FMath::Max(0.f, GlitchLeft - Delta);
	if (GlitchLeft <= 0.f) Glitches.Reset();
	GlitchWait -= Delta;
	if (GlitchWait <= 0.f)
	{
		GlitchWait = Random.FRandRange(2.5f, 5.5f);
		GlitchLeft = 0.06f;
		for (int32 Index = 0, Count = 1 + Random.RandHelper(3); Index < Count; ++Index)
		{
			const float Length = Random.FRandRange(17.f, 55.f);
			const bool bLeft = Random.GetFraction() < 0.5f;
			Glitches.Add(FVector4f(bLeft ? Random.FRandRange(2.f, 10.f) : PanelWidth - Length - Random.FRandRange(2.f, 10.f),
				Random.FRandRange(0.05f, 0.95f) * PanelHeight, Length, Random.FRandRange(1.f, 2.5f)));
		}
	}
	bHasLayout = true;
}

void UKnightHoloPanel::DrawSurface(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, UTexture2D* Texture, FSlateBrush& Brush,
	const FVector2f& UVScale, const FVector2f& UVOffset, float Alpha) const
{
	if (!Texture || !FSlateApplication::IsInitialized()) return;
	const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(Brush);
	if (!Handle.IsValid()) return;
	// A grid keeps the texture close to perspective-correct; each triangle maps affinely.
	constexpr int32 NX = 8, NY = 12;
	const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
	const FColor Tint(255, 255, 255, (uint8)FMath::Clamp(FMath::RoundToInt(Alpha * 255.f), 0, 255));
	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indices;
	Verts.Reserve((NX + 1) * (NY + 1));
	Indices.Reserve(NX * NY * 6);
	for (int32 J = 0; J <= NY; ++J)
		for (int32 I = 0; I <= NX; ++I)
		{
			const FVector2f Flat(PanelWidth * I / NX, PanelHeight * J / NY);
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Project(Flat), Flat * UVScale + UVOffset, FVector2f(1.f, 1.f), Tint));
		}
	for (int32 J = 0; J < NY; ++J)
		for (int32 I = 0; I < NX; ++I)
		{
			const SlateIndex A = J * (NX + 1) + I, B = A + 1, C = A + NX + 1, D = C + 1;
			Indices.Append({ A, B, D, A, D, C });
		}
	FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Verts, Indices, nullptr, 0, 0);
}

void UKnightHoloPanel::DrawPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, TArrayView<const FVector2f> FlatPoints,
	const FLinearColor& Color, float Thickness) const
{
	// Straight lines stay straight under a projection, so mapping the vertices is exact.
	TArray<FVector2f> Points;
	Points.Reserve(FlatPoints.Num());
	for (const FVector2f& Point : FlatPoints) Points.Add(Project(Point));
	FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
}

void UKnightHoloPanel::DrawRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min, const FVector2f& Max,
	const FLinearColor& Color) const
{
	const FVector2f Size = Max - Min;
	const FGeometry Child = Geometry.MakeChild(Size, FSlateLayoutTransform(Min), TransformFor(Min, Size), FVector2f::ZeroVector);
	FSlateDrawElement::MakeBox(Out, Layer, Child.ToPaintGeometry(), FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
}

float UKnightHoloPanel::DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& FlatPos, const FText& Text,
	const FSlateFontInfo& FontInfo, const FLinearColor& Color, float Tracking) const
{
	if (Text.IsEmpty() || !FSlateApplication::IsInitialized()) return 0.f;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	auto Draw = [&](const FString& Run, const FVector2f& At)
	{
		const FVector2f Size = FVector2f(Measure->Measure(Run, FontInfo));
		const FGeometry Child = Geometry.MakeChild(Size, FSlateLayoutTransform(At), TransformFor(At, Size), FVector2f::ZeroVector);
		FSlateDrawElement::MakeText(Out, Layer, Child.ToPaintGeometry(), Run, FontInfo, ESlateDrawEffect::None, Color);
		return Size.X;
	};
	if (Tracking <= 0.f) return Draw(Text.ToString(), FlatPos);
	// Plain text elements ignore FSlateFontInfo::LetterSpacing, so tracked captions go one glyph at a time.
	float X = 0.f;
	for (const TCHAR Glyph : Text.ToString()) X += Draw(FString(1, &Glyph), FlatPos + FVector2f(X, 0.f)) + Tracking;
	return X - Tracking;
}

int32 UKnightHoloPanel::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace KnightHolo;
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!bHasLayout) return LayerId;
	const float Fade = InWidgetStyle.GetColorAndOpacityTint().A;
	auto C = [Fade](const FColor& Color, float Alpha) { return Col(Color, Alpha * Fade); };
	const float W = PanelWidth, H = PanelHeight;
	FSlateWindowElementList& Out = OutDrawElements;
	const FGeometry& Geo = AllottedGeometry;

	// Glass and its live grain.
	DrawSurface(Out, ++LayerId, Geo, GlassTexture, GlassBrush, FVector2f(1.f / W, 1.f / H), FVector2f::ZeroVector, Fade);
	if (GrainTexture)
	{
		const FVector2f GrainSize(GrainTexture->GetSizeX(), GrainTexture->GetSizeY());
		DrawSurface(Out, ++LayerId, Geo, GrainTexture, GrainBrush, FVector2f(0.5f, 0.5f) / GrainSize, GrainOffset / GrainSize, Fade);
	}

	// Frame: cut top-left corner, soft glow underneath, brighter corner ticks.
	const int32 LineLayer = ++LayerId;
	const FVector2f Frame[] = { {CornerCut, 0.f}, {W, 0.f}, {W, H}, {0.f, H}, {0.f, CornerCut}, {CornerCut, 0.f} };
	DrawPolyline(Out, LineLayer, Geo, Frame, C(Line, 0.10f), 5.f);
	DrawPolyline(Out, LineLayer, Geo, Frame, C(Line, 0.59f));
	const FVector2f TickTL[] = { {0.f, CornerCut + CornerTick}, {0.f, CornerCut}, {CornerCut, 0.f}, {CornerCut + CornerTick, 0.f} };
	const FVector2f TickBR[] = { {W - CornerTick, H}, {W, H}, {W, H - CornerTick} };
	DrawPolyline(Out, LineLayer, Geo, TickTL, C(Line, 1.f));
	DrawPolyline(Out, LineLayer, Geo, TickBR, C(Line, 1.f));

	// Emitter on the floor just under the panel.
	const FVector2f Floor[] = { {-12.f, H + 10.f}, {W + 12.f, H + 10.f} };
	DrawPolyline(Out, LineLayer, Geo, Floor, C(Line, 0.06f), 12.f);
	DrawPolyline(Out, LineLayer, Geo, Floor, C(Line, 0.12f), 5.f);
	const FVector2f FloorCore[] = { {0.f, H + 10.f}, {W, H + 10.f} };
	DrawPolyline(Out, LineLayer, Geo, FloorCore, C(Line, 0.78f));

	// Ruler under the caption.
	const float RulerY = 70.f;
	const FVector2f Ruler[] = { {Margin, RulerY}, {W - Margin, RulerY} };
	DrawPolyline(Out, LineLayer, Geo, Ruler, C(Line, 0.31f));
	for (int32 Index = 0; Margin + Index * 12.f <= W - Margin; ++Index)
	{
		const float X = Margin + Index * 12.f;
		const FVector2f Tick[] = { {X, RulerY}, {X, RulerY + (Index % 5 == 0 ? 7.f : 3.5f)} };
		DrawPolyline(Out, LineLayer, Geo, Tick, C(Line, 0.31f));
	}

	// Divider above the quiet entry.
	for (const FItem& Item : Items)
		if (Item.bSecondary && Item.FlatSize.Y > 0.f)
		{
			const FVector2f Divider[] = { {NameX, Item.FlatPos.Y - 14.f}, {W - Margin, Item.FlatPos.Y - 14.f} };
			DrawPolyline(Out, LineLayer, Geo, Divider, C(Line, 0.18f));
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
		for (const auto& Corner : Corners) DrawPolyline(Out, LineLayer, Geo, Corner, Sel);
		const float MidY = (A.Y + B.Y) * 0.5f;
		DrawRect(Out, LineLayer, Geo, FVector2f(B.X - 21.f, MidY - 3.5f), FVector2f(B.X - 14.f, MidY + 3.5f), Sel);
	}

	// Labels: caption, entry numbers, lock boxes with their unlock condition, footer readout.
	const int32 TextLayer = ++LayerId;
	DrawText(Out, TextLayer, Geo, FVector2f(Margin, 34.f), Caption, MakeFont(TEXT("Bold"), 13), C(Line, 0.92f), 8.f);
	const FSlateFontInfo NumberFont = MakeFont(TEXT("SemiBold"), 10);
	const FSlateFontInfo BadgeFont = MakeFont(TEXT("Bold"), 12);
	const FSlateFontInfo ReasonFont = MakeFont(TEXT("Regular"), 14);
	for (const FItem& Item : Items)
	{
		if (Item.FlatSize.Y <= 0.f) continue;
		const float MidY = Item.FlatPos.Y + Item.FlatSize.Y * 0.5f;
		if (Item.Number > 0)
			DrawText(Out, TextLayer, Geo, FVector2f(Margin, MidY - 8.f), FText::AsCultureInvariant(FString::Printf(TEXT("%02d"), Item.Number)),
				NumberFont, Item.bHot ? C(Accent, 0.9f) : C(Line, 0.43f), 1.f);
		if (!Item.LockReason.IsEmpty())
		{
			const float BoxX = Item.FlatPos.X + Item.FlatSize.X + 18.f;
			const float TextW = FSlateApplication::IsInitialized()
				? FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(LockedLabel, BadgeFont).X : 26.f;
			const FVector2f Min(BoxX, MidY - 13.f), Max(BoxX + TextW + 12.f, MidY + 13.f);
			const FVector2f Box[] = { Min, {Max.X, Min.Y}, Max, {Min.X, Max.Y}, Min };
			DrawPolyline(Out, LineLayer, Geo, Box, C(Ink, 0.59f));
			DrawText(Out, TextLayer, Geo, FVector2f(BoxX + 6.f, MidY - 10.f), LockedLabel, BadgeFont, C(Ink, 0.82f));
			DrawText(Out, TextLayer, Geo, FVector2f(Max.X + 12.f, MidY - 11.f), Item.LockReason, ReasonFont, C(Reason, 0.94f));
		}
	}
	if (!Footer.IsEmpty())
	{
		DrawText(Out, TextLayer, Geo, FVector2f(Margin, H - 50.f), Footer, MakeFont(TEXT("SemiBold"), 10), C(Line, 0.51f), 1.5f);
		for (int32 Index = 0; Index < 12; ++Index)
		{
			const float X = W - Margin - (12 - Index) * 8.4f;
			DrawRect(Out, LineLayer, Geo, FVector2f(X, H - 43.f), FVector2f(X + 3.6f, H - 36.f), C(Line, Index < 9 ? 0.59f : 0.2f));
		}
	}

	// Edge glitch: a frame or two of bright runs.
	for (const FVector4f& Glitch : Glitches)
		DrawRect(Out, TextLayer, Geo, FVector2f(Glitch.X, Glitch.Y), FVector2f(Glitch.X + Glitch.Z, Glitch.Y + Glitch.W), C(Line, 0.45f));
	return LayerId;
}
