#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonTextBlock.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"

namespace
{
	// A flat fill drawn by the rounded-box shader: its edges are anti-aliased in the widget's own space, so a row
	// tilted by the panel projection keeps straight top and bottom edges instead of a stepped colour brush.
	FSlateRoundedBoxBrush Fill(const FLinearColor& Color)
	{
		return FSlateRoundedBoxBrush(Color, 0.f, FLinearColor::Transparent, 0.f);
	}
}

UKnightMaintenanceControlStyle::UKnightMaintenanceControlStyle()
{
	using namespace KnightHolo;
	NormalBase = Fill(Col(Tint, .18f));
	NormalHovered = Fill(Col(Line, .24f));
	SelectedBase = Fill(Col(Line, .22f));
	SelectedHovered = Fill(Col(Line, .23f));
	NormalPressed = SelectedPressed = Fill(Col(Accent, .32f));
}

UKnightMaintenanceModeStyle::UKnightMaintenanceModeStyle()
{
	using namespace KnightHolo;
	ButtonPadding = FMargin(18.f, 6.f);
	NormalBase = Fill(FLinearColor::Transparent);
	NormalHovered = Fill(Col(Line, .20f));
	SelectedBase = SelectedHovered = Fill(Col(Accent, .12f));   // the tab light (state extension) carries the selection
	NormalPressed = SelectedPressed = Fill(Col(Accent, .38f));
}

UKnightMaintenanceActionStyle::UKnightMaintenanceActionStyle()
{
	using namespace KnightHolo;
	NormalBase = FSlateRoundedBoxBrush(Col(FColor(36, 86, 113), .91f), 0.f, Col(Accent, .66f), 1.f);
	NormalHovered = FSlateRoundedBoxBrush(Col(FColor(42, 104, 136), .95f), 0.f, Col(Accent, 1.f), 1.f);
	NormalPressed = Fill(Col(Tint, 1.f));
	Disabled = FSlateRoundedBoxBrush(Col(Tint, .86f), 0.f, Col(Line, .42f), 1.f);
}

UKnightMaintenanceRowStyle::UKnightMaintenanceRowStyle()
{
	using namespace KnightHolo;
	ButtonPadding = FMargin(12.f, 4.f);
	NormalBase = Fill(Col(Tint, .22f));
	NormalHovered = Fill(Col(Line, .14f));
	SelectedBase = Fill(Col(Line, .15f));
	SelectedHovered = Fill(Col(Line, .23f));
	NormalPressed = SelectedPressed = Fill(Col(Accent, .34f));
}

void KnightMaintenancePresentation::AlignItemList(UScrollBox* List)
{
	if (!List) return;
	List->SetScrollbarThickness(FVector2D(4.f, 4.f));
	List->SetScrollbarPadding(FMargin(ControlGap, 0.f, 0.f, 0.f));
	FScrollBoxStyle Scroll = List->GetWidgetStyle();
	Scroll.TopShadowBrush = Scroll.BottomShadowBrush = Scroll.LeftShadowBrush = Scroll.RightShadowBrush = FSlateNoResource();
	List->SetWidgetStyle(Scroll);
	FScrollBarStyle Bar = List->GetWidgetBarStyle();
	Bar.VerticalBackgroundImage = Bar.HorizontalBackgroundImage = FSlateNoResource();
	Bar.NormalThumbImage = FSlateColorBrush(KnightHolo::Col(KnightHolo::Line, .62f));
	Bar.HoveredThumbImage = Bar.DraggedThumbImage = FSlateColorBrush(Accent);
	List->SetWidgetBarStyle(Bar);
}

