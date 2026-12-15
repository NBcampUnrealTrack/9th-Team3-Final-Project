#include "Codex/KnightCodexWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Input/KnightMenuHints.h"

void UKnightCodexWidget::StyleArchive()
{
	using namespace KnightCodexPresentation;
	if (!WidgetTree) return;
	// Keep the authored switchers, all focusable children and both independently scrollable panes.
	// The existing entrance animation fades the art and scrim together as one background.
	if (auto* Scrim = Cast<UBorder>(GetWidgetFromName(TEXT("Border_CodexScrim"))))
	{
		Scrim->SetBrushColor(Color(TEXT("04101A")));
		Scrim->SetPadding(FMargin());
		Backdrop = WidgetTree->ConstructWidget<UKnightCodexBackdrop>();
		Backdrop->SetVisibility(ESlateVisibility::HitTestInvisible);
		Scrim->SetContent(Backdrop);
	}
	auto Size = [&](FName Name, float Width)
	{
		if (auto* Box = Cast<USizeBox>(GetWidgetFromName(Name))) Box->SetWidthOverride(Width);
	};
	auto SetSpacing = [&](FName Name, FMargin Margin)
	{
		if (UWidget* Item = GetWidgetFromName(Name))
			if (auto* LayoutSlot = Cast<UVerticalBoxSlot>(Item->Slot)) LayoutSlot->SetPadding(Margin);
	};
	auto Label = [&](FName Name, int32 Points, bool Bold, const TCHAR* Ink)
	{
		if (auto* Text = Cast<UTextBlock>(GetWidgetFromName(Name)))
		{
			TextStyle(Text, Points, Bold);
			Text->SetLineHeightPercentage(1.f);
			Text->SetColorAndOpacity(Color(Ink));
		}
	};
	if (auto* Shell = GetWidgetFromName(TEXT("Column_CodexShell")))
		if (auto* LayoutSlot = Cast<UCanvasPanelSlot>(Shell->Slot)) LayoutSlot->SetOffsets(FMargin(72, 46, 72, 36));
	Size(TEXT("Size_Brand"), 384);
	Size(TEXT("Header_EndSpace"), 300);
	Size(TEXT("Size_EntryList"), 344);
	Size(TEXT("Size_MonsterInfo"), 448);
	Size(TEXT("Size_Close"), 178);
	if (auto* Footer = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("Row_ArchiveFooter"))))
	{
		// Match Slate navigation and the existing independent page-scroll shortcuts.
		// Reuse the translated menu strings and input glyphs, including controller overrides.
		using namespace KnightMenuHints;
		auto* Hints = WidgetTree->ConstructWidget<UHorizontalBox>();
		Hints->SetVisibility(ESlateVisibility::HitTestInvisible);
		auto* Style = WidgetTree->ConstructWidget<UTextBlock>();
		TextStyle(Style, 15, false, true);
		KnightMenuHints::Fill(*this, *Hints, {
			{{Left, Right, Up, Down}, NSLOCTEXT("knightUI", "PromptMove", "이동")},
			{{Confirm}, NSLOCTEXT("knightUI", "PromptSelect", "선택")},
			{{{EKeys::PageUp, EKeys::Gamepad_LeftShoulder}, {EKeys::PageDown, EKeys::Gamepad_RightShoulder}},
				NSLOCTEXT("KnightQuestMenu", "SocketDetailsHint", "상세")}
		}, Style, true);
		if (auto* LayoutSlot = Cast<UHorizontalBoxSlot>(Footer->InsertChildAt(0, Hints)))
			LayoutSlot->SetVerticalAlignment(VAlign_Center);
	}
	SetSpacing(TEXT("Row_CodexHeader"), FMargin(0,0,0,12));
	SetSpacing(TEXT("Rule_Header"), FMargin(0,0,0,42));
	SetSpacing(TEXT("Rule_Footer"), FMargin(0,26,0,16));
	SetSpacing(TEXT("Row_Label_CodexEntries"), FMargin(0,0,0,24));
	Label(TEXT("Label_ArchiveSubtitle"), 12, false, TEXT("81CBE3"));
	Label(TEXT("Label_Codex"), 32, true, TEXT("E9F6FF"));
	Label(TEXT("Label_CodexEntries"), 17, true, TEXT("B3CBD9"));
	if (auto* Caption = Cast<UTextBlock>(GetWidgetFromName(TEXT("Label_ArchiveSubtitle"))))
	{
		FSlateFontInfo Type = Caption->GetFont();
		Type.LetterSpacing = 200;
		Caption->SetFont(Type);
	}
	for (UButton* Button : {Button_World.Get(), Button_Mech.Get(), Button_Monster.Get()})
	{
		if (!Button || !Button->GetContent()) continue;
		if (auto* Box = Cast<USizeBox>(Button->GetParent())) Box->SetMinDesiredHeight(64);
		if (auto* LayoutSlot = Cast<UButtonSlot>(Button->GetContent()->Slot))
			LayoutSlot->SetPadding(FMargin(10, 8));
	}
	for (const TCHAR* Name : {TEXT("Label_Button_World"), TEXT("Label_Button_Mech"), TEXT("Label_Button_Monster")})
	{
		Label(Name, 19, true, TEXT("EAF8FF"));
		if (auto* Text = Cast<UTextBlock>(GetWidgetFromName(Name)))
			Text->SetJustification(ETextJustify::Center);
	}
	for (const TCHAR* Name : {TEXT("TabSeparatorSize_0"), TEXT("TabSeparatorSize_1")})
		if (auto* Divider = GetWidgetFromName(Name)) Divider->SetVisibility(ESlateVisibility::Collapsed);
	// Keep the article measure independent of the illustration. The right third stays open for
	// the atlas or the Knight even on short records. Longer translations wrap in their own column.
	for (const TCHAR* Prefix : {TEXT("World"), TEXT("Mech")})
	{
		auto Find = [&](const TCHAR* Pattern)
		{
			return GetWidgetFromName(*FString(Pattern).Replace(TEXT("$"), Prefix));
		};
		if (auto* Panel = Cast<UBorder>(Find(TEXT("Panel_$Reader_Surface"))))
		{
			Panel->SetBrushColor(FLinearColor::Transparent);
			Panel->SetPadding(FMargin(52.f, 36.f, 0.f, 22.f));
			Panel->SetHorizontalAlignment(HAlign_Left);
		}
		if (auto* Measure = Cast<USizeBox>(Find(TEXT("Size_$ReadingMeasure"))))
		{
			Measure->SetMaxDesiredWidth(724.f);
			Measure->SetWidthOverride(724.f);
		}
		if (auto* Divider = Cast<USizeBox>(Find(TEXT("Rule_$Title"))))
		{
			Divider->SetWidthOverride(724.f);
			if (auto* Row = Cast<UVerticalBoxSlot>(Divider->Slot)) Row->SetHorizontalAlignment(HAlign_Left);
		}
		if (auto* Title = Cast<UTextBlock>(Find(TEXT("Text_$Title"))))
		{
			TextStyle(Title, 29, true);
			Title->SetWrapTextAt(724.f);
			Title->SetLineHeightPercentage(1.f);
		}
		if (auto* Text = Cast<UTextBlock>(Find(TEXT("Text_$Body"))))
		{
			TextStyle(Text, 18);
			Text->SetLineHeightPercentage(1.08f);
			Text->SetColorAndOpacity(Color(TEXT("C7DBE7")));
		}
	}
	// The dossier keeps the entire 3:2 plate in view while observation text and drops scroll.
	Label(TEXT("Text_BossName"), 30, true, TEXT("ECFAFF"));
	Label(TEXT("Label_Observation"), 16, true, TEXT("73D9FF"));
	Label(TEXT("Label_Drops"), 16, true, TEXT("73D9FF"));
	Label(TEXT("Label_CombatTips"), 16, true, TEXT("73D9FF"));
	Label(TEXT("Text_BossDescription"), 16, false, TEXT("D7E8F3"));
	Label(TEXT("Text_BossExtra"), 16, false, TEXT("A5C5D9"));
	Label(TEXT("Text_CombatTips"), 16, false, TEXT("D7E8F3"));
	SetSpacing(TEXT("Text_BossName"), FMargin(0,0,0,18));
	SetSpacing(TEXT("Row_Label_Observation"), FMargin(0,0,0,8));
	SetSpacing(TEXT("Row_Label_Drops"), FMargin(0,0,0,12));
	SetSpacing(TEXT("Rule_MonsterTitle"), FMargin(0,20,0,18));
	if (auto* Reader = Cast<UBorder>(GetWidgetFromName(TEXT("Panel_Reader_Surface"))))
		Reader->SetBrushColor(FLinearColor::Transparent);
	if (auto* End = Cast<USizeBox>(GetWidgetFromName(TEXT("Header_EndSpace"))); End && !End->GetContent())
	{
		ArchiveIndex = WidgetTree->ConstructWidget<UTextBlock>();
		TextStyle(ArchiveIndex, 15, false, true);
		ArchiveIndex->SetJustification(ETextJustify::Right);
		End->SetContent(ArchiveIndex);
		if (auto* LayoutSlot = Cast<UHorizontalBoxSlot>(End->Slot)) LayoutSlot->SetVerticalAlignment(VAlign_Center);
	}
}

void UKnightCodexWidget::UpdateArchiveIndex()
{
	const bool bMonster = ActiveCategory == 2;
	if (auto* List = Cast<USizeBox>(GetWidgetFromName(TEXT("Size_EntryList"))))
		List->SetWidthOverride(bMonster ? 286.f : 344.f);
	if (Backdrop) Backdrop->SetPage(ActiveCategory);
	if (!ArchiveIndex) return;
	const int32 Count = bMonster ? GeneratedEntries.Num() : ReadingButtons[ActiveCategory].Num();
	const int32 Current = bMonster ? GeneratedEntries.IndexOfByPredicate([this](const UKnightCodexBossEntryWidget* W)
	{
		return W && W->GetBossId() == SelectedBossId;
	}) : ReadingSelectedIndices[ActiveCategory];
	ArchiveIndex->SetText(Current == INDEX_NONE ? FText::GetEmpty() :
		FText::AsCultureInvariant(FString::Printf(TEXT("%02d   /   %02d"), Current + 1, Count)));
}
