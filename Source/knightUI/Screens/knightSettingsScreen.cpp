#include "Screens/knightSettingsScreen.h"
#include "Input/KnightMenuHints.h"
#include "Input/knightInputPromptDevice.h"
#include "Engine/LocalPlayer.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Menu/UI/KnightMaintenanceShortcuts.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/knightSettingRow.h"
#include "Widgets/knightSettingDropdownList.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"

#define LOCTEXT_NAMESPACE "knightUI"

UknightSettingsTab::UknightSettingsTab(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	HoverScale = 1.f;
	PressedScale = 1.f;
	bSelectable = true;
}

void UknightSettingsTab::SetTab(const FText& Caption, const FText& Label)
{
	ConfigureSettingsButton(1);
	SetButtonText(Label);
	if (Txt_Caption)
	{
		Txt_Caption->SetText(Caption);
	}
}

void UknightSettingsTab::SetTabSelected(bool bInSelected)
{
	if (Img_Selected)
	{
		Img_Selected->SetVisibility(bInSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	SetSettingsSelected(bInSelected);
}

void UknightSettingsTab::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	OnTabFocused.ExecuteIfBound();
}

FReply UknightSettingsTab::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Down || InKeyEvent.GetKey() == EKeys::Gamepad_DPad_Down)
	{
		OnTabEntered.ExecuteIfBound();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void UknightSettingsSectionHeader::SetCaption(const FText& Caption)
{
	if (Txt_Caption)
	{
		Txt_Caption->SetText(Caption);
	}
}

namespace
{
	const KnightMenuHints::FShortcut ApplyShortcut{EKeys::F, EKeys::Gamepad_FaceButton_Left};
	const KnightMenuHints::FShortcut DefaultShortcut{EKeys::R, EKeys::Gamepad_FaceButton_Top};
	const KnightMenuHints::FShortcut RevertShortcut{EKeys::BackSpace, EKeys::Gamepad_LeftTrigger};
}

void UknightSettingsScreen::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.AddUObject(this, &ThisClass::HandleValuesChanged);
}

void UknightSettingsScreen::NativeDestruct()
{
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>()) Device->OnChanged.RemoveAll(this);
	Super::NativeDestruct();
}

void UknightSettingsScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	CalibrationBackdrop = Cast<UImage>(WidgetTree->FindWidget(TEXT("Img_Backdrop")));
	if (CalibrationBackdrop) OriginalBackdropTint = CalibrationBackdrop->GetColorAndOpacity();

	for (int32 Index = 0; Index < TabCount; ++Index)
	{
		if (UknightSettingsTab* const Tab = GetTabButton(Index))
		{
			Tab->SetTab(GetTabCaption(Index), GetTabLabel(Index));
			Tab->OnClicked().AddWeakLambda(this, [this, Index] { SetTab(Index); FocusLevel(true); });
			Tab->OnTabFocused.BindWeakLambda(this, [this, Index] { HandleTabFocused(Index); });
			Tab->OnTabEntered.BindWeakLambda(this, [this] { FocusLevel(true); });
		}
	}
	Btn_Apply->OnClicked().AddUObject(this, &ThisClass::Apply);
	Btn_Revert->OnClicked().AddUObject(this, &ThisClass::Revert);
	for (auto* Action : {Btn_Apply.Get(),Btn_Revert.Get(),Btn_Defaults.Get(),Btn_PromptApply.Get(),Btn_PromptDiscard.Get(),Btn_PromptContinue.Get()})
		if (Action) Action->ConfigureSettingsButton(2);
	KnightMenuHints::ReplaceLabel(*Btn_Apply, TEXT("Txt_Label"), {{{ApplyShortcut}, FText::GetEmpty()}});
	KnightMenuHints::ReplaceLabel(*Btn_Revert, TEXT("Txt_Label"), {{{RevertShortcut}, FText::GetEmpty()}});
	if (Btn_Defaults) KnightMenuHints::ReplaceLabel(*Btn_Defaults, TEXT("Txt_Label"), {{{DefaultShortcut}, FText::GetEmpty()}});
	if (auto* HeaderEnd = Cast<UContentWidget>(GetWidgetFromName(TEXT("Space_HeaderEnd"))))
	{
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		HeaderEnd->SetContent(Row);
		KnightMenuHints::Fill(*this, *Row, {{{KnightMaintenanceShortcuts::PreviousInfo, KnightMaintenanceShortcuts::NextInfo},
			LOCTEXT("SwitchTabHint", "탭 전환")}}, Cast<UTextBlock>(GetWidgetFromName(TEXT("Txt_DetailCaption"))));
	}
	if (Btn_Back)
	{
		Btn_Back->SetButtonText(LOCTEXT("BackActionCaption", "돌아가기"));
		KnightMenuHints::ReplaceLabel(*Btn_Back, TEXT("Txt_Label"), {{{KnightMenuHints::Back}, FText::GetEmpty()}});
		Btn_Back->ConfigureSettingsButton(3);
		Btn_Back->OnClicked().AddUObject(this,&ThisClass::RequestClose);
	}
	if (Btn_Defaults) Btn_Defaults->OnClicked().AddUObject(this, &ThisClass::RestoreDefaults);
	if (Btn_PromptApply)
	{
		PromptApplyText = Btn_PromptApply->GetButtonText();
		Btn_PromptApply->OnClicked().AddWeakLambda(this, [this] { IsDisplayConfirmShown() ? KeepDisplay() : ConfirmApply(); });
	}
	if (Btn_PromptDiscard)
	{
		PromptDiscardText = Btn_PromptDiscard->GetButtonText();
		Btn_PromptDiscard->OnClicked().AddWeakLambda(this, [this] { IsDisplayConfirmShown() ? RevertDisplay() : ConfirmDiscard(); });
	}
	if (Btn_PromptContinue) Btn_PromptContinue->OnClicked().AddUObject(this, &ThisClass::ConfirmContinue);
	if (auto* Space = GetWidgetFromName(TEXT("Space_Prompt")))
	{
		if (auto* Panel = Cast<UHorizontalBox>(Space->GetParent()))
		{
			const int32 Index = Panel->GetChildIndex(Space);
			UPanelSlot* Placement = Space->Slot;
			Panel->RemoveChildAt(Index);
			auto* Hints = WidgetTree->ConstructWidget<UHorizontalBox>();
			Hints->SetVisibility(ESlateVisibility::HitTestInvisible);
			Panel->InsertChildAt(Index, Hints, Placement);
			KnightMenuHints::Fill(*this, *Hints, {
				{{KnightMenuHints::Left, KnightMenuHints::Right}, LOCTEXT("PromptMove", "이동")},
				{{KnightMenuHints::Confirm}, LOCTEXT("PromptSelect", "선택")},
				{{KnightMenuHints::Back}, LOCTEXT("PromptCancel", "취소")}
			}, Cast<UTextBlock>(GetWidgetFromName(TEXT("Txt_Status"))));
		}
	}
	if (auto* Root = Cast<UOverlay>(WidgetTree->RootWidget))
	{
		DropdownList = WidgetTree->ConstructWidget<UknightSettingDropdownList>(UknightSettingDropdownList::StaticClass(), TEXT("DropdownList"));
		UOverlaySlot* const ListSlot = Root->AddChildToOverlay(DropdownList);
		ListSlot->SetHorizontalAlignment(HAlign_Fill);
		ListSlot->SetVerticalAlignment(VAlign_Fill);
	}
	HandleUnsavedPrompt(false);
}

bool UknightSettingsScreen::IsDropdownOpen() const
{
	return DropdownList && DropdownList->IsOpen();
}

void UknightSettingsScreen::OpenDropdown(UknightSettingRow* Row)
{
	if (!DropdownList || !Row || bPromptVisible || IsClosing() || IsDropdownOpen()) return;
	DropdownList->MoveSound = Row->GetChangeSound();
	DropdownList->Open(Row, Row->GetDropdownAnchor(), Row->GetValueFont());
}

UknightSettingsTab* UknightSettingsScreen::GetTabButton(int32 Index) const
{
	switch (Index)
	{
	case 0: return Tab_0;
	case 1: return Tab_1;
	case 2: return Tab_2;
	case 3: return Tab_3;
	default: return nullptr;
	}
}

bool UknightSettingsScreen::IsCapturingKey() const
{
	return Rows.ContainsByPredicate([](const UknightSettingRow* Row) { return Row && Row->IsCapturingKey(); });
}

