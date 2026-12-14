#include "Input/knightInputGlyph.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonInputSubsystem.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Input/knightInputPromptDevice.h"
#include "Templates/UnrealTemplate.h"

namespace
{
	struct FPalette
	{
		FLinearColor Ink, Outline, Face, Pressed;
	};
	// Grey keycaps of the HUD and maintenance screens.
	const FPalette Plain{ FLinearColor(FColor(234, 232, 228)), FLinearColor(FColor(190, 189, 185)), FLinearColor(FColor(42, 43, 44)), FLinearColor(FColor(234, 140, 57)) };
	// Line keycaps of the lobby holograms: dark glass, blue line, ice-cyan legend.
	const FPalette Holo{ FLinearColor(FColor(150, 214, 245)), FLinearColor(FColor(96, 156, 200)).CopyWithNewOpacity(.85f),
		FLinearColor(FColor(8, 16, 26)).CopyWithNewOpacity(.7f), FLinearColor(FColor(120, 218, 255)) };
	const FPalette* Colors = &Plain;

	// The outline must fade with its parent when a menu closes.
	FSlateRoundedBoxBrush GlyphBrush(const FLinearColor& Fill, FVector4 Radii, float Stroke)
	{
		FSlateRoundedBoxBrush Brush(Fill, Radii, Colors->Outline, Stroke);
		Brush.OutlineSettings.bUseBrushTransparency = true;
		return Brush;
	}

	UTextBlock* Text(UWidgetTree& Tree, const FText& Label, const FSlateFontInfo& Font)
	{
		UTextBlock* Block = Tree.ConstructWidget<UTextBlock>();
		Block->SetText(Label);
		Block->SetFont(Font);
		Block->SetColorAndOpacity(Colors->Ink);
		return Block;
	}

	USizeBox* Size(UWidgetTree& Tree, UWidget* Child, float Width, float Height)
	{
		USizeBox* Box = Tree.ConstructWidget<USizeBox>();
		Box->SetContent(Child);
		Box->SetWidthOverride(Width);
		Box->SetHeightOverride(Height);
		return Box;
	}

	// Rounded UMG shapes keep the outline and the highlighted physical switch legible at any DPI.
	UWidget* Mouse(UWidgetTree& Tree, FKey Key)
	{
		UCanvasPanel* Canvas = Tree.ConstructWidget<UCanvasPanel>();
		auto Shape = [&](float X, float Y, float W, float H, const FLinearColor& Fill, FVector4 Radii, float Stroke = 0.f)
		{
			UImage* Image = Tree.ConstructWidget<UImage>();
			Image->SetBrush(GlyphBrush(Fill, Radii, Stroke));
			UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Image);
			Slot->SetPosition(FVector2D(X, Y));
			Slot->SetSize(FVector2D(W, H));
			return Image;
		};

