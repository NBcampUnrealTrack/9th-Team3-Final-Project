#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Menu/UI/KnightButtonFillExtension.h"
#include "Blueprint/WidgetTree.h"
#include "Menu/UI/KnightMaintenanceProjection.h"
#include "Menu/UI/KnightMaintenanceEntryWidget.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/ContentWidget.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"

namespace
{
	constexpr float HoverHighlight = .34f;
	constexpr float NavigationHighlight = .78f;
	constexpr float SelectedFrameHighlight = .65f;
	constexpr float HighlightSpeed = 12.f;
	constexpr float ResultFlashDuration = .55f;
	constexpr float MinimumPressTime = .065f;
	constexpr float PressDistance = 1.5f;
}

void UKnightMaintenanceStateExtension::Enable(UCommonButtonBase* Button)
{
	if (!Button) return;
	UKnightButtonFillExtension::SetEnabled(Button, false);
	Button->GetOrAddExtension<UKnightMaintenanceStateExtension>().EnsureLayers();
}

void UKnightMaintenanceStateExtension::SetEquipped(UCommonButtonBase* Button, bool bInEquipped)
{
	Enable(Button);
	if (Button) Button->GetOrAddExtension<UKnightMaintenanceStateExtension>().bEquipped = bInEquipped;
}

void UKnightMaintenanceStateExtension::SetTab(UCommonButtonBase* Button)
{
	if (!Button) return;
	auto& State = Button->GetOrAddExtension<UKnightMaintenanceStateExtension>();
	State.bTab = true;
}

void UKnightMaintenanceStateExtension::SetFrameSelection(UCommonButtonBase* Button, bool bEnabled)
{
	Enable(Button);
	if (Button) Button->GetOrAddExtension<UKnightMaintenanceStateExtension>().bFrameSelection = bEnabled;
}

void UKnightMaintenanceStateExtension::NavigationFocus(UCommonButtonBase* Button)
{
	for (UWidget* Parent = Button ? Button->GetParent() : nullptr; Parent; Parent = Parent->GetParent())
		if (UKnightMaintenanceWidget* Screen = Parent->GetTypedOuter<UKnightMaintenanceWidget>())
		{
			Screen->NotifyNavigationInput();
			break;
		}
}

