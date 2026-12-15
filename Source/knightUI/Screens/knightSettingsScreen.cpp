#include "Screens/knightSettingsScreen.h"
#include "Input/KnightMenuHints.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Engine/LocalPlayer.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Menu/UI/KnightMaintenanceShortcuts.h"
#include "Menu/UI/KnightHoloSurface.h"

#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/knightSettingRow.h"
#include "Widgets/knightSettingDropdownList.h"
#include "Widgets/knightSettingsPresentation.h"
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

void UknightSettingsTab::SetTab(int32 Index, const FText& Label)
{
	ConfigureSettingsButton(1);
	SetButtonText(Label);
	if (Txt_Caption) Txt_Caption->SetVisibility(ESlateVisibility::Collapsed);
	if (auto* TabSize = Cast<USizeBox>(GetWidgetFromName(TEXT("Size_Tab"))))
	{
		TabSize->SetHeightOverride(68.f);
		if (auto* Placement = Cast<UOverlaySlot>(TabSize->Slot)) Placement->SetPadding(FMargin(12.f, 0.f));
		if (Txt_Label && TabSize->GetContent() == Txt_Label)
		{
			auto* Cluster = WidgetTree->ConstructWidget<UHorizontalBox>();
			Cluster->SetVisibility(ESlateVisibility::HitTestInvisible);
			CastChecked<USizeBoxSlot>(TabSize->SetContent(Cluster))->SetHorizontalAlignment(HAlign_Center);
			Icon = UknightSettingsArt::Make(WidgetTree, UknightSettingsArt::ELayer::Icon, Index);
			Cluster->AddChildToHorizontalBox(Icon)->SetVerticalAlignment(VAlign_Center);
			auto* Placement = Cluster->AddChildToHorizontalBox(Txt_Label);
			Placement->SetVerticalAlignment(VAlign_Center);
			Placement->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
		}
	}
	if (auto* Underline = Cast<UImage>(Img_Selected))
	{
		FSlateBrush Stroke = Underline->GetBrush();
		Stroke.TintColor = FLinearColor(KnightHolo::Accent);
		Underline->SetBrush(Stroke);
	}
}

void UknightSettingsTab::SetTabSelected(bool bInSelected)
{
	if (Icon) Icon->SetSelected(bInSelected);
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
	using namespace KnightHolo;
	if (Txt_Caption)
	{
		Txt_Caption->SetText(Caption.ToUpper());
		Txt_Caption->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 15, 220));
		Txt_Caption->SetColorAndOpacity(Col(Accent, .88f));
	}
	if (auto* Row = Cast<UHorizontalBox>(WidgetTree->RootWidget); Row && Row->GetChildIndex(GetWidgetFromName(TEXT("Size_SectionTitle"))) == 0)
	{
		auto* Mark = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Diamond, Col(Accent, .9f), FVector2f(9.f));
		Mark->Edit().Fill = Col(Accent, .28f);
		auto* Placement = CastChecked<UHorizontalBoxSlot>(Row->InsertChildAt(0, Mark));
		Placement->SetVerticalAlignment(VAlign_Center);
		Placement->SetPadding(FMargin(5.f, 0.f, 14.f, 0.f));
	}
	if (auto* Title = Cast<USizeBox>(GetWidgetFromName(TEXT("Size_SectionTitle"))))
		Title->SetHeightOverride(34.f);
	if (auto* Rule = Cast<UImage>(GetWidgetFromName(TEXT("Rule_Section"))))
	{
		Rule->SetRenderOpacity(.55f);
		if (auto* Placement = Cast<UHorizontalBoxSlot>(Rule->Slot)) Placement->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
}

namespace
{
	const KnightMenuHints::FShortcut ApplyShortcut{EKeys::F, EKeys::Gamepad_FaceButton_Left};
	const KnightMenuHints::FShortcut DefaultShortcut{EKeys::R, EKeys::Gamepad_FaceButton_Top};
	const KnightMenuHints::FShortcut RevertShortcut{EKeys::BackSpace, EKeys::Gamepad_LeftTrigger};

