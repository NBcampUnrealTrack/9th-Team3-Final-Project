#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "knightSettingDropdownList.generated.h"

class UknightSettingRow;
class USoundBase;

/**
 * Option list of a dropdown settings row. Lives on the settings screen's top overlay and covers the whole screen, so a click
 * outside the list cancels and nothing behind it reacts while it is open. Painted in code: up to 8 lines, scrolls past that,
 * a check on the current value. Moving never changes the setting; only a confirm calls the row's edit (no preview).
 */
UCLASS(meta=(DisableNativeTick))
class KNIGHTUI_API UknightSettingDropdownList : public UUserWidget
{
	GENERATED_BODY()

public:
	static constexpr int32 VisibleLines = 8;

	/** Opens under (or above, near the bottom) the anchor, an absolute-space rect of the row's value area. */
	void Open(UknightSettingRow* InRow, const FSlateRect& AnchorAbsolute, const FSlateFontInfo& InFont);
	/** Closes and gives focus back to the row. Confirm edits the row when the cursor is on a different option. */
	void Close(bool bConfirm);
	bool IsOpen() const { return Row.IsValid(); }
	UknightSettingRow* GetRow() const { return Row.Get(); }
	int32 GetCursor() const { return Cursor; }
	/** Moves the cursor (clamped, no wrap) and keeps it in view. */
	void MoveCursor(int32 Delta);

	UPROPERTY(EditAnywhere, Category="Knight|Settings")
	TObjectPtr<USoundBase> MoveSound;

protected:
	virtual void NativeOnInitialized() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FNavigationReply NativeOnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& InNavigationEvent, const FNavigationReply& InDefaultReply) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	struct FLayout
	{
		FSlateRect Panel;
		float LineHeight = 0.f;
		float ListTop = 0.f;
		float HintTop = 0.f;
		bool bValid = false;
	};
	FLayout ComputeLayout(const FGeometry& Geometry) const;
	/** Option under the point (local space), or INDEX_NONE. */
	int32 HitLine(const FGeometry& Geometry, const FVector2D& Local) const;
	void ScrollIntoView();
	FText MakeHint() const;

	TWeakObjectPtr<UknightSettingRow> Row;
	TArray<FText> Labels;
	int32 Current = INDEX_NONE;
	int32 Cursor = 0;
	int32 Top = 0;
	FSlateRect Anchor = FSlateRect(0, 0, 0, 0);
	FSlateFontInfo Font;
	FSlateFontInfo HintFont;
};