void UKnightMaintenanceStateExtension::SetCraftLocked(UCommonButtonBase* Button, bool bLocked)
{
	Enable(Button);
	if (Button)
		if (UImage* Shade = Button->GetOrAddExtension<UKnightMaintenanceStateExtension>().CraftLockShade)
			Shade->SetVisibility(bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UKnightMaintenanceStateExtension::SetAdditionalPressContent(UCommonButtonBase* Button, UWidget* Content)
{
	Enable(Button);
	if (Button) Button->GetOrAddExtension<UKnightMaintenanceStateExtension>().AdditionalPressContent = Content;
}

void UKnightMaintenanceStateExtension::PulsePress(UCommonButtonBase* Button)
{
	if (Button)
		if (UKnightMaintenanceStateExtension* Extension = Button->GetExtension<UKnightMaintenanceStateExtension>())
			Extension->BeginPress();
}

void UKnightMaintenanceStateExtension::PulseResultFrame(UCommonButtonBase* Button)
{
	if (Button)
		if (UKnightMaintenanceStateExtension* Extension = Button->GetExtension<UKnightMaintenanceStateExtension>())
		{
			Extension->ResultTimeLeft = ResultFlashDuration;
		}
}

void UKnightMaintenanceStateExtension::Construct()
{
	Super::Construct();
	EnsureLayers();
	if (UCommonButtonBase* Button = Cast<UCommonButtonBase>(GetUserWidget()))
	{
		Button->OnPressed().RemoveAll(this);
		Button->OnPressed().AddUObject(this, &ThisClass::BeginPress);
	}
}

void UKnightMaintenanceStateExtension::BeginPress()
{
	PressTimeLeft = MinimumPressTime;
}

void UKnightMaintenanceStateExtension::EnsureLayers()
{
	if (SelectionEdge) return;
	UUserWidget* Button = GetUserWidget();
	UWidgetTree* Tree = Button ? Button->WidgetTree : nullptr;
	UContentWidget* Root = Tree ? Cast<UContentWidget>(Tree->RootWidget) : nullptr;
	UWidget* Content = Root ? Root->GetContent() : nullptr;
	if (!Content) return;
	const UButtonSlot* OriginalSlot = Cast<UButtonSlot>(Content->Slot);
	const FMargin OriginalPadding = OriginalSlot ? OriginalSlot->GetPadding() : FMargin(0.f);
	PressSurface = Tree->ConstructWidget<UOverlay>();
	Root->SetContent(PressSurface);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(PressSurface->Slot))
	{
		ButtonSlot->SetHorizontalAlignment(HAlign_Fill);
		ButtonSlot->SetVerticalAlignment(VAlign_Fill);
		ButtonSlot->SetPadding(OriginalPadding);
	}
	if (Button->IsA<UKnightMaintenanceEntryWidget>())
	{
		auto* Inlay = Tree->ConstructWidget<UKnightMaintenanceProjection>();
		Inlay->SetListEntry(CastChecked<UCommonButtonBase>(Button));
		UOverlaySlot* Slot = PressSurface->AddChildToOverlay(Inlay);
		Slot->SetHorizontalAlignment(HAlign_Fill);
		Slot->SetVerticalAlignment(VAlign_Fill);
	}
	// Behind the label, so the light never tints the text. Tick stretches it over the style's padding to the cell edge.
	TabLight = UKnightHoloDecor::Make(Tree, EKnightHoloDecor::TabLight, KnightHolo::Col(KnightHolo::Accent, .95f));
	TabLight->Edit().Fill = KnightHolo::Col(KnightHolo::Accent, .24f);
	TabLight->SetVisibility(ESlateVisibility::Hidden);
	if (UOverlaySlot* LightSlot = PressSurface->AddChildToOverlay(TabLight))
	{
		LightSlot->SetHorizontalAlignment(HAlign_Fill);
		LightSlot->SetVerticalAlignment(VAlign_Fill);
	}
	UOverlaySlot* ContentSlot = PressSurface->AddChildToOverlay(Content);
	ContentSlot->SetHorizontalAlignment(HAlign_Fill);
	ContentSlot->SetVerticalAlignment(VAlign_Fill);
	// Adorners contribute zero desired size. Existing content alone determines row
	// dimensions; a short label never collapses the indicator to the text's bounds.
	USizeBox* AdornerFrame = Tree->ConstructWidget<USizeBox>();
	AdornerFrame->SetWidthOverride(0.f); AdornerFrame->SetHeightOverride(0.f);
	AdornerFrame->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* AdornerSlot = PressSurface->AddChildToOverlay(AdornerFrame);
	AdornerSlot->SetHorizontalAlignment(HAlign_Fill); AdornerSlot->SetVerticalAlignment(VAlign_Fill);
	UCanvasPanel* Adorners = Tree->ConstructWidget<UCanvasPanel>();
	AdornerFrame->SetContent(Adorners);
	// Row-local visual only: the row remains selectable and its selection edge stays above the shade.
	CraftLockShade = Tree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("CraftLockShade"));
	// Rounded-box fills keep anti-aliased edges when the panel projection tilts the row.
	CraftLockShade->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, 0.f, FLinearColor::Transparent, 0.f));
	CraftLockShade->SetColorAndOpacity(KnightHolo::Col(KnightHolo::Glass, .38f));
	CraftLockShade->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* ShadeSlot = Adorners->AddChildToCanvas(CraftLockShade);
	ShadeSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	ShadeSlot->SetOffsets(FMargin(0.f));
	// Selection, keyboard focus and a successful action use the same non-interactive frame.
	const auto AddFrame = [Adorners, Tree](EKnightHoloDecor Mode, float Inset)
	{
		UKnightHoloDecor* Decor = UKnightHoloDecor::Make(Tree, Mode, FLinearColor::Transparent);
		UCanvasPanelSlot* Cell = Adorners->AddChildToCanvas(Decor);
		Cell->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		Cell->SetOffsets(FMargin(Inset));
		Decor->SetVisibility(ESlateVisibility::Hidden);
		return Decor;
	};
	FocusFrame = AddFrame(EKnightHoloDecor::Box, 1.f);
	FocusCorners = AddFrame(EKnightHoloDecor::Brackets, 3.f);
	FocusCorners->SetColors(KnightMaintenancePresentation::Highlight);
	SelectionEdge = Tree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MaintenanceSelectionEdge"));
	FSlateBrush Edge = FSlateRoundedBoxBrush(FLinearColor::White, 0.f, FLinearColor::Transparent, 0.f, FVector2D(3.f, 1.f));
	SelectionEdge->SetBrush(Edge);
	SelectionEdge->SetColorAndOpacity(KnightMaintenancePresentation::Accent);
	UCanvasPanelSlot* EdgeSlot = Adorners->AddChildToCanvas(SelectionEdge);
	EdgeSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 1.f));
	EdgeSlot->SetOffsets(FMargin(0.f, 8.f, 3.f, 8.f));
	SelectionEdge->SetVisibility(ESlateVisibility::Hidden);
	// Overlay-only badge: no changing row width, text alignment or hit region.
	EquippedLabel = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MaintenanceEquippedLabel"));
	EquippedLabel->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 12));
	EquippedLabel->SetText(NSLOCTEXT("KnightMaintenance", "ActuallyEquipped", "장착 중"));
	EquippedLabel->SetColorAndOpacity(KnightMaintenancePresentation::Accent);
	UCanvasPanelSlot* BadgeSlot = Adorners->AddChildToCanvas(EquippedLabel);
	BadgeSlot->SetAnchors(FAnchors(1.f, 0.f));
	BadgeSlot->SetAlignment(FVector2D(1.f, 0.f));
	BadgeSlot->SetPosition(FVector2D(-6.f, 0.f));
	BadgeSlot->SetAutoSize(true);
	EquippedLabel->SetVisibility(ESlateVisibility::Hidden);
}

