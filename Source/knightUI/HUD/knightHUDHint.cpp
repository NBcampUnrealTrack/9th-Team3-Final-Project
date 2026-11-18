#include "HUD/knightHUDHint.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "GameFramework/Pawn.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Character/knightPartHealthComponent.h"
#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialBindings.h"
#include "Engine/World.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "TimerManager.h"

void UknightHUDHint::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::Collapsed);
	if (auto* Tutorial = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr)
	{
		PrepareTutorialHint();
		Tutorial->OnLessonPopupChanged.AddUObject(this, &ThisClass::RefreshTutorialHint);
		RefreshTutorialHint();
		GetWorld()->GetTimerManager().SetTimer(TutorialTimer, this, &ThisClass::RefreshTutorialHint, 0.05f, true);
	}
}

void UknightHUDHint::PrepareTutorialHint()
{
	if (UCanvasPanelSlot* Placement = Cast<UCanvasPanelSlot>(Slot))
	{
		Placement->SetAnchors(FAnchors(1.f, 0.f));
		Placement->SetAlignment(FVector2D(1.f, 0.f));
		Placement->SetPosition(FVector2D(-40.f, 36.f));
		Placement->SetAutoSize(true);
	}
	if (ObjectiveBindings || !Txt_HintBody) return;
	UBorder* Panel = Cast<UBorder>(GetRootWidget());
	if (!ensure(Panel)) return;
	auto* Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	BindingFont = FSlateFontInfo(Font, 16, TEXT("Medium"));
	Panel->SetBrush(FSlateRoundedBoxBrush(FLinearColor(.014f,.016f,.019f,.87f), 3.f,
		FLinearColor(.20f,.22f,.24f,.85f), 1.f));
	Panel->SetPadding(FMargin(16.f, 12.f));
	auto* Width = WidgetTree->ConstructWidget<USizeBox>();
	Width->SetWidthOverride(374.f);
	Panel->SetContent(Width);
	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Width->SetContent(Column);
	Txt_HintBody->RemoveFromParent();
	Txt_HintBody->SetFont(FSlateFontInfo(Font, 17, TEXT("Medium")));
	Txt_HintBody->SetColorAndOpacity(FLinearColor(FColor(239, 240, 240)));
	Txt_HintBody->SetAutoWrapText(true);
	Column->AddChildToVerticalBox(Txt_HintBody);
	ObjectiveBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("ObjectiveBindings"));
	Column->AddChildToVerticalBox(ObjectiveBindings)->SetPadding(FMargin(0.f, 5.f, 0.f, 0.f));
	RepairBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("RepairBindings"));
	Column->AddChildToVerticalBox(RepairBindings);
	RepairBindings->SetActions({knightGameplayTags::InputTag_Item_Use}, BindingFont);
	RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
}

void UknightHUDHint::RefreshTutorialHint()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	if (!Mode || !Mode->HasPracticeFeedback() || !ObjectiveBindings || !GetOwningPlayerPawn())
	{
		LastBody.Reset();
		LastInputs.Reset();
		LastLesson = MAX_uint8;
		HideHint();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	FString Body;
	TArray<FGameplayTag> Inputs;
	Mode->GetHint(Body, Inputs);
	if (LastLesson != static_cast<uint8>(Mode->GetLesson()))
	{
		LastLesson = static_cast<uint8>(Mode->GetLesson());
		ObjectiveStartTime = Now;
	}
	if (Body != LastBody)
	{
		LastBody = Body;
		ShowHint(FText::GetEmpty(), FText::FromString(Body));
	}
	if (Inputs != LastInputs)
	{
		LastInputs = Inputs;
		ObjectiveBindings->SetActions(Inputs, BindingFont);
		ObjectiveBindings->SetVisibility(Inputs.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	SetRenderOpacity(FMath::Clamp(float((Now - ObjectiveStartTime) / .18), 0.f, 1.f));
	if (Mode->GetLesson() != EKnightLesson::Tunnel && Mode->GetLesson() != EKnightLesson::Saving)
		RefreshRepairHint();
	else
		RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
}

void UknightHUDHint::RefreshRepairHint()
{
	// Show one optional repair reminder per visit, using the same damage and stock conditions as the kit.
	const double Now = GetWorld()->GetTimeSeconds();
	if (RepairStartTime >= 0. && Now >= RepairEndTime)
	{
		RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	APawn* Player = GetOwningPlayerPawn();
	const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	const auto* Core = ASC ? ASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	const auto* Mech = ASC ? ASC->GetSet<UknightAttributeSet>() : nullptr;
	if (!Core || !Mech)
	{
		RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const auto* Parts = Player->FindComponentByClass<UknightPartHealthComponent>();
	const bool NeedsRepair = Core->GetHealth() > 0.f && (Core->GetHealth() < Core->GetMaxHealth() || (Parts && Parts->HasDamagedPart()));
	const bool CanRemind = NeedsRepair && Mech->GetRepairKitCount() >= 1.f && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing);
	if (RepairStartTime < 0.)
	{
		if (!CanRemind)
		{
			RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
			return;
		}
		RepairStartTime = Now;
		RepairEndTime = Now + 8.;
		RepairBindings->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (!CanRemind) RepairEndTime = FMath::Min(RepairEndTime, Now + .2);
	RepairBindings->SetRenderOpacity(FMath::Clamp(float(FMath::Min(Now - RepairStartTime, RepairEndTime - Now) / .2), 0.f, 1.f));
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
	LastInputs.Reset();
	LastLesson = MAX_uint8;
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
