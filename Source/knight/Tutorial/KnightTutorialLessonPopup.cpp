#include "Tutorial/KnightTutorialLessonPopup.h"

#include "System/knightGameplayTags.h"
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
	struct FBriefingPage
	{
		const TCHAR* ImageName;
		FText Title;
		FText FirstHeading;
		FText FirstBody;
		FText SecondHeading;
		FText SecondBody;
		TArray<FGameplayTag> Actions;
	};

	const TArray<FBriefingPage>& BriefingPages()
	{
		using namespace knightGameplayTags;
		static const TArray<FBriefingPage> Pages = {
			{TEXT("LightCombo"), LOCTEXT("AttackPage", "공격"),
				LOCTEXT("LightHeading", "약공격 4번 연속 명중"), LOCTEXT("LightBody", "약공격을 이어서 1타부터 4타까지 차례로 맞히세요."),
				LOCTEXT("HeavyHeading", "차지 강공격 명중"), LOCTEXT("HeavyBody", "미노타우로스가 쓰러졌을 때 강공격을 길게 눌렀다 놓으세요."),
				{InputTag_Attack_Primary, InputTag_Attack_Secondary}},
			{TEXT("PerfectGuard"), LOCTEXT("DefensePage", "방어"),
				LOCTEXT("GuardHeading", "가드"), LOCTEXT("GuardBody", "적을 정면으로 보고 가드를 미리 눌러 유지하면 공격을 막습니다."),
				LOCTEXT("PerfectHeading", "퍼펙트 가드"), LOCTEXT("PerfectBody", "공격이 닿기 직전에 가드를 누르세요. 타이밍이 맞으면 반격할 틈이 생깁니다."),
				{InputTag_Guard}},
			{TEXT("Counter"), LOCTEXT("CounterPage", "반격과 수리"),
				LOCTEXT("CounterHeading", "패링 반격 명중"), LOCTEXT("CounterBody", "퍼펙트 가드에 성공한 직후 약공격을 눌러 반격하세요."),
				LOCTEXT("KitHeading", "수리 키트 충전"), LOCTEXT("KitBody", "키트가 최대 수량보다 적을 때 퍼펙트 가드에 성공하면 게이지가 찹니다. 게이지가 가득 차면 키트 1개를 회복합니다."),
				{InputTag_Attack_Primary, InputTag_Item_Use}}
		};
		return Pages;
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
	auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Layout->AddChildToVerticalBox(Header)->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
	Title = MakeText(TEXT("LessonTitle"), 36, TEXT("SemiBold"), FColor(245, 245, 242));
	Header->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	PageNumber = MakeText(TEXT("PageNumber"), 17, TEXT("Medium"), FColor(178, 181, 183));
	Header->AddChildToHorizontalBox(PageNumber)->SetVerticalAlignment(VAlign_Center);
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
	// Keep the navigation row in the same place while the instructions and glyph count change.
	auto* PageArea = WidgetTree->ConstructWidget<USizeBox>();
	PageArea->SetMinDesiredHeight(428.f);
	Layout->AddChildToVerticalBox(PageArea)->SetPadding(FMargin(0.f, 18.f));
	auto* Columns = WidgetTree->ConstructWidget<UHorizontalBox>();
	PageArea->SetContent(Columns);
	auto* Picture = WidgetTree->ConstructWidget<USizeBox>();
	Picture->SetWidthOverride(640.f);
	Picture->SetHeightOverride(360.f);
	Example = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("LessonExample"));
	Example->SetVisibility(ESlateVisibility::HitTestInvisible);
	Picture->SetContent(Example);
	Columns->AddChildToHorizontalBox(Picture)->SetVerticalAlignment(VAlign_Center);
	auto* Details = WidgetTree->ConstructWidget<UVerticalBox>();
	auto* DetailsSlot = Columns->AddChildToHorizontalBox(Details);
	DetailsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	DetailsSlot->SetPadding(FMargin(40.f, 0.f, 0.f, 0.f));
	DetailsSlot->SetVerticalAlignment(VAlign_Center);
	auto AddSection = [&](TObjectPtr<UTextBlock>& Heading, TObjectPtr<UTextBlock>& Body, FName HeadingName, FName BodyName, float Above)
	{
		Heading = MakeText(HeadingName, 24, TEXT("SemiBold"), FColor(248, 161, 72));
		Details->AddChildToVerticalBox(Heading)->SetPadding(FMargin(0.f, Above, 0.f, 4.f));
		Body = MakeText(BodyName, 20, TEXT("Regular"), FColor(233, 235, 235));
		Body->SetAutoWrapText(true);
		Details->AddChildToVerticalBox(Body);
	};
	AddSection(FirstHeading, FirstBody, TEXT("FirstHeading"), TEXT("FirstBody"), 0.f);
	AddSection(SecondHeading, SecondBody, TEXT("SecondHeading"), TEXT("SecondBody"), 18.f);
	Bindings = CreateWidget<UknightTutorialBindings>(GetOwningPlayer());
	Details->AddChildToVerticalBox(Bindings)->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));

	AddSeparator();
	auto* Footer = WidgetTree->ConstructWidget<UHorizontalBox>();
	auto* FooterSlot = Layout->AddChildToVerticalBox(Footer);
	FooterSlot->SetHorizontalAlignment(HAlign_Right);
	FooterSlot->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	auto AddButton = [&](FName Name, UTextBlock* Label, const FButtonStyle& Style)
	{
		auto* Size = WidgetTree->ConstructWidget<USizeBox>();
		Size->SetWidthOverride(160.f);
		Size->SetHeightOverride(54.f);
		Footer->AddChildToHorizontalBox(Size)->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
		auto* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetStyle(Style);
		Button->SetClickMethod(EButtonClickMethod::DownAndUp);
		Button->SetPressMethod(EButtonPressMethod::DownAndUp);
		Button->SetTouchMethod(EButtonTouchMethod::DownAndUp);
		for (const auto Direction : { EUINavigation::Left, EUINavigation::Right, EUINavigation::Up,
			EUINavigation::Down, EUINavigation::Next, EUINavigation::Previous })
			Button->SetNavigationRuleBase(Direction, EUINavigationRule::Stop);
		Size->SetContent(Button);
		auto* LabelSlot = CastChecked<UButtonSlot>(Button->AddChild(Label));
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		return Button;
	};
	FButtonStyle Primary = PracticeButtonStyle();
	FButtonStyle Secondary = Primary;
	Secondary.Normal.TintColor = FLinearColor(FColor(65, 66, 68));
	Secondary.Hovered.TintColor = FLinearColor(FColor(82, 83, 85));
	Secondary.Pressed.TintColor = FLinearColor(FColor(53, 54, 56));
	Secondary.Normal.OutlineSettings.Color = Secondary.Normal.TintColor;
	Secondary.Hovered.OutlineSettings.Color = Secondary.Hovered.TintColor;
	Secondary.Pressed.OutlineSettings.Color = Secondary.Pressed.TintColor;
	auto* PreviousLabel = MakeText(TEXT("PreviousLabel"), 20, TEXT("SemiBold"), FColor(235, 235, 232));
	PreviousLabel->SetText(LOCTEXT("Previous", "이전"));
	BackButton = AddButton(TEXT("PreviousPageButton"), PreviousLabel, Secondary);
	BackButton->OnClicked.AddDynamic(this, &ThisClass::PreviousPage);
	NextLabel = MakeText(TEXT("NextLabel"), 20, TEXT("SemiBold"), FColor(24, 22, 20));
	StartButton = AddButton(TEXT("StartPracticeButton"), NextLabel, Primary);
	StartButton->OnClicked.AddDynamic(this, &ThisClass::NextOrClose);
	BackButton->SetNavigationRuleExplicit(EUINavigation::Right, StartButton);
	BackButton->SetNavigationRuleExplicit(EUINavigation::Next, StartButton);

	RefreshPage();
	return Super::RebuildWidget();
}