void UknightSettingsScreen::HandleTabChanged()
{
	if (CalibrationBackdrop)
	{
		FLinearColor Tint = OriginalBackdropTint;
		// Only the background becomes translucent; row text/controls keep full opacity.
		Tint.A = GetCurrentTab() == 3 ? FMath::Min(Tint.A, 0.35f) : 1.f;
		CalibrationBackdrop->SetColorAndOpacity(Tint);
	}
	if (IsDropdownOpen()) DropdownList->Close(false);
	const bool bHadFocus = HasFocusedDescendants();
	Box_Rows->ClearChildren();
	Rows.Reset();
	PrimaryBindingHeader = SecondaryBindingHeader = nullptr;
	DetailRow.Reset();
	if (Txt_DetailTitle) Txt_DetailTitle->SetText(FText::GetEmpty());
	if (Txt_DetailBody) Txt_DetailBody->SetText(FText::GetEmpty());

	TArray<FKnightSettingSection> Sections;
	GetTabSections(GetCurrentTab(), Sections);
	bool bFirstSection = true;
	for (const FKnightSettingSection& Section : Sections)
	{
		if (SectionHeaderClass)
		{
			UknightSettingsSectionHeader* const Header = CreateWidget<UknightSettingsSectionHeader>(this, SectionHeaderClass);
			Header->SetCaption(Section.Caption);
			if (UVerticalBoxSlot* const HeaderSlot = Cast<UVerticalBoxSlot>(Box_Rows->AddChild(Header)); HeaderSlot && !bFirstSection)
			{
				HeaderSlot->SetPadding(FMargin(0.f, 20.f, 0.f, 0.f));
			}
		}
		bFirstSection = false;
		if (Section.bShowBindingColumns)
		{
			auto* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
			Line->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			auto* Size = WidgetTree->ConstructWidget<USizeBox>();
			Size->SetWidthOverride(UknightSettingRow::BindingColumnsWidth);
			auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
			Size->SetContent(Columns);
			Line->AddChildToHorizontalBox(Size)->SetPadding(FMargin(0, 0, 10, 0));
			PrimaryBindingHeader = WidgetTree->ConstructWidget<UCommonTextBlock>();
			SecondaryBindingHeader = WidgetTree->ConstructWidget<UCommonTextBlock>();
			for (auto* Label : {PrimaryBindingHeader.Get(), SecondaryBindingHeader.Get()})
			{
				if (NoteTextStyle) Label->SetStyle(NoteTextStyle);
				Label->SetJustification(ETextJustify::Center);
				Columns->AddChildToHorizontalBox(Label)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			}
			SecondaryBindingHeader->SetText(LOCTEXT("SecondaryBindingColumn", "보조 키"));
			RefreshBindingHeaders();
			Box_Rows->AddChild(Line);
		}

		for (const FKnightSettingItem& Item : Section.Items)
		{
			const TSubclassOf<UknightSettingRow> RowClass = Item.Type == EKnightSettingControl::Slider ? SliderRowClass
				: Item.Type == EKnightSettingControl::Key ? KeyRowClass
				: Item.Type == EKnightSettingControl::Dropdown && DropdownRowClass ? DropdownRowClass : RotatorRowClass;
			if (!RowClass)
			{
				continue;
			}
			UknightSettingRow* const Row = CreateWidget<UknightSettingRow>(this, RowClass);
			Row->Setup(Item);
			Row->OnEdited.BindUObject(this, &ThisClass::HandleRowEdited);
			Row->OnBindingEdited.BindUObject(this, &ThisClass::EditKeyBinding);
			Row->OnFocused.BindUObject(this, &ThisClass::HandleRowFocused);
			Row->OnDropdownRequested.BindUObject(this, &ThisClass::OpenDropdown);
			// Left / right belong to the value; up / down stop at the ends instead of leaving the list.
			Row->SetNavigationRuleBase(EUINavigation::Left, EUINavigationRule::Stop);
			Row->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Stop);
			Box_Rows->AddChild(Row);
			Rows.Add(Row);
		}

		if (!Section.Note.IsEmpty())
		{
			UCommonTextBlock* const Note = WidgetTree->ConstructWidget<UCommonTextBlock>();
			if (NoteTextStyle) Note->SetStyle(NoteTextStyle);
			Note->SetAutoWrapText(true);
			Note->SetStyle(nullptr);
			FSlateFontInfo Font=Note->GetFont(); Font.Size=18; Note->SetFont(Font);
			Note->SetColorAndOpacity(FLinearColor(FColor(155,193,214)));
			Note->SetText(Section.Note);
			if (UVerticalBoxSlot* const NoteSlot = Cast<UVerticalBoxSlot>(Box_Rows->AddChild(Note)))
			{
				NoteSlot->SetPadding(FMargin(12.f, 8.f, 0.f, 0.f));
			}
		}
	}

	for (int32 Index = 0; Index < TabCount; ++Index)
	{
		if (UknightSettingsTab* const Tab = GetTabButton(Index))
		{
			Tab->SetTabSelected(Index == GetCurrentTab());
		}
	}
	if (Scroll_Rows)
	{
		Scroll_Rows->ScrollToStart();
	}
	const TArray<TObjectPtr<UknightSettingRow>> Enabled = Rows.FilterByPredicate([](const UknightSettingRow* Row) { return Row && Row->GetIsEnabled(); });
	if (Enabled.Num() > 0)
	{
		Enabled[0]->SetNavigationRuleExplicit(EUINavigation::Up,GetTabButton(GetCurrentTab()));
		Enabled.Last()->SetNavigationRuleExplicit(EUINavigation::Down,Btn_Defaults);
		HandleRowFocused(Enabled[0], false);
	}
	if (bHadFocus && bRowsLevel)
	{
		FocusLevel(true);
	}
	if (DetailRow.IsValid()) HandleRowFocused(DetailRow.Get(),false);
	RefreshFooter();
}

