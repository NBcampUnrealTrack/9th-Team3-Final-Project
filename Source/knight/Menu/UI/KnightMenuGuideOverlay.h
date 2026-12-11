#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "KnightMenuGuideOverlay.generated.h"

class UBackgroundBlur;
class UCanvasPanel;
class UFont;

/**
 * First-launch sortie guide: everything but one target is blurred, dimmed and click-blocked, the target gets a holo frame,
 * and a speech panel says what to press. The menu owns the steps; this widget only draws and blocks around the rectangle
 * it is given each frame (absolute/desktop space, same as GetCachedGeometry). Code-built, no Blueprint asset.
 */
UCLASS()
class KNIGHT_API UKnightMenuGuideOverlay : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Target in absolute space. An invalid rect hides the guide and blocks nothing (the menu is between steps). */
	void SetTarget(const FSlateRect& AbsoluteRect, int32 InStep, int32 InStepCount, const FText& InMessage, const FText& InConfirmHint, const FText& InSkipHint);
	void ClearTarget();
	/** 0..1 progress of the held skip button; 0 hides the ring. */
	void SetSkipProgress(float Progress) { SkipProgress = Progress; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void Layout(const FGeometry& MyGeometry);

	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> Root;
	/** Top, bottom, left, right of the target. */
	UPROPERTY(Transient) TArray<TObjectPtr<UBackgroundBlur>> Shades;
	UPROPERTY(Transient) TObjectPtr<UFont> Font;

	FSlateRect TargetAbsolute = FSlateRect(0, 0, 0, 0);
	bool bHasTarget = false;
	/** Drawn frame in local space; glides to the new target when the step changes. */
	FSlateRect DrawnRect = FSlateRect(0, 0, 0, 0);
	FSlateRect GlideFrom = FSlateRect(0, 0, 0, 0);
	float GlideTime = 1.f;
	bool bHasDrawn = false;
	int32 Step = INDEX_NONE;
	int32 StepCount = 3;
	FText Message, ConfirmHint, SkipHint;
	float Clock = 0.f;
	float SkipProgress = 0.f;
};
