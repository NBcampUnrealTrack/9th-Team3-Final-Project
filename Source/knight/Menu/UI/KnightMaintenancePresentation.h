#pragma once

#include "CommonButtonBase.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "Input/KnightMenuHints.h"

class UWidgetTree;
class UCanvasPanel;
class UScrollBox;

namespace KnightMaintenancePresentation
{
	// Preserve the original content bounds, preview aperture and panel transition distances.
	inline constexpr float PanelArtworkInset = 55.f / 887.f;
	inline FAnchors ShiftSideAnchors(const FAnchors& Anchors, bool bRight)
	{
		const float Delta = (Anchors.Maximum.X - Anchors.Minimum.X) * PanelArtworkInset * (bRight ? 1.f : -1.f);
		return FAnchors(Anchors.Minimum.X + Delta, Anchors.Minimum.Y, Anchors.Maximum.X + Delta, Anchors.Maximum.Y);
	}
	// Both the contents and the glass use the visible width between the former rail insets.
	inline FAnchors SideContentAnchors(float ArtworkWidth, bool bRight)
	{
		const float VisibleWidth = ArtworkWidth * (1.f - 2.f * PanelArtworkInset);
		return bRight ? FAnchors(1.f - VisibleWidth, 0.f, 1.f, 1.f) : FAnchors(0.f, 0.f, VisibleWidth, 1.f);
	}
	inline constexpr float PanelInset = 20.f;
	// Crafting glass stands like the sortie briefing: turned 15 degrees about its outer edge, clear of the
	// header caption above and the hint row below.
	inline constexpr float CraftingTilt = 15.f;
	inline constexpr float CraftingGlassTop = 162.f;
	inline constexpr float CraftingGlassBottom = 96.f;
	/**
	 * Restyle a maintenance action as the hangar's chip: the back chip's glass and frame, its keycap in front of the
	 * label. The bound button keeps its clicks, lock and sounds; SetButtonLabel also writes ActionChipLabel.
	 */
	void MakeActionChip(UCommonButtonBase* Button, const KnightMenuHints::FShortcut* Shortcut);
	/** A page's one main action: an action chip (MakeActionChip first) at trigger size, its glass lit. */
	void MakeTriggerChip(UCommonButtonBase* Button, int32 FontSize = 26);
	inline constexpr float ControlGap = 8.f;
	inline constexpr int32 TabHeight = 50;
	inline constexpr int32 ItemHeight = 80;
	inline const FMargin ListRowPadding(0.f, 0.f, 0.f, ControlGap);
	void AlignItemList(UScrollBox* List);

	UCanvasPanel* MakeSidePanel(UWidgetTree* Tree, FName Name, bool bRight, UKnightHoloGlass*& Glass);
	FSlateBrush ReadoutBrush(bool bModal = false);

	// Use the same ink, glass and edge light as the hangar. Rarity and stat changes keep their own colors.
	inline const FLinearColor Primary(KnightHolo::Ink);
	inline const FLinearColor Secondary(KnightHolo::Reason);
	inline const FLinearColor Muted(FColor(134, 161, 185));
	inline const FLinearColor Accent(KnightHolo::Accent);
	inline const FLinearColor Highlight(FColor(175, 240, 255));
	inline const FLinearColor Divider = KnightHolo::Col(KnightHolo::Line, .42f);
	inline const FLinearColor Focus = KnightHolo::Col(KnightHolo::Accent, .95f);
	// Crafting row states, shared with the legend under the list.
	inline const FLinearColor StateCraftable(KnightHolo::Accent);
	inline const FLinearColor StateShort(KnightHolo::Reason);
	inline const FLinearColor StateLocked = KnightHolo::Col(KnightHolo::Line, .85f);
	// The two chamber textures are painted in amber. Preserve their etched details, with a navy
	// backing to supply blue where the source channel is almost black.
	inline const FLinearColor Chamber(FColor(14, 40, 78));
	inline const FLinearColor ArtTint(.019f, .125f, 1.f, .70f);
	inline const FLinearColor ModalBackdrop = KnightHolo::Col(KnightHolo::Glass, .62f);

	// knightUI depends on knight. Use its reflected presentation API, as with SetButtonText/SetLockedWithReason.
	KNIGHT_API void ConfigureButton(UCommonButtonBase* Button, bool bSelectable, bool bMainTab = false);
}