	void StyleActionHint(UknightButtonBase* Button, const KnightMenuHints::FShortcut& Key, bool bBack = false)
	{
		if (!Button) return;
		if (auto* Row = KnightMenuHints::ReplaceLabel(*Button, TEXT("Txt_Label"), {{{Key}, FText::GetEmpty()}}))
		{
			for (int32 Index = 0; Index < Row->GetChildrenCount(); ++Index)
				if (auto* Glyph = Cast<UknightInputGlyph>(Row->GetChildAt(Index))) Glyph->SetHoloLook(true);
			// The hangar's back chip reads chevron, label, then shortcut.
			if (bBack && Row->GetChildrenCount() == 2)
			{
				auto* Glyph = Row->GetChildAt(0);
				Row->ShiftChild(1, Glyph);
				if (auto* KeySlot = Cast<UHorizontalBoxSlot>(Glyph->Slot)) KeySlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
				if (auto* Placement = Cast<UOverlaySlot>(Row->Slot)) Placement->SetPadding(FMargin(32.f, 0.f, 10.f, 0.f));
			}
		}
	}
}

void UknightSettingsScreen::StyleSettingsPage()
{
	using namespace KnightHolo;
	// Retain the authored controls and focus routes. Navigation and rows share the left plane;
	// the description moves to a separate right-hinged glass like the sortie briefing.
	auto* Root = Cast<UOverlay>(WidgetTree->RootWidget);
	if (Root && CalibrationBackdrop && CalibrationBackdrop->GetParent() == Root)
	{
		BackField = UknightSettingsArt::Make(WidgetTree, UknightSettingsArt::ELayer::Field);
		auto* FieldSlot = CastChecked<UOverlaySlot>(Root->InsertChildAt(Root->GetChildIndex(CalibrationBackdrop) + 1, BackField));
		FieldSlot->SetHorizontalAlignment(HAlign_Fill);
		FieldSlot->SetVerticalAlignment(VAlign_Fill);
	}
	PageContent = GetWidgetFromName(TEXT("Page_Settings"));
	if (PageContent)
		if (auto* Placement = Cast<UOverlaySlot>(PageContent->Slot)) Placement->SetPadding(FMargin(96.f, 44.f, 96.f, 50.f));
	DetailPlane = Cast<USizeBox>(GetWidgetFromName(TEXT("Size_Detail")));
	DetailScroll = Cast<UScrollBox>(GetWidgetFromName(TEXT("Scroll_Detail")));
	if (Root && DetailPlane && DetailScroll && Panel_Editor)
	{
		DetailPlane->RemoveFromParent();
		DetailPlane->SetWidthOverride(544.f);
		auto* Right = Root->AddChildToOverlay(DetailPlane);
		Right->SetHorizontalAlignment(HAlign_Right);
		Right->SetVerticalAlignment(VAlign_Fill);
		Right->SetPadding(FMargin(0.f, 58.f, 96.f, 164.f));
		if (auto* Left = Cast<UVerticalBoxSlot>(Panel_Editor->Slot)) Left->SetPadding(FMargin(0.f, 0.f, 566.f, 0.f));
		auto* Plane = WidgetTree->ConstructWidget<UOverlay>();
		DetailPlane->SetContent(Plane);
		SettingsGlass = WidgetTree->ConstructWidget<UKnightHoloGlass>();
		auto& Surface = SettingsGlass->GetSurface();
		Surface.Angle = 17.f;
		Surface.bHingeRight = true;
		Surface.VanishX = 536.f;
		Surface.Focal = 1450.f;
		Surface.bFitToWidget = true;
		Surface.bFloorLine = false;
		Surface.Size = FVector2f(544.f, 858.f);
		Surface.Initialize(3107);
		auto* Lens = Plane->AddChildToOverlay(SettingsGlass);
		Lens->SetHorizontalAlignment(HAlign_Fill);
		Lens->SetVerticalAlignment(VAlign_Fill);
		auto* Readout = Plane->AddChildToOverlay(DetailScroll);
		Readout->SetPadding(FMargin(32.f, 26.f, 18.f, 60.f));
		Readout->SetHorizontalAlignment(HAlign_Fill);
		Readout->SetVerticalAlignment(VAlign_Fill);
		if (auto* Column = Cast<UVerticalBox>(GetWidgetFromName(TEXT("Column_Detail"))))
		{
			Instrument = UknightSettingsArt::Make(WidgetTree, UknightSettingsArt::ELayer::Instrument);
			Column->InsertChildAt(0, Instrument);
			auto* Ruler = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Ruler, Col(Line, .52f), FVector2f(0.f, 8.f));
			CastChecked<UVerticalBoxSlot>(Column->InsertChildAt(1, Ruler))->SetPadding(FMargin(0.f, 18.f, 0.f, 30.f));
			for (int32 I = 0; I < Column->GetChildrenCount(); ++I)
			{
				auto* Entry = CastChecked<UVerticalBoxSlot>(Column->GetChildAt(I)->Slot);
				FMargin Inset = Entry->GetPadding();
				Inset.Right += 20.f;
				Entry->SetPadding(Inset);
			}
		}
		DetailIndex = WidgetTree->ConstructWidget<UCommonTextBlock>();
		DetailIndex->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 14, 145));
		DetailIndex->SetColorAndOpacity(Col(Accent, .74f));
		auto* Position = Plane->AddChildToOverlay(DetailIndex);
		Position->SetHorizontalAlignment(HAlign_Right);
		Position->SetVerticalAlignment(VAlign_Bottom);
		Position->SetPadding(FMargin(0.f, 0.f, 42.f, 26.f));
	}
	TabStrip = GetWidgetFromName(TEXT("Row_TopTabs"));
	if (auto* Editor = Cast<UVerticalBox>(Panel_Editor); Editor && TabStrip)
	{
		TabStrip->RemoveFromParent();
		auto* Placement = CastChecked<UVerticalBoxSlot>(Editor->InsertChildAt(1, TabStrip));
		Placement->SetPadding(FMargin(0.f, 26.f, 0.f, 0.f));
	}

	// A single localized heading and ruler replace the old English caption above a second page title.
	if (auto* Caption = GetWidgetFromName(TEXT("Txt_Caption"))) Caption->SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Title = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("Txt_Title"))))
	{
		Title->SetText(Title->GetText().ToUpper());
		Title->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 34, 170));
		Title->SetColorAndOpacity(FLinearColor(Ink));
	}
	if (auto* Header = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("Row_Header"))))
	{
		auto* Ruler = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Ruler, Col(Line, .5f), FVector2f(0.f, 8.f));
		auto* Placement = CastChecked<UHorizontalBoxSlot>(Header->InsertChildAt(1, Ruler));
		Placement->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Placement->SetPadding(FMargin(26.f, 10.f, 32.f, 0.f));
		Placement->SetVerticalAlignment(VAlign_Center);
	}
	if (auto* TitleSize = Cast<USizeBox>(GetWidgetFromName(TEXT("Size_Title")))) TitleSize->ClearWidthOverride();
	if (auto* HeaderEnd = Cast<USizeBox>(GetWidgetFromName(TEXT("Space_HeaderEnd")))) HeaderEnd->ClearWidthOverride();
	if (auto* Rule = GetWidgetFromName(TEXT("Rule_Detail"))) Rule->SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Body = Scroll_Rows ? Cast<UHorizontalBox>(Scroll_Rows->GetParent()) : nullptr)
	{
		// Keep the native scroll box and all row focus routes under a non-interactive veil.
		auto* Stack = WidgetTree->ConstructWidget<UOverlay>();
		Stack->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		Scroll_Rows->RemoveFromParent();
		auto* Frame = Body->AddChildToHorizontalBox(Stack);
		Frame->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Frame->SetVerticalAlignment(VAlign_Fill);
		auto* RowsSlot = Stack->AddChildToOverlay(Scroll_Rows);
		RowsSlot->SetHorizontalAlignment(HAlign_Fill);
		RowsSlot->SetVerticalAlignment(VAlign_Fill);
		ScrollEdge = UknightSettingsArt::Make(WidgetTree, UknightSettingsArt::ELayer::ScrollEdge);
		auto* Cover = Stack->AddChildToOverlay(ScrollEdge);
		Cover->SetHorizontalAlignment(HAlign_Fill);
		Cover->SetVerticalAlignment(VAlign_Fill);
		Cover->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		ScrollEdge->SetRenderOpacity(0.f);
	}
	if (auto* Body = GetWidgetFromName(TEXT("Row_Body")))
		if (auto* Placement = Cast<UVerticalBoxSlot>(Body->Slot)) Placement->SetPadding(FMargin(0.f, 24.f, 0.f, 0.f));
	for (const TCHAR* Name : {TEXT("Rule_Header"), TEXT("Rule_Detail"), TEXT("Rule_Description"), TEXT("Rule_Footer")})
		if (auto* Rule = GetWidgetFromName(Name)) Rule->SetRenderOpacity(.68f);
	if (auto* Explanation = Cast<UCommonTextBlock>(GetWidgetFromName(TEXT("Txt_DetailCaption"))))
	{
		Explanation->SetText(Explanation->GetText().ToUpper());
		Explanation->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 14, 130));
		Explanation->SetColorAndOpacity(Col(Accent, .9f));
	}
	if (Txt_DetailTitle)
	{
		Txt_DetailTitle->SetFont(FKnightHoloSurface::MakeFont(TEXT("Bold"), 29));
		Txt_DetailTitle->SetColorAndOpacity(FLinearColor(Ink));
	}
	if (Txt_DetailBody)
	{
		Txt_DetailBody->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 19));
		Txt_DetailBody->SetColorAndOpacity(FLinearColor(Reason));
		Txt_DetailBody->SetLineHeightPercentage(1.16f);
	}
	for (auto* Label : {Txt_Status.Get(), Txt_DirtyCount.Get()})
	{
		if (!Label) continue;
		Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 16));
		Label->SetColorAndOpacity(FLinearColor(Label == Txt_DirtyCount ? Accent : Reason));
	}
	for (const TCHAR* Name : {TEXT("Size_Defaults"), TEXT("Size_Revert"), TEXT("Size_Apply"), TEXT("Size_Back")})
		if (auto* Box = Cast<USizeBox>(GetWidgetFromName(Name))) Box->SetWidthOverride(204.f);
	for (const TCHAR* Name : {TEXT("Size_Btn_PromptContinue"), TEXT("Size_Btn_PromptDiscard"), TEXT("Size_Btn_PromptApply")})
		if (auto* Box = Cast<USizeBox>(GetWidgetFromName(Name))) Box->SetWidthOverride(250.f);
}

