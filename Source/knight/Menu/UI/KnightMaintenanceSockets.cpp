#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Menu/UI/KnightMaintenanceProjection.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Item/knightItemDefinitions.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"

#define LOCTEXT_NAMESPACE "KnightSocketPresentation"

namespace
{
const FLinearColor Primary = KnightMaintenancePresentation::Primary;
const FLinearColor Secondary = KnightMaintenancePresentation::Secondary;

UCommonTextBlock* Text(UWidgetTree* Tree, FName Name, const FText& Value, int32 Pixels = 24,
	bool bCenter = false, FLinearColor Color = Primary)
{
	UCommonTextBlock* Label = Tree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(), Name);
	Label->SetFont(FKnightHoloSurface::MakeFont(Pixels >= 26 ? TEXT("Bold") : TEXT("Regular"), FMath::RoundToInt(Pixels * .75f)));
	Label->SetText(Value); Label->SetAutoWrapText(true);
	Label->SetJustification(bCenter ? ETextJustify::Center : ETextJustify::Left);
	Label->SetColorAndOpacity(FSlateColor(Color)); Label->SetVisibility(ESlateVisibility::HitTestInvisible);
	return Label;
}
UBorder* Frame(UWidgetTree* Tree, FName Name)
{
	UBorder* Result = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
	FSlateBrush Brush; Brush.DrawAs = ESlateBrushDrawType::NoDrawType;
	Result->SetBrush(Brush); Result->SetPadding(FMargin(0.f));
	Result->SetVisibility(ESlateVisibility::SelfHitTestInvisible); return Result;
}
UVerticalBoxSlot* Add(UVerticalBox* Box, UWidget* Child, float Bottom = 12.f)
{
	auto* Cell = Box->AddChildToVerticalBox(Child); Cell->SetPadding(FMargin(0.f, 0.f, 0.f, Bottom)); return Cell;
}
void Line(UWidgetTree* Tree, UVerticalBox* Box)
{
	// A hologram line: on the tilted glass it follows the perspective smoothly, where a 1px image steps into dashes.
	UKnightHoloDecor* const Divider = UKnightHoloDecor::Make(Tree, EKnightHoloDecor::Divider,
		KnightHolo::Col(KnightHolo::Line, .5f), FVector2f(8.f, 3.f));
	Divider->SetVisibility(ESlateVisibility::HitTestInvisible); Add(Box, Divider, 14.f);
}
void Label(UCommonButtonBase* Button, const FText& Value)
{
	if (UFunction* Function = Button ? Button->FindFunction(TEXT("SetButtonText")) : nullptr)
	{
		struct { FText InText; } Params{ Value }; Button->ProcessEvent(Function, &Params);
	}
}
USizeBox* Artwork(UWidgetTree* Tree, UTexture2D* Texture, float Side)
{
	USizeBox* Size = Tree->ConstructWidget<USizeBox>(); Size->SetWidthOverride(Side); Size->SetHeightOverride(Side);
	UScaleBox* Fit = Tree->ConstructWidget<UScaleBox>(); Fit->SetStretch(EStretch::ScaleToFit);
	UImage* Image = Tree->ConstructWidget<UImage>(); Image->SetBrushFromTexture(Texture, true);
	Fit->AddChild(Image); Size->AddChild(Fit);
	Size->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); return Size;
}
UOverlay* ButtonContent(UWidgetTree* Tree, UCommonButtonBase* Button, UWidget* Content, const FText& AccessibleLabel)
{
	Label(Button, AccessibleLabel);
	if (UWidget* NativeLabel = Button->GetWidgetFromName(TEXT("Txt_Label"))) NativeLabel->SetVisibility(ESlateVisibility::Collapsed);
	UKnightMaintenanceStateExtension::SetAdditionalPressContent(Button, Content);
	UOverlay* Overlay = Tree->ConstructWidget<UOverlay>();
	UOverlaySlot* ButtonSlot = Overlay->AddChildToOverlay(Button);
	ButtonSlot->SetHorizontalAlignment(HAlign_Fill); ButtonSlot->SetVerticalAlignment(VAlign_Fill);
	if (Content->GetVisibility() != ESlateVisibility::Collapsed) Content->SetVisibility(ESlateVisibility::HitTestInvisible);
	UOverlaySlot* Cell = Overlay->AddChildToOverlay(Content);
	Cell->SetHorizontalAlignment(HAlign_Fill); Cell->SetVerticalAlignment(VAlign_Center); Cell->SetPadding(FMargin(12.f));
	return Overlay;
}
}

