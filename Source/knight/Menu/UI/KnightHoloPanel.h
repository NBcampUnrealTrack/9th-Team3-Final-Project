#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "KnightHoloPanel.generated.h"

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

	/**
	 * Small panel standing beside the home panel (the maintenance choices): no floor line or footer, tighter margins,
	 * entries numbered "<Group>-1", "<Group>-2". Call right after construction; the size replaces PanelWidth/Height.
	 */
	void ConfigureSubPanel(const FVector2f& InSize, int32 InGroupNumber);
	FVector2f GetPanelSize() const { return Size; }
	/** Flat y where the first entry should start and the x where labels start, for laying the buttons out. */
	FVector2f GetContentOrigin() const { return FVector2f(Layout.NameX, Layout.ContentY); }
	/** Keeps this entry selected while nothing else is hovered or focused (the panel it opened is showing). */
	void SetPinnedItem(const UUserWidget* Item) { PinnedItem = Item; }
	/**
	 * Makes this panel the part of Host's glass at Offset (Host flat units): it is drawn with Host's live camera, so it
	 * shrinks with depth and leans with Host. A lead runs from Host's pinned entry to this panel's first entry.
	 */
	void SetPlaneHost(UKnightHoloPanel* InHost, const FVector2f& Offset);
	/** Flat y of an entry's middle once laid out; negative before that. */
	float GetItemMidY(const UUserWidget* Item) const;
	/**
	 * Sub panel opening: the lead runs out from the host, the frame unfolds up and down from the first entry, one scan
	 * sweeps the glass and the labels come in. Visual only; the buttons work from the first frame.
	 */
	void PlayReveal();
	/** Host side: the sub panel was just hidden, so play its opening backwards over the host's glass. */
	void PlayGuestClose();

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
		/** Eased hover fill, 0..1, timed by the button's fill extension. */
		float Fill = 0.f;
		int32 AppliedStyle = INDEX_NONE;
	};

	void UpdateItems(const FGeometry& MyGeometry);
	void ApplyLabelStyle(FItem& Item, int32 Style) const;

	/** Flat layout, home values by default. */
	struct FLayout
	{
		float Margin = 41.f;      // frame to caption, numbers, ruler, footer
		float NameX = 89.f;       // where the entry labels start
		float BracketX = 74.f;    // selection box left edge
		float CaptionY = 34.f;
		float RulerY = 70.f;
		float ContentY = 104.f;   // first entry's top
		int32 LabelSize = 24;
		int32 CaptionSize = 13;
		float CaptionTracking = 8.f;
		int32 GroupNumber = 0;    // 0: "01", "02"; otherwise "<Group>-1"
	};

	TArray<FItem> Items;
	FVector2f Size = FVector2f(PanelWidth, PanelHeight);
	FLayout Layout;
	TWeakObjectPtr<const UUserWidget> PinnedItem;
	TWeakObjectPtr<UKnightHoloPanel> PlaneHost;
	/** The selected entry is the pinned one: its panel's lead starts where the small square would be. */
	bool bHotIsPinned = false;
	FText Caption;
	FText Footer;
	FText LockedLabel;

	/** Glass, noise and the lean; Surface.Angle is the live angle. */
	FKnightHoloSurface Surface;

	float HoverExitLeft = 0.f;
	float NavigationLeft = 0.f;
	int32 LastHot = INDEX_NONE;
	bool bHasLayout = false;

	/** Selection corners glide between entries. */
	FVector2f BracketMin = FVector2f::ZeroVector, BracketMax = FVector2f::ZeroVector;
	float BracketAlpha = 0.f;

	/** Seconds into the opening; at or past RevealTime the panel is fully shown. */
	float RevealClock = 1.f;
	/** Sub panel this host leads to, and the closing played for it once it is hidden. */
	TWeakObjectPtr<UKnightHoloPanel> Guest;
	float GuestCloseClock = -1.f;
	float GuestLeadY = -1.f;
	FVector2f GuestOffset = FVector2f::ZeroVector, GuestSize = FVector2f::ZeroVector;
	float GuestAnchorY = 0.f;
	float LabelOpacity = 1.f;

	float GetFirstItemMidY() const;
	/** Lead from the host's pinned entry to the sub panel's first entry, host flat units; drawn up to Amount (0..1). */
	void PaintLead(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FKnightHoloSurface& On, const FVector2f& From,
		const FVector2f& To, float Amount, float Fade) const;
};
