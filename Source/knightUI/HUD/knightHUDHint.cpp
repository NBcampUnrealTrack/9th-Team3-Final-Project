#include "HUD/knightHUDHint.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Engine/Font.h"
#include "GameFramework/Pawn.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Character/knightPartHealthComponent.h"
#include "System/knightGameplayTags.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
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
		Tutorial->OnHintChanged.AddUObject(this, &ThisClass::RefreshTutorialHint);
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
	if (ObjectiveBindings) return;
	UBorder* Panel = Cast<UBorder>(GetRootWidget());
	if (!ensure(Panel)) return;
	if (Txt_HintBody)
	{
		Txt_HintBody->SetText(FText::GetEmpty());
		Txt_HintBody->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Txt_HintKey) Txt_HintKey->SetVisibility(ESlateVisibility::Collapsed);
	auto* Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	BindingFont = FSlateFontInfo(Font, 16, TEXT("Medium"));
	Panel->SetBrush(FSlateRoundedBoxBrush(FLinearColor(.014f,.016f,.019f,.87f), 3.f,
		FLinearColor(.20f,.22f,.24f,.85f), 1.f));
	Panel->SetPadding(FMargin(16.f, 12.f));
	auto* Width = WidgetTree->ConstructWidget<USizeBox>();
	Width->SetWidthOverride(242.f);
	Panel->SetContent(Width);
	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	Width->SetContent(Column);
	ObjectiveBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("ObjectiveBindings"));
	Column->AddChildToVerticalBox(ObjectiveBindings);
	const FGameplayTag Jump = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump"));
	ObjectiveBindings->SetControls({
		{knightGameplayTags::InputTag_Move, INVTEXT("이동")},
		{Jump, INVTEXT("점프")},
		{knightGameplayTags::InputTag_StanceSwitch, INVTEXT("스탠스 전환")}
	}, BindingFont);
	CombatBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("CombatBindings"));
	Column->AddChildToVerticalBox(CombatBindings);
	CombatBindings->SetVisibility(ESlateVisibility::Collapsed);
	RepairBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("RepairBindings"));
	Column->AddChildToVerticalBox(RepairBindings);
	RepairBindings->SetControls({{knightGameplayTags::InputTag_Item_Use, INVTEXT("수리 키트 사용")}}, BindingFont);
	RepairBindings->SetVisibility(ESlateVisibility::Collapsed);
}

void UknightHUDHint::RefreshTutorialHint()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	if (!Mode || !Mode->HasPracticeFeedback() || !ObjectiveBindings || !GetOwningPlayerPawn())
	{
		HideHint();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bTunnel = Mode->GetLesson() == EKnightLesson::Tunnel;
	const EKnightCombatHint Hint = Mode->GetCombatHint();
	const bool bCombatHint = Hint != EKnightCombatHint::None;
	if (Hint != DisplayedCombatHint)
	{
		using namespace knightGameplayTags;
		TArray<FKnightTutorialControl> Rows;
		switch (Hint)
		{
		case EKnightCombatHint::Attack:
			Rows = {{InputTag_Attack_Primary, INVTEXT("약공격")}, {InputTag_Attack_Secondary, INVTEXT("차지 강공격")}};
			break;
		case EKnightCombatHint::Groggy:
			Rows = {{InputTag_Attack_Primary, INVTEXT("그로기 공격")}};
			break;
		case EKnightCombatHint::Counter:
			Rows = {{InputTag_Attack_Primary, INVTEXT("패링 반격")}};
			break;
		case EKnightCombatHint::Guard:
			Rows = {{InputTag_Guard, INVTEXT("방어"), true}};
			break;
		case EKnightCombatHint::Roll:
			Rows = {{InputTag_Boost, INVTEXT("구르기"), true}};
			break;
		case EKnightCombatHint::WeaponSkill:
			Rows = {{knightWeaponSkill::InputTag_Skill, INVTEXT("무기 스킬"), true}};
			break;
		case EKnightCombatHint::None:
			break;
		}
		CombatBindings->SetControls(MoveTemp(Rows), BindingFont);
		DisplayedCombatHint = Hint;
	}
	CombatBindings->SetVisibility(bCombatHint ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	const float RepairOpacity = !bCombatHint && Mode->GetLesson() == EKnightLesson::Battle ? GetRepairHintOpacity(Now) : 0.f;
	ObjectiveBindings->SetVisibility(bTunnel ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	RepairBindings->SetVisibility(RepairOpacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SetVisibility(bTunnel || bCombatHint || RepairOpacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (bTunnel && TunnelHintStart < 0.) TunnelHintStart = Now;
	SetRenderOpacity(bTunnel ? FMath::Clamp(float((Now - TunnelHintStart) / .18), 0.f, 1.f) : bCombatHint ? 1.f : RepairOpacity);
}

float UknightHUDHint::GetRepairHintOpacity(double Now)
{
	// Show one optional repair reminder per visit, using the same damage and stock conditions as the kit.
	if (RepairStartTime >= 0. && Now >= RepairEndTime) return 0.f;
	APawn* Player = GetOwningPlayerPawn();
	const auto* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
	const auto* Core = ASC ? ASC->GetSet<UknightCoreAttributeSet>() : nullptr;
	const auto* Mech = ASC ? ASC->GetSet<UknightAttributeSet>() : nullptr;
	if (!Core || !Mech) return 0.f;
	const auto* Parts = Player->FindComponentByClass<UknightPartHealthComponent>();
	const bool NeedsRepair = Core->GetHealth() > 0.f && (Core->GetHealth() < Core->GetMaxHealth() || (Parts && Parts->HasDamagedPart()));
	const bool CanRemind = NeedsRepair && Mech->GetRepairKitCount() >= 1.f && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Repairing);
	if (RepairStartTime < 0.)
	{
		if (!CanRemind) return 0.f;
		RepairStartTime = Now;
		RepairEndTime = Now + 8.;
	}
	if (!CanRemind) RepairEndTime = FMath::Min(RepairEndTime, Now + .2);
	return FMath::Clamp(float(FMath::Min(Now - RepairStartTime, RepairEndTime - Now) / .2), 0.f, 1.f);
}

void UknightHUDHint::NativeDestruct()
{
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(TutorialTimer);
		if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
			Tutorial->OnHintChanged.RemoveAll(this);
	}
	TunnelHintStart = RepairStartTime = -1.;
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
