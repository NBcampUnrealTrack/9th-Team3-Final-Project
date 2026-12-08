#include "HUD/knightHUDHint.h"

#include "CommonTextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Settings/knightSettingsSubsystem.h"
#include "GameFramework/Pawn.h"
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
		if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
		{
			Settings->OnCombatGuideSizeChanged.AddUObject(this, &ThisClass::RefreshGuideSize);
		}
		RefreshGuideSize();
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
	BindingFont = FSlateFontInfo(Font, 18, TEXT("Medium"));
	FSlateBrush NoBackground;
	NoBackground.DrawAs = ESlateBrushDrawType::NoDrawType;
	Panel->SetBrush(NoBackground);
	Panel->SetPadding(0.f);
	GuideWidth = WidgetTree->ConstructWidget<USizeBox>();
	Panel->SetContent(GuideWidth);
	auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	GuideWidth->SetContent(Column);
	auto* ControlsPanel = WidgetTree->ConstructWidget<UBorder>();
	const FLinearColor Charcoal(FColor(24, 23, 22, 224));
	ControlsPanel->SetBrush(FSlateRoundedBoxBrush(Charcoal, 3.f, FLinearColor(FColor(106, 88, 71)), 1.f));
	ControlsPanel->SetPadding(FMargin(18.f, 8.f));
	Column->AddChildToVerticalBox(ControlsPanel);
	ObjectiveBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("ObjectiveBindings"));
	ControlsPanel->SetContent(ObjectiveBindings);
	bShowingTunnelBindings.Reset();

	const FLinearColor Amber(FColor(235, 149, 59));
	CombatPanel = WidgetTree->ConstructWidget<UBorder>();
	CombatPanel->SetBrush(FSlateRoundedBoxBrush(Charcoal, 5.f, Amber, 1.25f));
	CombatPanel->SetPadding(FMargin(18.f, 10.f));
	Column->AddChildToVerticalBox(CombatPanel)->SetPadding(FMargin(0, 12, 0, 0));
	auto* Contents = WidgetTree->ConstructWidget<UVerticalBox>();
	CombatPanel->SetContent(Contents);
	CombatTitle = WidgetTree->ConstructWidget<UTextBlock>();
	CombatTitle->SetFont(FSlateFontInfo(Font, 23, TEXT("Medium")));
	CombatTitle->SetColorAndOpacity(Amber);
	Contents->AddChildToVerticalBox(CombatTitle);
	CombatBindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), TEXT("CombatBindings"));
	Contents->AddChildToVerticalBox(CombatBindings);
	CombatPanel->SetVisibility(ESlateVisibility::Collapsed);
}

void UknightHUDHint::RefreshGuideSize()
{
	if (!GuideWidth || !CombatTitle) return;
	const float Scale = UknightSettingsSubsystem::GetCombatGuideScale(GetOwningLocalPlayer());
	GuideWidth->SetWidthOverride(350.f + 170.f * (Scale - 1.f));
	BindingFont.Size = FMath::RoundToInt(18.f * Scale);
	FSlateFontInfo TitleFont = CombatTitle->GetFont();
	TitleFont.Size = FMath::RoundToInt(23.f * Scale);
	CombatTitle->SetFont(TitleFont);
	bShowingTunnelBindings.Reset();
	DisplayedCombatHint = EKnightCombatHint::None;
	RefreshTutorialHint();
}

