#include "KnightSaveSlotCard.h"

#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"

#define LOCTEXT_NAMESPACE "KnightSaveSlotCard"

namespace
{
	FText FormatPlayTime(float Seconds)
	{
		const int64 Whole = FMath::Max<int64>(0, FMath::FloorToInt64(Seconds));
		return FText::FromString(FString::Printf(TEXT("%02lld:%02lld:%02lld"), Whole / 3600, (Whole / 60) % 60, Whole % 60));
	}

	void SetTextIf(UTextBlock* Text, const FText& Value)
	{
		if (Text)
		{
			Text->SetText(Value);
		}
	}

	void ShowIf(UWidget* Widget, bool bShow)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}
}

void UKnightSaveSlotCard::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Button_Continue) Button_Continue->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleContinueClicked);
	if (auto* Canvas = Cast<UCanvasPanel>(WidgetTree->FindWidget(TEXT("Canvas_Card"))))
	{
		Button_Delete = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Button_Delete"));
		FButtonStyle DeleteStyle = Button_Continue ? Button_Continue->GetStyle() : FButtonStyle();
		DeleteStyle.SetNormalPadding(FMargin(6.f, 2.f)); DeleteStyle.SetPressedPadding(FMargin(6.f, 2.f));
		Button_Delete->SetStyle(DeleteStyle);
		auto* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Txt_Delete"));
		Label->SetText(LOCTEXT("Delete", "삭제"));
		FSlateFontInfo Font = Txt_SlotCaption ? Txt_SlotCaption->GetFont() : Label->GetFont(); Font.Size = 16;
		Label->SetFont(Font); Label->SetColorAndOpacity(FLinearColor(.76f, .70f, .65f)); Label->SetJustification(ETextJustify::Center);
		Button_Delete->AddChild(Label);
		auto* Cell = Canvas->AddChildToCanvas(Button_Delete);
		Cell->SetAnchors(FAnchors(1.f, 0.f)); Cell->SetAlignment(FVector2D(1.f, 0.f));
		Cell->SetPosition(FVector2D(-32.f, 86.f)); Cell->SetSize(FVector2D(76.f, 30.f)); Cell->SetZOrder(20);
		Button_Delete->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleDeleteClicked);
		SetNavigationRuleExplicit(EUINavigation::Down, Button_Delete);
		Button_Delete->SetNavigationRuleExplicit(EUINavigation::Up, this);
	}
	Refresh();
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::NativePreConstruct()
{
	Super::NativePreConstruct();
	// Designer preview shows the empty state.
	Refresh();
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::SetSlotView(const FKnightSaveSlotView& InView)
{
	View = InView;
	Refresh();
}

FText UKnightSaveSlotCard::FormatSlotCaption(int32 SlotNumber)
{
	FNumberFormattingOptions Options;
	Options.SetMinimumIntegralDigits(2);
	return FText::Format(LOCTEXT("SlotCaption", "슬롯 {0}"), FText::AsNumber(SlotNumber, &Options)).ToUpper();
}

void UKnightSaveSlotCard::Refresh()
{
	SetTextIf(Txt_SlotName, FText::Format(LOCTEXT("SlotName", "저장 {0}"), FText::AsNumber(View.SlotNumber)));
	SetTextIf(Txt_SlotCaption, FormatSlotCaption(View.SlotNumber));

	const bool bReady = View.State == EKnightSaveSlotState::Ready;
	ShowIf(Panel_Filled, bReady);
	ShowIf(Panel_Empty, !bReady);
	ShowIf(Panel_Active, bReady && View.bActive);
	ShowIf(Txt_SlotName, bReady);
	ShowIf(Txt_EmptyPlus, View.State == EKnightSaveSlotState::Empty);
	// The footer is a real button; it shares the card's one existing activation path.
	if (Button_Continue) Button_Continue->SetVisibility(bReady ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Button_Delete) Button_Delete->SetVisibility(View.State != EKnightSaveSlotState::Empty ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);

	if (bReady)
	{
		SetTextIf(Txt_PlayTime, FormatPlayTime(View.PlayTimeSeconds));
		SetTextIf(Txt_LastPlayed, View.LastPlayed > FDateTime::MinValue()
			? FText::FromString(View.LastPlayed.ToString(TEXT("%Y-%m-%d  %H:%M")))
			: LOCTEXT("UnknownTime", "-"));
		SetTextIf(Txt_ClearedStages, FText::Format(LOCTEXT("ClearedStages", "{0}곳"), FText::AsNumber(View.ClearedStages)));
		SetTextIf(Txt_TotalClears, FText::Format(LOCTEXT("TotalClears", "{0}회"), FText::AsNumber(View.TotalClears)));
	}
	else if (View.State == EKnightSaveSlotState::Unreadable)
	{
		SetTextIf(Txt_EmptyTitle, LOCTEXT("ErrorTitle", "저장 파일 오류"));
		SetTextIf(Txt_EmptyBody, LOCTEXT("ErrorBody", "파일을 읽을 수 없습니다.\n원본은 그대로 보존됩니다."));
	}
	else
	{
		SetTextIf(Txt_EmptyTitle, LOCTEXT("EmptyTitle", "빈 슬롯"));
		SetTextIf(Txt_EmptyBody, LOCTEXT("NewGame", "새 게임 시작"));
	}
}

void UKnightSaveSlotCard::NativeOnHovered()
{
	Super::NativeOnHovered();
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	bPressedVisual = false;
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::HandleFocusReceived()
{
	Super::HandleFocusReceived();
	bFocused = true;
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::HandleFocusLost()
{
	Super::HandleFocusLost();
	bFocused = false;
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::RefreshFocusVisual()
{
	ShowIf(Img_FocusFrame, bFocused || IsHovered());
	ShowIf(Img_SelectedTop, bCardSelected);
	ShowIf(Img_SelectedMark, bCardSelected);
	if (Img_Background)
	{
		// Tint multiplies the authored charcoal brush; opacity stays translucent.
		const float Brightness = bPressedVisual ? .68f : (IsHovered() || bFocused ? 1.22f : 1.f);
		Img_Background->SetColorAndOpacity(FLinearColor(Brightness, Brightness, Brightness, 1.f));
	}
}

void UKnightSaveSlotCard::SetCardSelected(bool bInSelected)
{
	bCardSelected = bInSelected;
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::ResetInputVisual()
{
	bFocused = false;
	bPressedVisual = false;
	RefreshFocusVisual();
}

void UKnightSaveSlotCard::NativeOnPressed()
{
	Super::NativeOnPressed(); bPressedVisual = true; RefreshFocusVisual();
}

void UKnightSaveSlotCard::NativeOnReleased()
{
	Super::NativeOnReleased(); bPressedVisual = false; RefreshFocusVisual();
}

void UKnightSaveSlotCard::NativeDestruct()
{
	ResetInputVisual(); Super::NativeDestruct();
}

void UKnightSaveSlotCard::HandleContinueClicked()
{
	if (GetIsEnabled() && View.State == EKnightSaveSlotState::Ready) HandleButtonClicked();
}

void UKnightSaveSlotCard::HandleDeleteClicked()
{
	if (GetIsEnabled() && View.State != EKnightSaveSlotState::Empty) OnDeleteRequested.ExecuteIfBound();
}

#undef LOCTEXT_NAMESPACE
