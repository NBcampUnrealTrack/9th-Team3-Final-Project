#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "UObject/StrongObjectPtr.h"
#include "KnightHoloSurface.generated.h"

class SWidget;
class UFont;
class UTexture2D;

/** Shipped blue UI family used by the lobby and sortie holograms. */
namespace KnightHolo
{
	inline const FColor Line(96, 156, 200);
	inline const FColor Ink(226, 236, 248);
	inline const FColor Accent(120, 218, 255);
	inline const FColor Glass(8, 16, 26);
	inline const FColor Tint(8, 32, 52);
	inline const FColor Reason(170, 205, 240);

	inline FLinearColor Col(const FColor& Color, float Alpha) { return FLinearColor(Color).CopyWithNewOpacity(Alpha); }
}

/**
 * A glass panel standing in the hangar, turned away from the camera about its left or right edge.
 *
 * Content is laid out flat in a Size rectangle (Slate units, top-left origin). Project() maps a flat point to where it
 * is drawn. Lines and the glass are painted through the exact projection; widgets get a render transform that matches
 * the projection at their centre (ApplyTo / ProjectRows), so Slate hit tests and focus follow what is drawn.
 */
/** The projection alone, small enough to copy into every ornament that draws through it. */
struct KNIGHT_API FKnightHoloCamera
{
	FVector2f Size = FVector2f::ZeroVector;
	float Angle = 0.f;
	float Focal = 1314.f;
	float VanishX = 0.f;
	float EyeY = -1.f;
	bool bHingeRight = false;
	/** Where this surface sits on a larger plane (flat units): it is projected as that part of the plane. */
	FVector2f PlaneOffset = FVector2f::ZeroVector;

	FVector2f Project(const FVector2f& Flat) const;
};

class KNIGHT_API FKnightHoloSurface
{
public:
	FVector2f Size = FVector2f(528.f, 720.f);
	/** Lean in degrees. */
	float Angle = 34.f;
	/** Camera, flat units. VanishX is measured from the panel's left edge. */
	float Focal = 1314.f;
	float VanishX = 537.f;
	/** Flat Y of the eye line; negative means the panel centre. Below the panel, every row leans the same way. */
	float EyeY = -1.f;
	/** false: hinged on the left edge (the right edge goes back). true: hinged on the right edge. */
	bool bHingeRight = false;
	/** Soft emitter line on the floor just under the panel. */
	bool bFloorLine = true;
	/** Stretch the glass to a flat, responsive UMG slot without regenerating its texture on resize. */
	bool bFitToWidget = false;
	/** Non-zero: this surface is a piece of a larger plane, offset from that plane's origin (whose camera it uses). */
	FVector2f PlaneOffset = FVector2f::ZeroVector;
	/** Visible horizontal band of the glass and frame, flat y; a negative bottom means the full height. Reveal motions
	 *  narrow it to a line and open it back up. */
	float BandTop = 0.f;
	float BandBottom = -1.f;

	/** Builds the glass and grain textures for the current Size. */
	void Initialize(int32 Seed);
	/** Grain shimmer and the occasional edge glitch. */
	void Tick(float DeltaTime);

	FKnightHoloCamera Camera() const { return { Size, Angle, Focal, VanishX, EyeY, bHingeRight, PlaneOffset }; }
	FVector2f Project(const FVector2f& Flat) const { return Camera().Project(Flat); }
	/** Projection derivative at a flat point, as a Slate render matrix (row vectors: du row, dv row). */
	FMatrix2x2f Jacobian(const FVector2f& Flat) const;
	/** Render transform that lays a flat-space rectangle onto the projection, linearised at its centre. */
	FSlateRenderTransform TransformFor(const FVector2f& FlatPos, const FVector2f& RectSize) const;
	/** Writes TransformFor straight to the Slate widget: UWidget transforms are Scale/Shear/Angle only. */
	void ApplyTo(SWidget& Widget, const FVector2f& FlatPos, const FVector2f& RectSize) const;
	/**
	 * Walks the arranged tree under Root and projects every widget in Rows, then every element inside them (text,
	 * images, buttons, borders) on its own: one linear transform per row would turn the row into a parallelogram, while
	 * per-element transforms keep the near side larger. Each element's transform cancels its row's, so the row still
	 * carries the hit area. Ornaments get the exact projection for their corners. Positions come from each parent's
	 * ArrangeChildren layout, never from geometry that already includes the transforms written here.
	 */
	void ProjectRows(SWidget& Root, const FGeometry& RootGeometry, const FGeometry& PanelGeometry, const TSet<const SWidget*>& Rows) const;

