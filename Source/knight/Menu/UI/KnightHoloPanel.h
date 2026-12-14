#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KnightHoloPanel.generated.h"

class UFont;
class UTexture2D;
class UTextBlock;

/**
 * Lobby home menu as a glass hologram standing on the hangar floor, hinged at its left edge and turned away from the
 * camera. Idle it leans at TiltAngle; it straightens towards FocusAngle while the cursor is over it or the player is
 * navigating it with keys or a pad.
 *
 * The panel is laid out flat like any canvas child. The frame, glass, noise and small labels are painted here through
 * the real perspective projection. The menu buttons stay where the layout put them and get a render transform that
 * matches the projection at their centre, so Slate hit tests, focus and GetCachedGeometry follow what is drawn.
 * Code-built, no Blueprint asset.
 */
UCLASS()
class KNIGHT_API UKnightHoloPanel : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Flat layout size in Slate units. The menu buttons must be laid out inside this rectangle. */
	static constexpr float PanelWidth = 528.f;
	static constexpr float PanelHeight = 720.f;

	/** Numbered menu entries (01, 02, ...) and the quieter entry under the divider (타이틀로). Buttons must have a Txt_Label. */
	void SetItems(const TArray<UUserWidget*>& Numbered, UUserWidget* Secondary);
	/** "잠김" box and the unlock condition next to the entry. Empty text removes it. */
	void SetLockReason(const UUserWidget* Item, const FText& Reason);
	/** Word inside the lock box ("잠김"); the owner passes its own localized text. */
	void SetLockedLabel(const FText& InLabel) { LockedLabel = InLabel; }
	void SetCaption(const FText& InCaption) { Caption = InCaption; }
	void SetFooter(const FText& InFooter) { Footer = InFooter; }

	/** Flat panel point (local units) to where it is drawn. */
	FVector2f Project(const FVector2f& Flat) const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** Idle lean, degrees. */
	UPROPERTY(EditAnywhere, Category="Knight|Holo", meta=(ClampMin=0, ClampMax=60))
	float TiltAngle = 34.f;
	/** Lean while the player is using the menu, degrees. */
	UPROPERTY(EditAnywhere, Category="Knight|Holo", meta=(ClampMin=0, ClampMax=60))
	float FocusAngle = 10.f;
	/** Exponential approach rate; 11 settles in about 0.28 s. */
	UPROPERTY(EditAnywhere, Category="Knight|Holo", meta=(ClampMin=1))
	float TiltSpeed = 11.f;
	/** The cursor may leave the panel this long before it leans back, so a pass over the edge does not flap it. */
	UPROPERTY(EditAnywhere, Category="Knight|Holo", meta=(ClampMin=0, Units="s"))
	float HoverExitDelay = 0.25f;
	/** After the last key or pad move the panel stays straight this long. */
	UPROPERTY(EditAnywhere, Category="Knight|Holo", meta=(ClampMin=0, Units="s"))
	float NavigationHold = 4.f;

private:
	struct FItem
	{
		TWeakObjectPtr<UUserWidget> Button;
		TWeakObjectPtr<UTextBlock> Label;
		FText LockReason;
		int32 Number = 0;
		bool bSecondary = false;
		/** Layout rectangle in flat panel units, refreshed every tick. */
		FVector2f FlatPos = FVector2f::ZeroVector;
		FVector2f FlatSize = FVector2f::ZeroVector;
		bool bHot = false;
		int32 AppliedStyle = INDEX_NONE;
	};

	void BuildTextures();
	void UpdateItems(const FGeometry& MyGeometry);
	void ApplyLabelStyle(FItem& Item, int32 Style) const;
	/** Projection derivative at a flat point, as a Slate render matrix (row vectors: du row, dv row). */
	FMatrix2x2f Jacobian(const FVector2f& Flat) const;
	/** Render transform that lays a flat-space rectangle onto the projection, linearised at its centre. */
	FSlateRenderTransform TransformFor(const FVector2f& FlatPos, const FVector2f& Size) const;

	void DrawSurface(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, UTexture2D* Texture, FSlateBrush& Brush,
		const FVector2f& UVScale, const FVector2f& UVOffset, float Alpha) const;
	void DrawPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, TArrayView<const FVector2f> FlatPoints,
		const FLinearColor& Color, float Thickness = 1.f) const;
	void DrawRect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Min, const FVector2f& Max,
		const FLinearColor& Color) const;
	/** Text with its top-left at a flat point; Tracking adds flat units between glyphs. Returns the width in flat units. */
	float DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& FlatPos, const FText& Text,
		const FSlateFontInfo& Font, const FLinearColor& Color, float Tracking = 0.f) const;
	FSlateFontInfo MakeFont(FName Typeface, int32 Size, int32 LetterSpacing = 0) const;

	TArray<FItem> Items;
	FText Caption;
	FText Footer;
	FText LockedLabel;

	UPROPERTY(Transient) TObjectPtr<UFont> Font;
	/** Glass tint, scanlines and the pixel break-up along the edges: static. */
	UPROPERTY(Transient) TObjectPtr<UTexture2D> GlassTexture;
	/** Grain, one texel per 2x2 units, shifted every GrainStep so it shimmers like a live display. */
	UPROPERTY(Transient) TObjectPtr<UTexture2D> GrainTexture;
	mutable FSlateBrush GlassBrush;
	mutable FSlateBrush GrainBrush;

	float Angle = 34.f;
	float HoverExitLeft = 0.f;
	float NavigationLeft = 0.f;
	int32 LastHot = INDEX_NONE;
	bool bHasLayout = false;

	/** Selection corners glide between entries. */
	FVector2f BracketMin = FVector2f::ZeroVector, BracketMax = FVector2f::ZeroVector;
	float BracketAlpha = 0.f;

	FVector2f GrainOffset = FVector2f::ZeroVector;
	float GrainClock = 0.f;
	float GlitchWait = 3.f;
	float GlitchLeft = 0.f;
	/** Short bright runs on the left/right edge for a frame or two: x, y, length, height in flat units. */
	TArray<FVector4f> Glitches;
	FRandomStream Random;
};
