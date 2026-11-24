#include "Menu/UI/KnightMaintenanceStateExtension.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Menu/UI/KnightButtonFillExtension.h"
#include "Blueprint/WidgetTree.h"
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
#include "Materials/MaterialInstanceDynamic.h"
#include "Styling/CoreStyle.h"

namespace
{
	constexpr float HoverHighlight = .34f;
	constexpr float NavigationHighlight = .78f;
	// SetFrameSelection을 켠 버튼이 선택됐을 때의 테두리 밝기. 재질이 테두리 주황 부분에 (1 + 이 값)을 곱하므로
	// 1보다 커도 된다. 테두리 선이 가늘어서 키보드 선택(NavigationHighlight)보다 훨씬 커야 눈에 띈다.
	constexpr float SelectedFrameHighlight = 6.f;
	constexpr float HighlightSpeed = 12.f;
	constexpr float ResultFlashDuration = .55f;
	constexpr float MinimumPressTime = .065f;
	constexpr float PressDistance = 1.5f;
	const FName FrameHighlightParameter(TEXT("FrameHighlight"));
	const FName FrameTintParameter(TEXT("FrameTint"));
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
			if (UMaterialInstanceDynamic* Frame = Button->GetSingleMaterialStyleMID())
				Frame->SetScalarParameterValue(FrameHighlightParameter, 1.f);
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
	CraftLockShade->SetBrush(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	CraftLockShade->SetColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, .45f));
	CraftLockShade->SetVisibility(ESlateVisibility::Collapsed);
	UCanvasPanelSlot* ShadeSlot = Adorners->AddChildToCanvas(CraftLockShade);
	ShadeSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	ShadeSlot->SetOffsets(FMargin(0.f));
	SelectionEdge = Tree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MaintenanceSelectionEdge"));
	FSlateBrush Edge = *FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	Edge.ImageSize = FVector2D(3.f, 1.f);
	SelectionEdge->SetBrush(Edge);
	SelectionEdge->SetColorAndOpacity(KnightMaintenancePresentation::Accent);
	UCanvasPanelSlot* EdgeSlot = Adorners->AddChildToCanvas(SelectionEdge);
	EdgeSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 1.f));
	EdgeSlot->SetOffsets(FMargin(0.f, 8.f, 3.f, 8.f));
	SelectionEdge->SetVisibility(ESlateVisibility::Hidden);
	// Overlay-only badge: no changing row width, text alignment or hit region.
	EquippedLabel = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MaintenanceEquippedLabel"));
	if (UTextBlock* Name = Cast<UTextBlock>(Tree->FindWidget(TEXT("Txt_Label"))))
	{
		FSlateFontInfo Font = Name->GetFont(); Font.Size = 12; EquippedLabel->SetFont(Font);
	}
	else if (UTextBlock* ItemName = Cast<UTextBlock>(Tree->FindWidget(TEXT("Txt_Name"))))
	{
		FSlateFontInfo Font = ItemName->GetFont(); Font.Size = 12; EquippedLabel->SetFont(Font);
	}
	EquippedLabel->SetText(NSLOCTEXT("KnightMaintenance", "ActuallyEquipped", "장착 중"));
	EquippedLabel->SetColorAndOpacity(FLinearColor(FColor(187, 207, 199)));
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
	UMaterialInstanceDynamic* Frame = Button->GetSingleMaterialStyleMID();
	// 테두리 선택 표시를 켠 버튼은 선택 상태를 막대 대신 테두리 밝기로 보여 준다.
	const bool bFrameSelected = bFrameSelection && Frame && Button->GetSelected() && Button->GetIsEnabled();
	SelectionEdge->SetVisibility(Button->GetSelected() && !(bFrameSelection && Frame) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	EquippedLabel->SetVisibility(bEquipped ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	const float ResultStrength = FMath::Square(ResultTimeLeft / ResultFlashDuration);
	ResultTimeLeft = FMath::Max(0.f, ResultTimeLeft - DeltaTime);
	if (Frame)
	{
		// Focus wins when the pointer is also over this button. Both use the same frame material.
		const float Target = bFrameSelected ? SelectedFrameHighlight : !bHot ? 0.f : bFocus ? NavigationHighlight : HoverHighlight;
		FrameHighlight = bFeedbackActive || bFrameSelected ? FMath::FInterpConstantTo(FrameHighlight, Target, DeltaTime, HighlightSpeed) : 0.f;
		// 결과 깜빡임은 1.0까지 밝히되, 이미 더 밝은(선택된) 테두리를 어둡게 하지는 않는다.
		Frame->SetScalarParameterValue(FrameHighlightParameter, FMath::Lerp(FrameHighlight, FMath::Max(FrameHighlight, 1.f), ResultStrength));
		const UCommonButtonStyle* Style = Button->GetStyleCDO();
		FSlateBrush StateBrush;
		if (!Button->GetIsEnabled()) Style->GetDisabledBrush(StateBrush);
		else if (Button->IsPressed() && bInteractive)
		{
			if (Button->GetSelected()) Style->GetSelectedPressedBrush(StateBrush);
			else Style->GetNormalPressedBrush(StateBrush);
		}
		else if (Button->GetSelected()) Style->GetSelectedBaseBrush(StateBrush);
		else Style->GetNormalBaseBrush(StateBrush);
		Frame->SetVectorParameterValue(FrameTintParameter, StateBrush.TintColor.GetSpecifiedColor());
	}
	const bool bPressed = bFeedbackActive && (Button->IsPressed() || PressTimeLeft > 0.f);
	PressTimeLeft = bFeedbackActive ? FMath::Max(0.f, PressTimeLeft - DeltaTime) : 0.f;
	const float NewOffset = FMath::FInterpConstantTo(PressOffset, bPressed ? PressDistance : 0.f, DeltaTime, 42.f);
	if (NewOffset != PressOffset)
	{
		PressOffset = NewOffset;
		PressSurface->SetRenderTranslation(FVector2D(0.f, PressOffset));
		if (UWidget* Content = AdditionalPressContent.Get()) Content->SetRenderTranslation(FVector2D(0.f, PressOffset));
	}
	// Text-only styles still indicate focus through their label. Framed styles change only the frame.
	const bool bBrightLabel = bHot && !Frame;
	const FLinearColor Color(FColor(!bInteractive ? 153 : bBrightLabel ? 244 : 205,
		!bInteractive ? 155 : bBrightLabel ? 244 : 207, !bInteractive ? 158 : bBrightLabel ? 242 : 210));
	for (const TCHAR* Name : { TEXT("Txt_Label"), TEXT("Txt_Name") })
		if (UTextBlock* Text = Cast<UTextBlock>(Button->GetWidgetFromName(Name)))
		{
			if (UCommonTextBlock* Styled = Cast<UCommonTextBlock>(Text)) Styled->SetStyle(nullptr);
			Text->SetColorAndOpacity(Color);
		}
	if (UImage* Icon = Cast<UImage>(Button->GetWidgetFromName(TEXT("Img_Icon"))))
		Icon->SetColorAndOpacity(FLinearColor(bBrightLabel ? 1.f : .82f, bBrightLabel ? 1.f : .82f, bBrightLabel ? 1.f : .82f, bInteractive ? 1.f : .75f));
}
