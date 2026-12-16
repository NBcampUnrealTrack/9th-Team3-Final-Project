#include "Menu/UI/KnightHoloSurface.h"

#include "CommonButtonBase.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/SLeafWidget.h"

namespace KnightHolo
{
	constexpr float CornerCut = 22.f;
	constexpr float CornerTick = 26.f;
	constexpr float EdgeBand = 26.f;    // pixel break-up thins out over this distance from the edge
	constexpr int32 GrainPad = 64;      // extra grain texels to shift into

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

	FSlateResourceHandle Handle(FSlateBrush& Brush)
	{
		return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer()->GetResourceHandle(Brush) : FSlateResourceHandle();
	}
}

void FKnightHoloSurface::Initialize(int32 Seed)
{
	using namespace KnightHolo;
	Random.Initialize(Seed);
	const int32 W = FMath::RoundToInt(Size.X), H = FMath::RoundToInt(Size.Y);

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
		const int32 Speck = Sizes[Random.RandHelper(5)];
		FVector2f At;
		switch (Random.RandHelper(4))
		{
		case 0: At = FVector2f(U * W, T); break;
		case 1: At = FVector2f(W - 1 - T, U * H); break;
		case 2: At = FVector2f(U * W, H - 1 - T); break;
		default: At = FVector2f(T, U * H); break;
		}
		Fill((int32)At.X, (int32)At.Y, Speck, Speck, 90.f / 255.f * (1.f - T / EdgeBand) * Random.FRandRange(0.3f, 1.f));
	}
	for (int32 Index = 0; Index < 5; ++Index)
	{
		const int32 Y = (int32)(Random.FRandRange(0.08f, 0.92f) * H);
		const int32 Height = Random.RandHelper(3) == 2 ? 2 : 1;
		const int32 Length = (int32)Random.FRandRange(17.f, 55.f);
		const int32 X0 = Random.GetFraction() < 0.5f ? (int32)Random.FRandRange(2.f, 10.f) : W - Length - (int32)Random.FRandRange(2.f, 10.f);
		Fill(X0, Y, Length, Height, Random.FRandRange(40.f, 90.f) / 255.f);
	}
	GlassTexture.Reset(MakeTexture(W, H, Pixels, TF_Bilinear));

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
	GrainTexture.Reset(MakeTexture(GW, GH, Grain, TF_Nearest));

	GlassBrush.SetResourceObject(GlassTexture.Get());
	GlassBrush.ImageSize = FVector2D(W, H);
	GrainBrush.SetResourceObject(GrainTexture.Get());
	GrainBrush.ImageSize = FVector2D(GW, GH);
}

void FKnightHoloSurface::Tick(float DeltaTime)
{
	using namespace KnightHolo;
	const float Delta = FMath::Clamp(DeltaTime, 0.f, 0.1f);
	// Live-display texture: grain shifts every 0.1 s, an edge glitch flickers for a frame or two every few seconds.
	GrainClock += Delta;
	if (GrainClock >= 0.1f)
	{
		GrainClock = 0.f;
		GrainOffset = FVector2f(Random.RandHelper(GrainPad), Random.RandHelper(GrainPad));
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
			Glitches.Add(FVector4f(bLeft ? Random.FRandRange(2.f, 10.f) : Size.X - Length - Random.FRandRange(2.f, 10.f),
				Random.FRandRange(0.05f, 0.95f) * Size.Y, Length, Random.FRandRange(1.f, 2.5f)));
		}
	}
}

FVector2f FKnightHoloCamera::Project(const FVector2f& Flat) const
{
	// Distance from the hinge turns into depth; the hinge edge itself stays where the layout put it. A surface that is a
	// piece of a larger plane is projected in that plane's units and shifted back into its own.
	const FVector2f P = Flat + PlaneOffset;
	const float Radians = FMath::DegreesToRadians(Angle);
	const float Along = bHingeRight ? Size.X - P.X : P.X;
	const float X = bHingeRight ? Size.X - Along * FMath::Cos(Radians) : Along * FMath::Cos(Radians);
	const float K = Focal / (Focal + Along * FMath::Sin(Radians));
	const float Eye = EyeY >= 0.f ? EyeY : Size.Y * 0.5f;
	return FVector2f(VanishX + (X - VanishX) * K, Eye + (P.Y - Eye) * K) - PlaneOffset;
}

FMatrix2x2f FKnightHoloSurface::Jacobian(const FVector2f& Flat) const
{
	const FVector2f DU = Project(Flat + FVector2f(0.5f, 0.f)) - Project(Flat - FVector2f(0.5f, 0.f));
	const FVector2f DV = Project(Flat + FVector2f(0.f, 0.5f)) - Project(Flat - FVector2f(0.f, 0.5f));
	return FMatrix2x2f(DU.X, DU.Y, DV.X, DV.Y);
}

FSlateRenderTransform FKnightHoloSurface::TransformFor(const FVector2f& FlatPos, const FVector2f& RectSize) const
{
	// Slate maps a child point q to q*M + T before the layout offset. Pick T so the rectangle's centre lands exactly
	// on the projection and its edges follow the local slope there.
	const FVector2f Half = RectSize * 0.5f;
	const FMatrix2x2f M = Jacobian(FlatPos + Half);
	return FSlateRenderTransform(M, Project(FlatPos + Half) - M.TransformPoint(Half) - FlatPos);
}

