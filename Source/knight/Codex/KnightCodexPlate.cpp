#include "Codex/KnightCodexWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "KnightCodex"

namespace
{
	struct FPlate
	{
		FName Texture;
		FText Detail;
		// Rectangles in the original 1536 x 1024 dossier. A clean vertical strip inside each
		// label band supplies its background without covering any drawing or frame rules.
		FIntRect Captions[3];
		int32 CleanStripX[3];
	};
	const FPlate* FindPlate(const UTexture2D& Texture)
	{
		static const FPlate Plates[] = {
			{ TEXT("Janyeol2"), LOCTEXT("PortraitBack", "등판"),
				{{48, 48, 361, 110}, {1175, 148, 1286, 181}, {1175, 452, 1286, 482}}, {348, 1235, 1240} },
			{ TEXT("janhyang3"), LOCTEXT("PortraitTail", "꼬리"),
				{{56, 34, 342, 88}, {1189, 120, 1310, 155}, {1189, 477, 1310, 511}}, {347, 1251, 1251} },
			{ TEXT("heukgwan1"), LOCTEXT("PortraitWing", "날개"),
				{{46, 28, 350, 79}, {1200, 120, 1268, 145}, {1200, 408, 1268, 434}}, {356, 1257, 1257} },
		};
		for (const FPlate& Plate : Plates)
			if (Plate.Texture == Texture.GetFName()) return &Plate;
		return nullptr;
	}
}

void UKnightCodexWidget::BuildPortraitLabels()
{
	UScaleBox* Fit = Image_Portrait ? Cast<UScaleBox>(Image_Portrait->GetParent()) : nullptr;
	if (!Fit) return;
	Image_Portrait->RemoveFromParent();
	UOverlay* Art = WidgetTree->ConstructWidget<UOverlay>();
	Fit->AddChild(Art);
	Art->AddChildToOverlay(Image_Portrait);
	PortraitLabels = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("PortraitLabels"));
	UOverlaySlot* LabelsSlot = Art->AddChildToOverlay(PortraitLabels);
	LabelsSlot->SetHorizontalAlignment(HAlign_Fill);
	LabelsSlot->SetVerticalAlignment(VAlign_Fill);
	PortraitLabels->SetVisibility(ESlateVisibility::Collapsed);
	const FName Names[] = {TEXT("PortraitTitle"), TEXT("PortraitHead"), TEXT("PortraitDetail")};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
	{
		UBorder* Patch = WidgetTree->ConstructWidget<UBorder>();
		Patch->SetPadding(FMargin(0));
		Patch->SetHorizontalAlignment(HAlign_Left);
		Patch->SetVerticalAlignment(VAlign_Center);
		UScaleBox* TextFit = WidgetTree->ConstructWidget<UScaleBox>();
		TextFit->SetStretch(EStretch::ScaleToFit);
		TextFit->SetStretchDirection(EStretchDirection::DownOnly);
		Patch->AddChild(TextFit);
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Names[Index]);
		KnightCodexPresentation::TextStyle(Label, Index == 0 ? 34 : 16, true);
		Label->SetAutoWrapText(false);
		Label->SetColorAndOpacity(FLinearColor::FromSRGBColor(FColor(141, 209, 249)));
		TextFit->AddChild(Label);
		PortraitLabels->AddChildToCanvas(Patch);
	}
}

void UKnightCodexWidget::RefreshPortraitLabels()
{
	if (!PortraitLabels) return;
	UTexture2D* Texture = Cast<UTexture2D>(Image_Portrait->GetBrush().GetResourceObject());
	const FPlate* Plate = Texture ? FindPlate(*Texture) : nullptr;
	const FText Head = LOCTEXT("PortraitHead", "머리");
	// The display string follows both the editor's game-language preview and Standalone settings.
	// Korean uses the original inked labels; unlabelled illustrations never need an overlay.
	if (!Plate || Head.ToString() == TEXT("머리"))
	{
		PortraitLabels->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const FText Captions[] = {Text_BossName->GetText(), Head, Plate->Detail};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Captions); ++Index)
	{
		const FIntRect& Bounds = Plate->Captions[Index];
		UBorder* Patch = CastChecked<UBorder>(PortraitLabels->GetChildAt(Index));
		UCanvasPanelSlot* Position = CastChecked<UCanvasPanelSlot>(Patch->Slot);
		Position->SetPosition(FVector2D(Bounds.Min));
		Position->SetSize(FVector2D(Bounds.Size()));
		const int32 SampleX = Plate->CleanStripX[Index];
		FSlateBrush Brush;
		Brush.SetResourceObject(Texture);
		Brush.SetUVRegion(FBox2D(FVector2D(SampleX / 1536., Bounds.Min.Y / 1024.),
			FVector2D((SampleX + 3) / 1536., Bounds.Max.Y / 1024.)));
		Patch->SetBrush(Brush);
		UScaleBox* TextFit = CastChecked<UScaleBox>(Patch->GetContent());
		CastChecked<UTextBlock>(TextFit->GetContent())->SetText(Captions[Index]);
	}
	PortraitLabels->SetVisibility(ESlateVisibility::HitTestInvisible);
}

#undef LOCTEXT_NAMESPACE
