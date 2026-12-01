#include "HUD/knightHUDUltimatePrompt.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "HUD/knightHUDMessageLog.h"
#include "Settings/knightSettingsSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "Input/knightInputGlyph.h"
#include "Input/knightInputPromptDevice.h"
#include "Raid/knightRaidGameMode.h"
#include "System/knightGameplayTags.h"
#include "knightCharacter.h"

#define LOCTEXT_NAMESPACE "KnightUltimatePrompt"

TSharedRef<SWidget> UknightHUDUltimatePrompt::RebuildWidget()
{
	if (WidgetTree && !Panel)
	{
		auto* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
		WidgetTree->RootWidget = Canvas;
		Panel = WidgetTree->ConstructWidget<UBorder>();
		Panel->SetBrush(FSlateRoundedBoxBrush(FLinearColor(.016f, .021f, .027f, .86f), 4.f,
			FLinearColor(.43f, .56f, .65f, .85f), 1.f));
		Panel->SetPadding(FMargin(13.f, 7.f));
		Panel->SetVisibility(ESlateVisibility::Collapsed);
		auto* Anchor = Canvas->AddChildToCanvas(Panel);
		Anchor->SetAnchors(FAnchors(.5f, .74f));
		Anchor->SetAlignment(FVector2D(.5f, .5f));
		Anchor->SetAutoSize(true);

		auto* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Panel->SetContent(Row);
		Glyph = CreateWidget<UknightInputGlyph>(GetOwningPlayer());
		if (Glyph)
		{
			Row->AddChildToHorizontalBox(Glyph)->SetVerticalAlignment(VAlign_Center);
		}
		Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr,
			TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR")), 20, TEXT("SemiBold")));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor(.93f, .95f, .97f)));
		auto* TextSlot = Row->AddChildToHorizontalBox(Label);
		TextSlot->SetPadding(FMargin(8.f, 0.f, 3.f, 0.f));
		TextSlot->SetVerticalAlignment(VAlign_Center);
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	return Super::RebuildWidget();
}

void UknightHUDUltimatePrompt::NativeConstruct()
{
	Super::NativeConstruct();
	if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
	{
		Settings->OnCombatGuideSizeChanged.AddUObject(this, &ThisClass::RefreshGuideSize);
	}
	RefreshGuideSize();
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::RefreshInputKeys);
	}
	RefreshInputKeys();
}

void UknightHUDUltimatePrompt::RefreshGuideSize()
{
	if (!Label) return;
	FSlateFontInfo Font = Label->GetFont();
	Font.Size = FMath::RoundToInt(20.f * UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer()));
	Label->SetFont(Font);
}

void UknightHUDUltimatePrompt::NativeDestruct()
{
	if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
	{
		Settings->OnCombatGuideSizeChanged.RemoveAll(this);
	}
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::RefreshInputKeys);
	}
	Super::NativeDestruct();
}

void UknightHUDUltimatePrompt::RefreshInputKeys()
{
	LastPawn = GetOwningPlayerPawn();
	const auto* Character = Cast<AknightCharacter>(LastPawn.Get());
	const auto* Config = Character ? Character->GetKnightInputConfig() : nullptr;
	const auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer());
	const auto* Action = Config ? Config->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Interact, false) : nullptr;
	KeyboardKey = GamepadKey = FKey();
	FKey Alternate;
	if (Input && Action)
	{
		for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
		{
			if (Key.IsGamepadKey()) { if (!GamepadKey.IsValid()) GamepadKey = Key; }
			else if (!KeyboardKey.IsValid()) KeyboardKey = Key;
			else if (Key.IsValid() && Key != KeyboardKey) Alternate = Key;
		}
	}
	if (Glyph) Glyph->SetShortcut(KeyboardKey, GamepadKey, false, Alternate);
}

FKey UknightHUDUltimatePrompt::GetActivePromptKey() const
{
	const auto* Device = ULocalPlayer::GetSubsystem<UknightInputPromptDevice>(GetOwningLocalPlayer());
	return Device && Device->IsGamepad() ? GamepadKey : KeyboardKey;
}

void UknightHUDUltimatePrompt::SetMessageLog(UknightHUDMessageLog* InLog)
{
	MessageLog = InLog;
}

FBox2D UknightHUDUltimatePrompt::GetVisibleBounds(const FGeometry& RelativeTo) const
{
	if (Displayed == EknightUltimateInteraction::None || !Panel) return FBox2D(ForceInit);
	const FGeometry& Box = Panel->GetCachedGeometry();
	if (Box.GetLocalSize().IsNearlyZero()) return FBox2D(ForceInit);
	return FBox2D(RelativeTo.AbsoluteToLocal(Box.LocalToAbsolute(FVector2D::ZeroVector)),
		RelativeTo.AbsoluteToLocal(Box.LocalToAbsolute(Box.GetLocalSize())));
}

void UknightHUDUltimatePrompt::FitAboveMessages(const FGeometry& Geometry)
{
	auto* Placement = Cast<UCanvasPanelSlot>(Panel->Slot);
	if (!Placement) return;
	double Offset = 0.;
	if (const auto* Log = MessageLog.Get(); Log && Log->IsVisible() && Log->GetDesiredSize().Y > 0.f)
	{
		const FGeometry& LogGeometry = Log->GetCachedGeometry();
		if (LogGeometry.GetLocalSize().Y > 0.f)
		{
			const double Top = Geometry.AbsoluteToLocal(LogGeometry.LocalToAbsolute(FVector2D::ZeroVector)).Y;
			const double DefaultCenter = Geometry.GetLocalSize().Y * Placement->GetAnchors().Minimum.Y;
			Offset = FMath::Min(0., Top - 16. - Panel->GetDesiredSize().Y * .5 - DefaultCenter);
		}
	}
	if (!FMath::IsNearlyEqual(Placement->GetPosition().Y, Offset, .5))
		Placement->SetPosition(FVector2D(0., Offset));
}

void UknightHUDUltimatePrompt::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	APawn* Player = GetOwningPlayerPawn();
	if (LastPawn.Get() != Player) RefreshInputKeys();
	const auto* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	const auto Available = Raid && GetActivePromptKey().IsValid() ? Raid->GetAvailableUltimateInteraction(Player) : EknightUltimateInteraction::None;
	if (Available != EknightUltimateInteraction::None) FitAboveMessages(Geometry);
	if (Available == Displayed) return;
	Displayed = Available;
	Panel->SetVisibility(Displayed == EknightUltimateInteraction::None ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (Displayed != EknightUltimateInteraction::None)
		Label->SetText(Displayed == EknightUltimateInteraction::CoreStab ? LOCTEXT("Stab", "찌르기") : LOCTEXT("Execute", "처형"));
}

#undef LOCTEXT_NAMESPACE