void UKnightTutorialLessonPopup::RefreshPage()
{
	const FBriefingPage& Page = BriefingPages()[PageIndex];
	Title->SetText(Page.Title);
	PageNumber->SetText(FText::Format(LOCTEXT("PageCount", "{0} / {1}"), PageIndex + 1, BriefingPages().Num()));
	FirstHeading->SetText(Page.FirstHeading);
	FirstBody->SetText(Page.FirstBody);
	SecondHeading->SetText(Page.SecondHeading);
	SecondBody->SetText(Page.SecondBody);
	const FString Path = FString::Printf(TEXT("/Game/Knight/UI/Tutorial/T_Lesson_%s.T_Lesson_%s"), Page.ImageName, Page.ImageName);
	Example->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr, *Path));
	Bindings->SetActions(Page.Actions, FSlateFontInfo(Font, 18, TEXT("Medium")));
	NextLabel->SetText(PageIndex == BriefingPages().Num() - 1 ? LOCTEXT("Close", "닫기") : LOCTEXT("Next", "다음"));
	BackButton->SetIsEnabled(PageIndex > 0);
	BackButton->SetRenderOpacity(PageIndex > 0 ? 1.f : .55f);
	for (const auto Direction : { EUINavigation::Left, EUINavigation::Previous })
	{
		if (PageIndex > 0) StartButton->SetNavigationRuleExplicit(Direction, BackButton);
		else StartButton->SetNavigationRuleBase(Direction, EUINavigationRule::Stop);
	}
}

void UKnightTutorialLessonPopup::NextOrClose()
{
	if (bConfirmed) return;
	if (PageIndex < BriefingPages().Num() - 1)
	{
		++PageIndex;
		RefreshPage();
		return;
	}
	bConfirmed = true;
	OnStartPractice.ExecuteIfBound();
}

void UKnightTutorialLessonPopup::PreviousPage()
{
	if (PageIndex == 0 || bConfirmed) return;
	--PageIndex;
	RefreshPage();
	if (PageIndex == 0) StartButton->SetUserFocus(GetOwningPlayer());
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