void FKnightHoloSurface::ApplyTo(SWidget& Widget, const FVector2f& FlatPos, const FVector2f& RectSize) const
{
	// Reapplied every tick in case UMG resynchronises it; Slate ignores an unchanged value.
	Widget.SetRenderTransformPivot(FVector2D::ZeroVector);
	Widget.SetRenderTransform(TransformFor(FlatPos, RectSize));
}

namespace KnightHolo
{
	/** Hands an ornament its exact projection (defined next to the ornament widget below). */
	void SetDecorWarp(SWidget& Widget, const FKnightHoloCamera& Camera, const FSlateRenderTransform& PanelToLocal, const FVector2f& FlatPos);
}

void FKnightHoloSurface::ProjectRows(SWidget& Root, const FGeometry& RootGeometry, const FGeometry& PanelGeometry,
	const TSet<const SWidget*>& Rows) const
{
	if (Rows.IsEmpty()) return;
	static const FName BorderType(TEXT("SBorder")), ButtonType(TEXT("SButton")), CommonButtonType(TEXT("SCommonButton")), DecorType(TEXT("SKnightHoloDecor"));
	static const FName RetainerType(TEXT("SRetainerWidget"));
	// Measure with layout transforms only: arranged geometry already carries each widget's own render transform, and
	// reading that back would feed this pass's projection into the next one (content settles halfway).
	const FVector2f PanelAbs = FVector2f(PanelGeometry.GetAccumulatedLayoutTransform().GetTranslation());
	const float Scale = FMath::Max(PanelGeometry.GetAccumulatedLayoutTransform().GetScale(), KINDA_SMALL_NUMBER);
	const FKnightHoloCamera Cam = Camera();
	// ToPanel: where the walked widget's local points end up in panel space, with every transform written so far.
	TFunction<void(SWidget&, const FGeometry&, const FSlateRenderTransform&, bool)> Walk =
		[&](SWidget& Widget, const FGeometry& Geometry, const FSlateRenderTransform& ToPanel, bool bInRow)
	{
		const FVector2f Origin(Geometry.GetAccumulatedLayoutTransform().GetTranslation());
		FArrangedChildren Arranged(EVisibility::All);
		Widget.ArrangeChildren(Geometry, Arranged);
		for (int32 Index = 0; Index < Arranged.Num(); ++Index)
		{
			const FArrangedWidget& Child = Arranged[Index];
			SWidget& ChildWidget = Child.Widget.Get();
			const FVector2f ChildOrigin(Child.Geometry.GetAccumulatedLayoutTransform().GetTranslation());
			const FVector2f Offset = (ChildOrigin - Origin) / Scale;
			const FVector2f FlatPos = (ChildOrigin - PanelAbs) / Scale;
			const FVector2f ChildSize = Child.Geometry.GetLocalSize();
			const FChildren* const Grandchildren = ChildWidget.GetChildren();
			// A retainer reports no children while it renders off-screen (entrance wipe), but still arranges its
			// content. Walk through it, or rows stay flat for the whole wipe and snap to the tilt when it ends.
			const bool bLeaf = (!Grandchildren || Grandchildren->Num() == 0) && ChildWidget.GetType() != RetainerType;
			const FName Type = ChildWidget.GetType();
			const bool bRow = Rows.Contains(&ChildWidget);
			const bool bElement = bInRow && (bLeaf || Type == BorderType || Type == ButtonType || Type == CommonButtonType);
			FSlateRenderTransform ChildToPanel = Concatenate(FSlateRenderTransform(Offset), ToPanel);
			if ((bRow || bElement) && ChildSize.X > 0.f && ChildSize.Y > 0.f)
			{
				// Wanted: local point q lands on the projection linearised at this widget's centre. Undo what the
				// parents already do, then the layout offset Slate applies after the render transform.
				const FSlateRenderTransform Projected = Concatenate(TransformFor(FlatPos, ChildSize), FSlateRenderTransform(FlatPos));
				ChildWidget.SetRenderTransformPivot(FVector2D::ZeroVector);
				ChildWidget.SetRenderTransform(Concatenate(Concatenate(Projected, ToPanel.Inverse()), FSlateRenderTransform(-Offset)));
				ChildToPanel = Projected;
				if (Type == DecorType) KnightHolo::SetDecorWarp(ChildWidget, Cam, Projected.Inverse(), FlatPos);
			}
			if (!bLeaf) Walk(ChildWidget, Child.Geometry, ChildToPanel, bInRow || bRow);
		}
	};
	Walk(Root, RootGeometry, FSlateRenderTransform(), false);
}

FSlateFontInfo FKnightHoloSurface::MakeFont(FName Typeface, int32 FontSize, int32 LetterSpacing)
{
	static TWeakObjectPtr<UFont> Cached;
	if (!Cached.IsValid()) Cached = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	FSlateFontInfo Info = Cached.IsValid() ? FSlateFontInfo(Cached.Get(), FontSize, Typeface) : FCoreStyle::GetDefaultFontStyle(Typeface, FontSize);
	Info.LetterSpacing = LetterSpacing;
	return Info;
}