void UknightSettingsScreen::NativeConstruct()
{
	Super::NativeConstruct();
	if (!PresentationTicker.IsValid())
		PresentationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::AnimateSettings));
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.AddUObject(this, &ThisClass::HandleValuesChanged);
}

void UknightSettingsScreen::NativeDestruct()
{
	FTSTicker::RemoveTicker(PresentationTicker);
	PresentationTicker.Reset();
	if (auto* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>()) Device->OnChanged.RemoveAll(this);
	Super::NativeDestruct();
}

bool UknightSettingsScreen::AnimateSettings(float Delta)
{
	// The raid can be paused. Leave all exit transforms to FKnightSettingsExitTransition.
	if (IsClosing() || !IsVisible()) return true;
	const auto Ease = [](float T)
	{
		const float R = 1.f - FMath::Clamp(T, 0.f, 1.f);
		return 1.f - R * R * R;
	};
	PageAge += Delta;
	TabAge += Delta;
	DetailAge += Delta;
	const float Entry = Ease(PageAge / .44f);
	const float Swap = Ease(TabAge / .28f);
	if (ScrollEdge && Scroll_Rows)
	{
		const float Remaining = Scroll_Rows->GetScrollOffsetOfEnd() - Scroll_Rows->GetScrollOffset();
		ScrollEdge->SetRenderOpacity(FMath::Clamp(Remaining / UknightSettingsArt::ScrollFadeHeight, 0.f, 1.f) * Swap);
	}
	const float Read = Ease(DetailAge / .22f);
	if (PageAge <= .65f + Delta)
	{
		if (PageContent)
		{
			FWidgetTransform Motion;
			Motion.Translation.X = -72.f * (1.f - Entry);
			Motion.Shear.X = 5.f * (1.f - Entry);
			Motion.Scale.X = .94f + .06f * Entry;
			PageContent->SetRenderTransform(Motion);
			PageContent->SetRenderOpacity(Entry);
		}
		for (int32 I = 0; I < TabCount; ++I)
		{
			if (auto* Tab = GetTabButton(I))
			{
				const float Rise = Ease((PageAge - I * .036f) / .32f);
				Tab->SetRenderOpacity(Rise);
				Tab->SetRenderTranslation(FVector2D(0.f, 22.f * (1.f - Rise)));
			}
		}
	}
	if (Scroll_Rows && TabAge <= .29f + Delta)
	{
		Scroll_Rows->SetRenderOpacity(.46f + .54f * Swap);
		Scroll_Rows->SetRenderTranslation(FVector2D(0.f, 18.f * (1.f - Swap)));
	}
	if (RowSelection && DetailAge <= .23f + Delta)
		RowSelection->Show(GetCurrentTab(), false, 0.f, Read, 0.f);
	if (!DetailPlane || !SettingsGlass) return true;
	auto& Surface = SettingsGlass->GetSurface();
	Surface.Tick(Delta);
	const float Unfold = Ease((PageAge - .048f) / .48f);
	Surface.Angle = 17.f + 28.f * (1.f - Unfold) + 4.f * (1.f - Swap) + 1.5f * (1.f - Read);
	DetailPlane->SetRenderOpacity(Unfold);
	DetailPlane->SetRenderTranslation(FVector2D(72.f * (1.f - Unfold), 0.f));
	if (DetailScroll) DetailScroll->SetRenderOpacity(.52f + .48f * Read);
	if (Instrument && DetailRow.IsValid())
	{
		const FKnightSettingItem& Item = DetailRow->GetItem();
		const float Value = Item.Type == EKnightSettingControl::Slider
			? FMath::GetRangePct(Item.Min, Item.Max, FCString::Atof(*Item.Value)) : .72f;
		Instrument->Show(GetCurrentTab(), Item.Id == TEXT("Language") || Item.Id == TEXT("Dubbing"),
			FMath::Clamp(Value, 0.f, 1.f), Read, PageAge);
	}
	// Project only the readout. The editable plane remains flat once settled for exact slider and mouse hit tests.
	const auto PlaneSlate = DetailPlane->GetCachedWidget();
	const FGeometry& Geometry = DetailPlane->GetCachedGeometry();
	if (PlaneSlate && Geometry.GetLocalSize().X > 0.f && Geometry.GetLocalSize().Y > 0.f)
	{
		Surface.Size = Geometry.GetLocalSize();
		TSet<const SWidget*> Readouts;
		if (DetailScroll && DetailScroll->GetChildrenCount())
		{
			if (auto* Column = Cast<UPanelWidget>(DetailScroll->GetChildAt(0)))
				for (int32 I = 0; I < Column->GetChildrenCount(); ++I)
					if (auto Slate = Column->GetChildAt(I)->GetCachedWidget()) Readouts.Add(Slate.Get());
		}
		if (DetailIndex)
			if (auto Slate = DetailIndex->GetCachedWidget()) Readouts.Add(Slate.Get());
		Surface.ProjectRows(*PlaneSlate, Geometry, Geometry, Readouts);
	}
	return true;
}

void UknightSettingsScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	CalibrationBackdrop = Cast<UImage>(WidgetTree->FindWidget(TEXT("Img_Backdrop")));
	if (CalibrationBackdrop) OriginalBackdropTint = CalibrationBackdrop->GetColorAndOpacity();
	StyleSettingsPage();

	for (int32 Index = 0; Index < TabCount; ++Index)
	{
		if (UknightSettingsTab* const Tab = GetTabButton(Index))
		{
			Tab->SetTab(Index, GetTabLabel(Index));
			Tab->OnClicked().AddWeakLambda(this, [this, Index] { SetTab(Index); FocusLevel(true); });
			Tab->OnTabFocused.BindWeakLambda(this, [this, Index] { HandleTabFocused(Index); });
			Tab->OnTabEntered.BindWeakLambda(this, [this] { FocusLevel(true); });
		}
	}
	Btn_Apply->OnClicked().AddUObject(this, &ThisClass::Apply);
	Btn_Revert->OnClicked().AddUObject(this, &ThisClass::Revert);
	for (auto* Action : {Btn_Apply.Get(),Btn_Revert.Get(),Btn_Defaults.Get(),Btn_PromptApply.Get(),Btn_PromptDiscard.Get(),Btn_PromptContinue.Get()})
		if (Action) Action->ConfigureSettingsButton(2);
	StyleActionHint(Btn_Apply, ApplyShortcut);
	StyleActionHint(Btn_Revert, RevertShortcut);
	StyleActionHint(Btn_Defaults, DefaultShortcut);
	if (auto* HeaderEnd = Cast<UContentWidget>(GetWidgetFromName(TEXT("Space_HeaderEnd"))))
	{
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		HeaderEnd->SetContent(Row);
		KnightMenuHints::Fill(*this, *Row, {{{KnightMaintenanceShortcuts::PreviousInfo, KnightMaintenanceShortcuts::NextInfo},
			LOCTEXT("SwitchTabHint", "탭 전환")}}, Cast<UTextBlock>(GetWidgetFromName(TEXT("Txt_DetailCaption"))), true);
	}
	if (Btn_Back)
	{
		Btn_Back->SetButtonText(LOCTEXT("BackActionCaption", "돌아가기"));
		Btn_Back->ConfigureSettingsButton(3);
		StyleActionHint(Btn_Back, KnightMenuHints::Back, true);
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
			}, Cast<UTextBlock>(GetWidgetFromName(TEXT("Txt_Status"))), true);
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
	TabAge = 0.f;
	RowSelection = nullptr;
	if (BackField) BackField->Show(GetCurrentTab(), false, 0.f, 1.f, 0.f);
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
			Line->AddChildToHorizontalBox(Size)->SetPadding(FMargin(0, 0, 18, 0));
			PrimaryBindingHeader = WidgetTree->ConstructWidget<UCommonTextBlock>();
			SecondaryBindingHeader = WidgetTree->ConstructWidget<UCommonTextBlock>();
			for (auto* Label : {PrimaryBindingHeader.Get(), SecondaryBindingHeader.Get()})
			{
				Label->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 15, 45));
				Label->SetColorAndOpacity(FLinearColor(KnightHolo::Reason));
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
			Note->SetAutoWrapText(true);
			Note->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 16));
			Note->SetColorAndOpacity(KnightHolo::Col(KnightHolo::Reason, .9f));
			Note->SetText(Section.Note);
			if (UVerticalBoxSlot* const NoteSlot = Cast<UVerticalBoxSlot>(Box_Rows->AddChild(Note)))
			{
				NoteSlot->SetPadding(FMargin(28.f, 8.f, 12.f, 0.f));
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
	if (DetailPlane) DetailPlane->SetIsEnabled(!bShow);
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
	if (BackField) BackField->SetRenderOpacity(Alpha);
	if (ScrollEdge) ScrollEdge->SetRenderOpacity(FMath::Min(Alpha, ScrollEdge->GetRenderOpacity()));
	if (TabStrip) TabStrip->SetRenderOpacity(Alpha);
	for (UknightButtonBase* Button : { Btn_Defaults.Get(), Btn_Revert.Get(), Btn_Apply.Get(), Btn_Back.Get(),
		Btn_PromptApply.Get(), Btn_PromptDiscard.Get(), Btn_PromptContinue.Get() })
		if (Button) Button->SetSettingsOutlineOpacity(Alpha);
}