void UknightSettingsScreen::HandleValuesChanged()
{
	RefreshBindingHeaders();
	TArray<FKnightSettingSection> Sections;
	GetTabSections(GetCurrentTab(), Sections);
	for (const FKnightSettingSection& Section : Sections)
	{
		for (const FKnightSettingItem& Item : Section.Items)
		{
			if (TObjectPtr<UknightSettingRow>* const Row = Rows.FindByPredicate([&Item](const UknightSettingRow* Candidate) { return Candidate && Candidate->GetItem().Id == Item.Id; }))
			{
				(*Row)->Refresh(Item);
			}
		}
	}
	if (DetailRow.IsValid()) HandleRowFocused(DetailRow.Get(),false);
	RefreshFooter();
}

void UknightSettingsScreen::RefreshBindingHeaders()
{
	if (!PrimaryBindingHeader || !SecondaryBindingHeader) return;
	const auto* Player = GetOwningLocalPlayer();
	const auto* Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	const bool bPad = Device && Device->IsGamepad();
	PrimaryBindingHeader->SetText(bPad ? LOCTEXT("PadBindingColumn", "패드 버튼") : LOCTEXT("PrimaryBindingColumn", "기본 키"));
	SecondaryBindingHeader->SetVisibility(bPad ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
}

FReply UknightSettingsScreen::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	for (UknightSettingRow* Row : Rows)
	{
		if (Row && Row->IsCapturingKey())
		{
			Row->FinishKeyCapture(Event.GetEffectingButton());
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

void UknightSettingsScreen::RefreshFooter()
{
	const int32 DirtyCount = GetDirtyCount();
	const bool bCanRevert = IsCurrentTabDirty();
	// Applying or reverting from the keyboard disables the button under the focus; hand the focus on first.
	const bool bLosingFocus = (DirtyCount == 0 && Btn_Apply->HasFocusedDescendants())
		|| (!bCanRevert && Btn_Revert->HasFocusedDescendants());
	Btn_Apply->SetIsEnabled(DirtyCount > 0);
	Btn_Revert->SetIsEnabled(bCanRevert);
	if (bLosingFocus && !FocusFooter())
	{
		FocusLevel(false);
	}
	if (Txt_DirtyCount)
	{
		Txt_DirtyCount->SetText(FText::Format(LOCTEXT("SettingsDirtyCount", "●  적용하지 않은 변경 {0}"), FText::AsNumber(DirtyCount)));
		Txt_DirtyCount->SetVisibility(DirtyCount > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
}

void UknightSettingsScreen::HandleStatusChanged(const FText& Status)
{
	if (Txt_Status)
	{
		Txt_Status->SetText(Status);
	}
}

void UknightSettingsScreen::HandleUnsavedPrompt(bool bShow)
{
	if (Btn_PromptApply) Btn_PromptApply->SetButtonText(PromptApplyText);
	if (Btn_PromptDiscard) Btn_PromptDiscard->SetButtonText(PromptDiscardText);
	if (Btn_PromptContinue) Btn_PromptContinue->SetVisibility(ESlateVisibility::Visible);
	ShowPrompt(bShow, Btn_PromptApply);
}

void UknightSettingsScreen::HandleDisplayConfirm(bool bShow)
{
	if (!bShow)
	{
		HandleUnsavedPrompt(false);
		return;
	}
	if (Btn_PromptApply) Btn_PromptApply->SetButtonText(LOCTEXT("SettingsDisplayKeep", "유지"));
	if (Btn_PromptDiscard) Btn_PromptDiscard->SetButtonText(LOCTEXT("SettingsDisplayRevert", "되돌리기"));
	if (Btn_PromptContinue) Btn_PromptContinue->SetVisibility(ESlateVisibility::Collapsed);
	// Focus starts on revert: a stray Enter on a screen the player cannot read must not keep it.
	ShowPrompt(true, Btn_PromptDiscard);
}

void UknightSettingsScreen::ShowPrompt(bool bShow, UknightButtonBase* FocusTarget)
{
	bPromptVisible=bShow;
	if (Panel_Editor) Panel_Editor->SetIsEnabled(!bShow);
	if (Panel_Prompt)
	{
		Panel_Prompt->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (Panel_Footer)
	{
		Panel_Footer->SetVisibility(bShow ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
	if (bShow && FocusTarget)
	{
		FocusTarget->SetFocus();
	}
}

void UknightSettingsScreen::HandleExitChromeOpacity(float Alpha)
{
	for (UknightButtonBase* Button : { Btn_Defaults.Get(), Btn_Revert.Get(), Btn_Apply.Get(), Btn_Back.Get(),
		Btn_PromptApply.Get(), Btn_PromptDiscard.Get(), Btn_PromptContinue.Get() })
		if (Button) Button->SetSettingsOutlineOpacity(Alpha);
}

void UknightSettingsScreen::HandleOpened()
{
	HandleExitChromeOpacity(1.f);
	SetRowsLevel(false);
}

void UknightSettingsScreen::HandleFocusRequested()
{
	FocusLevel(bRowsLevel);
}

bool UknightSettingsScreen::HandleBackRequested()
{
	if (bBackClosesScreen) return false;
	if (!bRowsLevel && !IsFooterFocused())
	{
		return false;
	}
	FocusLevel(false);
	return true;
}

bool UknightSettingsScreen::IsFooterFocused() const
{
	for (const UknightButtonBase* const Button : { Btn_Defaults.Get(), Btn_Revert.Get(), Btn_Apply.Get(), Btn_Back.Get() })
	{
		if (Button && Button->HasFocusedDescendants())
		{
			return true;
		}
	}
	return false;
}

bool UknightSettingsScreen::FocusFooter()
{
	for (UknightButtonBase* const Button : { Btn_Defaults.Get(), Btn_Revert.Get(), Btn_Apply.Get() })
	{
		if (Button && Button->GetIsEnabled() && Button->IsVisible())
		{
			SetRowsLevel(false);
			Button->SetFocus();
			return true;
		}
	}
	return false;
}

void UknightSettingsScreen::FocusLevel(bool bRows)
{
	if (bRows)
	{
		for (UknightSettingRow* const Row : Rows)
		{
			if (Row && Row->GetIsEnabled())
			{
				SetRowsLevel(true);
				Row->SetFocus();
				return;
			}
		}
	}
	SetRowsLevel(false);
	if (UknightSettingsTab* const Tab = GetTabButton(GetCurrentTab()))
	{
		Tab->SetFocus();
	}
	else
	{
		SetKeyboardFocus();
	}
}

void UknightSettingsScreen::SetRowsLevel(bool bRows)
{
	bRowsLevel = bRows;
	if (Panel_HintsTabs)
	{
		Panel_HintsTabs->SetVisibility(bRows ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (Panel_HintsRows)
	{
		Panel_HintsRows->SetVisibility(bRows ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UknightSettingsScreen::HandleTabFocused(int32 Index)
{
	// The rows follow the highlighted category, so the player sees what is inside before entering it.
	SetRowsLevel(false);
	SetTab(Index);
}

void UknightSettingsScreen::HandleRowFocused(UknightSettingRow* Row, bool bKeyboardFocus)
{
	if (!Row)
	{
		return;
	}
	if (Txt_DetailTitle) Txt_DetailTitle->SetText(Row->GetItem().Label);
	if (Txt_DetailBody) Txt_DetailBody->SetText(Row->GetItem().Description);
	DetailRow=Row;
	for (UknightSettingRow* Candidate : Rows) Candidate->SetSettingsSelected(Candidate==Row);
	if (bKeyboardFocus)
	{
		SetRowsLevel(true);
		if (Scroll_Rows)
		{
			Scroll_Rows->ScrollWidgetIntoView(Row, false, EDescendantScrollDestination::IntoView);
		}
	}
}

void UknightSettingsScreen::HandleRowEdited(FName Id, const FString& Value)
{
	OptionEdited(Id, Value);
}

void UknightSettingsScreen::SwitchTab(int32 Direction)
{
	SetTab(GetCurrentTab() + Direction);
	FocusLevel(bRowsLevel);
	if (TabSound)
	{
		UGameplayStatics::PlaySound2D(this, TabSound);
	}
}

FReply UknightSettingsScreen::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsClosing()) return FReply::Handled();
	const FKey Key = InKeyEvent.GetKey();
	if (!bPromptVisible && !IsCapturingKey() && !IsDropdownOpen())
	{
		const bool Left=Key==EKeys::Left || Key==EKeys::Gamepad_DPad_Left;
		const bool Right=Key==EKeys::Right || Key==EKeys::Gamepad_DPad_Right;
		if ((Left || Right) && GetTabButton(GetCurrentTab())->HasFocusedDescendants())
		{ SetRowsLevel(false); SwitchTab(Right?1:-1); return FReply::Handled(); }
	}
	if (!bPromptVisible && !bRowsLevel && !IsCapturingKey() && !IsDropdownOpen())
	{
		// Tab reaches the fixed footer; Up returns to the current category.
		UknightSettingsTab* const LastTab = GetTabButton(TabCount - 1);
		if (Key == EKeys::Tab && LastTab && GetTabButton(GetCurrentTab())->HasFocusedDescendants() && FocusFooter())
		{
			return FReply::Handled();
		}
		if ((Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up) && IsFooterFocused())
		{
			FocusLevel(false);
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UknightSettingsScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsClosing()) return FReply::Handled();
	const FKey Key = InKeyEvent.GetKey();
	if (IsDisplayConfirmShown() || bPromptVisible || IsCapturingKey() || IsDropdownOpen())
	{
		return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
	}
	if (KnightMaintenanceShortcuts::PreviousInfo.Matches(Key) || KnightMaintenanceShortcuts::NextInfo.Matches(Key))
	{
		if (!InKeyEvent.IsRepeat()) SwitchTab(KnightMaintenanceShortcuts::NextInfo.Matches(Key) ? 1 : -1);
		return FReply::Handled();
	}
	if (DefaultShortcut.Matches(Key))
	{
		if (!InKeyEvent.IsRepeat()) RestoreDefaults();
		return FReply::Handled();
	}
	if (RevertShortcut.Matches(Key))
	{
		if (!InKeyEvent.IsRepeat() && IsCurrentTabDirty()) Revert();
		return FReply::Handled();
	}
	if (ApplyShortcut.Matches(Key))
	{
		if (!InKeyEvent.IsRepeat() && IsDirty()) Apply();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs GknightUISettingsTabCommand(
	TEXT("knight.UI.SettingsTab"),
	TEXT("Switches every open settings screen in this world to the given category (0-3)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const int32 Tab = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
		for (TObjectIterator<UknightSettingsScreen> It; It; ++It)
		{
			if (It->GetWorld() == World && It->GetCachedWidget().IsValid())
			{
				It->SetTab(Tab);
			}
		}
	}));
#endif

#undef LOCTEXT_NAMESPACE