void UKnightMaintenanceWidget::BuildSocketPresentation()
{
	UCanvasPanel* Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	if (!Root || SocketColumns) return;
	UScaleBox* Backdrop = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("SocketArtwork"));
	Backdrop->SetStretch(EStretch::ScaleToFill);
	Backdrop->SetClipping(EWidgetClipping::ClipToBoundsAlways);
	UImage* Art = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SocketCarrierArt"));
	Art->SetBrushFromTexture(SocketBackgroundTexture, true);
	Art->SetColorAndOpacity(KnightMaintenancePresentation::ArtTint.CopyWithNewOpacity(.28f));
	Art->SetVisibility(ESlateVisibility::HitTestInvisible);
	Backdrop->AddChild(Art);
	UCanvasPanelSlot* ArtCell = Root->AddChildToCanvas(Backdrop);
	// Cover the chamber behind both panels. Cropping the tinted raster at the center
	// column leaves a visible rectangle on the two sides of the projection.
	ArtCell->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
	ArtCell->SetOffsets(FMargin(0.f)); ArtCell->SetZOrder(-8);
	Backdrop->SetVisibility(ESlateVisibility::Collapsed); SocketArtwork = Backdrop;

	UCanvasPanel* Columns = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("SocketColumns"));
	SocketColumns = Columns;
	UCanvasPanelSlot* Layout = Root->AddChildToCanvas(Columns);
	Layout->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f)); Layout->SetOffsets(FMargin(0.f)); Layout->SetZOrder(1);
	auto Column = [this, Columns](const TCHAR* Name, const FAnchors& Anchors, FMargin ContentPadding)
	{
		UBorder* Border = Frame(WidgetTree, Name); Border->SetPadding(ContentPadding);
		UCanvasPanelSlot* Cell = Columns->AddChildToCanvas(Border);
		Cell->SetAnchors(Anchors); Cell->SetOffsets(FMargin(0.f));
		return Border;
	};
	const float Inset = KnightMaintenancePresentation::PanelInset;
	UBorder* LeftFrame = Column(TEXT("SocketOwnedColumn"), KnightMaintenancePresentation::SideContentAnchors(.23f, false), FMargin(Inset, 174.f, Inset, 42.f));
	UBorder* CenterFrame = Column(TEXT("SocketAssignmentColumn"), FAnchors(.23f, 0.f, .77f, 1.f), FMargin(0.f));
	UBorder* RightFrame = Column(TEXT("SocketEffectsColumn"), KnightMaintenancePresentation::SideContentAnchors(.23f, true), FMargin(Inset, 174.f, Inset, 110.f));
	UVerticalBox* Left = WidgetTree->ConstructWidget<UVerticalBox>(); LeftFrame->SetContent(Left);
	UCanvasPanel* Center = WidgetTree->ConstructWidget<UCanvasPanel>(); CenterFrame->SetContent(Center);
	UVerticalBox* Right = WidgetTree->ConstructWidget<UVerticalBox>(); RightFrame->SetContent(Right);
	Add(Left, Text(WidgetTree, TEXT("SocketOwnedTitle"), LOCTEXT("Owned", "보유 소켓"), 28)); Line(WidgetTree, Left);
	SocketOwnedList = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SocketOwnedList"));
	KnightMaintenancePresentation::AlignItemList(SocketOwnedList);
	Add(Left, SocketOwnedList)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	SocketListStatus = Text(WidgetTree, TEXT("SocketListStatus"), FText::GetEmpty(), 22, false, Secondary); Add(Left, SocketListStatus, 0.f);
	auto* Carrier = WidgetTree->ConstructWidget<UKnightMaintenanceProjection>();
	Carrier->SetCarrier();
	auto* CarrierCell = Center->AddChildToCanvas(Carrier);
	CarrierCell->SetAnchors(FAnchors(0.f, .10f, 1.f, .725f));
	CarrierCell->SetOffsets(FMargin(0.f));
	UVerticalBox* Heading = WidgetTree->ConstructWidget<UVerticalBox>();
	Add(Heading, Text(WidgetTree, TEXT("SocketAssignmentTitle"), LOCTEXT("Assignments", "소켓 장착"), 36, true), 0.f);
	UCanvasPanelSlot* HeadingCell = Center->AddChildToCanvas(Heading);
	HeadingCell->SetAnchors(FAnchors(0.f, 0.f, 1.f, 0.f)); HeadingCell->SetOffsets(FMargin(40.f, 56.f, 40.f, 66.f));

	// The projected carrier is decorative. All three positions remain real CommonUI controls.
	// Normalize the row to the apparatus aperture; scale it uniformly so every
	// position stays square in one row, including the project's 720p DPI scale.
	UScaleBox* Fit = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("SocketCarrierPositions"));
	Fit->SetStretch(EStretch::ScaleToFit); Fit->SetStretchDirection(EStretchDirection::DownOnly);
	USizeBox* RowSize = WidgetTree->ConstructWidget<USizeBox>(); RowSize->SetWidthOverride(798.f); RowSize->SetHeightOverride(360.f);
	SocketSlotHost = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SocketSlotRow"));
	RowSize->AddChild(SocketSlotHost); Fit->AddChild(RowSize);
	UCanvasPanelSlot* RowCell = Center->AddChildToCanvas(Fit);
	RowCell->SetAnchors(FAnchors(.07f, .26f, .93f, .605f)); RowCell->SetOffsets(FMargin(0.f));

	UBorder* Readout = Frame(WidgetTree, TEXT("SocketAssignmentReadout"));
	Readout->SetBrush(KnightMaintenancePresentation::ReadoutBrush()); Readout->SetPadding(FMargin(28.f, 14.f));
	UCanvasPanelSlot* ReadoutCell = Center->AddChildToCanvas(Readout);
	ReadoutCell->SetAnchors(FAnchors(.06f, .703f, .94f, 1.f)); ReadoutCell->SetOffsets(FMargin(0.f, 0.f, 0.f, 48.f));
	UVerticalBox* ReadoutBody = WidgetTree->ConstructWidget<UVerticalBox>(); Readout->SetContent(ReadoutBody);
	SocketAssignmentSummary = Text(WidgetTree, TEXT("SocketAssignmentSummary"), FText::GetEmpty(), 26, true, KnightMaintenancePresentation::Highlight);
	Add(ReadoutBody, SocketAssignmentSummary, 8.f);
	UScrollBox* CenterScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SocketAssignmentScroll"));
	Add(ReadoutBody, CenterScroll, 8.f)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(); CenterScroll->AddChild(Body);
	SocketCandidateText = Text(WidgetTree, TEXT("SocketCandidateText"), FText::GetEmpty(), 22, true);
	Add(Body, SocketCandidateText, 8.f);
	SocketFeedbackText = Text(WidgetTree, TEXT("SocketFeedback"), FText::GetEmpty(), 20, false, Secondary);
	Add(Body, SocketFeedbackText, 0.f);
	const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr, TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
	UHorizontalBox* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
	auto Action = [this, ButtonClass, Actions](const TCHAR* Name, const FText& Caption, bool bEquip)
	{
		UCommonButtonBase* Button = ButtonClass ? CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass, Name) : nullptr;
		if (!Button) return Button;
		Label(Button, Caption); KnightMaintenancePresentation::ConfigureButton(Button, false);
		Button->OnClicked().AddWeakLambda(this, [this, bEquip]() { if (bEquip) RequestSocketEquip(true); else RequestSocketUnequip(true); });
		USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(); Size->SetMinDesiredHeight(62.f); Size->AddChild(Button);
		UHorizontalBoxSlot* Cell = Actions->AddChildToHorizontalBox(Size); Cell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Cell->SetPadding(FMargin(bEquip ? 0.f : KnightMaintenancePresentation::ControlGap, 0.f, 0.f, 0.f)); return Button;
	};
	SocketEquipButton = Action(TEXT("SocketEquipAction"), LOCTEXT("Equip", "장착"), true);
	SocketUnequipButton = Action(TEXT("SocketUnequipAction"), LOCTEXT("Unequip", "해제"), false);
	Add(ReadoutBody, Actions, 0.f);
	SocketDetailTitle = Text(WidgetTree, TEXT("SocketDetailTitle"), FText::GetEmpty(), 28);
	Add(Right, SocketDetailTitle); Line(WidgetTree, Right);
	UScrollBox* Details = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SocketEffectsScroll"));
	Add(Right, Details)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UVerticalBox* DetailBody = WidgetTree->ConstructWidget<UVerticalBox>(); Details->AddChild(DetailBody);
	SocketDetailDescription = Text(WidgetTree, TEXT("SocketDetailDescription"), FText::GetEmpty(), 22, false, Secondary);
	SocketDetailDescription->SetVisibility(ESlateVisibility::Collapsed);
	Add(DetailBody, SocketDetailDescription, 0.f);
	SocketEffectsText = Text(WidgetTree, TEXT("SocketEffectsText"), FText::GetEmpty(), 23, false, Secondary); Add(DetailBody, SocketEffectsText, 0.f);
	Columns->SetVisibility(ESlateVisibility::Collapsed);
}