void UknightSettingsScreen::HandleOpened()
{
	PageAge = TabAge = DetailAge = 0.f;
	HandleExitChromeOpacity(1.f);
	AnimateSettings(0.f);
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
	if (DetailRow.Get() != Row)
	{
		DetailAge = 0.f;
		if (DetailScroll) DetailScroll->ScrollToStart();
		if (DetailIndex)
			DetailIndex->SetText(FText::AsCultureInvariant(FString::Printf(TEXT("%02d  /  %02d"), Rows.IndexOfByKey(Row) + 1, Rows.Num())));
		auto* State = Cast<UBorder>(Row->GetWidgetFromName(TEXT("Border_State")));
		RowSelection = State ? Cast<UknightSettingsArt>(State->GetContent()) : nullptr;
		if (RowSelection) RowSelection->Show(GetCurrentTab(), false, 0.f, 0.f, 0.f);
	}
	DetailRow=Row;
	for (UknightSettingRow* Candidate : Rows) Candidate->SetSettingsSelected(Candidate==Row);
	if (bKeyboardFocus)
	{
		SetRowsLevel(true);
		if (Scroll_Rows)
		{
			Scroll_Rows->ScrollWidgetIntoView(Row, false, EDescendantScrollDestination::IntoView, UknightSettingsArt::ScrollFadeHeight);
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