	/** Glass tint, scanlines, edge break-up and the live grain. */
	void PaintGlass(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const;
	/** Frame with the cut top-left corner, corner ticks and (optionally) the floor emitter. */
	void PaintFrame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const;
	void PaintGlitches(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, float Fade) const;

	void DrawPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, TArrayView<const FVector2f> FlatPoints,
		const FLinearColor& Color, float Thickness = 1.f) const;
	void DrawRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min, const FVector2f& Max,
		const FLinearColor& Color) const;
	/** Exact projected quad with a left-to-right colour ramp (columns keep the ramp close to perspective-correct). */
	void DrawGradientRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min, const FVector2f& Max,
		const FLinearColor& Left, const FLinearColor& Right) const;
	/** Text with its top-left at a flat point; Tracking adds flat units between glyphs. Returns the width in flat units. */
	float DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& FlatPos, const FText& Text,
		const FSlateFontInfo& Font, const FLinearColor& Color, float Tracking = 0.f) const;

	/** IBM Plex KR (the shipped UI font) at a typeface such as Regular, SemiBold or Bold. */
	static FSlateFontInfo MakeFont(FName Typeface, int32 FontSize, int32 LetterSpacing = 0);

private:
	void DrawSurface(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, UTexture2D* Texture, FSlateBrush& Brush,
		const FVector2f& UVScale, const FVector2f& UVOffset, float Alpha) const;

	TStrongObjectPtr<UTexture2D> GlassTexture;
	/** One texel per 2x2 units, shifted every 0.1 s. */
	TStrongObjectPtr<UTexture2D> GrainTexture;
	mutable FSlateBrush GlassBrush;
	mutable FSlateBrush GrainBrush;
	FVector2f GrainOffset = FVector2f::ZeroVector;
	float GrainClock = 0.f;
	float GlitchWait = 3.f;
	float GlitchLeft = 0.f;
	/** Short bright runs on the left/right edge: x, y, length, height in flat units. */
	TArray<FVector4f> Glitches;
	FRandomStream Random;
};

/** Paints a FKnightHoloSurface's glass, frame and glitches. Lay it out over the whole panel rectangle. */
UCLASS()
class KNIGHT_API UKnightHoloGlass : public UWidget
{
	GENERATED_BODY()

public:
	UKnightHoloGlass();
	FKnightHoloSurface& GetSurface() const { return *Surface; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	TSharedPtr<FKnightHoloSurface> Surface;
	TSharedPtr<SWidget> MyGlass;
};

UENUM()
enum class EKnightHoloDecor : uint8
{
	/** Hairline with a tick every 12 units, longer every fifth. */
	Ruler,
	/** Hairline through the middle. */
	Divider,
	/** Selection corners around the whole rectangle. */
	Brackets,
	/** Filled rectangle with an outline and an optional accent strip on the left. */
	Box,
	/** Outline with diagonal hatching: "cannot be used", readable without colour. */
	Hatch,
	Diamond,
	/** Level squares: Level filled out of Count. */
	Pips,
	Check,
	/** Launch bar: outline plus a fill that follows the watched button's hover, focus and press, and the hold progress. */
	LaunchBar,
	/** Back button chip: glass (Fill) with a cut top-left corner and a chevron, a Color frame; an Accent scan fill sweeps in on hover and focus. */
	BackChip,
	/** Action chip: the back chip's glass, frame and scan fill without the chevron. A locked watched button draws dim. */
	ActionChip,
	/** Selected tab: light (Fill) rising off the bottom edge, and the edge itself (Color) brightest in the middle. */
	TabLight,
	/** Console plate: glass (Fill) cut at the top-left and bottom-right corners, a Color frame, Accent strokes on the cuts. */
	Plate,
	/** Socket strip: Count small dials joined by a trace, like the big socket dials. Equipped (Mask bit) = Accent ring and lit core,
	 *  open = Color ring with four ticks, locked (index >= Level) = dashed Color ring with a padlock. */
	SocketChain,
};

/** Small line ornaments for hologram content. Inside a projected panel every corner goes through the exact projection. */
UCLASS()
class KNIGHT_API UKnightHoloDecor : public UWidget
{
	GENERATED_BODY()

public:
	struct FStyle
	{
		EKnightHoloDecor Mode = EKnightHoloDecor::Divider;
		FLinearColor Color = FLinearColor::White;
		FLinearColor Fill = FLinearColor::Transparent;
		FLinearColor Accent = FLinearColor::Transparent;
		float Strip = 0.f;
		/** LaunchBar: hold-to-launch fill, 0..1 from the left. */
		float Progress = 0.f;
		int32 Count = 3;
		int32 Level = 0;
		/** SocketChain: one bit per equipped slot. */
		uint32 Mask = 0;
		FVector2f DesiredSize = FVector2f::ZeroVector;
		TWeakObjectPtr<UWidget> Watch;
	};

	static UKnightHoloDecor* Make(UObject* Outer, EKnightHoloDecor Mode, const FLinearColor& Color, const FVector2f& DesiredSize = FVector2f::ZeroVector);
	FStyle& Edit() { return *Style; }
	void SetColors(const FLinearColor& Color, const FLinearColor& Fill = FLinearColor::Transparent);
	void SetLevel(int32 Level, int32 Count = 3);
	/** SocketChain: Unlocked of Count slots are open, Equipped holds one bit per filled slot. */
	void SetSockets(int32 Count, int32 Unlocked, uint32 Equipped);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	TSharedPtr<FStyle> Style = MakeShared<FStyle>();
	TSharedPtr<SWidget> MyDecor;
};
