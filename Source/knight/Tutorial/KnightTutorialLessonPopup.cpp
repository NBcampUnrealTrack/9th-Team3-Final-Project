#include "Tutorial/KnightTutorialLessonPopup.h"

#include "Tutorial/KnightTutorialGameMode.h"
#include "Tutorial/KnightTutorialBindings.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonButtonBase.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "KnightTutorialLessonPopup"

namespace
{
	struct FLessonCard
	{
		const TCHAR* ImageName;
		FText Title;
		FText Description;
		FText Condition;
	};

	const FLessonCard& CardFor(EKnightLesson Lesson)
	{
		static const FLessonCard Cards[] = {
			{TEXT("Tunnel"), LOCTEXT("TunnelTitle", "이동과 점프"), LOCTEXT("TunnelBody", "터널을 따라 밖으로 이동하세요."), LOCTEXT("TunnelGoal", "점프 1회 · 출구 도달")},
			{TEXT("LockOn"), LOCTEXT("LockOnTitle", "락온"), LOCTEXT("LockOnBody", "미노타우로스가 보이는 곳까지 다가가세요."), LOCTEXT("LockOnGoal", "미노타우로스 락온")},
			{TEXT("LightCombo"), LOCTEXT("LightTitle", "약공격 연계"), LOCTEXT("LightBody", "미노타우로스에게 약공격을 이어 가세요."), LOCTEXT("LightGoal", "4번 연속 명중")},
			{TEXT("Guard"), LOCTEXT("GuardTitle", "가드"), LOCTEXT("GuardBody", "가까이에서 미노타우로스를 정면으로 보고 가드를 유지하세요."), LOCTEXT("GuardGoal", "공격 1회 방어")},
			{TEXT("PerfectGuard"), LOCTEXT("ParryTitle", "퍼펙트 가드"), LOCTEXT("ParryBody", "공격이 닿기 직전에 가드를 누르고 유지하세요."), LOCTEXT("ParryGoal", "퍼펙트 가드 성공")},
			{TEXT("Counter"), LOCTEXT("CounterTitle", "반격"), LOCTEXT("CounterBody", "퍼펙트 가드로 생긴 틈에 약공격을 사용하세요."), LOCTEXT("CounterGoal", "반격 명중")},
			{TEXT("Groggy"), LOCTEXT("GroggyTitle", "그로기"), LOCTEXT("GroggyBody", "미노타우로스가 쓰러진 틈을 노리세요."), LOCTEXT("GroggyGoal", "쓰러진 적에게 1회 명중")},
			{TEXT("Charge"), LOCTEXT("ChargeTitle", "차지 공격"), LOCTEXT("ChargeBody", "강공격을 길게 눌러 힘을 모은 뒤 놓으세요."), LOCTEXT("ChargeGoal", "차지 공격 명중")},
			{TEXT("Rage"), LOCTEXT("RageTitle", "분노"), LOCTEXT("RageBody", "일어선 미노타우로스가 포효하면 분노 상태에 들어갑니다. 다음 공격을 지켜보세요."), FText::GetEmpty()},
			{TEXT("Roll"), LOCTEXT("RollTitle", "구르기"), LOCTEXT("RollBody", "미노타우로스가 도약하면 착지 타이밍에 맞춰 구르세요."), LOCTEXT("RollGoal", "내려찍기 회피")},
			{TEXT("Battle"), LOCTEXT("BattleTitle", "자유 전투"), LOCTEXT("BattleBody", "배운 공격과 방어를 활용해 자유롭게 싸우세요."), LOCTEXT("BattleGoal", "미노타우로스 탈진")},
			{TEXT("Finisher"), LOCTEXT("FinishTitle", "무기 스킬"), LOCTEXT("FinishBody", "탈진한 미노타우로스에게 마지막 일격을 가하세요."), LOCTEXT("FinishGoal", "무기 스킬 명중")}
		};
		static_assert(UE_ARRAY_COUNT(Cards) == static_cast<uint8>(EKnightLesson::Saving));
		check(Lesson < EKnightLesson::Saving);
		return Cards[static_cast<uint8>(Lesson)];
	}