		Shape(3, 1, 26, 35, Colors->Face, FVector4(13,13,11,11), 1.4f);
		if (Key == EKeys::LeftMouseButton) Shape(4.5f, 2.5f, 11.5f, 15.5f, Colors->Pressed, FVector4(11,0,0,0));
		if (Key == EKeys::RightMouseButton) Shape(16, 2.5f, 11.5f, 15.5f, Colors->Pressed, FVector4(0,11,0,0));
		Shape(4, 18, 24, 1, Colors->Outline, FVector4(0,0,0,0));
		Shape(15.5f, 2, 1, 16, Colors->Outline, FVector4(0,0,0,0));
		const bool bWheel = Key == EKeys::MiddleMouseButton || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown;
		Shape(13, 7, 6, 10, bWheel ? Colors->Pressed : Colors->Face, FVector4(3,3,3,3), 1.f);
		if (Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown)
		{
			const float Angle = Key == EKeys::MouseScrollUp ? -40.f : 40.f;
			Shape(10, 25, 7, 2, Colors->Pressed, FVector4(1,1,1,1))->SetRenderTransformAngle(Angle);
			Shape(15, 25, 7, 2, Colors->Pressed, FVector4(1,1,1,1))->SetRenderTransformAngle(-Angle);
		}
		if (Key == EKeys::ThumbMouseButton || Key == EKeys::ThumbMouseButton2)
		{
			Shape(1, Key == EKeys::ThumbMouseButton ? 19 : 11, 4, 8, Colors->Pressed, FVector4(2,2,2,2));
		}
		return Size(Tree, Canvas, 32, 37);
	}

	struct FCap
	{
		FText Label;
		float Width = 32;
		FVector4 Radii = FVector4(4,4,4,4);
	};

	FCap KeyAppearance(FKey Key, FName Gamepad)
	{
		if (Key == EKeys::Mouse2D) return {NSLOCTEXT("knightUI", "MouseLookGlyph", "마우스"), 70};
		if (Key == EKeys::Escape) return {INVTEXT("Esc"), 37};
		if (Key == EKeys::BackSpace) return {INVTEXT("Bksp"), 48};
		if (Key == EKeys::SpaceBar) return {INVTEXT("Space"), 68};
		if (Key == EKeys::LeftControl) return {INVTEXT("L Ctrl"), 59};
		if (Key == EKeys::RightControl) return {INVTEXT("R Ctrl"), 59};
		if (Key == EKeys::LeftShift) return {INVTEXT("L Shift"), 72};
		if (Key == EKeys::RightShift) return {INVTEXT("R Shift"), 72};
		static const FKey Arrows[] = {EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right};
		static const TCHAR* const ArrowLabels[] = {TEXT("↑"), TEXT("↓"), TEXT("←"), TEXT("→")};
		for (int I = 0; I < UE_ARRAY_COUNT(Arrows); ++I)
			if (Key == Arrows[I]) return {FText::FromString(ArrowLabels[I])};

		if (Key.IsGamepadKey())
		{
			const FString Type = Gamepad.ToString();
			const bool bPS = Type.Contains(TEXT("Dual")) || Type.Contains(TEXT("PS4")) || Type.Contains(TEXT("PS5")) || Type.Contains(TEXT("PlayStation"));
			const bool bSwitchPro = Gamepad == TEXT("SwitchPro");
			static const FKey Faces[] = {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top};
			static const TCHAR* const XInput[] = {TEXT("A"),TEXT("B"),TEXT("X"),TEXT("Y")};
			static const TCHAR* const PS[] = {TEXT("×"),TEXT("○"),TEXT("□"),TEXT("△")};
			static const TCHAR* const SwitchPro[] = {TEXT("B"),TEXT("A"),TEXT("Y"),TEXT("X")};
			const auto* FaceLabels = bSwitchPro ? SwitchPro : bPS ? PS : XInput;
			const FVector4 Round(16,16,16,16);
			for (int I = 0; I < UE_ARRAY_COUNT(Faces); ++I)
				if (Key == Faces[I]) return {FText::FromString(FaceLabels[I]), 32, Round};
			if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder)
			{
				const bool bLeft = Key == EKeys::Gamepad_LeftShoulder;
				const TCHAR* Label = bPS ? (bLeft ? TEXT("L1") : TEXT("R1")) : (bLeft ? TEXT("LB") : TEXT("RB"));
				if (bSwitchPro) Label = bLeft ? TEXT("L") : TEXT("R");
				return {FText::FromString(Label), 43, FVector4(11,11,4,4)};
			}
			if (Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Gamepad_LeftTriggerAxis || Key == EKeys::Gamepad_RightTriggerAxis)
			{
				const bool bLeft = Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_LeftTriggerAxis;
				const TCHAR* Label = bPS ? (bLeft ? TEXT("L2") : TEXT("R2")) : (bLeft ? TEXT("LT") : TEXT("RT"));
				if (bSwitchPro) Label = bLeft ? TEXT("ZL") : TEXT("ZR");
				return {FText::FromString(Label), 40, FVector4(4,4,11,11)};
			}
			if (Key == EKeys::Gamepad_LeftThumbstick || Key == EKeys::Gamepad_RightThumbstick)
			{
				const bool bLeft = Key == EKeys::Gamepad_LeftThumbstick;
				if (bSwitchPro)
				{
					return {bLeft ? NSLOCTEXT("knightUI", "SwitchLeftStick", "L 스틱")
						: NSLOCTEXT("knightUI", "SwitchRightStick", "R 스틱"), 72, Round};
				}
				const TCHAR* Label = bPS ? (bLeft ? TEXT("L3") : TEXT("R3")) : (bLeft ? TEXT("LS") : TEXT("RS"));
				return {FText::FromString(Label), 34, Round};
			}
			if (Key == EKeys::Gamepad_Left2D || Key == EKeys::Gamepad_LeftX || Key == EKeys::Gamepad_LeftY)
				return {INVTEXT("L"), 32, Round};
			if (Key == EKeys::Gamepad_Right2D || Key == EKeys::Gamepad_RightX || Key == EKeys::Gamepad_RightY)
				return {INVTEXT("R"), 32, Round};
			if (Key == EKeys::Gamepad_Special_Right)
			{
				if (bPS) return {INVTEXT("Options"), 72};
				return {bSwitchPro ? INVTEXT("+") : INVTEXT("≡"), 32};
			}
			if (Key == EKeys::Gamepad_Special_Left) return {bSwitchPro ? INVTEXT("-") : INVTEXT("▣"), 32};
		}
		const FText Name = Key.IsValid() ? Key.GetDisplayName(false) : NSLOCTEXT("knightUI", "UnassignedGlyph", "미지정");
		return {Name, FMath::Max(32.f, 16.f + Name.ToString().Len() * 14.f)};
	}

	UWidget* DPad(UWidgetTree& Tree, const FKey& Key)
	{
		const FKey Directions[] = {EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left};
		const FVector2D Positions[] = {{11, 1}, {21, 11}, {11, 21}, {1, 11}};
		auto* Canvas = Tree.ConstructWidget<UCanvasPanel>();
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Directions); ++Index)
		{
			auto* Tile = Tree.ConstructWidget<UImage>();
			Tile->SetBrush(GlyphBrush(Key == Directions[Index] ? Colors->Pressed : Colors->Face, FVector4(2, 2, 2, 2), 1.f));
			auto* Slot = Canvas->AddChildToCanvas(Tile);
			Slot->SetPosition(Positions[Index]);
			Slot->SetSize(FVector2D(10, 10));
		}
		auto* Center = Tree.ConstructWidget<UImage>();
		Center->SetBrush(GlyphBrush(Colors->Face, FVector4(2, 2, 2, 2), 1.f));
		auto* CenterSlot = Canvas->AddChildToCanvas(Center);
		CenterSlot->SetPosition(FVector2D(11, 11));
		CenterSlot->SetSize(FVector2D(10, 10));
		return Size(Tree, Canvas, 32, 32);
	}

}

