#include "knightGalleryLabelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

void UknightGalleryLabelWidget::Setup(int32 InLineCount, UObject* InFont, int32 InTitleSize, int32 InLineSize)
{
	LineCount = FMath::Max(1, InLineCount);
	Font = InFont;
	TitleSize = InTitleSize;
	LineSize = InLineSize;
}

TSharedRef<SWidget> UknightGalleryLabelWidget::RebuildWidget()
{
	// 위젯 에셋이 없으니 처음 그릴 때 글자 줄을 코드로 만든다: 반투명 검은 판 + 세로 줄.
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UBorder* const Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Panel"));
		Panel->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.55f));
		Panel->SetPadding(FMargin(14.f, 8.f));
		UVerticalBox* const Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
		Panel->SetContent(Box);
		TextLines.Reset();
		for (int32 Index = 0; Index < LineCount; ++Index)
		{
			UTextBlock* const Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			FSlateFontInfo FontInfo = Text->GetFont();
			if (Font)
			{
				FontInfo.FontObject = Font;
			}
			FontInfo.Size = Index == 0 ? TitleSize : LineSize;
			Text->SetFont(FontInfo);
			Text->SetColorAndOpacity(FSlateColor(Index == 0 ? FLinearColor::White : FLinearColor(0.85f, 0.85f, 0.85f)));
			Text->SetAutoWrapText(true);
			Text->SetWrapTextAt(620.f);
			if (UVerticalBoxSlot* const BoxSlot = Box->AddChildToVerticalBox(Text))
			{
				BoxSlot->SetHorizontalAlignment(HAlign_Center);
			}
			TextLines.Add(Text);
		}
		WidgetTree->RootWidget = Panel;
	}
	return Super::RebuildWidget();
}

void UknightGalleryLabelWidget::SetLines(const TArray<FString>& Lines, const FLinearColor& TitleColor)
{
	for (int32 Index = 0; Index < TextLines.Num(); ++Index)
	{
		if (UTextBlock* const Text = TextLines[Index])
		{
			Text->SetText(FText::FromString(Lines.IsValidIndex(Index) ? Lines[Index] : FString()));
			if (Index == 0)
			{
				Text->SetColorAndOpacity(FSlateColor(TitleColor));
			}
		}
	}
}
