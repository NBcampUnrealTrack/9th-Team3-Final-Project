#include "Widgets/knightSettingRow.h"
#include "Input/KnightMenuHints.h"
#include "Menu/UI/KnightHoloSurface.h"

#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "InputCoreTypes.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "knightUI"

UknightSettingRow::UknightSettingRow(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// A full-width row should not grow on hover like a menu button.
	HoverScale = 1.f;
	PressedScale = 1.f;
}

void UknightSettingRow::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ConfigureSettingsButton(0);
	if (auto* Height = Cast<USizeBox>(GetWidgetFromName(TEXT("SizeBox_Height"))))
	{
		Height->SetHeightOverride(52.f);
		if (auto* Placement = Cast<UOverlaySlot>(Height->Slot)) Placement->SetPadding(FMargin(24.f, 0.f, 18.f, 0.f));
	}
	if (Txt_Value) Txt_Value->SetFont(FKnightHoloSurface::MakeFont(TEXT("SemiBold"), 18));
	for (const TCHAR* Name : {TEXT("Btn_Prev_Glyph"), TEXT("Btn_Next_Glyph")})
		if (auto* Arrow = Cast<UCommonTextBlock>(GetWidgetFromName(Name))) Arrow->SetColorAndOpacity(FLinearColor(KnightHolo::Accent));
	if (auto* Rule = GetWidgetFromName(TEXT("Rule_Row"))) Rule->SetRenderOpacity(.24f);
	OnClicked().AddUObject(this, &ThisClass::HandleRowClicked);
	if (Btn_Prev)
	{
		Btn_Prev->OnClicked.AddUniqueDynamic(this, &ThisClass::HandlePrevClicked);
	}
	if (Btn_Next)
	{
		Btn_Next->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleNextClicked);
	}
	if (Slider_Value)
	{
		FSliderStyle Track = Slider_Value->GetWidgetStyle();
		Track.NormalBarImage.TintColor = KnightHolo::Col(KnightHolo::Line, .65f);
		Track.HoveredBarImage.TintColor = FLinearColor(KnightHolo::Line);
		Track.NormalThumbImage.TintColor = FLinearColor(KnightHolo::Accent);
		Track.HoveredThumbImage.TintColor = FLinearColor(KnightHolo::Ink);
		Slider_Value->SetWidgetStyle(Track);
		// The builder makes the slider and the arrows unfocusable: focus stays on the row, they only take the mouse.
		Slider_Value->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleSliderChanged);
	}
}

void UknightSettingRow::Setup(const FKnightSettingItem& InItem)
{
	if (InItem.Id == TEXT("ButtonIcons") && Txt_Value && !ButtonPreview)
	{
		SetupButtonPreview();
	}
	if (InItem.Type == EKnightSettingControl::Key && Txt_Value && !BindingGlyph)
	{
		if (auto* Columns = Cast<UHorizontalBox>(Txt_Value->GetParent()))
		{
			Columns->RemoveChild(Txt_Value);
			SecondaryText = WidgetTree->ConstructWidget<UCommonTextBlock>();
			SecondaryText->SetFont(Txt_Value->GetFont());
			BindingGlyph = WidgetTree->ConstructWidget<UknightInputGlyph>();
			SecondaryGlyph = WidgetTree->ConstructWidget<UknightInputGlyph>();
			auto MakeCell = [this, Columns](UCommonTextBlock& Text, UknightInputGlyph& Glyph)
			{
				// Binding columns describe the device being edited, even with pinned HUD prompts.
				Glyph.SetFollowInputDevice(true);
				Glyph.SetHoloLook(true);
				auto* Cell = WidgetTree->ConstructWidget<UBorder>();
				Cell->SetPadding(FMargin(4, 2));
				Cell->SetVisibility(ESlateVisibility::HitTestInvisible);
				auto* Content = WidgetTree->ConstructWidget<UOverlay>();
				for (UWidget* Child : {static_cast<UWidget*>(&Text), static_cast<UWidget*>(&Glyph)})
				{
					auto* Placement = Content->AddChildToOverlay(Child);
					Placement->SetHorizontalAlignment(HAlign_Center);
					Placement->SetVerticalAlignment(VAlign_Center);
				}
				Cell->SetContent(Content);
				auto* Column = Columns->AddChildToHorizontalBox(Cell);
				Column->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				Column->SetPadding(FMargin(3, 1));
				return Cell;
			};
			PrimaryCell = MakeCell(*Txt_Value, *BindingGlyph);
			SecondaryCell = MakeCell(*SecondaryText, *SecondaryGlyph);
		}
	}
	if (InItem.Type == EKnightSettingControl::Dropdown)
	{
		// One arrow pointing down instead of the pair: the value opens a list.
		if (Btn_Prev) Btn_Prev->SetVisibility(ESlateVisibility::Collapsed);
		if (Btn_Next) Btn_Next->SetRenderTransformAngle(90.f);
	}
	SetButtonText(InItem.Label);
	SetToolTipText(InItem.Description);
	if (Txt_Label) Txt_Label->SetToolTipText(InItem.Label);
	if (Slider_Value)
	{
		bUpdating = true;
		Slider_Value->SetMinValue(InItem.Min);
		Slider_Value->SetMaxValue(InItem.Max);
		Slider_Value->SetStepSize(1.f);
		bUpdating = false;
	}
	Refresh(InItem);
}