	FButtonStyle PracticeButtonStyle()
	{
		FButtonStyle Style;
		if (const auto Class = LoadClass<UCommonButtonStyle>(nullptr, TEXT("/Game/Knight/UI/Style/BS_Knight_Primary.BS_Knight_Primary_C")))
		{
			const auto* Primary = Class->GetDefaultObject<UCommonButtonStyle>();
			Style.SetNormal(Primary->NormalBase).SetHovered(Primary->NormalHovered).SetPressed(Primary->NormalPressed);
			Style.SetNormalPadding(Primary->ButtonPadding).SetPressedPadding(Primary->ButtonPadding);
			Style.SetPressedSound(Primary->PressedSlateSound).SetHoveredSound(Primary->HoveredSlateSound);
		}
		// Keep the menu button's shape, padding and sounds; use the tutorial accent on its surface.
		auto Accent = [](FSlateBrush& Brush, FColor Surface)
		{
			Brush.TintColor = FLinearColor(Surface);
			Brush.OutlineSettings.Color = FLinearColor(Surface);
		};
		Accent(Style.Normal, FColor(231, 143, 58));
		Accent(Style.Hovered, FColor(252, 170, 88));
		Accent(Style.Pressed, FColor(211, 123, 43));
		return Style;
	}
}

UKnightTutorialLessonPopup::UKnightTutorialLessonPopup(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsModal = true;
	bAutoActivate = true;
}

UWidget* UKnightTutorialLessonPopup::NativeGetDesiredFocusTarget() const
{
	return StartButton;
}

TOptional<FUIInputConfig> UKnightTutorialLessonPopup::GetDesiredInputConfig() const
{
	return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
}

void UKnightTutorialLessonPopup::SetLesson(EKnightLesson InLesson)
{
	Lesson = InLesson;
	bConfirmed = false;
	if (Title) RefreshLesson();
}

TSharedRef<SWidget> UKnightTutorialLessonPopup::RebuildWidget()
{
	if (WidgetTree->RootWidget) return Super::RebuildWidget();
	SetVisibility(ESlateVisibility::Visible);
	Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	auto MakeText = [this](FName Name, int32 Size, FName Face, FColor Color)
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Text->SetFont(FSlateFontInfo(Font, Size, Face));
		Text->SetColorAndOpacity(FLinearColor(Color));
		Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		return Text;
	};

	auto* Backdrop = WidgetTree->ConstructWidget<UBorder>();
	WidgetTree->RootWidget = Backdrop;
	Backdrop->SetBrush(FSlateRoundedBoxBrush(FLinearColor(0.f, 0.f, 0.f, .60f), 0.f));
	Backdrop->SetPadding(FMargin(32.f));
	auto* Fit = WidgetTree->ConstructWidget<UScaleBox>();
	Fit->SetStretch(EStretch::ScaleToFit);
	Fit->SetStretchDirection(EStretchDirection::DownOnly);
	Backdrop->SetContent(Fit);
	auto* CardSize = WidgetTree->ConstructWidget<USizeBox>();
	CardSize->SetWidthOverride(1400.f);
	Fit->SetContent(CardSize);
	auto* Panel = WidgetTree->ConstructWidget<UBorder>();
	Panel->SetBrush(FSlateRoundedBoxBrush(FLinearColor(FColor(34, 35, 37)), 4.f, FLinearColor(FColor(103, 105, 106)), 1.f));
	Panel->SetPadding(FMargin(42.f, 30.f, 42.f, 28.f));
	CardSize->SetContent(Panel);
	auto* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Panel->SetContent(Layout);
	Title = MakeText(TEXT("LessonTitle"), 38, TEXT("SemiBold"), FColor(245, 245, 242));
	Layout->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.f, 0.f, 0.f, 22.f));
	auto AddSeparator = [&]()
	{
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		Size->SetHeightOverride(1.f);
		auto* Line = WidgetTree->ConstructWidget<UImage>();
		Line->SetColorAndOpacity(FLinearColor(FColor(74, 76, 78)));
		Size->SetContent(Line);
		Layout->AddChildToVerticalBox(Size);
	};
	AddSeparator();
	auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(Columns)->SetPadding(FMargin(0.f, 28.f));
	auto* Picture = WidgetTree->ConstructWidget<USizeBox>();
	Picture->SetWidthOverride(736.f);
	Picture->SetHeightOverride(414.f);
	Example = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("LessonExample"));
	Example->SetVisibility(ESlateVisibility::HitTestInvisible);
	Picture->SetContent(Example);
	Columns->AddChildToHorizontalBox(Picture);
	auto* Details = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* DetailsSlot = Columns->AddChildToHorizontalBox(Details);
	DetailsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	DetailsSlot->SetPadding(FMargin(40.f, 0.f, 0.f, 0.f));
	DetailsSlot->SetVerticalAlignment(VAlign_Center);
	Description = MakeText(TEXT("LessonDescription"), 25, TEXT("Regular"), FColor(233, 235, 235));
	Description->SetAutoWrapText(true);
	Details->AddChildToVerticalBox(Description);
	Condition = MakeText(TEXT("LessonCondition"), 30, TEXT("SemiBold"), FColor(248, 161, 72));
	Condition->SetAutoWrapText(true);
	Details->AddChildToVerticalBox(Condition)->SetPadding(FMargin(0.f, 10.f, 0.f, 0.f));
	Bindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer());
	Details->AddChildToVerticalBox(Bindings)->SetPadding(FMargin(0.f, 26.f, 0.f, 0.f));

	AddSeparator();
	auto* ButtonSize = WidgetTree->ConstructWidget<USizeBox>();
	ButtonSize->SetWidthOverride(208.f);
	ButtonSize->SetHeightOverride(58.f);
	auto* Footer = Layout->AddChildToVerticalBox(ButtonSize);
	Footer->SetHorizontalAlignment(HAlign_Right);
	Footer->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	StartButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("StartPracticeButton"));
	StartButton->SetStyle(PracticeButtonStyle());
	StartButton->SetClickMethod(EButtonClickMethod::DownAndUp);
	StartButton->SetPressMethod(EButtonPressMethod::DownAndUp);
	StartButton->SetTouchMethod(EButtonTouchMethod::DownAndUp);
	StartButton->OnClicked.AddDynamic(this, &ThisClass::StartPractice);
	for (const auto Direction : { EUINavigation::Left, EUINavigation::Right, EUINavigation::Up,
		EUINavigation::Down, EUINavigation::Previous, EUINavigation::Next })
		StartButton->SetNavigationRuleBase(Direction, EUINavigationRule::Stop);
	ButtonSize->SetContent(StartButton);
	auto* Label = MakeText(TEXT("PracticeLabel"), 22, TEXT("SemiBold"), FColor(24, 22, 20));
	Label->SetText(LOCTEXT("Practice", "연습 시작"));
	auto* LabelSlot = CastChecked<UButtonSlot>(StartButton->AddChild(Label));
	LabelSlot->SetHorizontalAlignment(HAlign_Center);
	LabelSlot->SetVerticalAlignment(VAlign_Center);

	RefreshLesson();
	return Super::RebuildWidget();
}