void FKnightHoloSurface::DrawSurface(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, UTexture2D* Texture, FSlateBrush& Brush,
	const FVector2f& UVScale, const FVector2f& UVOffset, float Alpha) const
{
	if (!Texture) return;
	const FSlateResourceHandle Resource = KnightHolo::Handle(Brush);
	if (!Resource.IsValid()) return;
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
			const FVector2f Flat(Size.X * I / NX, FMath::Lerp(BandTop, BandBottom < 0.f ? Size.Y : BandBottom, (float)J / NY));
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Project(Flat), Flat * UVScale + UVOffset, FVector2f(1.f, 1.f), Tint));
		}
	for (int32 J = 0; J < NY; ++J)
		for (int32 I = 0; I < NX; ++I)
		{
			const SlateIndex A = J * (NX + 1) + I, B = A + 1, C = A + NX + 1, D = C + 1;
			Indices.Append({ A, B, D, A, D, C });
		}
	FSlateDrawElement::MakeCustomVerts(Out, Layer, Resource, Verts, Indices, nullptr, 0, 0);
}

void FKnightHoloSurface::PaintGlass(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const
{
	DrawSurface(Out, Layer, Geometry, GlassTexture.Get(), GlassBrush, FVector2f(1.f / Size.X, 1.f / Size.Y), FVector2f::ZeroVector, Fade);
	if (UTexture2D* const Grain = GrainTexture.Get())
	{
		const FVector2f GrainSize(Grain->GetSizeX(), Grain->GetSizeY());
		DrawSurface(Out, Layer + 1, Geometry, Grain, GrainBrush, FVector2f(0.5f, 0.5f) / GrainSize, GrainOffset / GrainSize, Fade);
	}
}

void FKnightHoloSurface::PaintFrame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const
{
	using namespace KnightHolo;
	auto C = [Fade](const FColor& Color, float Alpha) { return Col(Color, Alpha * Fade); };
	const float W = Size.X, H = BandBottom < 0.f ? Size.Y : BandBottom, T = BandTop;
	// Cut top-left corner, soft glow underneath, brighter corner ticks. A narrow band shrinks the cut and ticks with it.
	const float Cut = FMath::Min(CornerCut, (H - T) * 0.5f), Tick = FMath::Min(CornerTick, (H - T) * 0.5f);
	const FVector2f Frame[] = { {Cut, T}, {W, T}, {W, H}, {0.f, H}, {0.f, T + Cut}, {Cut, T} };
	DrawPolyline(Out, Layer, Geometry, Frame, C(Line, 0.10f), 5.f);
	DrawPolyline(Out, Layer, Geometry, Frame, C(Line, 0.59f));
	const FVector2f TickTL[] = { {0.f, T + Cut + Tick}, {0.f, T + Cut}, {Cut, T}, {Cut + CornerTick, T} };
	const FVector2f TickBR[] = { {W - CornerTick, H}, {W, H}, {W, H - Tick} };
	DrawPolyline(Out, Layer, Geometry, TickTL, C(Line, 1.f));
	DrawPolyline(Out, Layer, Geometry, TickBR, C(Line, 1.f));
	if (bFitToWidget)
	{
		// The maintenance leaves have a luminous spine and an engraved scale.
		const float Side = bHingeRight ? W : 0.f;
		const float In = bHingeRight ? -1.f : 1.f;
		const FLinearColor Clear = C(Line, 0.f), Blue = C(Line, .16f);
		DrawGradientRect(Out, Layer, Geometry, { 1.f, 2.f }, { W - 1.f, 149.f },
			bHingeRight ? Clear : Blue, bHingeRight ? Blue : Clear);
		const FVector2f Spine[] = { { Side, 48.f }, { Side, 134.f } };
		DrawPolyline(Out, Layer, Geometry, Spine, C(Accent, .28f), 7.f);
		DrawPolyline(Out, Layer, Geometry, Spine, C(Accent, .94f), 2.f);
		for (int32 I = 0; I < 5; ++I)
		{
			const float X = (bHingeRight ? 30.f : W - 30.f) - In * I * 10.f;
			const FVector2f Mark[] = { { X, 35.f }, { X - In * 9.f, 49.f } };
			DrawPolyline(Out, Layer, Geometry, Mark, C(Accent, .85f - I * .17f), 3.f);
		}
		for (int32 I = 0; I <= 36; ++I)
		{
			const float Y = H - 32.f - I * 9.f;
			const FVector2f Mark[] = { { Side, Y }, { Side + In * (I % 6 ? 6.f : 13.f), Y } };
			DrawPolyline(Out, Layer, Geometry, Mark, C(Line, I % 6 ? .44f : .86f));
		}
	}
	if (!bFloorLine) return;
	const FVector2f Floor[] = { {-12.f, H + 10.f}, {W + 12.f, H + 10.f} };
	DrawPolyline(Out, Layer, Geometry, Floor, C(Line, 0.06f), 12.f);
	DrawPolyline(Out, Layer, Geometry, Floor, C(Line, 0.12f), 5.f);
	const FVector2f FloorCore[] = { {0.f, H + 10.f}, {W, H + 10.f} };
	DrawPolyline(Out, Layer, Geometry, FloorCore, C(Line, 0.78f));
}

void FKnightHoloSurface::PaintGlitches(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const
{
	for (const FVector4f& Glitch : Glitches)
		DrawRect(Out, Layer, Geometry, FVector2f(Glitch.X, Glitch.Y), FVector2f(Glitch.X + Glitch.Z, Glitch.Y + Glitch.W),
			KnightHolo::Col(KnightHolo::Line, 0.45f * Fade));
}

void FKnightHoloSurface::DrawPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, TArrayView<const FVector2f> FlatPoints,
	const FLinearColor& Color, float Thickness) const
{
	// Straight lines stay straight under a projection, so mapping the vertices is exact.
	TArray<FVector2f> Points;
	Points.Reserve(FlatPoints.Num());
	for (const FVector2f& Point : FlatPoints) Points.Add(Project(Point));
	FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
}

void FKnightHoloSurface::DrawRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min, const FVector2f& Max,
	const FLinearColor& Color) const
{
	const FVector2f RectSize = Max - Min;
	const FGeometry Child = Geometry.MakeChild(RectSize, FSlateLayoutTransform(Min), TransformFor(Min, RectSize), FVector2f::ZeroVector);
	FSlateDrawElement::MakeBox(Out, Layer, Child.ToPaintGeometry(), FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")), ESlateDrawEffect::None, Color);
}

void FKnightHoloSurface::DrawGradientRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min,
	const FVector2f& Max, const FLinearColor& Left, const FLinearColor& Right) const
{
	if (Max.X <= Min.X || Max.Y <= Min.Y || (Left.A <= 0.f && Right.A <= 0.f)) return;
	constexpr int32 Columns = 6;
	const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indices;
	Verts.Reserve((Columns + 1) * 2);
	Indices.Reserve(Columns * 6);
	for (int32 Column = 0; Column <= Columns; ++Column)
	{
		const float Alpha = (float)Column / Columns;
		const float X = FMath::Lerp(Min.X, Max.X, Alpha);
		const FColor Color = FMath::Lerp(Left, Right, Alpha).ToFColor(true);
		Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Project(FVector2f(X, Min.Y)), FVector2f::ZeroVector, Color));
		Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Project(FVector2f(X, Max.Y)), FVector2f::ZeroVector, Color));
		if (Column > 0)
		{
			const SlateIndex B = (SlateIndex)(Column * 2);
			Indices.Append({ (SlateIndex)(B - 2), (SlateIndex)(B - 1), B, (SlateIndex)(B - 1), (SlateIndex)(B + 1), B });
		}
	}
	FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
}