void UknightSettingRow::Refresh(const FKnightSettingItem& InItem)
{
	Item = InItem;
	SetIsEnabled(Item.bEnabled);
	if (Slider_Value)
	{
		bUpdating = true;
		Slider_Value->SetValue(FCString::Atof(*Item.Value));
		bUpdating = false;
	}
	if (Img_Dirty)
	{
		Img_Dirty->SetVisibility(Item.bDirty ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	RefreshValueText();
	if (Txt_Value) Txt_Value->SetToolTipText(Txt_Value->GetText());
}

void UknightSettingRow::RefreshValueText()
{
	if (!Txt_Value)
	{
		return;
	}
	switch (Item.Type)
	{
	case EKnightSettingControl::Slider:
		Txt_Value->SetText(FText::AsNumber(FMath::RoundToInt(FCString::Atof(*Item.Value))));
		break;
	case EKnightSettingControl::Key:
		RefreshBindingCells();
		break;
	default:
	{
		// 값은 언어와 상관없는 키라서, 같은 순서의 OptionLabels에서 보여 줄 이름을 찾는다
		const int32 Index = Item.Options.IndexOfByKey(Item.Value);
		Txt_Value->SetText(Item.OptionLabels.IsValidIndex(Index) ? Item.OptionLabels[Index] : FText::AsCultureInvariant(Item.Value));
		if (ButtonPreview) RefreshButtonPreview();
		break;
	}
	}
}

namespace
{
	struct FFaceButtonPlacement
	{
		FName Name;
		FKey Key;
		FVector2D Direction;
	};

	const FFaceButtonPlacement FaceButtons[] = {
		{TEXT("PadFaceTop"), EKeys::Gamepad_FaceButton_Top, {0, -1}},
		{TEXT("PadFaceLeft"), EKeys::Gamepad_FaceButton_Left, {-1, 0}},
		{TEXT("PadFaceRight"), EKeys::Gamepad_FaceButton_Right, {1, 0}},
		{TEXT("PadFaceBottom"), EKeys::Gamepad_FaceButton_Bottom, {0, 1}}
	};
}

void UknightSettingRow::SetupButtonPreview()
{
	auto* Rotator = Cast<UHorizontalBox>(Txt_Value->GetParent());
	auto* HeightBox = Cast<USizeBox>(GetWidgetFromName(TEXT("SizeBox_Height")));
	if (!Rotator || !HeightBox) return;

	// Keep the arrows in place while switching between text and the four-button layout.
	constexpr float Diameter = 28.f;
	constexpr float Offset = 22.f;
	constexpr float Extent = Diameter + 2.f * Offset;
	HeightBox->SetHeightOverride(Extent + 8.f);
	auto* Box = WidgetTree->ConstructWidget<USizeBox>();
	Box->SetWidthOverride(Extent);
	Box->SetHeightOverride(Extent);
	Rotator->InsertChildAt(Rotator->GetChildIndex(Txt_Value) + 1, Box, Txt_Value->Slot);
	ButtonPreview = Box;
	auto* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	Box->SetContent(Canvas);

	FSlateFontInfo Font = Txt_Value->GetFont();
	Font.Size = 15;
	Font.TypefaceFontName = TEXT("SemiBold");
	const FLinearColor Ink(KnightHolo::Ink);
	FSlateRoundedBoxBrush Brush(FLinearColor(KnightHolo::Tint), Diameter * .5f, FLinearColor(KnightHolo::Line), 1.5f);
	Brush.OutlineSettings.bUseBrushTransparency = true;
	for (const auto& Face : FaceButtons)
	{
		auto* Cap = WidgetTree->ConstructWidget<UBorder>();
		Cap->SetBrush(Brush);
		Cap->SetPadding(FMargin(0));
		Cap->SetHorizontalAlignment(HAlign_Center);
		Cap->SetVerticalAlignment(VAlign_Center);
		auto* Placement = Canvas->AddChildToCanvas(Cap);
		Placement->SetPosition(FVector2D(Offset, Offset) + Face.Direction * Offset);
		Placement->SetSize(FVector2D(Diameter, Diameter));
		auto* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Face.Name);
		Label->SetFont(Font);
		Label->SetColorAndOpacity(Ink);
		Cap->SetContent(Label);
		FaceLabels.Add(Label);
	}
}

void UknightSettingRow::RefreshButtonPreview()
{
	const bool bShowButtons = Item.Value != TEXT("Auto") && Item.Value != TEXT("Keyboard");
	Txt_Value->SetVisibility(bShowButtons ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	ButtonPreview->SetVisibility(bShowButtons ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShowButtons) return;

	const FName Pad(*Item.Value);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(FaceButtons); ++Index)
	{
		FaceLabels[Index]->SetText(UknightInputGlyph::GetKeyLabel(FaceButtons[Index].Key, Pad));
	}
}

bool UknightSettingRow::IsUsingGamepad() const
{
	const auto* Player = GetOwningLocalPlayer();
	const auto* Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	return Device && Device->IsGamepad();
}

void UknightSettingRow::RefreshBindingCells()
{
	const FKey PrimaryKey(*Item.Value);
	if (!PrimaryCell)
	{
		if (Txt_Value) Txt_Value->SetText(PrimaryKey.GetDisplayName(false));
		return;
	}
	const bool bPad = IsUsingGamepad();
	const bool bFocused = HasKeyboardFocus() || HasFocusedDescendants();
	for (const bool bSecondary : {false, true})
	{
		auto* Cell = bSecondary ? SecondaryCell.Get() : PrimaryCell.Get();
		auto* Glyph = bSecondary ? SecondaryGlyph.Get() : BindingGlyph.Get();
		auto* Text = bSecondary ? SecondaryText.Get() : Txt_Value.Get();
		const FKey Key = bSecondary ? Item.SecondaryKey : PrimaryKey;
		const bool bCellSelected = !Item.bFixedBinding && !bPad && bSecondarySelected == bSecondary;
		const bool bWaiting = bCapturingKey && bSecondarySelected == bSecondary;
		const bool bShowGlyph = !bWaiting && (bPad ? !bSecondary && Item.GamepadKey.IsValid() : Key.IsValid());
		Glyph->SetShortcut(Key, bSecondary ? EKeys::Invalid : Item.GamepadKey);
		Glyph->SetVisibility(bShowGlyph ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Text->SetText(bWaiting ? LOCTEXT("SettingKeyWaiting", "키를 누르세요") : bShowGlyph
			? (bPad ? Item.GamepadKey : Key).GetDisplayName(false) : INVTEXT("—"));
		Text->SetVisibility(bShowGlyph ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		Cell->SetVisibility(bPad && bSecondary && !bWaiting ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
		const bool bHighlight = bCellSelected && (bFocused || bWaiting);
		const FLinearColor Stroke = bHighlight ? FLinearColor(KnightHolo::Accent) : KnightHolo::Col(KnightHolo::Line, .45f);
		FSlateRoundedBoxBrush CellBrush(KnightHolo::Col(KnightHolo::Tint, bHighlight ? .9f : .45f), 0.f, Stroke, 1.f);
		CellBrush.OutlineSettings.bUseBrushTransparency = true;
		Cell->SetBrush(CellBrush);
	}
}

void UknightSettingRow::NativeOnHovered()
{
	Super::NativeOnHovered();
	OnFocused.ExecuteIfBound(this, false);
}

void UknightSettingRow::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	if (Item.Type == EKnightSettingControl::Key) RefreshBindingCells();
	OnFocused.ExecuteIfBound(this, true);
}

void UknightSettingRow::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	SetCapturingKey(false);
	if (Item.Type == EKnightSettingControl::Key) RefreshBindingCells();
}

FReply UknightSettingRow::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	OnFocused.ExecuteIfBound(this,true);
	if (bCapturingKey)
	{
		if (!InKeyEvent.IsRepeat()) FinishKeyCapture(InKeyEvent.GetKey());
		return FReply::Handled();
	}
	// Left / right change the value. Caught in preview: otherwise Slate turns them into focus navigation first,
	// which would jump out of the list.
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Delete && Item.Type == EKnightSettingControl::Key && bSecondarySelected && !IsUsingGamepad() && !Item.bFixedBinding)
	{
		if (!InKeyEvent.IsRepeat()) OnBindingEdited.ExecuteIfBound(Item.Id, EKeys::Invalid, true);
		return FReply::Handled();
	}
	if (Key == EKeys::Left || Key == EKeys::Right || Key==EKeys::Gamepad_DPad_Left || Key==EKeys::Gamepad_DPad_Right)
	{
		if (Item.Type != EKnightSettingControl::Key)
		{
			Step(Key == EKeys::Right || Key==EKeys::Gamepad_DPad_Right ? 1 : -1);
		}
		else if (!IsUsingGamepad() && !Item.bFixedBinding)
		{
			bSecondarySelected = Key == EKeys::Right;
			RefreshBindingCells();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UknightSettingRow::NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bCapturingKey)
	{
		FinishKeyCapture(InMouseEvent.GetEffectingButton());
		return FReply::Handled();
	}
	if (SecondaryCell && !Item.bFixedBinding)
	{
		const FVector2D Position = InMouseEvent.GetScreenSpacePosition();
		const bool bHitSecondary = SecondaryCell->GetCachedGeometry().IsUnderLocation(Position);
		const bool bLeftClick = InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton;
		if (bLeftClick && (bHitSecondary || PrimaryCell->GetCachedGeometry().IsUnderLocation(Position)))
		{
			bSecondarySelected = bHitSecondary;
			SetFocus();
			SetCapturingKey(true);
			return FReply::Handled();
		}
		if (bHitSecondary && InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
		{
			bSecondarySelected = true;
			SetFocus();
			OnBindingEdited.ExecuteIfBound(Item.Id, EKeys::Invalid, true);
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewMouseButtonDown(InGeometry, InMouseEvent);
}

void UknightSettingRow::HandleRowClicked()
{
	if (Item.Type == EKnightSettingControl::Dropdown)
	{
		if (GetIsEnabled() && Item.Options.Num() > 0) OnDropdownRequested.ExecuteIfBound(this);
	}
	else if (Item.Type == EKnightSettingControl::Rotator)
	{
		Step(1);
	}
	else if (Item.Type == EKnightSettingControl::Key && !Item.bFixedBinding)
	{
		if (!IsUsingGamepad()) SetCapturingKey(true);
	}
}

void UknightSettingRow::HandlePrevClicked() { Step(-1); }
void UknightSettingRow::HandleNextClicked()
{
	if (Item.Type == EKnightSettingControl::Dropdown) HandleRowClicked();
	else Step(1);
}

void UknightSettingRow::PickOption(int32 Index)
{
	if (!GetIsEnabled() || !Item.Options.IsValidIndex(Index) || Item.Options[Index] == Item.Value) return;
	PlayChangeSound();
	Edit(Item.Options[Index]);
}

FSlateRect UknightSettingRow::GetDropdownAnchor() const
{
	const UWidget* const Control = Txt_Value && Txt_Value->GetParent() ? static_cast<const UWidget*>(Txt_Value->GetParent()) : static_cast<const UWidget*>(this);
	const FGeometry& Geometry = Control->GetCachedGeometry();
	const FVector2D TopLeft = Geometry.LocalToAbsolute(FVector2D::ZeroVector);
	const FVector2D BottomRight = Geometry.LocalToAbsolute(Geometry.GetLocalSize());
	return FSlateRect(TopLeft.X, TopLeft.Y, BottomRight.X, BottomRight.Y);
}

FSlateFontInfo UknightSettingRow::GetValueFont() const
{
	return Txt_Value ? Txt_Value->GetFont() : FCoreStyle::GetDefaultFontStyle("Regular", 18);
}

void UknightSettingRow::HandleSliderChanged(float Value)
{
	if (bUpdating)
	{
		return;
	}
	const FString NewValue = FString::SanitizeFloat(FMath::RoundToFloat(Value));
	if (NewValue != Item.Value)
	{
		PlayChangeSound();
		Edit(NewValue);
	}
}

float UknightSettingRow::GetSliderStep() const
{
	const float Range = Item.Max - Item.Min;
	return Range <= 50.f ? 1.f : (Range <= 100.f ? 5.f : 10.f);
}

void UknightSettingRow::Step(int32 Direction)
{
	if (!GetIsEnabled())
	{
		return;
	}
	if ((Item.Type == EKnightSettingControl::Rotator || Item.Type == EKnightSettingControl::Dropdown) && Item.Options.Num() > 0)
	{
		// Wraps around, so a two-option switch flips either way.
		const int32 Current = FMath::Max(0, Item.Options.IndexOfByKey(Item.Value));
		const int32 Next = (Current + Direction + Item.Options.Num()) % Item.Options.Num();
		PlayChangeSound();
		Edit(Item.Options[Next]);
	}
	else if (Item.Type == EKnightSettingControl::Slider)
	{
		const float Current = FCString::Atof(*Item.Value);
		const float StepSize = GetSliderStep();
		const float Next = FMath::Clamp(FMath::GridSnap(Current + Direction * StepSize, StepSize), Item.Min, Item.Max);
		if (!FMath::IsNearlyEqual(Next, Current))
		{
			PlayChangeSound();
			Edit(FString::SanitizeFloat(Next));
		}
	}
}

void UknightSettingRow::Edit(const FString& Value)
{
	// Shown at once; the screen's refresh confirms it (or puts back a rejected value).
	Item.Value = Value;
	RefreshValueText();
	OnEdited.ExecuteIfBound(Item.Id, Value);
}

void UknightSettingRow::SetCapturingKey(bool bCapturing)
{
	if (bCapturingKey == bCapturing)
	{
		return;
	}
	bCapturingKey = bCapturing;
	RefreshValueText();
}

void UknightSettingRow::FinishKeyCapture(const FKey& Key)
{
	SetCapturingKey(false);
	if (KnightMenuHints::Back.Matches(Key) || Key == KnightMenuHints::Pause.Gamepad || !Key.IsValid())
	{
		return;
	}
	OnBindingEdited.ExecuteIfBound(Item.Id, Key, bSecondarySelected);
}

void UknightSettingRow::PlayChangeSound()
{
	const double Now = FPlatformTime::Seconds();
	if (ChangeSound && Now - LastSoundTime >= ChangeSoundInterval)
	{
		LastSoundTime = Now;
		UGameplayStatics::PlaySound2D(this, ChangeSound);
	}
}

#undef LOCTEXT_NAMESPACE