void UKnightTutorialLessonPopup::RefreshLesson()
{
	const auto& Card = CardFor(Lesson);
	Title->SetText(Card.Title);
	Description->SetText(Card.Description);
	Condition->SetText(Card.Condition);
	Condition->SetVisibility(Card.Condition.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	// The existing /Game/Knight/UI cook rule includes these per-lesson captures.
	const FString Path = FString::Printf(TEXT("/Game/Knight/UI/Tutorial/T_Lesson_%s.T_Lesson_%s"), Card.ImageName, Card.ImageName);
	Example->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr, *Path));

	TArray<FGameplayTag> Actions;
	if (const auto* Mode = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
	{
		FString CurrentHint;
		Mode->GetHint(CurrentHint, Actions);
	}
	Bindings->SetVisibility(Actions.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	Bindings->SetActions(Actions, FSlateFontInfo(Font, 19, TEXT("Medium")));
}

void UKnightTutorialLessonPopup::StartPractice()
{
	if (bConfirmed) return;
	bConfirmed = true;
	OnStartPractice.ExecuteIfBound();
}

FReply UKnightTutorialLessonPopup::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// An accept key held in gameplay can start repeating after focus moves into this popup.
	if (Event.IsRepeat() || Event.GetKey() == EKeys::Escape || Event.GetKey() == EKeys::Gamepad_FaceButton_Right)
		return FReply::Handled();
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UKnightTutorialLessonPopup::NativeOnKeyDown(const FGeometry&, const FKeyEvent&)
{
	return FReply::Handled();
}

FReply UKnightTutorialLessonPopup::NativeOnMouseButtonDown(const FGeometry&, const FPointerEvent&)
{
	return FReply::Handled().SetUserFocus(StartButton->TakeWidget(), EFocusCause::Mouse);
}

FReply UKnightTutorialLessonPopup::NativeOnMouseButtonUp(const FGeometry&, const FPointerEvent&)
{
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