float FKnightHoloSurface::DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& FlatPos, const FText& Text,
	const FSlateFontInfo& FontInfo, const FLinearColor& Color, float Tracking) const
{
	if (Text.IsEmpty() || !FSlateApplication::IsInitialized()) return 0.f;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	auto Draw = [&](const FString& Run, const FVector2f& At)
	{
		const FVector2f RunSize = FVector2f(Measure->Measure(Run, FontInfo));
		const FGeometry Child = Geometry.MakeChild(RunSize, FSlateLayoutTransform(At), TransformFor(At, RunSize), FVector2f::ZeroVector);
		FSlateDrawElement::MakeText(Out, Layer, Child.ToPaintGeometry(), Run, FontInfo, ESlateDrawEffect::None, Color);
		return RunSize.X;
	};
	if (Tracking <= 0.f) return Draw(Text.ToString(), FlatPos);
	// Plain text elements ignore FSlateFontInfo::LetterSpacing, so tracked captions go one glyph at a time.
	float X = 0.f;
	for (const TCHAR Glyph : Text.ToString()) X += Draw(FString(1, &Glyph), FlatPos + FVector2f(X, 0.f)) + Tracking;
	return X - Tracking;
}

// ------------------------------------------------------------------------------------------------------------------

namespace
{
	class SKnightHoloGlass : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKnightHoloGlass) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedPtr<FKnightHoloSurface>& InSurface)
		{
			Surface = InSurface;
			SetCanTick(false);
			ForceVolatile(true);   // the grain and glitches change without any layout change
		}

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			if (!Surface) return Layer;
			if (Surface->bFitToWidget)
			{
				const FVector2f Extent = Geometry.GetLocalSize();
				if (Extent.X <= 0.f || Extent.Y <= 0.f) return Layer;
				Surface->Size = Extent;
			}
			const float Fade = Style.GetColorAndOpacityTint().A;
			Surface->PaintGlass(Out, Layer, Geometry, Fade);
			Surface->PaintFrame(Out, Layer + 2, Geometry, Fade);
			Surface->PaintGlitches(Out, Layer + 3, Geometry, Fade);
			return Layer + 3;
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

	private:
		TSharedPtr<FKnightHoloSurface> Surface;
	};

	class SKnightHoloDecor : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SKnightHoloDecor) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const TSharedPtr<UKnightHoloDecor::FStyle>& InStyle)
		{
			Style = InStyle;
			SetCanTick(false);
			// Both follow the watched button's state every frame.
			if (Style && (Style->Mode == EKnightHoloDecor::LaunchBar || Style->Mode == EKnightHoloDecor::BackChip
				|| Style->Mode == EKnightHoloDecor::ActionChip)) ForceVolatile(true);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return Style ? FVector2D(Style->DesiredSize) : FVector2D::ZeroVector; }

		void SetWarp(const FKnightHoloCamera& InCamera, const FSlateRenderTransform& InPanelToLocal, const FVector2f& InFlatPos)
		{
			Camera = InCamera; PanelToLocal = InPanelToLocal; FlatPos = InFlatPos; bWarp = true;
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		/** Local point -> where the exact projection puts it, in this widget's (linearly transformed) local space. */
		FVector2f Map(const FVector2f& Point) const
		{
			return bWarp ? PanelToLocal.TransformPoint(Camera.Project(FlatPos + Point)) : Point;
		}

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override
		{
			if (!Style) return Layer;
			const FStyle& S = *Style;
			const FLinearColor Tint = WidgetStyle.GetColorAndOpacityTint();
			const FVector2f Size = Geometry.GetLocalSize();
			// Each segment is a thin band whose two outer edges fade to nothing. Slate's own lines snap a 1px line to
			// whole pixels, so a line the panel projection tilts slightly breaks into 1px steps along its length.
			auto Lines = [&](TArray<FVector2f> Points, const FLinearColor& Color, float Thickness = 1.f)
			{
				if (Color.A <= 0.f || Points.Num() < 2) return;
				const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
				const FColor Core = (Color * Tint).ToFColor(true);
				const FColor Clear(Core.R, Core.G, Core.B, 0);
				constexpr float Feather = 1.f;
				TArray<FSlateVertex> Verts;
				TArray<SlateIndex> Indices;
				for (int32 Index = 1; Index < Points.Num(); ++Index)
				{
					const FVector2f A = Map(Points[Index - 1]), B = Map(Points[Index]);
					const FVector2f Along = (B - A).GetSafeNormal();
					if (Along.IsNearlyZero()) continue;
					const FVector2f Normal(-Along.Y, Along.X);
					const float Half = FMath::Max(0.f, Thickness * .5f - .5f);   // core plus the two fades carry the line's full weight
					const SlateIndex Base = (SlateIndex)Verts.Num();
					for (const FVector2f& End : { A, B })
					{
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, End + Normal * (Half + Feather), FVector2f::ZeroVector, Clear));
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, End + Normal * Half, FVector2f::ZeroVector, Core));
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, End - Normal * Half, FVector2f::ZeroVector, Core));
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, End - Normal * (Half + Feather), FVector2f::ZeroVector, Clear));
					}
					for (SlateIndex Band = 0; Band < 3; ++Band)
					{
						const SlateIndex P = Base + Band, Q = Base + 4 + Band;
						Indices.Append({ P, (SlateIndex)(P + 1), Q, (SlateIndex)(P + 1), (SlateIndex)(Q + 1), Q });
					}
				}
				if (!Indices.IsEmpty()) FSlateDrawElement::MakeCustomVerts(Out, Layer + 1, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
			};
			auto Polygon = [&](const TArray<FVector2f>& Points, const FLinearColor& Color)
			{
				if (Color.A <= 0.f || Points.Num() < 3) return;
				const FColor Fill = (Color * Tint).ToFColor(true);
				TArray<FSlateVertex> Verts;
				TArray<SlateIndex> Indices;
				for (const FVector2f& Point : Points)
					Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(), Map(Point), FVector2f::ZeroVector, Fill));
				for (int32 Index = 1; Index + 1 < Points.Num(); ++Index) Indices.Append({ 0, (SlateIndex)Index, (SlateIndex)(Index + 1) });
				FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
			};
			// Filled rectangles become the projected quad, so a wide box keeps its near side taller.
			auto Box = [&](const FVector2f& Min, const FVector2f& BoxSize, const FLinearColor& Color)
			{
				Polygon({ Min, { Min.X + BoxSize.X, Min.Y }, Min + BoxSize, { Min.X, Min.Y + BoxSize.Y } }, Color);
			};
			auto Outline = [&](const FVector2f& Min, const FVector2f& Max, const FLinearColor& Color)
			{
				if (Color.A > 0.f) Lines({ Min, {Max.X, Min.Y}, Max, {Min.X, Max.Y}, Min }, Color);
			};

			switch (S.Mode)
			{
			case EKnightHoloDecor::Ruler:
				Lines({ {0.f, 0.5f}, {Size.X, 0.5f} }, S.Color);
				for (int32 Index = 0; Index * 12.f <= Size.X; ++Index)
					Lines({ {Index * 12.f, 0.5f}, {Index * 12.f, 0.5f + (Index % 5 == 0 ? 7.f : 3.5f)} }, S.Color);
				break;
			case EKnightHoloDecor::Divider:
				Lines({ {0.f, Size.Y * 0.5f}, {Size.X, Size.Y * 0.5f} }, S.Color);
				break;
			case EKnightHoloDecor::Brackets:
			{
				const float L = 11.f;
				const FVector2f A(0.5f, 0.5f), B(Size.X - 0.5f, Size.Y - 0.5f);
				Lines({ {A.X, A.Y + L}, A, {A.X + L, A.Y} }, S.Color);
				Lines({ {B.X - L, A.Y}, {B.X, A.Y}, {B.X, A.Y + L} }, S.Color);
				Lines({ {A.X, B.Y - L}, {A.X, B.Y}, {A.X + L, B.Y} }, S.Color);
				Lines({ {B.X - L, B.Y}, B, {B.X, B.Y - L} }, S.Color);
				break;
			}
			case EKnightHoloDecor::Box:
				Box(FVector2f::ZeroVector, Size, S.Fill);
				Outline(FVector2f(0.5f), Size - FVector2f(0.5f), S.Color);
				if (S.Strip > 0.f) Box(FVector2f::ZeroVector, FVector2f(S.Strip, Size.Y), S.Accent);
				break;
			case EKnightHoloDecor::Plate:
			{
				const float W = Size.X, H = Size.Y, C = FMath::Min(16.f, H * .3f);
				Polygon({ {0.f, C}, {C, 0.f}, {W, 0.f}, {W, H - C}, {W - C, H}, {0.f, H} }, S.Fill);
				// Scan lines across the glass, kept inside both cut corners.
				for (float Y = 2.f; Y < H - 1.f; Y += 3.f)
					Lines({ {FMath::Max(0.f, C - Y) + 1.f, Y}, {W - FMath::Max(0.f, Y - (H - C)) - 1.f, Y} }, S.Accent.CopyWithNewOpacity(S.Accent.A * .05f));
				Lines({ {C, .5f}, {W - .5f, .5f}, {W - .5f, H - C}, {W - C, H - .5f}, {.5f, H - .5f}, {.5f, C}, {C, .5f} }, S.Color);
				const float L = FMath::Min(34.f, W * .2f);
				Lines({ {.5f, C + L}, {.5f, C}, {C, .5f}, {C + L, .5f} }, S.Accent, 2.f);
				Lines({ {W - C - L, H - .5f}, {W - C, H - .5f}, {W - .5f, H - C}, {W - .5f, H - C - L} }, S.Color, 2.f);
				break;
			}
			case EKnightHoloDecor::Hatch:
				Outline(FVector2f(0.5f), Size - FVector2f(0.5f), S.Color);
				for (float X = 6.f; X + 13.f < Size.X - 1.f; X += 18.f)
					Lines({ {X, Size.Y - 1.f}, {X + 13.f, 1.f} }, S.Fill);
				break;
			case EKnightHoloDecor::Diamond:
			{
				const FVector2f C = Size * 0.5f, R = Size * 0.5f - FVector2f(0.5f);
				const TArray<FVector2f> Points{ {C.X - R.X, C.Y}, {C.X, C.Y - R.Y}, {C.X + R.X, C.Y}, {C.X, C.Y + R.Y} };
				Polygon(Points, S.Fill);
				Lines({ Points[0], Points[1], Points[2], Points[3], Points[0] }, S.Color);
				break;
			}
			case EKnightHoloDecor::Pips:
			{
				const float Pip = Size.Y, Step = S.Count > 1 ? (Size.X - Pip) / (S.Count - 1) : 0.f;
				for (int32 Index = 0; Index < S.Count; ++Index)
				{
					const FVector2f Min(Index * Step, 0.f);
					if (Index < S.Level) Box(Min, FVector2f(Pip), S.Fill);
					else Outline(Min + FVector2f(0.5f), Min + FVector2f(Pip - 0.5f), S.Color);
				}
				break;
			}
			case EKnightHoloDecor::SocketChain:
			{
				auto Arc = [](const FVector2f& C, float R, float From, float To, int32 Steps)
				{
					TArray<FVector2f> Points;
					for (int32 Step = 0; Step <= Steps; ++Step)
					{
						const float A = FMath::DegreesToRadians(FMath::Lerp(From, To, (float)Step / Steps));
						Points.Add(C + FVector2f(FMath::Cos(A), FMath::Sin(A)) * R);
					}
					return Points;
				};
				const float R = Size.Y * .5f - 4.f;
				const float Step = S.Count > 1 ? (Size.X - 2.f * (R + 4.f)) / (S.Count - 1) : 0.f;
				auto Centre = [&](int32 Index) { return FVector2f(R + 4.f + Index * Step, Size.Y * .5f); };
				auto Lit = [&](int32 Index) { return Index < S.Level && (S.Mask & (1u << Index)) != 0; };
				for (int32 Index = 0; Index + 1 < S.Count; ++Index)
				{
					// The trace runs bright out of a filled dial and faint between empty ones.
					const FVector2f A = Centre(Index) + FVector2f(R + 1.f, 0.f), B = Centre(Index + 1) - FVector2f(R + 1.f, 0.f);
					if (Lit(Index)) Lines({ A, B }, S.Accent.CopyWithNewOpacity(S.Accent.A * .8f), 2.f);
					else Lines({ A, B }, S.Color.CopyWithNewOpacity(S.Color.A * .4f));
				}
				for (int32 Index = 0; Index < S.Count; ++Index)
				{
					const FVector2f C = Centre(Index);
					if (Lit(Index))
					{
						for (int32 Halo = 1; Halo <= 3; ++Halo)
							Lines(Arc(C, R + Halo * 1.6f, 0.f, 360.f, 40), S.Accent.CopyWithNewOpacity(S.Accent.A * (.26f - Halo * .07f)), 2.f);
						Lines(Arc(C, R, 0.f, 360.f, 40), S.Accent, 2.f);
						const float Core = R * .45f;
						Polygon(Arc(C, Core, 0.f, 360.f, 24), S.Accent);
						Lines(Arc(C, Core, 0.f, 360.f, 24), S.Accent);
					}
					else if (Index < S.Level)
					{
						Lines(Arc(C, R, 0.f, 360.f, 40), S.Color, 2.f);
						for (const FVector2f& Dir : { FVector2f(1.f, 0.f), FVector2f(0.f, 1.f), FVector2f(-1.f, 0.f), FVector2f(0.f, -1.f) })
							Lines({ C + Dir * (R + 1.5f), C + Dir * (R + 3.5f) }, S.Color);
					}
					else
					{
						const FLinearColor Dim = S.Color.CopyWithNewOpacity(S.Color.A * .55f);
						for (float From = 0.f; From < 360.f; From += 30.f) Lines(Arc(C, R, From, From + 16.f, 4), Dim, 1.5f);
						const float U = R * .2f;
						Box(C + FVector2f(-2.f * U, -.4f * U), FVector2f(4.f * U, 2.8f * U), Dim);
						Lines(Arc(C + FVector2f(0.f, -.4f * U), 1.3f * U, 180.f, 360.f, 8), Dim, 1.5f);
					}
				}
				break;
			}
			case EKnightHoloDecor::Check:
				Lines({ {0.f, Size.Y * 0.55f}, {Size.X * 0.36f, Size.Y * 0.92f}, {Size.X, Size.Y * 0.08f} }, S.Color, 2.f);
				break;
			case EKnightHoloDecor::LaunchBar:
			{
				const UWidget* const Watched = S.Watch.Get();
				const bool bUsable = Watched && Watched->GetIsEnabled() && bParentEnabled;
				const bool bHot = bUsable && (Watched->IsHovered() || Watched->HasAnyUserFocus() || Watched->HasFocusedDescendants());
				const float FillAlpha = !bUsable ? 0.f : bHot ? 0.30f : 0.12f;
				if (FillAlpha > 0.f) Box(FVector2f(1.f), Size - FVector2f(2.f), S.Fill.CopyWithNewOpacity(S.Fill.A * FillAlpha));
				Outline(FVector2f(0.5f), Size - FVector2f(0.5f), bUsable ? S.Color : S.Color.CopyWithNewOpacity(S.Color.A * 0.5f));
				if (bHot) Lines({ {S.Strip, 1.f}, {S.Strip, Size.Y - 1.f} }, S.Accent);
				if (S.Progress > 0.f)
				{
					// Hold to launch: the bar charges from the left with a bright leading edge.
					const float Edge = 1.f + (Size.X - 2.f) * FMath::Min(S.Progress, 1.f);
					Box(FVector2f(1.f), FVector2f(Edge - 1.f, Size.Y - 2.f), S.Accent.CopyWithNewOpacity(S.Accent.A * .34f));
					Lines({ {Edge, 1.f}, {Edge, Size.Y - 1.f} }, S.Accent, 2.f);
				}
				break;
			}
			case EKnightHoloDecor::TabLight:
			{
				// Vertex colours carry both fades, so the cell reads as lit from its edge rather than underlined.
				const FSlateRenderTransform& ToWindow = Geometry.GetAccumulatedRenderTransform();
				auto Grid = [&](const TArray<float>& Xs, const TArray<float>& Ys, TFunctionRef<FLinearColor(int32, int32)> Colour, int32 DrawLayer)
				{
					TArray<FSlateVertex> Verts;
					TArray<SlateIndex> Indices;
					for (int32 Row = 0; Row < Ys.Num(); ++Row)
						for (int32 Column = 0; Column < Xs.Num(); ++Column)
							Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(ToWindow, Map({ Xs[Column], Ys[Row] }),
								FVector2f::ZeroVector, (Colour(Column, Row) * Tint).ToFColor(true)));
					const int32 Stride = Xs.Num();
					for (int32 Row = 0; Row + 1 < Ys.Num(); ++Row)
						for (int32 Column = 0; Column + 1 < Xs.Num(); ++Column)
						{
							const SlateIndex A = (SlateIndex)(Row * Stride + Column), B = A + 1, C = A + Stride, D = C + 1;
							Indices.Append({ A, B, D, A, D, C });
						}
					FSlateDrawElement::MakeCustomVerts(Out, DrawLayer, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
				};
				const float W = Size.X, H = Size.Y;
				// Along the edge: dark at both ends, full across the middle.
				const TArray<float> Xs{ 0.f, W * .16f, W * .84f, W };
				const auto Across = [](int32 Column) { return Column == 0 || Column == 3 ? 0.f : 1.f; };
				if (S.Fill.A > 0.f)
					Grid(Xs, { H * .30f, H }, [&](int32 Column, int32 Row)
						{ return S.Fill.CopyWithNewOpacity(S.Fill.A * Row * FMath::Lerp(.45f, 1.f, Across(Column))); }, Layer);
				if (S.Color.A > 0.f)
					// Feathered on both sides like Lines: a hard edge stair-steps once the panel projection tilts the tab.
					Grid(Xs, { H - 3.5f, H - 2.25f, H - 1.f, H }, [&](int32 Column, int32 Row)
						{ return S.Color.CopyWithNewOpacity(S.Color.A * (Row == 1 || Row == 2 ? 1.f : 0.f) * Across(Column)); }, Layer + 1);
				break;
			}
			case EKnightHoloDecor::BackChip:
			case EKnightHoloDecor::ActionChip:
			{
				const UWidget* const Watched = S.Watch.Get();
				const UCommonButtonBase* const Button = Cast<UCommonButtonBase>(Watched);
				const bool bUsable = Watched && Watched->GetIsEnabled() && bParentEnabled && !(Button && Button->GetLocked());
				const bool bHot = Watched && (Watched->IsHovered() || Watched->HasAnyUserFocus() || Watched->HasFocusedDescendants());
				const bool bPressed = bHot && Button && Button->IsPressed();
				// Same timing as the menu's scan fill: 0.2 s in, 0.12 s out, ease-out cubic.
				const double Now = FSlateApplication::Get().GetCurrentTime();
				const float Delta = LastPaintTime > 0.0 ? FMath::Clamp(float(Now - LastPaintTime), 0.f, .1f) : 0.f;
				LastPaintTime = Now;
				FillTime = FMath::Clamp(FillTime + (bHot ? Delta / .2f : -Delta / .12f), 0.f, 1.f);
				const float P = 1.f - FMath::Pow(1.f - FillTime, 3.f);

				const float W = Size.X, H = Size.Y, C = FMath::Min(10.f, H * .4f);
				// The fill region of the chip up to X, cut corner included.
				auto Region = [&](float X) -> TArray<FVector2f>
				{
					if (X >= C) return { {0.f, C}, {C, 0.f}, {X, 0.f}, {X, H}, {0.f, H} };
					return { {0.f, C}, {X, C - X}, {X, H}, {0.f, H} };
				};
				Polygon(Region(W), S.Fill.CopyWithNewOpacity(S.Fill.A * (bUsable ? .78f : .5f)));
				if (P > 0.f)
				{
					const float Edge = FMath::Max(1.f, W * P);
					Polygon(Region(Edge), S.Accent.CopyWithNewOpacity(bPressed ? .26f : .14f * (1.f - .4f * P) + .04f));
					for (float Y = 2.f; Y < H - 1.f; Y += 3.f)
						Lines({ {FMath::Max(0.f, C - Y) + 1.f, Y}, {Edge, Y} }, S.Accent.CopyWithNewOpacity(.1f));
					if (P < .995f) Lines({ {Edge, FMath::Max(0.f, C - Edge)}, {Edge, H} }, FMath::Lerp(S.Accent, FLinearColor::White, .6f).CopyWithNewOpacity(.9f), 2.f);
					Box(FVector2f(0.f, C), FVector2f(3.f, H - C), S.Accent.CopyWithNewOpacity(.86f * FMath::Min(1.f, P * 4.f)));
				}
				const FLinearColor Frame = !bUsable ? S.Color.CopyWithNewOpacity(.3f)
					: FMath::Lerp(S.Color.CopyWithNewOpacity(.62f), S.Accent.CopyWithNewOpacity(.95f), P);
				Lines({ {C, .5f}, {W - .5f, .5f}, {W - .5f, H - .5f}, {.5f, H - .5f}, {.5f, C}, {C, .5f} }, Frame);
				// Heavier stroke along the cut corner, as on the hangar panel.
				Lines({ {.5f, C + 12.f}, {.5f, C}, {C, .5f}, {C + 12.f, .5f} }, Frame, 2.f);
				if (S.Mode == EKnightHoloDecor::ActionChip) break;
				// Back chevron.
				const FVector2f Tip(15.f, H * .5f);
				Lines({ Tip + FVector2f(6.f, -6.f), Tip, Tip + FVector2f(6.f, 6.f) },
					bUsable ? FMath::Lerp(KnightHolo::Col(KnightHolo::Ink, .85f), S.Accent, P) : KnightHolo::Col(KnightHolo::Ink, .35f), 2.f);
				break;
			}
			}
			return Layer + 1;
		}

	private:
		mutable double LastPaintTime = 0.0;
		mutable float FillTime = 0.f;
		using FStyle = UKnightHoloDecor::FStyle;
		TSharedPtr<FStyle> Style;
		FKnightHoloCamera Camera;
		FSlateRenderTransform PanelToLocal;
		FVector2f FlatPos = FVector2f::ZeroVector;
		bool bWarp = false;
	};
}