UCanvasPanel* KnightMaintenancePresentation::MakeSidePanel(UWidgetTree* Tree, FName Name, bool bRight, UKnightHoloGlass*& Glass)
{
	UCanvasPanel* Panel = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), Name);
	Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
	// The original anchors extend beyond the screen. Inset just the visible glass, so its corners and the
	// list stay together throughout the retainer slide. Keep the live preview and hangar free of any overlay.
	const FAnchors Visible(PanelArtworkInset, 0.f, 1.f - PanelArtworkInset, 1.f);
	auto Layer = [Panel, Visible](UWidget* Child, int32 Depth)
	{
		UCanvasPanelSlot* Slot = Panel->AddChildToCanvas(Child);
		Slot->SetAnchors(Visible);
		Slot->SetOffsets(FMargin(0.f));
		Slot->SetZOrder(Depth);
		return Slot;
	};
	UImage* Backing = Tree->ConstructWidget<UImage>();
	Backing->SetBrush(FSlateColorBrush(KnightHolo::Col(KnightHolo::Glass, .755f)));
	Layer(Backing, 0);
	Glass = Tree->ConstructWidget<UKnightHoloGlass>();
	FKnightHoloSurface& Surface = Glass->GetSurface();
	Surface.Size = FVector2f(480.f, 1080.f);
	Surface.Angle = 0.f;
	Surface.bFloorLine = false;
	Surface.bHingeRight = bRight;
	Surface.bFitToWidget = true;
	Surface.Initialize(bRight ? 29 : 23);
	Layer(Glass, 1);

	auto* Ruler = UKnightHoloDecor::Make(Tree, EKnightHoloDecor::Ruler, KnightHolo::Col(KnightHolo::Line, .54f));
	UCanvasPanelSlot* Header = Layer(Ruler, 2);
	Header->SetAnchors(FAnchors(Visible.Minimum.X, 0.f, Visible.Maximum.X, 0.f));
	Header->SetOffsets(FMargin(PanelInset, 148.f, PanelInset, 8.f));
	return Panel;
}

FSlateBrush KnightMaintenancePresentation::ReadoutBrush(bool bModal)
{
	return FSlateRoundedBoxBrush(KnightHolo::Col(KnightHolo::Glass, bModal ? .985f : .89f),
		0.f, KnightHolo::Col(KnightHolo::Line, bModal ? .90f : .60f), 1.f);
}

void KnightMaintenancePresentation::ConfigureButton(UCommonButtonBase* Button, bool bSelectable, bool bMainTab)
{
	if (!Button) return;
	UKnightMaintenanceStateExtension::Enable(Button);
	if (bSelectable && (bMainTab || Button->GetName().StartsWith(TEXT("Btn_"))))
		UKnightMaintenanceStateExtension::SetTab(Button);
	if (UFunction* Function = Button->FindFunction(TEXT("ConfigureMaintenanceButton")))
	{
		struct { bool bSelectable; bool bMainTab; } Params{bSelectable, bMainTab};
		Button->ProcessEvent(Function, &Params);
	}
	// Retain the maintenance selection order, input and sounds. The glass owns focus and label styling.
	if (UFunction* Holo = Button->FindFunction(TEXT("ConfigureHoloMenuItem")))
		Button->ProcessEvent(Holo, nullptr);
	const FName Id = Button->GetFName();
	const bool bAction = Id == TEXT("Btn_Execute") || Id == TEXT("Btn_Unequip") || Id == TEXT("Btn_ConfirmOk")
		|| Id == TEXT("Phase7_UpgradeButton") || Id == TEXT("SocketEquipAction") || Id == TEXT("SocketUnequipAction");
	UKnightHoloButtonStyle::Apply(Button, bAction ? UKnightMaintenanceActionStyle::StaticClass() : UKnightMaintenanceControlStyle::StaticClass());
	if (UTextBlock* Label = Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Txt_Label"))))
	{
		if (auto* Styled = Cast<UCommonTextBlock>(Label)) Styled->SetStyle(nullptr);
		Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), bMainTab || bAction ? 19 : 16, bAction ? 110 : bMainTab ? 25 : 0));
		Label->SetColorAndOpacity(Primary);
		// Scale only the caption, never its focus target or shortcut. Equipment rows replace this with columns.
		if (auto* Overlay = Cast<UOverlay>(Label->GetParent()))
		{
			Label->RemoveFromParent();
			auto* Fit = Button->WidgetTree->ConstructWidget<UScaleBox>();
			Fit->SetStretch(EStretch::ScaleToFit);
			Fit->SetStretchDirection(EStretchDirection::DownOnly);
			Fit->SetVisibility(ESlateVisibility::HitTestInvisible);
			Fit->SetContent(Label);
			auto* Slot = Overlay->AddChildToOverlay(Fit);
			Slot->SetHorizontalAlignment(HAlign_Fill);
			Slot->SetVerticalAlignment(VAlign_Fill);
			Slot->SetPadding(FMargin(3.f, 3.f));
		}
	}
}