void UknightHUDHint::RefreshTutorialHint()
{
	auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	if (!Mode || !Mode->HasPracticeFeedback() || !ObjectiveBindings || !GetOwningPlayerPawn())
	{
		HideHint();
		return;
	}
	const bool bTunnel = Mode->GetLesson() == EKnightLesson::Tunnel;
	if (!bShowingTunnelBindings.IsSet() || bShowingTunnelBindings.GetValue() != bTunnel)
	{
		using namespace knightGameplayTags;
		TArray<FKnightTutorialControl> Controls = {
			{InputTag_Move, NSLOCTEXT("KnightTutorialControls", "Move", "기본 이동")},
			{InputTag_Item_Use, NSLOCTEXT("KnightTutorialLessonPopup", "KitHeading", "수리 키트")},
			{InputTag_Boost, NSLOCTEXT("KnightTutorialControls", "Roll", "구르기")},
			{InputTag_Guard, NSLOCTEXT("KnightTutorialLessonPopup", "GuardInput", "가드")}};
		if (bTunnel)
		{
			Controls.Emplace(FKnightTutorialControl{FGameplayTag::RequestGameplayTag(TEXT("InputTag.Jump")), NSLOCTEXT("KnightTutorialControls", "Jump", "점프")});
			Controls.Emplace(FKnightTutorialControl{InputTag_StanceSwitch, NSLOCTEXT("KnightTutorialControls", "Stance", "스탠스 전환")});
		}
		ObjectiveBindings->SetControls(MoveTemp(Controls), BindingFont);
		bShowingTunnelBindings = bTunnel;
	}
	const EKnightCombatHint Hint = Mode->GetCombatHint();
	const bool bCombatHint = Hint != EKnightCombatHint::None;
	if (Hint != DisplayedCombatHint)
	{
		using namespace knightGameplayTags;
		TArray<FKnightTutorialControl> Rows;
		switch (Hint)
		{
		case EKnightCombatHint::Attack:
			Rows = {{InputTag_Attack_Primary, NSLOCTEXT("KnightTutorialControls", "TapAttack", "일반 공격 · 짧게 누르기")},
				{InputTag_Attack_Secondary, NSLOCTEXT("KnightTutorialControls", "HoldAttack", "차지 강공격 · 길게 누르기")}};
			break;
		case EKnightCombatHint::Groggy:
			Rows = {{InputTag_Attack_Primary, NSLOCTEXT("KnightTutorialControls", "GroggyAttack", "그로기 공격")}};
			break;
		case EKnightCombatHint::Counter:
			Rows = {{InputTag_Attack_Primary, NSLOCTEXT("KnightTutorialLessonPopup", "CounterHeading", "패링 반격")}};
			break;
		case EKnightCombatHint::Guard:
			Rows = {{InputTag_Guard, NSLOCTEXT("KnightTutorialControls", "PressToContinue", "눌러 계속"), false, true}};
			break;
		case EKnightCombatHint::Roll:
			Rows = {{InputTag_Boost, NSLOCTEXT("KnightTutorialControls", "PressToContinue", "눌러 계속"), false, true}};
			break;
		case EKnightCombatHint::WeaponSkill:
			Rows = {{knightWeaponSkill::InputTag_Skill, NSLOCTEXT("KnightTutorialLessonPopup", "SkillControl", "무기 스킬"), true}};
			break;
		case EKnightCombatHint::None:
			break;
		}
		const bool bDefensive = Hint == EKnightCombatHint::Guard || Hint == EKnightCombatHint::Roll;
		CombatTitle->SetVisibility(bDefensive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bDefensive)
			CombatTitle->SetText(Hint == EKnightCombatHint::Guard ? NSLOCTEXT("KnightTutorialLessonPopup", "GuardTitle", "가드")
				: NSLOCTEXT("KnightTutorialControls", "Roll", "구르기"));
		CombatBindings->SetControls(MoveTemp(Rows), BindingFont);
		DisplayedCombatHint = Hint;
	}
	CombatPanel->SetVisibility(bCombatHint ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UknightHUDHint::NativeDestruct()
{
	if (auto* Settings = ULocalPlayer::GetSubsystem<UknightSettingsSubsystem>(GetOwningLocalPlayer()))
	{
		Settings->OnCombatGuideSizeChanged.RemoveAll(this);
	}
	FTSTicker::RemoveTicker(HideTicker);
	HideTicker.Reset();
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(TutorialTimer);
		if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
			Tutorial->OnHintChanged.RemoveAll(this);
	}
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