void UKnightMaintenanceStateExtension::Tick(const FGeometry& Geometry, float DeltaTime)
{
	EnsureLayers();
	UCommonButtonBase* Button = Cast<UCommonButtonBase>(GetUserWidget());
	if (!Button || !SelectionEdge) return;
	const UKnightMaintenanceWidget* Screen = nullptr;
	for (UWidget* Parent = Button->GetParent(); Parent && !Screen; Parent = Parent->GetParent())
		Screen = Parent->GetTypedOuter<UKnightMaintenanceWidget>();
	const bool bNavigation = !Screen || Screen->UsesNavigationFeedback();
	const bool bInteractive = Button->GetIsEnabled() && Button->IsInteractionEnabled() && !Button->GetLocked();
	const bool bFeedbackActive = bInteractive && (!Screen || !Screen->IsTransitionActive());
	const bool bFocus = bNavigation && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants());
	const bool bHot = bFeedbackActive && (bFocus || Button->IsHovered());
	const bool bSelected = Button->GetSelected() && Button->GetIsEnabled();
	SelectionEdge->SetVisibility(bSelected && !bFrameSelection && !bTab ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	if (TabLight)
	{
		TabLight->SetVisibility(bTab && bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		if (bTab)
			if (UOverlaySlot* LightSlot = Cast<UOverlaySlot>(TabLight->Slot))
			{
				const UCommonButtonStyle* const ButtonStyle = Button->GetStyleCDO();
				const FMargin Edge = ButtonStyle ? ButtonStyle->ButtonPadding * -1.f : FMargin(0.f);
				if (LightSlot->GetPadding() != Edge) LightSlot->SetPadding(Edge);
			}
	}
	EquippedLabel->SetVisibility(bEquipped ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	const float ResultStrength = FMath::Square(ResultTimeLeft / ResultFlashDuration);
	ResultTimeLeft = FMath::Max(0.f, ResultTimeLeft - DeltaTime);
	const float Target = bHot ? (bFocus ? NavigationHighlight : HoverHighlight) : 0.f;
	FrameHighlight = FMath::FInterpConstantTo(FrameHighlight,
		FMath::Max(Target, bSelected ? SelectedFrameHighlight : 0.f), DeltaTime, HighlightSpeed);
	const float Brightness = FMath::Lerp(FrameHighlight, 1.f, ResultStrength);
	if (bTab && bSelected && TabLight) TabLight->SetRenderOpacity(FMath::Min(1.f, FrameHighlight / SelectedFrameHighlight));
	FocusFrame->SetVisibility(Brightness > 0.f && !bTab ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	if (Brightness > 0.f && FocusFrame->Edit().Color.A != Brightness)
	{
		FocusFrame->SetColors(KnightHolo::Col(KnightHolo::Accent, Brightness),
			KnightHolo::Col(KnightHolo::Accent, Brightness * .065f + ResultStrength * .10f));
	}
	FocusCorners->SetVisibility(bFocus && bFeedbackActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	const bool bPressed = bFeedbackActive && (Button->IsPressed() || PressTimeLeft > 0.f);
	PressTimeLeft = bFeedbackActive ? FMath::Max(0.f, PressTimeLeft - DeltaTime) : 0.f;
	const float NewOffset = FMath::FInterpConstantTo(PressOffset, bPressed ? PressDistance : 0.f, DeltaTime, 42.f);
	if (NewOffset != PressOffset)
	{
		PressOffset = NewOffset;
		PressSurface->SetRenderTranslation(FVector2D(0.f, PressOffset));
		if (UWidget* Content = AdditionalPressContent.Get()) Content->SetRenderTranslation(FVector2D(0.f, PressOffset));
	}
	const bool bBrightLabel = bHot || bSelected;
	const FLinearColor Color = !bInteractive ? KnightMaintenancePresentation::Muted
		: bBrightLabel ? KnightMaintenancePresentation::Highlight : KnightMaintenancePresentation::Primary;
	for (const TCHAR* Name : { TEXT("Txt_Label"), TEXT("Txt_Name") })
		if (UTextBlock* Text = Cast<UTextBlock>(Button->GetWidgetFromName(Name)))
		{
			if (Text->GetColorAndOpacity() != FSlateColor(Color)) Text->SetColorAndOpacity(Color);
		}
	if (UImage* Icon = Cast<UImage>(Button->GetWidgetFromName(TEXT("Img_Icon"))))
		Icon->SetColorAndOpacity(FLinearColor(bBrightLabel ? 1.f : .82f, bBrightLabel ? 1.f : .82f, bBrightLabel ? 1.f : .82f, bInteractive ? 1.f : .75f));
}
