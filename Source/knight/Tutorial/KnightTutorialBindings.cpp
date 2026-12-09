#include "Tutorial/KnightTutorialBindings.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "System/knightGameplayTags.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "knightCharacter.h"

namespace
{
	const FLinearColor Ink(FColor(234, 232, 228));
	const FLinearColor Outline(FColor(190, 189, 185));
	const FLinearColor Face(FColor(42, 43, 44));
	const FLinearColor Pressed(FColor(234, 140, 57));

	FKey FindPrimaryKey(const UInputAction* Action, const TArray<FKey>& Active, UEnhancedInputUserSettings* Settings)
	{
		const auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
		if (!Profile) return Active.IsEmpty() ? FKey() : Active[0];
		for (const auto& Row : Profile->GetPlayerMappingRows())
		{
			for (const auto& Mapping : Row.Value.Mappings)
			{
				if (Mapping.GetAssociatedInputAction() == Action && Mapping.GetSlot() == EPlayerMappableKeySlot::First
					&& Active.Contains(Mapping.GetCurrentKey()))
					return Mapping.GetCurrentKey();
			}
		}
		return FKey();
	}

	TArray<FKey> MovementKeys(const TArray<FKey>& Active, const UInputAction* Move, UEnhancedInputUserSettings* Settings)
	{
		// Show one bound key per direction, including a remapped WASD set.
		TMap<FKey, FKey> Remapped;
		TArray<FKey> Alternates;
		if (const auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr)
		{
			for (const auto& Row : Profile->GetPlayerMappingRows())
				for (const auto& Mapping : Row.Value.Mappings)
					if (Mapping.GetAssociatedInputAction() == Move && Active.Contains(Mapping.GetCurrentKey()))
					{
						if (Mapping.GetSlot() == EPlayerMappableKeySlot::Second) Alternates.AddUnique(Mapping.GetCurrentKey());
						else Remapped.FindOrAdd(Mapping.GetDefaultKey()) = Mapping.GetCurrentKey();
					}
		}
		TArray<FKey> Primary;
		for (const FKey& Default : { EKeys::W, EKeys::A, EKeys::S, EKeys::D })
		{
			const FKey* Bound = Remapped.Find(Default);
			const FKey Key = Bound ? *Bound : Default;
			if (Active.Contains(Key)) Primary.AddUnique(Key);
		}
		if (Primary.Num() != 4) return Active;
		for (const FKey& Key : Alternates) Primary.AddUnique(Key);
		return Primary;
	}

	UTextBlock* Text(UWidgetTree& Tree, const FText& Label, const FSlateFontInfo& Font)
	{
		UTextBlock* Block = Tree.ConstructWidget<UTextBlock>();
		Block->SetText(Label);
		Block->SetFont(Font);
		Block->SetColorAndOpacity(Ink);
		return Block;
	}

}

void UknightTutorialBindings::SetControls(TArray<FKnightTutorialControl> InControls, const FSlateFontInfo& InFont)
{
	Controls = MoveTemp(InControls);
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
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.AddUObject(this, &ThisClass::Refresh);
	}
	Refresh();
}

void UknightTutorialBindings::NativeDestruct()
{
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::Refresh);
		if (auto* Device = Player->GetSubsystem<UknightInputPromptDevice>())
			Device->OnChanged.RemoveAll(this);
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
	const auto* Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	if (!Input || !Config) return;

	const bool bPreferGamepad = Device && Device->ShouldShowGamepad();
	const FName PadName = Device ? Device->GetGamepadName() : NAME_None;
	const bool bMovementRow = Controls.ContainsByPredicate([](const FKnightTutorialControl& Control)
	{
		return Control.Action == knightGameplayTags::InputTag_Move;
	});
	const bool bAttackGuide = Controls.ContainsByPredicate([](const FKnightTutorialControl& Control)
	{
		return Control.Action == knightGameplayTags::InputTag_Attack_Secondary;
	});
	for (const FKnightTutorialControl& Control : Controls)
	{
		const auto* Action = Config->FindNativeInputActionForTag(Control.Action, false);
		if (!Action) Action = Config->FindAbilityInputActionForTag(Control.Action, false);
		TArray<FKey> Keys = Action ? Input->QueryKeysMappedToAction(Action) : TArray<FKey>();
		const bool bHasPreferredKey = Keys.ContainsByPredicate([bPreferGamepad](const FKey& Key)
		{
			return Key.IsValid() && Key.IsGamepadKey() == bPreferGamepad;
		});
		const bool bGamepad = bHasPreferredKey ? bPreferGamepad : !bPreferGamepad;
		Keys.RemoveAll([bGamepad](FKey Key){ return !Key.IsValid() || Key.IsGamepadKey() != bGamepad; });
		if (!bGamepad && Control.Action == knightGameplayTags::InputTag_Move)
			Keys = MovementKeys(Keys, Action, Input->GetUserSettings());
		else if (!bGamepad && (Control.Action == knightGameplayTags::InputTag_Attack_Primary
			|| Control.Action == knightGameplayTags::InputTag_Attack_Secondary))
		{
			const FKey Primary = FindPrimaryKey(Action, Keys, Input->GetUserSettings());
			Keys.Reset();
			if (Primary.IsValid()) Keys.Add(Primary);
		}
		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Rows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 4));

		// Reserve the same label origin and line height even when four movement keys become one stick.
		auto* Area = WidgetTree->ConstructWidget<USizeBox>();
		Area->SetWidthOverride(bMovementRow ? 136.f : bAttackGuide ? 54.f : 92.f);
		Area->SetHeightOverride(Control.bLargeGlyph ? 65.f : 38.f);
		Row->AddChildToHorizontalBox(Area)->SetVerticalAlignment(VAlign_Center);
		auto* Icons = WidgetTree->ConstructWidget<UHorizontalBox>();
		Area->SetContent(Icons);
		for (const FKey& Key : Keys)
		{
			auto* Scaler = WidgetTree->ConstructWidget<UScaleBox>();
			Scaler->SetStretch(EStretch::ScaleToFit);
			Scaler->SetStretchDirection(Control.bLargeGlyph ? EStretchDirection::Both : EStretchDirection::DownOnly);
			Scaler->SetContent(UknightInputGlyph::Draw(*WidgetTree, Key, PadName, LabelFont));
			auto* Cell = Icons->AddChildToHorizontalBox(Scaler);
			Cell->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			Cell->SetHorizontalAlignment(HAlign_Fill);
			Cell->SetVerticalAlignment(VAlign_Fill);
			Cell->SetPadding(FMargin(0, 0, 3, 0));
		}
		if (Keys.IsEmpty())
			Icons->AddChildToHorizontalBox(Text(*WidgetTree, NSLOCTEXT("knightUI", "UnassignedGlyph", "미지정"), LabelFont))->SetVerticalAlignment(VAlign_Center);

		auto* Label = Text(*WidgetTree, Control.Label, LabelFont);
		if (Control.bHighlighted) Label->SetColorAndOpacity(Pressed);
		Label->SetAutoWrapText(true);
		Label->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		auto* LabelSlot = Row->AddChildToHorizontalBox(Label);
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetPadding(FMargin(7, 0, 0, 0));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}
}
