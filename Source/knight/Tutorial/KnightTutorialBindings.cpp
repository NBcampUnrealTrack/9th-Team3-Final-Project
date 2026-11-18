#include "Tutorial/KnightTutorialBindings.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonInputSubsystem.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

namespace
{
	const FLinearColor Ink(FColor(234, 232, 228));
	const FLinearColor Outline(FColor(190, 189, 185));
	const FLinearColor Face(FColor(42, 43, 44));
	const FLinearColor Pressed(FColor(234, 140, 57));

	FText ActionLabel(FGameplayTag Tag)
	{
		using namespace knightGameplayTags;
		if (Tag == InputTag_Move) return INVTEXT("이동");
		if (Tag == InputTag_LockOn) return INVTEXT("락온");
		if (Tag == InputTag_Attack_Primary) return INVTEXT("약공격");
		if (Tag == InputTag_Attack_Secondary) return INVTEXT("강공격");
		if (Tag == InputTag_Item_Use) return INVTEXT("수리 키트 사용");
		if (Tag == InputTag_Guard) return INVTEXT("가드");
		if (Tag == InputTag_Boost) return INVTEXT("구르기");
		if (Tag == InputTag_Run) return INVTEXT("달리기");
		if (Tag == InputTag_LockOn_SwitchLeft) return INVTEXT("이전 표적");
		if (Tag == InputTag_LockOn_SwitchRight) return INVTEXT("다음 표적");
		if (Tag == knightWeaponSkill::InputTag_Skill) return INVTEXT("무기 스킬");
		if (Tag == FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump"), false)) return INVTEXT("점프");
		return FText::GetEmpty();
	}

	UTextBlock* Text(UWidgetTree& Tree, const FText& Label, const FSlateFontInfo& Font)
	{
		UTextBlock* Block = Tree.ConstructWidget<UTextBlock>();
		Block->SetText(Label);
		Block->SetFont(Font);
		Block->SetColorAndOpacity(Ink);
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
			Image->SetBrush(FSlateRoundedBoxBrush(Fill, Radii, Outline, Stroke));
			UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Image);
			Slot->SetPosition(FVector2D(X, Y));
			Slot->SetSize(FVector2D(W, H));
		};

		Shape(3, 1, 26, 35, Face, FVector4(13,13,11,11), 1.4f);
		if (Key == EKeys::LeftMouseButton) Shape(4.5f, 2.5f, 11.5f, 15.5f, Pressed, FVector4(11,0,0,0));
		if (Key == EKeys::RightMouseButton) Shape(16, 2.5f, 11.5f, 15.5f, Pressed, FVector4(0,11,0,0));
		Shape(4, 18, 24, 1, Outline, FVector4(0,0,0,0));
		Shape(15.5f, 2, 1, 16, Outline, FVector4(0,0,0,0));
		const bool bWheel = Key == EKeys::MiddleMouseButton || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown;
		Shape(13, 7, 6, 10, bWheel ? Pressed : Face, FVector4(3,3,3,3), 1.f);
		if (Key == EKeys::ThumbMouseButton || Key == EKeys::ThumbMouseButton2)
		{
			Shape(1, Key == EKeys::ThumbMouseButton ? 19 : 11, 4, 8, Pressed, FVector4(2,2,2,2));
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
		if (Key == EKeys::SpaceBar) return {INVTEXT("Space"), 68};
		if (Key == EKeys::LeftControl) return {INVTEXT("L Ctrl"), 59};
		if (Key == EKeys::RightControl) return {INVTEXT("R Ctrl"), 59};
		if (Key == EKeys::LeftShift) return {INVTEXT("L Shift"), 72};
		if (Key == EKeys::RightShift) return {INVTEXT("R Shift"), 72};
		static const FKey Arrows[] = {EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right};
		static const FKey DPad[] = {EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right};
		static const TCHAR* const ArrowLabels[] = {TEXT("↑"), TEXT("↓"), TEXT("←"), TEXT("→")};
		for (int I = 0; I < UE_ARRAY_COUNT(Arrows); ++I)
			if (Key == Arrows[I] || Key == DPad[I]) return {FText::FromString(ArrowLabels[I])};

		if (Key.IsGamepadKey())
		{
			const FString Type = Gamepad.ToString();
			const bool bPS = Type.Contains(TEXT("Dual")) || Type.Contains(TEXT("PS4")) || Type.Contains(TEXT("PS5")) || Type.Contains(TEXT("PlayStation"));
			static const FKey Faces[] = {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top};
			static const TCHAR* const XInput[] = {TEXT("A"),TEXT("B"),TEXT("X"),TEXT("Y")};
			static const TCHAR* const PS[] = {TEXT("×"),TEXT("○"),TEXT("□"),TEXT("△")};
			const FVector4 Round(16,16,16,16);
			for (int I = 0; I < UE_ARRAY_COUNT(Faces); ++I)
				if (Key == Faces[I]) return {FText::FromString(bPS ? PS[I] : XInput[I]), 32, Round};
			if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder)
				return {FText::FromString(Key == EKeys::Gamepad_LeftShoulder ? (bPS ? TEXT("L1") : TEXT("LB")) : (bPS ? TEXT("R1") : TEXT("RB"))), 43, FVector4(11,11,4,4)};
			if (Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Gamepad_LeftTriggerAxis || Key == EKeys::Gamepad_RightTriggerAxis)
			{
				const bool bLeft = Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Gamepad_LeftTriggerAxis;
				return {FText::FromString(bLeft ? (bPS ? TEXT("L2") : TEXT("LT")) : (bPS ? TEXT("R2") : TEXT("RT"))), 40, FVector4(4,4,11,11)};
			}
			if (Key == EKeys::Gamepad_LeftThumbstick || Key == EKeys::Gamepad_RightThumbstick)
				return {FText::FromString(Key == EKeys::Gamepad_LeftThumbstick ? (bPS ? TEXT("L3") : TEXT("LS")) : (bPS ? TEXT("R3") : TEXT("RS"))), 34, Round};
			if (Key == EKeys::Gamepad_Left2D || Key == EKeys::Gamepad_Right2D)
				return {FText::FromString(Key == EKeys::Gamepad_Left2D ? TEXT("L") : TEXT("R")), 32, Round};
		}
		const FText Name = Key.GetDisplayName(false);
		return {Name, FMath::Max(32.f, 16.f + Name.ToString().Len() * 14.f)};
	}

	UWidget* Glyph(UWidgetTree& Tree, FKey Key, FName Gamepad, FSlateFontInfo Font)
	{
		if (Key.IsMouseButton() || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown) return Mouse(Tree, Key);
		FSlateBrush PlatformBrush;
		if (Key.IsGamepadKey() && UCommonInputPlatformSettings::Get()->TryGetInputBrush(PlatformBrush, Key, ECommonInputType::Gamepad, Gamepad))
		{
			UImage* Icon = Tree.ConstructWidget<UImage>();
			Icon->SetBrush(PlatformBrush);
			const FVector2D D = PlatformBrush.GetImageSize();
			return Size(Tree, Icon, D.Y > 0 ? 32.f * D.X / D.Y : 32.f, 32);
		}

		const FCap Appearance = KeyAppearance(Key, Gamepad);
		UBorder* Cap = Tree.ConstructWidget<UBorder>();
		Cap->SetBrush(FSlateRoundedBoxBrush(Face, Appearance.Radii, Outline, 1.4f));
		Cap->SetPadding(FMargin(5, 0));
		Cap->SetHorizontalAlignment(HAlign_Center);
		Cap->SetVerticalAlignment(VAlign_Center);
		Font.Size = 14;
		Cap->SetContent(Text(Tree, Appearance.Label, Font));
		return Size(Tree, Cap, Appearance.Width, 32);
	}
}

