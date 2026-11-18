#include "HUD/knightHUDHint.h"

#include "CommonTextBlock.h"
#include "CommonInputSubsystem.h"
#include "EnhancedInputSubsystems.h"
#include "Input/knightInputConfig.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "knightCharacter.h"
#include "TimerManager.h"

void UknightHUDHint::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (GetWorld() && GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
	{
		RefreshTutorialHint();
		GetWorld()->GetTimerManager().SetTimer(TutorialTimer, this, &ThisClass::RefreshTutorialHint, 0.15f, true);
	}
}

void UknightHUDHint::RefreshTutorialHint()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	auto* Character = Cast<AknightCharacter>(GetOwningPlayerPawn());
	auto* LP = GetOwningLocalPlayer();
	if (!Mode || !Character || !LP) return;
	auto* Input = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	auto* Common = LP->GetSubsystem<UCommonInputSubsystem>();
	const auto* Config = Character->GetKnightInputConfig();
	const bool bPad = Common && Common->GetCurrentInputType() == ECommonInputType::Gamepad;
	FString Body;
	TArray<FGameplayTag> Actions;
	Mode->GetHint(Body, Actions);
	TArray<FString> Keys;
	if (Config && Input)
	{
		for (auto Tag : Actions)
		{
			auto* Action = Config->FindNativeInputActionForTag(Tag, false);
			if (!Action) Action = Config->FindAbilityInputActionForTag(Tag, false);
			TArray<FString> Labels;
			if (Action)
			{
				for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				{
					if (Key.IsGamepadKey() == bPad) Labels.AddUnique(Key.GetDisplayName().ToString());
				}
			}
			Keys.Add(Labels.IsEmpty() ? TEXT("미지정") : FString::Join(Labels, TEXT("/")));
		}
	}
	FString KeyLine = FString::Join(Keys, TEXT(" · "));
	if (Body != LastBody || KeyLine != LastKeys)
	{
		LastBody = Body; LastKeys = KeyLine;
		ShowHint(FText::FromString(KeyLine), FText::FromString(Body));
	}
}

void UknightHUDHint::NativeDestruct()
{
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(TutorialTimer);
	LastBody.Reset();
	LastKeys.Reset();
	Super::NativeDestruct();
}

void UknightHUDHint::ShowHint(const FText& Key, const FText& Body, float Duration)
{
	if (Txt_HintKey)
	{
		Txt_HintKey->SetText(Key);
		Txt_HintKey->SetVisibility(Key.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (Txt_HintBody)
	{
		Txt_HintBody->SetText(Body);
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	if (Duration > 0.f)
	{
		HideTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			HideTicker.Reset();
			HideHint();
			return false;
		}), Duration);
	}
}

void UknightHUDHint::HideHint()
{
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	SetVisibility(ESlateVisibility::Collapsed);
}