void UKnightMaintenanceWidget::RebuildSocketList()
{
	if (!SocketOwnedList || !SocketSlotHost || !WidgetTree) return;
	const FFocusReturn SlotFocus = RememberFocus(EFocusList::SocketSlots);
	const FFocusReturn ItemFocus = RememberFocus(EFocusList::SocketItems);
	SocketOwnedList->ClearChildren(); SocketSlotHost->ClearChildren();
	Entries.Reset(); // Retire hidden Crafting rows from the shared confirm-key route.
	SocketListButtons.Reset(); SocketSlotButtons.Reset(); SocketCandidateButtons.Reset(); SocketCandidateIds.Reset();
	UknightProgressionSubsystem* Progression = GetProgression();
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const FString Profile = Saves ? Saves->GetActiveSlotId() : FString();
	const int32 Unlocked = Progression ? Progression->GetUnlockedSharedSocketSlots() : 0;
	TArray<FKnightSocketAssignment> Assignments;
	if (Progression) Progression->GetSocketAssignments(Assignments);
	if (SocketSelectionProfileId != Profile)
	{
		SelectedSocketSlot = INDEX_NONE; SelectedSocketCandidateId = FPrimaryAssetId(); SelectedSocketItem = nullptr;
		SocketSelectionProfileId.Reset(); SocketFeedback = FText::GetEmpty();
	}
	if (SelectedSocketSlot >= FMath::Min(Unlocked, 3) || SelectedSocketSlot < INDEX_NONE) SelectedSocketSlot = INDEX_NONE;
	const auto ButtonClass = LoadClass<UCommonButtonBase>(nullptr, TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
	if (!ButtonClass || !GetOwningPlayer()) return;
	auto Button = [this, ButtonClass](FName Name, bool bSelected)
	{
		auto* Result = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass, Name);
		KnightMaintenancePresentation::ConfigureButton(Result, true);
		Result->SetStyle(UKnightMaintenanceRowStyle::StaticClass());
		UKnightMaintenanceStateExtension::SetFrameSelection(Result, true); // 선택은 테두리를 밝게 해서 보여 준다
		if (bSelected) Result->SetIsSelected(true, false); else Result->ClearSelection();
		SocketListButtons.Add(Result); return Result;
	};
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const bool bUnlocked = Index < Unlocked;
		const FKnightSocketAssignment* Assignment = Assignments.IsValidIndex(Index) ? &Assignments[Index] : nullptr;
		const auto* Item = Assignment ? Assignment->Item.Get() : nullptr;
		const FText State = !bUnlocked ? LOCTEXT("Locked", "잠김") : Item ? Item->DisplayName
			: Assignment && Assignment->ItemId.IsValid() ? LOCTEXT("Unknown", "장착 정보 확인 불가") : LOCTEXT("Empty", "빈 슬롯");
		UCommonButtonBase* SlotButton = Button(FName(*FString::Printf(TEXT("Phase8_SocketSlot%d"), Index)), SelectedSocketSlot == Index);
		// The projected socket draws its own circular bezel. Keep the original square navigation target.
		SlotButton->SetStyle(UKnightHoloBackButtonStyle::StaticClass());
		SlotButton->SetIsLocked(!bUnlocked);
		SlotButton->OnClicked().AddWeakLambda(this, [this, Index, Profile]()
		{
			const auto* Current = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
			if (Current && Current->GetActiveSlotId() == Profile) SelectSocketSlot(Index);
		});
		UVerticalBox* Cell = WidgetTree->ConstructWidget<UVerticalBox>();
		Add(Cell, Text(WidgetTree, NAME_None, FText::Format(LOCTEXT("Position", "소켓 {0}"), Index + 1), 26, true, Primary), 8.f);
		UTexture2D* Icon = Item ? Item->Icon.LoadSynchronous() : nullptr;
		USizeBox* Square = WidgetTree->ConstructWidget<USizeBox>(); Square->SetWidthOverride(226.f); Square->SetHeightOverride(226.f);
		UOverlay* Layers = WidgetTree->ConstructWidget<UOverlay>();
		auto* Dial = WidgetTree->ConstructWidget<UKnightMaintenanceProjection>();
		Dial->ObserveSocket(SlotButton, Icon != nullptr, Index);
		auto* DialCell = Layers->AddChildToOverlay(Dial);
		DialCell->SetHorizontalAlignment(HAlign_Fill); DialCell->SetVerticalAlignment(VAlign_Fill);
		auto* HitCell = Layers->AddChildToOverlay(ButtonContent(WidgetTree, SlotButton, Artwork(WidgetTree, Icon, 114.f), State));
		HitCell->SetHorizontalAlignment(HAlign_Fill); HitCell->SetVerticalAlignment(VAlign_Fill);
		Square->AddChild(Layers);
		Add(Cell, Square, 8.f)->SetHorizontalAlignment(HAlign_Center);
		Add(Cell, Text(WidgetTree, NAME_None, State, 21, true, bUnlocked ? KnightMaintenancePresentation::Highlight : Secondary), 0.f);
		auto* Position = SocketSlotHost->AddChildToHorizontalBox(Cell);
		Position->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Position->SetPadding(FMargin(10.f, 0.f));
		SocketSlotButtons.Add(SlotButton);
	}
	TArray<FknightItemStack> Owned;
	const bool bOwnedComplete = Progression && Progression->GetOwnedSockets(Owned);
	Owned.Sort([](const FknightItemStack& A, const FknightItemStack& B) { return A.Item && B.Item ? A.Item->DisplayName.ToString() < B.Item->DisplayName.ToString() : A.Item != nullptr; });
	const bool bHasItemIcons = Owned.ContainsByPredicate([](const FknightItemStack& Stack)
	{
		return Stack.Item && !Stack.Item->Icon.IsNull() && Stack.Count > 0;
	});
	SelectedSocketItem = nullptr;
	for (const FknightItemStack& Stack : Owned)
	{
		const auto* Item = Cast<UknightSocketItemDefinition>(Stack.Item);
		if (!Item || Stack.Count <= 0) continue;
		const FPrimaryAssetId Id = Item->GetPrimaryAssetId();
		if (Id == SelectedSocketCandidateId) SelectedSocketItem = Item;
		UCommonButtonBase* Row = Button(FName(*FString::Printf(TEXT("Phase8_SocketCandidate%d"), SocketCandidateButtons.Num())), Id == SelectedSocketCandidateId);
		UKnightMaintenanceStateExtension::SetEquipped(Row, Assignments.ContainsByPredicate([&Id](const FKnightSocketAssignment& Assignment)
		{
			return Assignment.ItemId == Id;
		}));
		Row->OnClicked().AddWeakLambda(this, [this, Item, Profile]()
		{
			const auto* Current = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
			if (Current && Current->GetActiveSlotId() == Profile) SelectSocketCandidate(Item);
		});
		UHorizontalBox* Content = WidgetTree->ConstructWidget<UHorizontalBox>();
		if (bHasItemIcons)
		{
			auto* Icon = Artwork(WidgetTree, Item->Icon.LoadSynchronous(), 60.f);
			if (Icon->GetVisibility() == ESlateVisibility::Collapsed) Icon->SetVisibility(ESlateVisibility::Hidden);
			auto* IconCell = Content->AddChildToHorizontalBox(Icon);
			IconCell->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
			IconCell->SetVerticalAlignment(VAlign_Center);
		}
		UVerticalBox* Labels = WidgetTree->ConstructWidget<UVerticalBox>();
		// 장착한 줄은 오른쪽 위에 '장착 중' 표시가 겹쳐 그려진다. 이름이 그 밑으로 들어가지 않게 오른쪽을 비워 둔다
		// (아이콘이 있으면 이름이 오른쪽으로 밀려 겹치기 쉽다). 표시 글자 폭이 바뀌면 이 여백도 같이 맞춘다.
		constexpr float EquippedBadgeReserve = 56.f;
		Add(Labels, Text(WidgetTree, NAME_None, Item->DisplayName, 24), 8.f)->SetPadding(FMargin(0.f, 0.f, EquippedBadgeReserve, 8.f));
		Add(Labels, Text(WidgetTree, NAME_None, FText::Format(LOCTEXT("Quantity", "보유 {0} · 사용 가능 {1}"), Stack.Count, Progression->GetAvailableSocketItemCount(Item)), 20, false, Secondary), 0.f);
		UHorizontalBoxSlot* LabelsSlot = Content->AddChildToHorizontalBox(Labels); LabelsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); LabelsSlot->SetVerticalAlignment(VAlign_Center);
		USizeBox* RowSize = WidgetTree->ConstructWidget<USizeBox>(); RowSize->SetMinDesiredHeight(104.f);
		RowSize->AddChild(ButtonContent(WidgetTree, Row, Content, Item->DisplayName));
		Cast<UScrollBoxSlot>(SocketOwnedList->AddChild(RowSize))->SetPadding(KnightMaintenancePresentation::ListRowPadding);
		SocketCandidateButtons.Add(Row); SocketCandidateIds.Add(Id);
	}
	if (!SelectedSocketItem) SelectedSocketCandidateId = FPrimaryAssetId();
	SocketListStatus->SetText(!bOwnedComplete ? LOCTEXT("Incomplete", "일부 보유 소켓 정의를 확인할 수 없습니다.")
		: Owned.IsEmpty() ? LOCTEXT("NoOwned", "보유 소켓이 없습니다.") : LOCTEXT("Choose", "장착할 소켓을 선택하세요."));
	RefreshCurrency(); RefreshSocketDetails();
	RestoreFocus(SlotFocus);
	RestoreFocus(ItemFocus);
}

#undef LOCTEXT_NAMESPACE
