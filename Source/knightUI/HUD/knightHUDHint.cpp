#include "HUD/knightHUDHint.h"

#include "CommonTextBlock.h"
#include "Engine/World.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "TimerManager.h"

void UknightHUDHint::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Tutorial = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr)
	{
		Tutorial->OnLessonPopupChanged.AddUObject(this, &ThisClass::RefreshTutorialHint);
		RefreshTutorialHint();
		GetWorld()->GetTimerManager().SetTimer(TutorialTimer, this, &ThisClass::RefreshTutorialHint, 0.15f, true);
	}
}

void UknightHUDHint::RefreshTutorialHint()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	if (!Mode || !Mode->HasPracticeFeedback())
	{
		LastBody.Reset();
		HideHint();
		return;
	}
	FString Body;
	TArray<FGameplayTag> Inputs;
	Mode->GetHint(Body, Inputs);
	if (Body != LastBody)
	{
		LastBody = Body;
		ShowHint(FText::GetEmpty(), FText::FromString(Body));
	}
}

void UknightHUDHint::NativeDestruct()
{
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(TutorialTimer);
		if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
			Tutorial->OnLessonPopupChanged.RemoveAll(this);
	}
	LastBody.Reset();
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