void UknightTutorialBindings::SetActions(const TArray<FGameplayTag>& InActions, const FSlateFontInfo& InFont)
{
	Actions = InActions;
	LabelFont = InFont;
	Refresh();
}

TSharedRef<SWidget> UknightTutorialBindings::RebuildWidget()
{
	if (WidgetTree && !Rows)
	{
		Rows = WidgetTree->ConstructWidget<UVerticalBox>();
		WidgetTree->RootWidget = Rows;
	}
	return Super::RebuildWidget();
}

void UknightTutorialBindings::NativeConstruct()
{
	Super::NativeConstruct();
	if (IsVisible()) SetVisibility(ESlateVisibility::HitTestInvisible);
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::Refresh);
		if (auto* Common = UCommonInputSubsystem::Get(Player))
			Common->OnInputMethodChangedNative.AddWeakLambda(this, [this](ECommonInputType) { Refresh(); });
	}
	Refresh();
}

void UknightTutorialBindings::NativeDestruct()
{
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::Refresh);
		if (auto* Common = UCommonInputSubsystem::Get(Player))
			Common->OnInputMethodChangedNative.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UknightTutorialBindings::Refresh()
{
	if (!Rows) return;
	Rows->ClearChildren();
	ULocalPlayer* Player = GetOwningLocalPlayer();
	const auto* Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
	const auto* Config = Character ? Character->GetKnightInputConfig() : nullptr;
	const auto* Input = Player ? Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	const auto* Common = Player ? UCommonInputSubsystem::Get(Player) : nullptr;
	if (!Input || !Config) return;

	const bool bGamepad = Common && Common->GetCurrentInputType() == ECommonInputType::Gamepad;
	const FName PadName = Common ? Common->GetCurrentGamepadName() : NAME_None;
	for (const FGameplayTag& Tag : Actions)
	{
		const auto* Action = Config->FindNativeInputActionForTag(Tag, false);
		if (!Action) Action = Config->FindAbilityInputActionForTag(Tag, false);
		TArray<FKey> Keys = Input->QueryKeysMappedToAction(Action);
		Keys.RemoveAll([bGamepad](FKey Key){ return Key.IsGamepadKey() != bGamepad; });
		// Display WASD in reading order; keep rebound and alternate keys from the actual mapping.
		if (Keys.Contains(EKeys::W) && Keys.Contains(EKeys::A) && Keys.Contains(EKeys::S) && Keys.Contains(EKeys::D))
		{
			TArray<FKey> Ordered{EKeys::W, EKeys::A, EKeys::S, EKeys::D};
			for (FKey Key : Keys) Ordered.AddUnique(Key);
			Keys = MoveTemp(Ordered);
		}
		UWrapBox* Row = WidgetTree->ConstructWidget<UWrapBox>();
		UVerticalBoxSlot* RowSlot = Rows->AddChildToVerticalBox(Row);
		RowSlot->SetPadding(FMargin(0, 4));
		for (FKey Key : Keys)
		{
			auto* SlotForKey = Row->AddChildToWrapBox(Glyph(*WidgetTree, Key, PadName, LabelFont));
			SlotForKey->SetVerticalAlignment(VAlign_Center);
			SlotForKey->SetPadding(FMargin(0,0,4,0));
		}
		if (Keys.IsEmpty()) Row->AddChildToWrapBox(Text(*WidgetTree, INVTEXT("미지정"), LabelFont));
		auto* LabelSlot = Row->AddChildToWrapBox(Text(*WidgetTree, ActionLabel(Tag), LabelFont));
		LabelSlot->SetPadding(FMargin(7,0,0,0));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
}
