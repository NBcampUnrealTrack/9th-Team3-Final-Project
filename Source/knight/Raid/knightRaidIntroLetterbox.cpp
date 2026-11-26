#include "Raid/knightRaidIntroLetterbox.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Input/KnightMenuHints.h"

TSharedRef<SWidget> UknightRaidIntroLetterbox::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		auto* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
		WidgetTree->RootWidget = Canvas;
		auto AddBar = [&](float Y)
		{
			auto* Bar = WidgetTree->ConstructWidget<UBorder>();
			Bar->SetBrushColor(FLinearColor::Black);
			auto* CanvasSlot = Canvas->AddChildToCanvas(Bar);
			CanvasSlot->SetAnchors(FAnchors(0, Y, 1, Y));
			CanvasSlot->SetAlignment(FVector2D(0, Y));
			CanvasSlot->SetOffsets(FMargin(0));
			return CanvasSlot;
		};
		Top = AddBar(0);
		Bottom = AddBar(1);

		Prompt = WidgetTree->ConstructWidget<UBorder>();
		Prompt->SetBrushColor(FLinearColor(0, 0, 0, .7f));
		Prompt->SetPadding(FMargin(12, 7));
		Prompt->SetVisibility(ESlateVisibility::Collapsed);
		auto* CanvasSlot = Canvas->AddChildToCanvas(Prompt);
		CanvasSlot->SetAnchors(FAnchors(1, 1));
		CanvasSlot->SetAlignment(FVector2D(1, 1));
		CanvasSlot->SetPosition(FVector2D(-26, -25));
		CanvasSlot->SetAutoSize(true);
		auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		Prompt->SetContent(Column);
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Column->AddChildToVerticalBox(Row);
		auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr,
			TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR")), 18, TEXT("Regular")));
		Label->SetText(NSLOCTEXT("KnightRaidIntroLetterbox", "SkipHint", "길게 눌러 건너뛰기"));
		KnightMenuHints::Fill(*this, *Row, {{{KnightMenuHints::Pause}, FText::GetEmpty()}}, Label);
		Progress = WidgetTree->ConstructWidget<UProgressBar>();
		FProgressBarStyle Style = Progress->GetWidgetStyle();
		Style.BackgroundImage.SetImageSize(FVector2D(1, 3));
		Style.FillImage.SetImageSize(FVector2D(1, 3));
		Progress->SetWidgetStyle(Style);
		Progress->SetFillColorAndOpacity(FLinearColor(1, .55f, .16f));
		Column->AddChildToVerticalBox(Progress)->SetPadding(FMargin(0, 4, 0, 0));
	}
	return Super::RebuildWidget();
}

void UknightRaidIntroLetterbox::NativeTick(const FGeometry& Geometry, float Delta)
{
	Super::NativeTick(Geometry, Delta);
	const FVector2D Size = Geometry.GetLocalSize();
	const float Height = FMath::Max(0.f, float(Size.Y - Size.X / 2.39f) * .5f) * FMath::Clamp(Amount, 0.f, 1.f);
	if (Top && Bottom && Top->GetOffsets().Bottom != Height)
	{
		Top->SetOffsets(FMargin(0, 0, 0, Height));
		Bottom->SetOffsets(FMargin(0, 0, 0, Height));
	}
}

void UknightRaidIntroLetterbox::SetSkipProgress(float Value)
{
	if (!Prompt || !Progress) return;
	Prompt->SetVisibility(Value < 0 ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	Progress->SetPercent(FMath::Max(0.f, Value));
}