FText UknightInputGlyph::GetKeyLabel(const FKey& Key, FName Gamepad)
{
	return KeyAppearance(Key, Gamepad).Label;
}

UWidget* UknightInputGlyph::Draw(UWidgetTree& Tree, const FKey& Key, FName Gamepad, FSlateFontInfo Font, bool bKeyboardLabelOnly, bool bHolo)
{
	TGuardValue<const FPalette*> Palette(Colors, bHolo ? &Holo : &Plain);
	if (Key.IsMouseButton() || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown) return Mouse(Tree, Key);
	FSlateBrush PlatformBrush;
	if (Key.IsGamepadKey() && UCommonInputPlatformSettings::Get()->TryGetInputBrush(PlatformBrush, Key, ECommonInputType::Gamepad, Gamepad))
	{
		UImage* Icon = Tree.ConstructWidget<UImage>();
		Icon->SetBrush(PlatformBrush);
		const FVector2D D = PlatformBrush.GetImageSize();
		return Size(Tree, Icon, D.Y > 0 ? 32.f * D.X / D.Y : 32.f, 32);
	}
	if (Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_DPad_Left)
		return DPad(Tree, Key);

	const FCap Appearance = KeyAppearance(Key, Gamepad);
	if (bKeyboardLabelOnly && !Key.IsGamepadKey())
	{
		Font.Size = 16;
		Font.TypefaceFontName = TEXT("SemiBold");
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = FLinearColor::Black;
		UTextBlock* const Label = Text(Tree, Appearance.Label, Font);
		Label->SetShadowOffset(FVector2D(0.8f, 1.f));
		Label->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.92f));
		return Label;
	}

	UBorder* Cap = Tree.ConstructWidget<UBorder>();
	Cap->SetBrush(GlyphBrush(Colors->Face, Appearance.Radii, 1.4f));
	Cap->SetPadding(FMargin(5, 0));
	Cap->SetHorizontalAlignment(HAlign_Center);
	Cap->SetVerticalAlignment(VAlign_Center);
	Font.Size = 14;
	Cap->SetContent(Text(Tree, Appearance.Label, Font));
	return Size(Tree, Cap, Appearance.Width, 32);
}

