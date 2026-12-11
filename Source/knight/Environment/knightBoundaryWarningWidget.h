#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightBoundaryWarningWidget.generated.h"

class UFont;

/**
 * Screen-edge warning for the invisible arena wall (#1206), in the HUD's own language: on the edge facing the wall,
 * a thin amber rim, an instrument tick ruler with an amber mark at the contact height, and a letter-spaced label with
 * the same underline + short accent as the objective panel. Painted in code, added to the player screen by
 * UknightBoundaryHoloComponent the first time the Knight touches a wall. Never takes input.
 */
UCLASS(meta=(DisableNativeTick))
class KNIGHT_API UknightBoundaryWarningWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * The Knight is pressed against a wall. WallDirection points from the Knight into the wall (world, flat); Contact is
	 * the touched point, marked on the ruler. bNewContact restarts the entrance; bShowCaption also shows the label
	 * (the component applies the cooldown).
	 */
	void Touch(const FVector& WallDirection, const FVector& Contact, bool bNewContact, bool bShowCaption);

	/** How long the edge stays after the first touch, then fades. Kept while the Knight keeps pushing. */
	UPROPERTY(EditAnywhere, Category="Knight|Boundary", meta=(ClampMin=0.1, Units="s"))
	float ShowTime = 0.8f;

	UPROPERTY(EditAnywhere, Category="Knight|Boundary", meta=(ClampMin=0.05, Units="s"))
	float FadeTime = 0.35f;

	UPROPERTY(EditAnywhere, Category="Knight|Boundary", meta=(ClampMin=0.5, Units="s"))
	float CaptionTime = 1.6f;

protected:
	virtual void NativeOnInitialized() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	float Now() const;
	/** Screen direction of the wall: x right, y down, unit length. */
	FVector2D ScreenDirection() const;
	/** Contact projected into this widget's space, or false when it is behind the camera. */
	bool ProjectContact(FVector2D& Out) const;

	UPROPERTY(Transient) TObjectPtr<UFont> Font;
	FVector WallDirection = FVector::ForwardVector;
	FVector Contact = FVector::ZeroVector;
	float StartTime = -100.f;
	float LastTouchTime = -100.f;
	float CaptionStart = -100.f;
	// Paint-side smoothing: the contact point jitters frame to frame as the Knight slides along the wall, so the mark eases toward it,
	// and the edge only changes when the other axis clearly wins (no flicker between two edges near a corner).
	mutable int32 ShownEdge = INDEX_NONE;	// 0 left, 1 right, 2 top, 3 bottom
	mutable float ShownMark = 0.f;
	mutable float ShownStart = -100.f;
	mutable float LastPaintTime = -1.f;
};