void KnightHolo::SetDecorWarp(SWidget& Widget, const FKnightHoloCamera& Camera, const FSlateRenderTransform& PanelToLocal, const FVector2f& FlatPos)
{
	static_cast<SKnightHoloDecor&>(Widget).SetWarp(Camera, PanelToLocal, FlatPos);
}

UKnightHoloGlass::UKnightHoloGlass()
	: Surface(MakeShared<FKnightHoloSurface>())
{
	SetVisibilityInternal(ESlateVisibility::HitTestInvisible);
}

TSharedRef<SWidget> UKnightHoloGlass::RebuildWidget()
{
	MyGlass = SNew(SKnightHoloGlass, Surface);
	return MyGlass.ToSharedRef();
}

void UKnightHoloGlass::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyGlass.Reset();
}

UKnightHoloDecor* UKnightHoloDecor::Make(UObject* Outer, EKnightHoloDecor Mode, const FLinearColor& Color, const FVector2f& DesiredSize)
{
	UKnightHoloDecor* const Decor = NewObject<UKnightHoloDecor>(Outer);
	Decor->Style->Mode = Mode;
	Decor->Style->Color = Color;
	Decor->Style->DesiredSize = DesiredSize;
	Decor->SetVisibility(ESlateVisibility::HitTestInvisible);
	return Decor;
}

void UKnightHoloDecor::SetColors(const FLinearColor& Color, const FLinearColor& Fill)
{
	Style->Color = Color;
	Style->Fill = Fill;
	if (MyDecor) MyDecor->Invalidate(EInvalidateWidgetReason::Paint);
}

void UKnightHoloDecor::SetLevel(int32 Level, int32 Count)
{
	Style->Level = Level;
	Style->Count = Count;
	if (MyDecor) MyDecor->Invalidate(EInvalidateWidgetReason::Paint);
}

void UKnightHoloDecor::SetSockets(int32 Count, int32 Unlocked, uint32 Equipped)
{
	if (Style->Count == Count && Style->Level == Unlocked && Style->Mask == Equipped) return;
	Style->Count = Count;
	Style->Level = Unlocked;
	Style->Mask = Equipped;
	if (MyDecor) MyDecor->Invalidate(EInvalidateWidgetReason::Paint);
}

TSharedRef<SWidget> UKnightHoloDecor::RebuildWidget()
{
	MyDecor = SNew(SKnightHoloDecor, Style);
	return MyDecor.ToSharedRef();
}

void UKnightHoloDecor::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyDecor.Reset();
}
