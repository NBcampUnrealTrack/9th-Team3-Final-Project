#include "Input/KnightMenuHints.h"
#include "Input/knightInputGlyph.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/OverlaySlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"

namespace KnightMenuHints
{
	void Fill(UUserWidget& Owner, UHorizontalBox& Row, const TArray<FHint>& Hints, UTextBlock* Style, bool bHolo)
	{
		Row.ClearChildren();
		for (const FHint& Hint : Hints)
		{
			for (const FShortcut& Key : Hint.Shortcuts)
			{
				auto* Glyph = Owner.WidgetTree->ConstructWidget<UknightInputGlyph>();
				Glyph->SetHoloLook(bHolo);
				Glyph->SetShortcut(Key.Keyboard, Key.Gamepad);
				Row.AddChildToHorizontalBox(Glyph)->SetVerticalAlignment(VAlign_Center);
			}
			UTextBlock* Caption = Style;
			if (!Hint.Caption.IsEmpty())
			{
				Caption = Owner.WidgetTree->ConstructWidget<UTextBlock>();
				if (Style)
				{
					Caption->SetFont(Style->GetFont());
					Caption->SetColorAndOpacity(Style->GetColorAndOpacity());
				}
				Caption->SetText(Hint.Caption);
			}
			if (Caption)
			{
				auto* Slot = Row.AddChildToHorizontalBox(Caption);
				Slot->SetVerticalAlignment(VAlign_Center);
				Slot->SetPadding(FMargin(4, 0, &Hint == &Hints.Last() ? 0 : 16, 0));
			}
		}
	}

	UHorizontalBox* ReplaceLabel(UUserWidget& Owner, FName Name, const TArray<FHint>& Hints)
	{
		auto* Label = Cast<UTextBlock>(Owner.GetWidgetFromName(Name));
		UPanelWidget* Parent = Label ? Label->GetParent() : nullptr;
		if (!Parent) return nullptr;
		const int32 Index = Parent->GetChildIndex(Label);
		UPanelSlot* Template = Label->Slot;
		Parent->RemoveChildAt(Index);
		auto* Row = Owner.WidgetTree->ConstructWidget<UHorizontalBox>();
		Row->SetVisibility(ESlateVisibility::HitTestInvisible);
		Parent->InsertChildAt(Index, Row, Template);
		if (Owner.IsA<UCommonButtonBase>())
		{
			if (auto* ButtonSlot = Cast<UOverlaySlot>(Row->Slot)) ButtonSlot->SetHorizontalAlignment(HAlign_Center);
		}
		Fill(Owner, *Row, Hints, Label);
		return Row;
	}
}
