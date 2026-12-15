#pragma once

#include "CommonButtonBase.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Menu/UI/KnightMaintenanceStateExtension.h"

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
	// The two chamber textures are painted in amber. Preserve their etched details, with a navy
	// backing to supply blue where the source channel is almost black.
	inline const FLinearColor Chamber(FColor(14, 40, 78));
	inline const FLinearColor ArtTint(.019f, .125f, 1.f, .70f);
	inline const FLinearColor ModalBackdrop = KnightHolo::Col(KnightHolo::Glass, .62f);

	// knightUI depends on knight. Use its reflected presentation API, as with SetButtonText/SetLockedWithReason.
	KNIGHT_API void ConfigureButton(UCommonButtonBase* Button, bool bSelectable, bool bMainTab = false);
}