void UknightInputGlyph::SetShortcut(FKey InKeyboard, FKey InGamepad, bool bInKeyboardLabelOnly, FKey InAlternate)
{
	if (KeyboardKey == InKeyboard && AlternateKeyboardKey == InAlternate && GamepadKey == InGamepad && bKeyboardLabelOnly == bInKeyboardLabelOnly) return;
	KeyboardKey = InKeyboard;
	AlternateKeyboardKey = InAlternate;
	GamepadKey = InGamepad;
	bKeyboardLabelOnly = bInKeyboardLabelOnly;
	Refresh();
}

void UknightInputGlyph::SetHoloLook(bool bInHolo)
{
	if (bHolo == bInHolo) return;
	bHolo = bInHolo;
	Refresh();
}

void UknightInputGlyph::SetFollowInputDevice(bool bFollow)
{
	if (bFollowInputDevice == bFollow) return;
	bFollowInputDevice = bFollow;
	Refresh();
}

TSharedRef<SWidget> UknightInputGlyph::RebuildWidget()
{
	if (WidgetTree && !Frame)
	{
		Frame = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Size(*WidgetTree, Frame, 44.f, 28.f);
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	return Super::RebuildWidget();
}

void UknightInputGlyph::NativeConstruct()
{
	Super::NativeConstruct();
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.AddUObject(this, &ThisClass::Refresh);
	Refresh();
}

void UknightInputGlyph::NativeDestruct()
{
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.RemoveAll(this);
	Super::NativeDestruct();
}

void UknightInputGlyph::Refresh()
{
	if (!Frame) return;
	Frame->ClearChildren();
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const auto* Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	const FKey PrimaryKeyboardKey = KeyboardKey.IsValid() ? KeyboardKey : AlternateKeyboardKey;
	const bool bPreferPad = Device && (bFollowInputDevice ? Device->IsGamepad() : Device->ShouldShowGamepad());
	const bool bPad = GamepadKey.IsValid() && (bPreferPad || !PrimaryKeyboardKey.IsValid());
	const FKey Key = bPad ? GamepadKey : PrimaryKeyboardKey;
	static const TCHAR* FontPath = TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR");
	const FSlateFontInfo Font(LoadObject<UFont>(nullptr, FontPath), 14, TEXT("Medium"));
	auto* Scaler = WidgetTree->ConstructWidget<UScaleBox>();
	Scaler->SetStretch(EStretch::ScaleToFit);
	Scaler->SetStretchDirection(EStretchDirection::DownOnly);
	UWidget* Content = Draw(*WidgetTree, Key, Device ? Device->GetGamepadName() : NAME_None, Font, bKeyboardLabelOnly, bHolo);
	if (!bPad && AlternateKeyboardKey.IsValid() && AlternateKeyboardKey != Key)
	{
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		if (Content) Row->AddChildToHorizontalBox(Content)->SetVerticalAlignment(VAlign_Center);
		Row->AddChildToHorizontalBox(Draw(*WidgetTree, AlternateKeyboardKey, NAME_None, Font, bKeyboardLabelOnly, bHolo))->SetPadding(FMargin(4, 0, 0, 0));
		Content = Row;
	}
	Scaler->SetContent(Content);
	auto* Cell = Frame->AddChildToOverlay(Scaler);
	Cell->SetHorizontalAlignment(HAlign_Fill);
	Cell->SetVerticalAlignment(VAlign_Fill);
}
