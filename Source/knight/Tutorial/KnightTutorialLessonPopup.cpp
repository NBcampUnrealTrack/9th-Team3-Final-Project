#include "Tutorial/KnightTutorialLessonPopup.h"
#include "Tutorial/KnightTutorialGameMode.h"

#include "System/knightGameplayTags.h"
#include "Tutorial/KnightTutorialBindings.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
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
		FKnightTutorialControl FirstInput;
		FText SecondHeading;
		FKnightTutorialControl SecondInput;
		FText Note;
	};

	const TArray<FBriefingPage>& BriefingPages(EKnightTutorialNotice Notice)
	{
		using namespace knightGameplayTags;
		if (Notice == EKnightTutorialNotice::WeaponSkill)
		{
			static const TArray<FBriefingPage> FinisherPage = {
				{TEXT("Finisher"), LOCTEXT("SkillTitle", "무기 스킬"),
					LOCTEXT("SkillDescription", "무기별 고유의 무기 스킬을 사용할 수 있습니다."),
					{knightWeaponSkill::InputTag_Skill, LOCTEXT("SkillControl", "무기 스킬")}, {}, {}, {}}
			};
			return FinisherPage;
		}
		if (Notice == EKnightTutorialNotice::Guard)
		{
			static const TArray<FBriefingPage> GuardPage = {
				{TEXT("PerfectGuard"), LOCTEXT("GuardTitle", "가드"),
					LOCTEXT("GuardTiming", "퍼펙트 가드가 가능한 공격은 닿기 직전에 가드를 누르세요."),
					{InputTag_Guard, LOCTEXT("GuardInput", "가드")}, {}, {}, {}}
			};
			return GuardPage;
		}
		if (Notice == EKnightTutorialNotice::Groggy)
		{
			static const TArray<FBriefingPage> GroggyPage = {
				{TEXT("Groggy"), LOCTEXT("GroggyTitle", "그로기"),
					LOCTEXT("GroggyOpportunity", "적이 쓰러져 있는 동안은 공격 기회입니다."), {}, {}, {}, {}}
			};
			return GroggyPage;
		}
		static const TArray<FBriefingPage> Pages = {
			{TEXT("LightCombo"), LOCTEXT("AttackPage", "공격"),
				LOCTEXT("LightHeading", "약공격"), {InputTag_Attack_Primary, LOCTEXT("LightControl", "연속 입력으로 콤보")},
				LOCTEXT("HeavyHeading", "강공격"), {InputTag_Attack_Secondary, LOCTEXT("HeavyHoldControl", "길게 누르기 · 차지 후 떼면 강공격")},
				FText::GetEmpty()},
			{TEXT("Counter"), LOCTEXT("CounterPage", "반격과 수리"),
				LOCTEXT("CounterHeading", "패링 반격"), {InputTag_Attack_Primary, LOCTEXT("CounterControl", "퍼펙트 가드 직후 입력해 반격")},
				LOCTEXT("KitHeading", "수리 키트"), {InputTag_Item_Use, LOCTEXT("KitControl", "눌러서 수리")},
				LOCTEXT("KitRecharge", "키트가 최대 수량보다 적으면 퍼펙트 가드로 충전됩니다. 게이지가 차면 키트 1개를 회복합니다.")}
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

void UKnightTutorialLessonPopup::Configure(EKnightTutorialNotice InNotice)
{
	Notice = InNotice;
	PageIndex = 0;
	if (StartButton) RefreshPage();
	PresentWeaponSkillIfActive();
}

void UKnightTutorialLessonPopup::NativeOnActivated()
{
	Super::NativeOnActivated();
	PresentWeaponSkillIfActive();
}

void UKnightTutorialLessonPopup::PresentWeaponSkillIfActive()
{
	if (IsActivated() && Notice == EKnightTutorialNotice::WeaponSkill)
	{
		if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
		{
			Tutorial->PresentWeaponSkillGuide(this);
		}
	}
}

void UKnightTutorialLessonPopup::SetWeaponSkillDescription(const FText& Text)
{
	WeaponSkillDescription = Text;
	if (FirstHeading && Notice == EKnightTutorialNotice::WeaponSkill)
	{
		FirstHeading->SetText(Text);
	}
}

TSharedRef<SWidget> UKnightTutorialLessonPopup::RebuildWidget()
{
	if (WidgetTree->RootWidget) return Super::RebuildWidget();
	SetVisibility(ESlateVisibility::Visible);
	Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	auto MakeText = [this](FName Name, int32 Size, FName FontFace, FColor Color)
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Text->SetFont(FSlateFontInfo(Font, Size, FontFace));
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
	auto AddSection = [&](TObjectPtr<UTextBlock>& Heading, TObjectPtr<UknightTutorialBindings>& Input, FName HeadingName, FName InputName, float Above)
	{
		Heading = MakeText(HeadingName, 24, TEXT("SemiBold"), FColor(242, 243, 241));
		Heading->SetAutoWrapText(true);
		Details->AddChildToVerticalBox(Heading)->SetPadding(FMargin(0.f, Above, 0.f, 4.f));
		Input = CreateWidget<UknightTutorialBindings>(GetOwningPlayer(), UknightTutorialBindings::StaticClass(), InputName);
		Details->AddChildToVerticalBox(Input);
	};
	AddSection(FirstHeading, FirstInput, TEXT("FirstHeading"), TEXT("FirstInput"), 0.f);
	AddSection(SecondHeading, SecondInput, TEXT("SecondHeading"), TEXT("SecondInput"), 24.f);
	Note = MakeText(TEXT("RechargeNote"), 17, TEXT("Regular"), FColor(199, 202, 201));
	Note->SetAutoWrapText(true);
	Details->AddChildToVerticalBox(Note)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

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
	const TArray<FBriefingPage>& Pages = BriefingPages(Notice);
	const FBriefingPage& Page = Pages[PageIndex];
	Title->SetText(Page.Title);
	PageNumber->SetText(FText::Format(LOCTEXT("PageCount", "{0} / {1}"), PageIndex + 1, Pages.Num()));
	PageNumber->SetVisibility(Pages.Num() > 1 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	FirstHeading->SetText(Notice == EKnightTutorialNotice::WeaponSkill && !WeaponSkillDescription.IsEmpty() ? WeaponSkillDescription : Page.FirstHeading);
	SecondHeading->SetText(Page.SecondHeading);
	SecondHeading->SetVisibility(Page.SecondHeading.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const FSlateFontInfo ControlFont(Font, 20, TEXT("Medium"));
	auto ShowInput = [&ControlFont](UknightTutorialBindings* Widget, const FKnightTutorialControl& Control)
	{
		Widget->SetVisibility(Control.Action.IsValid() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Control.Action.IsValid()) Widget->SetControls({Control}, ControlFont);
	};
	ShowInput(FirstInput, Page.FirstInput);
	ShowInput(SecondInput, Page.SecondInput);
	Note->SetText(Page.Note);
	Note->SetVisibility(Page.Note.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const FString Path = FString::Printf(TEXT("/Game/Knight/UI/Tutorial/T_Lesson_%s.T_Lesson_%s"), Page.ImageName, Page.ImageName);
	Example->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr, *Path));
	NextLabel->SetText(PageIndex == Pages.Num() - 1 ? LOCTEXT("Close", "닫기") : LOCTEXT("Next", "다음"));
	BackButton->GetParent()->SetVisibility(Pages.Num() > 1 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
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
	if (PageIndex < BriefingPages(Notice).Num() - 1)
	{
		++PageIndex;
		RefreshPage();
		return;
	}
	bConfirmed = true;
	OnConfirmed.ExecuteIfBound();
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
