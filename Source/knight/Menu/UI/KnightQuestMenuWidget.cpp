#include "Menu/UI/KnightQuestMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/ButtonSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/BorderSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Input/KnightMenuHints.h"
#include "Input/knightInputPromptDevice.h"
#include "Widgets/Layout/SBorder.h"
#include "Rendering/DrawElements.h"
#include "Framework/Application/SlateApplication.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Sound/SoundBase.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Monster/knightMonsterDefinition.h"
#include "Quest/KnightQuestData.h"
#include "knightItemDefinition.h"
#include "Item/knightItemDefinitions.h"
#include "knight.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Menu/UI/KnightOperationMapPresentation.h"
#include "Menu/UI/KnightButtonFillExtension.h"

#define LOCTEXT_NAMESPACE "KnightQuestMenu"

namespace
{
	// Briefing hologram camera, flat units at 1920x1080: hinged on its right edge, same focal length as the lobby.
	// Leans 15 degrees, less than the approved mock's 21.2, so the far-side reward text stays readable while every
	// element still shrinks toward the far edge (left edge at ~91% height).
	constexpr float BriefingAngle = 15.f;
	constexpr float BriefingFocal = 1314.f;
	constexpr float BriefingVanishX = 522.f;
	constexpr float BriefingMargin = 43.f;
	const FColor TileFill(13, 26, 42);

	UCommonTextBlock* NewHoloText(UWidgetTree* Tree, FName Typeface, int32 Size, const FLinearColor& Color, int32 LetterSpacing = 0)
	{
		UCommonTextBlock* const Text = Tree->ConstructWidget<UCommonTextBlock>();
		Text->SetStyle(nullptr);
		Text->SetFont(FKnightHoloSurface::MakeFont(Typeface, Size, LetterSpacing));
		Text->SetColorAndOpacity(FSlateColor(Color));
		Text->SetAutoWrapText(false);
		return Text;
	}

	/** Hover cards share the hologram look instead of the engine's default tooltip box and font. */
	void StyleHoloTooltip(UBorder& Frame)
	{
		Frame.SetBrush(FSlateRoundedBoxBrush(KnightHolo::Col(KnightHolo::Glass, .94f), 0.f, KnightHolo::Col(KnightHolo::Line, .7f), 1.f));
		Frame.SetPadding(FMargin(12.f, 6.f));
	}

	UCommonTextBlock* NewHoloCaption(UWidgetTree* Tree, const FText& Label)
	{
		UCommonTextBlock* const Text = NewHoloText(Tree, TEXT("Regular"), 13, KnightHolo::Col(KnightHolo::Line, .67f), 460);
		Text->SetText(Label);
		return Text;
	}

	UCommonButtonBase* NewQuestButton(APlayerController* Owner, bool bSelectable = false)
	{
		const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
			TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
		UCommonButtonBase* const Button = Owner && ButtonClass ? CreateWidget<UCommonButtonBase>(Owner, ButtonClass) : nullptr;
		if (Button)
		{
			UKnightButtonFillExtension::SetEnabled(Button, false);
			if (UFunction* Function = Button->FindFunction(TEXT("ConfigureOperationMapButton")))
			{
				struct { bool bInSelectable; } Params { bSelectable };
				Button->ProcessEvent(Function, &Params);
			}
		}
		return Button;
	}

	FText RewardCount(const FknightRaidReward& Reward)
	{
		return Reward.MinCount == Reward.MaxCount ? FText::AsNumber(Reward.MinCount)
			: FText::Format(LOCTEXT("CountRange", "{0}~{1}"), FText::AsNumber(Reward.MinCount), FText::AsNumber(Reward.MaxCount));
	}

	FText BadgeFor(const UKnightQuestDefinition& Quest)
	{
		return Quest.Objective == EKnightQuestObjective::Tutorial ? LOCTEXT("TutorialBadge", "튜토리얼")
			: Quest.bMapExplorationOnly ? LOCTEXT("ExploreBadge", "맵 탐색")
			: Quest.Difficulty == EKnightQuestDifficulty::Hard ? LOCTEXT("Hard", "어려움") : LOCTEXT("Normal", "일반");
	}

	/** Difficulty squares: one for normal and tutorial, three for hard, none for a map test. */
	int32 LevelFor(const UKnightQuestDefinition& Quest)
	{
		return Quest.bMapExplorationOnly ? 0 : Quest.Difficulty == EKnightQuestDifficulty::Hard ? 3 : 1;
	}

	USoundBase* MenuSound(const TCHAR* Name)
	{
		return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Knight/UI/Sounds/%s.%s"), Name, Name));
	}
}

void UKnightQuestMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildLayout();
}

namespace
{
    // The polygon, its border and its children share exactly the same layout geometry.
    class SOperationQuestFrame : public SBorder
    {
    public:
        virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull,
            FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const override
        {
            const FVector2f Size(G.GetLocalSize());
            const float Cut = FMath::Min(14.f, Size.Y * .18f);
            TArray<FVector2f> Points{{Cut,0},{Size.X-Cut,0},{Size.X,Cut},{Size.X,Size.Y-Cut},
                {Size.X-Cut,Size.Y},{Cut,Size.Y},{0,Size.Y-Cut},{0,Cut}};
            TArray<FSlateVertex> V; TArray<SlateIndex> Indices;
            const FLinearColor Tint = Style.GetColorAndOpacityTint();
            const FColor Fill = (FLinearColor(FColor(9,20,31,239)) * Tint).ToFColor(true);
            for (const auto& Point : Points)
                V.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(G.GetAccumulatedRenderTransform(), Point, FVector2f::ZeroVector, Fill));
            for (int32 I=1; I<7; ++I) { Indices.Add(0); Indices.Add(I); Indices.Add(I+1); }
            FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), V, Indices, nullptr, 0, 0);
            TArray<FVector2D> Edge; for (const auto& Point : Points) Edge.Add(FVector2D(Point)); Edge.Add(FVector2D(Points[0]));
            FSlateDrawElement::MakeLines(Out, Layer+1, G.ToPaintGeometry(), Edge, ESlateDrawEffect::None,
                FLinearColor(FColor(78,128,165,210)) * Tint, true, 1.f);
            // SCompoundWidget draws only the children, not SBorder's rectangular brush.
            return SCompoundWidget::OnPaint(Args, G, Cull, Out, Layer+2, Style, Enabled);
        }
    };
    FText PartCondition(const FknightRaidReward& Reward, EKnightQuestBreakPart Fallback)
    {
        const FString Tag = Reward.RequiredBrokenPart.ToString();
        if (Tag.EndsWith(TEXT(".Chest"))) return LOCTEXT("ChestBreak", "가슴 파괴");
        if (Tag.EndsWith(TEXT(".Head"))) return LOCTEXT("HeadBreak", "머리 파괴");
        if (Tag.EndsWith(TEXT(".Tail"))) return LOCTEXT("TailBreak", "꼬리 파괴");
        if (!Tag.IsEmpty()) return FText::FromString(Tag);
        return Fallback == EKnightQuestBreakPart::Head ? LOCTEXT("HeadBreak", "머리 파괴")
            : Fallback == EKnightQuestBreakPart::Tail ? LOCTEXT("TailBreak", "꼬리 파괴") : LOCTEXT("PartBreak", "부위 파괴");
    }
}

TSharedRef<SWidget> UKnightQuestPanelFrame::RebuildWidget()
{
    MyBorder = SNew(SOperationQuestFrame);
    if (GetChildrenCount() > 0) CastChecked<UBorderSlot>(GetContentSlot())->BuildSlot(MyBorder.ToSharedRef());
    return MyBorder.ToSharedRef();
}

UVerticalBoxSlot* UKnightQuestMenuWidget::AddRow(UVerticalBox* Column, UWidget* Row, const FMargin& RowPadding)
{
	UVerticalBoxSlot* const RowSlot = Column->AddChildToVerticalBox(Row);
	RowSlot->SetPadding(RowPadding);
	ProjectedRows.Add(Row);
	return RowSlot;
}

void UKnightQuestMenuWidget::AddCaption(const FText& Label, float Top)
{
	AddRow(RewardRows, NewHoloCaption(WidgetTree, Label), FMargin(0.f, Top, 0.f, 8.f));
}

void UKnightQuestMenuWidget::BuildLayout()
{
    using namespace KnightHolo;
    if (!WidgetTree || WidgetTree->RootWidget) return;
    UOverlay* const Root = WidgetTree->ConstructWidget<UOverlay>();
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    WidgetTree->RootWidget = Root;

    Glass = WidgetTree->ConstructWidget<UKnightHoloGlass>();
    FKnightHoloSurface& Surface = Glass->GetSurface();
    Surface.Size = FVector2f(PanelWidth, PanelHeight);
    Surface.Angle = BriefingAngle;
    Surface.Focal = BriefingFocal;
    Surface.VanishX = BriefingVanishX;
    Surface.bHingeRight = true;
    Surface.bFloorLine = false;
    Surface.Initialize(11);
    UOverlaySlot* const GlassSlot = Root->AddChildToOverlay(Glass);
    GlassSlot->SetHorizontalAlignment(HAlign_Fill);
    GlassSlot->SetVerticalAlignment(VAlign_Fill);

    ContentColumn = WidgetTree->ConstructWidget<UVerticalBox>();
    UOverlaySlot* const ColumnSlot = Root->AddChildToOverlay(ContentColumn);
    ColumnSlot->SetHorizontalAlignment(HAlign_Fill);
    ColumnSlot->SetVerticalAlignment(VAlign_Fill);
    ColumnSlot->SetPadding(FMargin(BriefingMargin, 26.f, BriefingMargin, 28.f));

    // Header: region, ruler, target, difficulty rows.
    RegionHeading = NewHoloText(WidgetTree, TEXT("Bold"), 28, Col(Ink, 1.f));
    RegionHeading->SetAutoWrapText(true);
    RegionHeading->SetText(LOCTEXT("ChooseRegion", "지도에서 구역을 선택하세요"));
    AddRow(ContentColumn, RegionHeading, FMargin(0.f));
    HeaderRuler = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Ruler, Col(Line, .31f), FVector2f(0.f, 8.f));
    AddRow(ContentColumn, HeaderRuler, FMargin(0.f, 10.f, 0.f, 0.f));
    TargetCaption = NewHoloCaption(WidgetTree, LOCTEXT("TargetCaption", "대상").ToUpper());
    AddRow(ContentColumn, TargetCaption, FMargin(0.f, 12.f, 0.f, 0.f));
    DetailTitle = NewHoloText(WidgetTree, TEXT("Bold"), 35, Col(Ink, 1.f));
    AddRow(ContentColumn, DetailTitle, FMargin(0.f));
    DifficultyCaption = NewHoloCaption(WidgetTree, NSLOCTEXT("KnightMainMenu", "StageDifficultyHint", "난이도").ToUpper());
    AddRow(ContentColumn, DifficultyCaption, FMargin(0.f, 12.f, 0.f, 4.f));
    DifficultyRows = WidgetTree->ConstructWidget<UVerticalBox>();
    ContentColumn->AddChildToVerticalBox(DifficultyRows);
    BadgePlaceholder = NewHoloText(WidgetTree, TEXT("Regular"), 16, Col(Ink, 1.f));
    BadgePlaceholder->SetVisibility(ESlateVisibility::Collapsed);
    DifficultyBadge = BadgePlaceholder;
    HeaderDivider = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Divider, Col(Line, .18f), FVector2f(0.f, 1.f));
    AddRow(ContentColumn, HeaderDivider, FMargin(0.f, 12.f, 0.f, 12.f));

    // Rewards. They fit without scrolling at every supported size; the scroller stays for long lists.
    RewardScroll = WidgetTree->ConstructWidget<UScrollBox>(); RewardScroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
    RewardScroll->SetScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);
    RewardScroll->SetScrollbarThickness(FVector2D(3,3)); RewardScroll->SetAnimateWheelScrolling(false);
    FScrollBoxStyle ScrollStyle = RewardScroll->GetWidgetStyle();
    ScrollStyle.TopShadowBrush = ScrollStyle.BottomShadowBrush = ScrollStyle.LeftShadowBrush = ScrollStyle.RightShadowBrush = FSlateNoResource();
    RewardScroll->SetWidgetStyle(ScrollStyle);
    FScrollBarStyle BarStyle = RewardScroll->GetWidgetBarStyle();
    BarStyle.VerticalBackgroundImage = BarStyle.HorizontalBackgroundImage = FSlateNoResource();
    BarStyle.NormalThumbImage = FSlateColorBrush(Col(Line, .5f));
    BarStyle.HoveredThumbImage = BarStyle.DraggedThumbImage = FSlateColorBrush(Col(Accent, .8f));
    RewardScroll->SetWidgetBarStyle(BarStyle);
    UVerticalBoxSlot* const ScrollSlot = ContentColumn->AddChildToVerticalBox(RewardScroll);
    ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    // Rows near the hinge are drawn a few units right of their flat place; widen the clip so right-aligned text keeps
    // its last pixels, and pull the content back in by the same amount. The bottom gap keeps the list clear of the
    // launch bar even after rounding at other DPI scales.
    ScrollSlot->SetPadding(FMargin(0.f, 0.f, -8.f, 8.f));
    RewardRows = WidgetTree->ConstructWidget<UVerticalBox>();
    if (UScrollBoxSlot* const RowsSlot = Cast<UScrollBoxSlot>(RewardScroll->AddChild(RewardRows))) RowsSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));

    // Launch bar: a transparent button over a line bar that follows its hover and focus. A quest that cannot launch
    // shows the hatched bar with "잠김" and the reason in the same place; the button keeps its size underneath.
    USizeBox* const LaunchHeight = WidgetTree->ConstructWidget<USizeBox>();
    LaunchHeight->SetHeightOverride(56.f);
    UOverlay* const LaunchStack = WidgetTree->ConstructWidget<UOverlay>();
    LaunchHeight->SetContent(LaunchStack);
    UKnightHoloDecor* const Bar = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::LaunchBar, Col(Line, .67f));
    Bar->Edit().Fill = Col(Accent, 1.f);
    Bar->Edit().Accent = Col(Accent, 1.f);
    Bar->Edit().Strip = 4.f;
    UOverlaySlot* const BarSlot = LaunchStack->AddChildToOverlay(Bar);
    BarSlot->SetHorizontalAlignment(HAlign_Fill); BarSlot->SetVerticalAlignment(VAlign_Fill);
    LaunchButton = NewQuestButton(GetOwningPlayer());
    if (LaunchButton)
    {
        if (UFunction* const Holo = LaunchButton->FindFunction(TEXT("ConfigureHoloMenuItem"))) LaunchButton->ProcessEvent(Holo, nullptr);
        // The lobby menu style: no plate behind the label, same hover and confirm sounds.
        if (const TSubclassOf<UCommonButtonStyle> StyleClass = LoadClass<UCommonButtonStyle>(nullptr,
            TEXT("/Game/Knight/UI/Style/BS_Knight_MenuItem.BS_Knight_MenuItem_C"))) LaunchButton->SetStyle(StyleClass);
        // The button keeps its name for focus and narration, but its own label sits low inside the button template.
        // The visible word is drawn centred on the bar instead, so the two stay one shape under the perspective.
        SetButtonLabel(LaunchButton, LOCTEXT("Launch", "출격"));
        if (UWidget* const TemplateLabel = LaunchButton->GetWidgetFromName(TEXT("Txt_Label"))) TemplateLabel->SetVisibility(ESlateVisibility::Hidden);
        Bar->Edit().Watch = LaunchButton;
        UOverlaySlot* const ButtonSlot = LaunchStack->AddChildToOverlay(LaunchButton);
        ButtonSlot->SetHorizontalAlignment(HAlign_Fill); ButtonSlot->SetVerticalAlignment(VAlign_Fill);
        // Press and release, not click: SButton turns mouse, Enter, Space and the pad's confirm into the same pair,
        // and losing focus releases it, so a held key cannot launch after the player moved away.
        LaunchButton->OnPressed().AddUObject(this, &ThisClass::BeginLaunchHold);
        LaunchButton->OnReleased().AddUObject(this, &ThisClass::EndLaunchHold);
        UCommonTextBlock* const Word = NewHoloText(WidgetTree, TEXT("Bold"), 26, Col(Ink, 1.f), 320);
        Word->SetText(LOCTEXT("Launch", "출격"));
        Word->SetVisibility(ESlateVisibility::HitTestInvisible);
        UOverlaySlot* const WordSlot = LaunchStack->AddChildToOverlay(Word);
        WordSlot->SetHorizontalAlignment(HAlign_Center); WordSlot->SetVerticalAlignment(VAlign_Center);
        LaunchLabel = Word;
        LaunchPercent = NewHoloText(WidgetTree, TEXT("Regular"), 13, Col(Accent, .9f), 80);
        LaunchPercent->SetVisibility(ESlateVisibility::Collapsed);
        UOverlaySlot* const PercentSlot = LaunchStack->AddChildToOverlay(LaunchPercent);
        PercentSlot->SetHorizontalAlignment(HAlign_Right); PercentSlot->SetVerticalAlignment(VAlign_Center);
        PercentSlot->SetPadding(FMargin(0.f, 0.f, 18.f, 0.f));
    }
    LaunchBar = Bar;
    UOverlay* const Locked = WidgetTree->ConstructWidget<UOverlay>();
    UKnightHoloDecor* const Hatch = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Hatch, Col(Ink, .35f));
    Hatch->Edit().Fill = Col(Ink, .09f);
    UOverlaySlot* const HatchSlot = Locked->AddChildToOverlay(Hatch);
    HatchSlot->SetHorizontalAlignment(HAlign_Fill); HatchSlot->SetVerticalAlignment(VAlign_Fill);
    UVerticalBox* const LockedTexts = WidgetTree->ConstructWidget<UVerticalBox>();
    UOverlaySlot* const TextsSlot = Locked->AddChildToOverlay(LockedTexts);
    TextsSlot->SetVerticalAlignment(VAlign_Center);
    TextsSlot->SetPadding(FMargin(22.f, 0.f, 16.f, 0.f));
    LockedWord = NewHoloText(WidgetTree, TEXT("Bold"), 16, Col(Ink, .75f));
    LockedWord->SetText(LOCTEXT("LockedWord", "잠김"));
    LockedTexts->AddChildToVerticalBox(LockedWord);
    DetailAvailability = NewHoloText(WidgetTree, TEXT("Bold"), 21, Col(Ink, 1.f));
    LockedTexts->AddChildToVerticalBox(DetailAvailability);
    LockedBar = Locked;
    LockedBar->SetVisibility(ESlateVisibility::Collapsed);
    UOverlaySlot* const LockedSlot = LaunchStack->AddChildToOverlay(Locked);
    LockedSlot->SetHorizontalAlignment(HAlign_Fill); LockedSlot->SetVerticalAlignment(VAlign_Fill);
    AddRow(ContentColumn, LaunchHeight, FMargin(0.f, 8.f, 0.f, 0.f));
}

void UKnightQuestMenuWidget::SetButtonLabel(UCommonButtonBase* Button, const FText& Label)
{
	UFunction* const Function = Button ? Button->FindFunction(TEXT("SetButtonText")) : nullptr;
	if (!Function) return;
	struct { FText InText; } Params{ Label };
	Button->ProcessEvent(Function, &Params);
}

FText UKnightQuestMenuWidget::GetAvailability(const UKnightQuestDefinition* Quest, bool& bCanLaunch) const
{
	const auto State = KnightOperationMapPresentation::Query(Catalog, Quest, GetGameInstance());
	bCanLaunch = State.bCanLaunch;
	return bCanLaunch ? FText::GetEmpty() : State.Reason.IsEmpty() ? State.Availability : State.Reason;
}

FMargin UKnightQuestMenuWidget::GetLeaderInset() const
{
	if (!Glass) return FMargin(0.f);
	const FKnightHoloSurface& Surface = Glass->GetSurface();
	const FVector2f Top = Surface.Project(FVector2f(0.f, 0.f)), Bottom = Surface.Project(FVector2f(0.f, PanelHeight));
	return FMargin(Top.X, Top.Y, 0.f, PanelHeight - Bottom.Y);
}

void UKnightQuestMenuWidget::RefreshQuests()
{
	Catalog = UKnightQuestSettings::LoadCatalog();
	if (!bPanelChanging) RebuildRegionContent();
}

void UKnightQuestMenuWidget::SetRegionQuests(FName RegionId, const FText& RegionName, const TArray<FName>& QuestIds, bool bAnimate)
{
	const bool bChanged = ActiveRegionId != RegionId;
	ActiveRegionId = RegionId;
	ActiveRegionName = RegionName;
	RegionQuestIds = QuestIds;
	if (!RegionQuestIds.Contains(SelectedQuestId)) SelectedQuestId = NAME_None;
	// The map has no difficulty pins: a region opens on its first launchable quest (normal before hard), so the
	// briefing always shows rewards and the launch bar. A quest picked earlier in the same region is kept above.
	if (SelectedQuestId.IsNone() && Catalog && !RegionQuestIds.IsEmpty())
	{
	    const UKnightQuestCatalog* const Quests = Catalog.Get();
	    TArray<FName> Ordered = RegionQuestIds;
	    Ordered.StableSort([Quests](FName A, FName B)
	    {
	        const auto Rank = [Quests](FName Id)
	        {
	            const UKnightQuestDefinition* const Quest = Quests->FindQuest(Id);
	            return !Quest ? 3 : Quest->bMapExplorationOnly ? 2 : Quest->Difficulty == EKnightQuestDifficulty::Hard ? 1 : 0;
	        };
	        return Rank(A) < Rank(B);
	    });
	    FName Pick;
	    for (const FName Id : Ordered)
	    {
	        const UKnightQuestDefinition* const Quest = Quests->FindQuest(Id);
	        if (!Quest) continue;
	        if (Pick.IsNone()) Pick = Id;
	        if (KnightOperationMapPresentation::Query(Catalog, Quest, GetGameInstance()).bCanLaunch) { Pick = Id; break; }
	    }
	    if (!Pick.IsNone())
	    {
	        SelectedQuestId = Pick;
	        OnSelectionChanged.Broadcast(Pick);
	    }
	}
	if (bChanged && bAnimate && ContentColumn)
	{
		bPanelChanging = bFadingOut = true; FadeElapsed = 0.f;
		FadeStartOpacity = ContentColumn->GetRenderOpacity();
		ContentColumn->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (LaunchButton) LaunchButton->SetIsEnabled(false);
		return;
	}
	if (!bPanelChanging || !bAnimate) FinishPanelChange();
}

void UKnightQuestMenuWidget::FinishPanelChange()
{
	bPanelChanging = bFadingOut = false; FadeElapsed = 0.f;
	if (ContentColumn) { ContentColumn->SetRenderOpacity(1.f); ContentColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
	RebuildRegionContent();
}

void UKnightQuestMenuWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	if (!PendingRowPick.IsNone())
	{
		const FName Pick = PendingRowPick;
		PendingRowPick = NAME_None;
		if (Pick != SelectedQuestId && !bPanelChanging) SelectQuest(Pick);
	}
	UpdateSocketRewardTooltip();
	TickPanelFade(DeltaTime);
	TickLaunchHold(DeltaTime);

	// Perspective last, after anything above rebuilt rows this frame.
	if (!Glass) return;
	Glass->GetSurface().Tick(DeltaTime);
	ProjectedRows.RemoveAll([](const TWeakObjectPtr<UWidget>& Row) { return !Row.IsValid() || !Row->GetParent(); });
	TSet<const SWidget*> Rows;
	for (const TWeakObjectPtr<UWidget>& Row : ProjectedRows)
		if (const TSharedPtr<SWidget> Slate = Row->GetCachedWidget()) Rows.Add(Slate.Get());
	if (const TSharedPtr<SWidget> Self = GetCachedWidget()) Glass->GetSurface().ProjectRows(*Self, Geometry, Geometry, Rows);
}

void UKnightQuestMenuWidget::TickPanelFade(float DeltaTime)
{
	if (!bPanelChanging || !ContentColumn) return;
	FadeElapsed += FMath::Max(0.f, DeltaTime);
	const float OutDuration = PanelFadeDuration / 3.f;
	if (bFadingOut && FadeElapsed >= OutDuration)
	{
		ContentColumn->SetRenderOpacity(0.f);
		bFadingOut = false;
		RebuildRegionContent();
		ContentColumn->ForceLayoutPrepass();
	}
	if (bFadingOut)
		ContentColumn->SetRenderOpacity(FadeStartOpacity * (1.f - FMath::SmoothStep(0.f, OutDuration, FadeElapsed)));
	else
		ContentColumn->SetRenderOpacity(FMath::SmoothStep(OutDuration, PanelFadeDuration, FadeElapsed));
	if (FadeElapsed >= PanelFadeDuration)
	{
		bPanelChanging = false;
		ContentColumn->SetRenderOpacity(1.f); ContentColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		RefreshDetails();
		OnPanelReady.Broadcast();
	}
}

void UKnightQuestMenuWidget::NativeDestruct()
{
	bPanelChanging = bFadingOut = false;
	if (ContentColumn) { ContentColumn->SetRenderOpacity(1.f); ContentColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
	Super::NativeDestruct();
}

void UKnightQuestMenuWidget::RebuildRegionContent()
{
    if (RegionHeading) RegionHeading->SetText(ActiveRegionId.IsNone() ? LOCTEXT("ChooseRegion", "지도에서 구역을 선택하세요")
        : ActiveRegionName.IsEmpty() ? FText::FromName(ActiveRegionId) : ActiveRegionName);
    if (!Catalog || !RegionQuestIds.Contains(SelectedQuestId)) SelectedQuestId = NAME_None;
    RefreshDetails();
}

bool UKnightQuestMenuWidget::SelectQuest(FName QuestId)
{
	if (!QuestId.IsNone() && (!Catalog || !RegionQuestIds.Contains(QuestId) || !Catalog->FindQuest(QuestId))) return false;
	const bool bChanged = SelectedQuestId != QuestId;
	SelectedQuestId = QuestId;
	if (!bPanelChanging || !bFadingOut) RefreshDetails();
	if (bChanged) OnSelectionChanged.Broadcast(QuestId);
	return true;
}

void UKnightQuestMenuWidget::HandleRowPicked(FName QuestId)
{
	PendingRowPick = QuestId;
}

UWidget* UKnightQuestMenuWidget::GetFocusButton() const
{
    return !bPanelChanging && LaunchButton && LaunchButton->GetIsEnabled() ? LaunchButton.Get() : nullptr;
}

bool UKnightQuestMenuWidget::FocusSocketRewards()
{
    if (bPanelChanging || SocketRewardButtons.IsEmpty()) return false;
    SocketRewardButtons[0]->SetUserFocus(GetOwningPlayer());
    return true;
}

bool UKnightQuestMenuWidget::HasSocketRewardFocus() const
{
    return SocketRewardButtons.ContainsByPredicate([this](const UButton* Button)
    {
        return Button->HasUserFocus(GetOwningPlayer());
    });
}

void UKnightQuestMenuWidget::RebuildDifficultyRows(const UKnightQuestDefinition* Selected)
{
    using namespace KnightHolo;
    DifficultyRows->ClearChildren();
    DifficultyBadge = BadgePlaceholder;
    if (!Catalog || !Selected) return;

    FButtonStyle RowStyle;
    RowStyle.SetNormal(FSlateNoResource());
    RowStyle.SetHovered(FSlateColorBrush(Col(Accent, .06f)));
    RowStyle.SetPressed(FSlateColorBrush(Col(Accent, .10f)));
    RowStyle.SetDisabled(FSlateNoResource());
    RowStyle.SetNormalPadding(FMargin(0.f));
    RowStyle.SetPressedPadding(FMargin(0.f));
    if (USoundBase* const Hover = MenuSound(TEXT("S_UI_Hover"))) { FSlateSound Sound; Sound.SetResourceObject(Hover); RowStyle.SetHoveredSound(Sound); }
    if (USoundBase* const Confirm = MenuSound(TEXT("S_UI_Confirm"))) { FSlateSound Sound; Sound.SetResourceObject(Confirm); RowStyle.SetPressedSound(Sound); }

    // Same order as the map pins: normal, hard, then map exploration.
    TArray<FName> Ordered = RegionQuestIds;
    const UKnightQuestCatalog* const Quests = Catalog.Get();
    Ordered.StableSort([Quests](FName A, FName B)
    {
        const auto Rank = [Quests](FName Id)
        {
            const UKnightQuestDefinition* const Quest = Quests->FindQuest(Id);
            return !Quest ? 3 : Quest->bMapExplorationOnly ? 2 : Quest->Difficulty == EKnightQuestDifficulty::Hard ? 1 : 0;
        };
        return Rank(A) < Rank(B);
    });
    for (const FName QuestId : Ordered)
    {
        const UKnightQuestDefinition* const Quest = Catalog->FindQuest(QuestId);
        if (!Quest) continue;
        const FKnightQuestPresentation State = KnightOperationMapPresentation::Query(Catalog, Quest, GetGameInstance());
        const bool bSelected = QuestId == SelectedQuestId;
        const bool bLocked = !State.bCanLaunch;

        UKnightQuestRowButton* const Row = WidgetTree->ConstructWidget<UKnightQuestRowButton>();
        Row->SetStyle(RowStyle);
        Row->QuestId = QuestId;
        Row->OnPicked = [WeakThis = TWeakObjectPtr<ThisClass>(this)](FName Picked) { if (WeakThis.IsValid()) WeakThis->HandleRowPicked(Picked); };
        Row->Bind();
        UOverlay* const Stack = WidgetTree->ConstructWidget<UOverlay>();
        // UButton centres its content by default; the row spans the column so the level pips sit on the right edge.
        if (UButtonSlot* const ContentSlot = Cast<UButtonSlot>(Row->SetContent(Stack)))
        {
            ContentSlot->SetHorizontalAlignment(HAlign_Fill); ContentSlot->SetVerticalAlignment(VAlign_Fill); ContentSlot->SetPadding(FMargin(0.f));
        }
        if (bSelected)
        {
            UOverlaySlot* const BracketSlot = Stack->AddChildToOverlay(UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Brackets, Col(bLocked ? Line : Accent, 1.f)));
            BracketSlot->SetHorizontalAlignment(HAlign_Fill); BracketSlot->SetVerticalAlignment(VAlign_Fill);
        }
        UHorizontalBox* const LineBox = WidgetTree->ConstructWidget<UHorizontalBox>();
        UOverlaySlot* const LineSlot = Stack->AddChildToOverlay(LineBox);
        LineSlot->SetHorizontalAlignment(HAlign_Fill);
        LineSlot->SetPadding(FMargin(16.f, 5.f, 14.f, 5.f));

        UCommonTextBlock* const Label = NewHoloText(WidgetTree, bSelected ? TEXT("Bold") : TEXT("Regular"), 23,
            Col(Ink, bSelected ? (bLocked ? .75f : 1.f) : (bLocked ? .47f : .59f)), bSelected ? 200 : 40);
        Label->SetText(BadgeFor(*Quest));
        LineBox->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
        if (State.bCompleted)
        {
            UHorizontalBoxSlot* const CheckSlot = LineBox->AddChildToHorizontalBox(UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Check, Col(Ink, .78f), FVector2f(13.f, 13.f)));
            CheckSlot->SetVerticalAlignment(VAlign_Center);
            CheckSlot->SetPadding(FMargin(14.f, 0.f, 6.f, 0.f));
            UCommonTextBlock* const Clear = NewHoloText(WidgetTree, TEXT("Regular"), 15, Col(Ink, .7f));
            Clear->SetText(LOCTEXT("ClearMark", "클리어"));
            LineBox->AddChildToHorizontalBox(Clear)->SetVerticalAlignment(VAlign_Center);
        }
        LineBox->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        if (Quest->Difficulty == EKnightQuestDifficulty::Hard && !Quest->bMapExplorationOnly)
        {
            // Hard always advertises its guaranteed socket, selected or not.
            UKnightHoloDecor* const Diamond = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Diamond, Col(Accent, .9f), FVector2f(12.f, 12.f));
            Diamond->Edit().Fill = Col(Accent, bSelected ? .78f : .24f);
            LineBox->AddChildToHorizontalBox(Diamond)->SetVerticalAlignment(VAlign_Center);
            UCommonTextBlock* const Socket = NewHoloText(WidgetTree, TEXT("Regular"), 15, Col(Ink, bSelected ? .78f : .59f));
            Socket->SetText(LOCTEXT("SocketMark", "소켓"));
            UHorizontalBoxSlot* const SocketSlot = LineBox->AddChildToHorizontalBox(Socket);
            SocketSlot->SetVerticalAlignment(VAlign_Center);
            SocketSlot->SetPadding(FMargin(8.f, 0.f, 20.f, 0.f));
        }
        if (const int32 Level = LevelFor(*Quest))
        {
            UKnightHoloDecor* const Pips = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Pips, Col(Line, .43f), FVector2f(38.f, 10.f));
            Pips->Edit().Fill = Col(bSelected && !bLocked ? Accent : Line, bSelected ? 1.f : .55f);
            Pips->SetLevel(Level, 3);
            LineBox->AddChildToHorizontalBox(Pips)->SetVerticalAlignment(VAlign_Center);
        }
        AddRow(DifficultyRows, Row, FMargin(0.f, 0.f, 0.f, 2.f));
        if (bSelected) DifficultyBadge = Label;
    }
}

UWidget* UKnightQuestMenuWidget::MakeRewardTile(const FknightRaidReward& Reward, int32 RewardIndex, float Size, const FText& Name)
{
    using namespace KnightHolo;
    USizeBox* const Box = WidgetTree->ConstructWidget<USizeBox>();
    Box->SetWidthOverride(Size);
    Box->SetHeightOverride(Size);
    UOverlay* const Tile = WidgetTree->ConstructWidget<UOverlay>();
    Box->SetContent(Tile);
    UKnightHoloDecor* const Back = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Box, Col(Line, .35f));
    Back->Edit().Fill = Col(TileFill, .63f);
    UOverlaySlot* const BackSlot = Tile->AddChildToOverlay(Back);
    BackSlot->SetHorizontalAlignment(HAlign_Fill); BackSlot->SetVerticalAlignment(VAlign_Fill);

    UImage* const Icon = WidgetTree->ConstructWidget<UImage>();
    if (RewardIcons.IsValidIndex(RewardIndex)) RewardIcons[RewardIndex] = Icon;
    UTexture2D* const Texture = Reward.Item ? Reward.Item->Icon.LoadSynchronous() : nullptr;
    UOverlaySlot* IconSlot = nullptr;
    if (Texture)
    {
        Icon->SetBrushFromTexture(Texture, false);
        IconSlot = Tile->AddChildToOverlay(Icon);
    }
    else
    {
        // Existing neutral missing-image convention: an em dash, not a fabricated item illustration.
        UCommonTextBlock* const Missing = NewHoloText(WidgetTree, TEXT("Regular"), 16, Col(Ink, .6f));
        Missing->SetText(FText::FromString(TEXT("—")));
        IconSlot = Tile->AddChildToOverlay(Missing);
        const FString Path = Reward.Item ? Reward.Item->Icon.ToString() : TEXT("null item");
        const FString ItemPath = GetPathNameSafe(Reward.Item);
        if (!ReportedMissingIcons.Contains(ItemPath)) { ReportedMissingIcons.Add(ItemPath); UE_LOG(Logknight, Warning, TEXT("OperationMap missing reward icon: item=%s icon=%s"), *ItemPath, *Path); }
    }
    IconSlot->SetHorizontalAlignment(Texture ? HAlign_Fill : HAlign_Center);
    IconSlot->SetVerticalAlignment(Texture ? VAlign_Fill : VAlign_Center);
    IconSlot->SetPadding(FMargin(3.f));
    if (Reward.Chance < 1.f - KINDA_SMALL_NUMBER)
    {
        // Drop chance tag on the icon corner.
        UBorder* const Tag = WidgetTree->ConstructWidget<UBorder>();
        Tag->SetBrushColor(Col(KnightHolo::Glass, .86f));
        Tag->SetPadding(FMargin(3.f, 0.f));
        UCommonTextBlock* const Chance = NewHoloText(WidgetTree, TEXT("Bold"), 12, Col(Line, 1.f));
        Chance->SetText(FText::AsPercent(Reward.Chance));
        Tag->SetContent(Chance);
        UOverlaySlot* const TagSlot = Tile->AddChildToOverlay(Tag);
        TagSlot->SetHorizontalAlignment(HAlign_Right);
        TagSlot->SetVerticalAlignment(VAlign_Bottom);
        TagSlot->SetPadding(FMargin(1.f));
    }
    // Names stay out of the grid but come up on hover.
    UBorder* const Tooltip = WidgetTree->ConstructWidget<UBorder>();
    StyleHoloTooltip(*Tooltip);
    UCommonTextBlock* const TooltipText = NewHoloText(WidgetTree, TEXT("Regular"), 16, Col(Ink, 1.f));
    TooltipText->SetText(Name);
    Tooltip->SetContent(TooltipText);
    Box->SetToolTip(Tooltip);
    Box->SetVisibility(ESlateVisibility::Visible);
    return Box;
}

void UKnightQuestMenuWidget::AddSocketRewards(const UKnightQuestDefinition& Quest)
{
    using namespace KnightHolo;
    UOverlay* const Box = WidgetTree->ConstructWidget<UOverlay>();
    UKnightHoloDecor* const Back = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Box, Col(Accent, .47f));
    Back->Edit().Fill = Col(Tint, .59f);
    Back->Edit().Accent = Col(Accent, 1.f);
    Back->Edit().Strip = 4.f;
    UOverlaySlot* const BackSlot = Box->AddChildToOverlay(Back);
    BackSlot->SetHorizontalAlignment(HAlign_Fill); BackSlot->SetVerticalAlignment(VAlign_Fill);
    UHorizontalBox* const Row = WidgetTree->ConstructWidget<UHorizontalBox>();
    UOverlaySlot* const RowSlot = Box->AddChildToOverlay(Row);
    RowSlot->SetHorizontalAlignment(HAlign_Fill);
    RowSlot->SetPadding(FMargin(18.f, 9.f, 12.f, 9.f));

    UVerticalBox* const Texts = WidgetTree->ConstructWidget<UVerticalBox>();
    UHorizontalBoxSlot* const TextsSlot = Row->AddChildToHorizontalBox(Texts);
    TextsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    TextsSlot->SetVerticalAlignment(VAlign_Center);
    UCommonTextBlock* const Title = NewHoloText(WidgetTree, TEXT("Bold"), 20, Col(Ink, 1.f));
    Title->SetText(LOCTEXT("HardSocketGuaranteed", "소켓 1개 확정"));
    // The details hint shares the title line to keep the box short enough for the rewards below to fit unscrolled.
    UHorizontalBox* const TitleRow = WidgetTree->ConstructWidget<UHorizontalBox>();
    TitleRow->AddChildToHorizontalBox(Title)->SetVerticalAlignment(VAlign_Center);
    TitleRow->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    Texts->AddChildToVerticalBox(TitleRow);
    UCommonTextBlock* const Explanation = NewHoloText(WidgetTree, TEXT("Regular"), 14, Col(Ink, .69f));
    Explanation->SetAutoWrapText(true);
    Explanation->SetText(LOCTEXT("SocketEvenOdds", "두 종류 중 하나를 같은 확률로 획득"));
    Texts->AddChildToVerticalBox(Explanation)->SetPadding(FMargin(0.f, 4.f, 4.f, 0.f));
    UHorizontalBox* const HintRow = WidgetTree->ConstructWidget<UHorizontalBox>();
    UCommonTextBlock* const HintStyle = NewHoloText(WidgetTree, TEXT("Regular"), 14, Col(Ink, .69f));
    KnightMenuHints::Fill(*this, *HintRow, {{{KnightMenuHints::SocketRewardDetails}, LOCTEXT("SocketDetailsHint", "상세")}}, HintStyle);
    UHorizontalBoxSlot* const HintSlot = TitleRow->AddChildToHorizontalBox(HintRow);
    HintSlot->SetVerticalAlignment(VAlign_Center);
    HintSlot->SetPadding(FMargin(8.f, 0.f, 8.f, 0.f));

    FButtonStyle Style;
    Style.SetNormal(FSlateRoundedBoxBrush(Col(TileFill, .63f), 0.f, Col(Line, .43f), 1.f));
    Style.SetHovered(FSlateRoundedBoxBrush(Col(Tint, .9f), 0.f, Col(Accent, 1.f), 1.f));
    Style.SetPressed(Style.Hovered);
    Style.SetNormalPadding(FMargin(2.f));
    Style.SetPressedPadding(FMargin(2.f));
    const FText Percentage = FText::AsPercent(1.f / Quest.HardSocketRewardPool.Num());
    for (const UknightSocketItemDefinition* Socket : Quest.HardSocketRewardPool)
    {
        UButton* const Button = WidgetTree->ConstructWidget<UButton>();
        Button->SetStyle(Style);
        USizeBox* const Size = WidgetTree->ConstructWidget<USizeBox>();
        Size->SetWidthOverride(46.f);
        Size->SetHeightOverride(46.f);
        Size->SetVisibility(ESlateVisibility::HitTestInvisible);
        UImage* const Icon = WidgetTree->ConstructWidget<UImage>();
        Icon->SetBrushFromTexture(Socket->Icon.LoadSynchronous(), false);
        Size->SetContent(Icon);
        Button->SetContent(Size);
        UHorizontalBoxSlot* const ButtonSlot = Row->AddChildToHorizontalBox(Button);
        ButtonSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
        ButtonSlot->SetVerticalAlignment(VAlign_Center);
        SocketRewardButtons.Add(Button);
        SocketRewardDetails.Add(FText::Format(LOCTEXT("SocketCandidateDetails", "{0} · {1}"), Socket->DisplayName, Percentage));
    }

    for (int32 Index = 0; Index < SocketRewardButtons.Num(); ++Index)
    {
        auto* Button = SocketRewardButtons[Index].Get();
        Button->SetNavigationRuleExplicit(EUINavigation::Left, SocketRewardButtons[FMath::Max(Index - 1, 0)]);
        Button->SetNavigationRuleExplicit(EUINavigation::Right, SocketRewardButtons[FMath::Min(Index + 1, SocketRewardButtons.Num() - 1)]);
        Button->SetNavigationRuleBase(EUINavigation::Up, EUINavigationRule::Stop);
        Button->SetNavigationRuleBase(EUINavigation::Down, EUINavigationRule::Stop);
    }
    AddRow(RewardRows, Box, FMargin(0.f, 0.f, 0.f, 6.f));

    SocketTooltipFrame = WidgetTree->ConstructWidget<UBorder>();
    StyleHoloTooltip(*SocketTooltipFrame);
    SocketTooltipFrame->SetVisibility(ESlateVisibility::Collapsed);
    SocketTooltipText = NewHoloText(WidgetTree, TEXT("Regular"), 16, Col(Ink, 1.f));
    SocketTooltipFrame->SetContent(SocketTooltipText);
    AddRow(RewardRows, SocketTooltipFrame, FMargin(0.f, 0.f, 0.f, 6.f))->SetHorizontalAlignment(HAlign_Left);
}

void UKnightQuestMenuWidget::UpdateSocketRewardTooltip()
{
    if (!SocketTooltipFrame) return;
    int32 Candidate = INDEX_NONE;
    if (!bPanelChanging)
    {
        const auto* Player = GetOwningLocalPlayer();
        const auto* Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
        if (!Device || !Device->IsGamepad())
        {
            Candidate = SocketRewardButtons.IndexOfByPredicate([](const UButton* Button) { return Button->IsHovered(); });
        }
        if (Candidate == INDEX_NONE)
        {
            Candidate = SocketRewardButtons.IndexOfByPredicate([this](const UButton* Button)
            {
                return Button->HasUserFocus(GetOwningPlayer());
            });
        }
    }
    if (Candidate == ShownSocketReward) return;
    if (SocketRewardButtons.IsValidIndex(ShownSocketReward))
        SocketRewardButtons[ShownSocketReward]->SetBackgroundColor(FLinearColor::White);
    ShownSocketReward = Candidate;
    if (Candidate != INDEX_NONE)
    {
        SocketRewardButtons[Candidate]->SetBackgroundColor(FLinearColor(1.4f, 1.4f, 1.4f));
        SocketTooltipText->SetText(SocketRewardDetails[Candidate]);
    }
    SocketTooltipFrame->SetVisibility(Candidate == INDEX_NONE ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UKnightQuestMenuWidget::RefreshDetails()
{
    using namespace KnightHolo;
    const bool bSelectionChanged = DisplayedQuestId != SelectedQuestId;
    DisplayedQuestId = SelectedQuestId;
    const UKnightQuestDefinition* Quest = Catalog ? Catalog->FindQuest(SelectedQuestId) : nullptr;
    const float Scroll = bSelectionChanged ? 0.f : RewardScroll->GetScrollOffset();
    RewardRows->ClearChildren(); RewardIcons.Reset(); RewardValues.Reset(); CurrencyText = nullptr;
    SocketRewardButtons.Reset(); SocketRewardDetails.Reset(); ShownSocketReward = INDEX_NONE;
    SocketTooltipFrame = nullptr; SocketTooltipText = nullptr;
    RebuildDifficultyRows(Quest);
    const ESlateVisibility HeaderVisibility = Quest ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
    for (UWidget* const Header : TArray<UWidget*>{ TargetCaption.Get(), DetailTitle.Get(), DifficultyCaption.Get(), HeaderDivider.Get() })
        if (Header) Header->SetVisibility(HeaderVisibility);
    DifficultyRows->SetVisibility(Quest ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    auto UpdateLaunchLabel = [this]()
    {
        if (LaunchLabel && LaunchButton)
            LaunchLabel->SetColorAndOpacity(FSlateColor(Col(Ink, LaunchButton->GetIsEnabled() ? 1.f : .4f)));
    };
    if (!Quest)
    {
        UCommonTextBlock* const Empty = NewHoloText(WidgetTree, TEXT("Regular"), 18, Col(Ink, .69f));
        Empty->SetAutoWrapText(true);
        Empty->SetText(LOCTEXT("SelectQuest", "지도에서 퀘스트를 선택하세요."));
        AddRow(RewardRows, Empty, FMargin(0.f));
        DetailAvailability->SetVisibility(ESlateVisibility::Collapsed);
        LockedBar->SetVisibility(ESlateVisibility::Collapsed);
        RewardScroll->SetRenderOpacity(1.f);
        if (LaunchButton) { LaunchButton->SetRenderOpacity(1.f); LaunchButton->SetIsEnabled(false); }
        UpdateLaunchLabel();
        ContentColumn->ForceLayoutPrepass();
        return;
    }

    // Target: the boss itself for a hunt, otherwise the mission name without its difficulty suffix.
    FText MissionTitle;
    if (Quest->Objective == EKnightQuestObjective::DefeatBoss && Quest->BossDefinition && !Quest->BossDefinition->DisplayName.IsEmpty())
    {
        MissionTitle = Quest->BossDefinition->DisplayName;
    }
    else
    {
        FString MissionName = Quest->DisplayName.ToString();
        const FString BadgeString = BadgeFor(*Quest).ToString();
        if (!MissionName.RemoveFromEnd(FString::Printf(TEXT(" (%s)"), *BadgeString))
            && !MissionName.RemoveFromEnd(FString::Printf(TEXT("（%s）"), *BadgeString)))
        {
            MissionName.RemoveFromEnd(Quest->Difficulty == EKnightQuestDifficulty::Hard ? TEXT(" (어려움)") : TEXT(" (일반)"));
        }
        MissionTitle = FText::FromString(MissionName.TrimEnd());
    }
    DetailTitle->SetText(MissionTitle);

    if (Quest->bMapExplorationOnly)
    {
        UCommonTextBlock* const Empty = NewHoloText(WidgetTree, TEXT("Regular"), 18, Col(Ink, .69f));
        Empty->SetAutoWrapText(true);
        Empty->SetText(LOCTEXT("ExplorationRewards", "탐색 출격에는 보상이 없습니다."));
        AddRow(RewardRows, Empty, FMargin(0.f));
    }
    else
    {
        UHorizontalBox* const RewardHeader = WidgetTree->ConstructWidget<UHorizontalBox>();
        UHorizontalBoxSlot* const CaptionSlot = RewardHeader->AddChildToHorizontalBox(NewHoloCaption(WidgetTree, LOCTEXT("RewardCaption", "보상").ToUpper()));
        CaptionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CaptionSlot->SetVerticalAlignment(VAlign_Center);
        CurrencyText = NewHoloText(WidgetTree, TEXT("Bold"), 20, Col(Ink, 1.f));
        CurrencyText->SetText(FText::Format(LOCTEXT("QuestMoneyReward", "{0} 골드"), FText::AsNumber(Quest->MoneyReward)));
        RewardHeader->AddChildToHorizontalBox(CurrencyText)->SetVerticalAlignment(VAlign_Center);
        AddRow(RewardRows, RewardHeader, FMargin(0.f, 0.f, 0.f, 6.f));

        FText RewardConfigurationError;
        if (Quest->Difficulty == EKnightQuestDifficulty::Hard && Quest->HasValidConfiguration(RewardConfigurationError))
            AddSocketRewards(*Quest);

        // One icon and one value per actual reward, clear rewards first, in data order. A clear reward that needs a
        // broken part is listed with the part rewards.
        const bool bClearRewards = Quest->Objective != EKnightQuestObjective::Tutorial;
        const int32 ClearCount = bClearRewards ? Quest->ClearRewards.Num() : 0;
        RewardIcons.SetNum(ClearCount + Quest->PartBreakRewards.Num());
        RewardValues.SetNum(RewardIcons.Num());
        struct FPart { const FknightRaidReward* Reward; int32 Index; FText Condition; };
        TArray<FPart> Parts;
        UWrapBox* Materials = nullptr;
        for (int32 Index = 0; Index < ClearCount; ++Index)
        {
            const FknightRaidReward& Reward = Quest->ClearRewards[Index];
            if (Reward.RequiredBrokenPart.IsValid())
            {
                Parts.Add({ &Reward, Index, PartCondition(Reward, EKnightQuestBreakPart::Other) });
                continue;
            }
            if (!Materials)
            {
                AddCaption(NSLOCTEXT("KnightMaintenance", "MaterialsTab", "소재").ToUpper(), 4.f);
                Materials = WidgetTree->ConstructWidget<UWrapBox>();
                Materials->SetInnerSlotPadding(FVector2D(13.f, 10.f));
                AddRow(RewardRows, Materials, FMargin(0.f));
            }
            UVerticalBox* const Entry = WidgetTree->ConstructWidget<UVerticalBox>();
            Entry->AddChildToVerticalBox(MakeRewardTile(Reward, Index, 48.f,
                Reward.Item ? Reward.Item->DisplayName : LOCTEXT("UnknownItem", "아이템 정보 없음")));
            UCommonTextBlock* const Count = NewHoloText(WidgetTree, TEXT("Regular"), 17, Col(Ink, .78f));
            Count->SetText(FText::Format(LOCTEXT("TileCount", "×{0}"), RewardCount(Reward)));
            RewardValues[Index] = Count;
            Entry->AddChildToVerticalBox(Count)->SetPadding(FMargin(2.f, 4.f, 0.f, 0.f));
            Materials->AddChildToWrapBox(Entry);
        }
        if (bClearRewards && !Materials)
        {
            UCommonTextBlock* const NoMaterials = NewHoloText(WidgetTree, TEXT("Regular"), 15, Col(Ink, .6f));
            NoMaterials->SetText(LOCTEXT("NoMaterials", "소재 보상 없음"));
            AddRow(RewardRows, NoMaterials, FMargin(0.f, 8.f, 0.f, 0.f));
        }
        for (int32 Index = 0; Index < Quest->PartBreakRewards.Num(); ++Index)
        {
            const FKnightQuestPartBreakReward& Entry = Quest->PartBreakRewards[Index];
            Parts.Add({ &Entry.Reward, ClearCount + Index, PartCondition(Entry.Reward, Entry.Part) });
        }
        if (!Parts.IsEmpty())
        {
            AddCaption(LOCTEXT("PartBreak", "부위 파괴").ToUpper(), 8.f);
            UWrapBox* const PartBox = WidgetTree->ConstructWidget<UWrapBox>();
            PartBox->SetInnerSlotPadding(FVector2D(28.f, 10.f));
            for (const FPart& Part : Parts)
            {
                UHorizontalBox* const Entry = WidgetTree->ConstructWidget<UHorizontalBox>();
                Entry->AddChildToHorizontalBox(MakeRewardTile(*Part.Reward, Part.Index, 42.f,
                    Part.Reward->Item ? Part.Reward->Item->DisplayName : LOCTEXT("UnknownItem", "아이템 정보 없음")));
                UCommonTextBlock* const Value = NewHoloText(WidgetTree, TEXT("Regular"), 18, Col(Ink, .75f));
                Value->SetText(FText::Format(LOCTEXT("PartTileValue", "{0} ×{1}"), Part.Condition, RewardCount(*Part.Reward)));
                RewardValues[Part.Index] = Value;
                UHorizontalBoxSlot* const ValueSlot = Entry->AddChildToHorizontalBox(Value);
                ValueSlot->SetVerticalAlignment(VAlign_Center);
                ValueSlot->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
                PartBox->AddChildToWrapBox(Entry);
            }
            AddRow(RewardRows, PartBox, FMargin(0.f));
        }
        if (Quest->FirstBossSocketSlots > 0)
        {
            UHorizontalBox* const Bonus = WidgetTree->ConstructWidget<UHorizontalBox>();
            UKnightHoloDecor* const Diamond = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Diamond, Col(Accent, .9f), FVector2f(12.f, 12.f));
            Diamond->Edit().Fill = Col(Accent, .9f);
            Bonus->AddChildToHorizontalBox(Diamond)->SetVerticalAlignment(VAlign_Center);
            UCommonTextBlock* const Text = NewHoloText(WidgetTree, TEXT("Regular"), 16, Col(Ink, .82f));
            Text->SetAutoWrapText(true);
            Text->SetText(FText::Format(LOCTEXT("FirstBossSocket", "해당 보스 최초 토벌: 공용 소켓 +{0}칸"), FText::AsNumber(Quest->FirstBossSocketSlots)));
            UHorizontalBoxSlot* const TextSlot = Bonus->AddChildToHorizontalBox(Text);
            TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            TextSlot->SetVerticalAlignment(VAlign_Center);
            TextSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
            AddRow(RewardRows, Bonus, FMargin(0.f, 8.f, 0.f, 0.f));
        }
    }
    RewardScroll->SetScrollOffset(Scroll);
    bool CanLaunch = false; const FText LockReason = GetAvailability(Quest, CanLaunch);
    DetailAvailability->SetText(LockReason);
    DetailAvailability->SetVisibility(LockReason.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    // A locked quest keeps its rewards visible (what unlocking earns) but lets them recede.
    LockedBar->SetVisibility(LockReason.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    RewardScroll->SetRenderOpacity(CanLaunch ? 1.f : .5f);
    const auto* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
    if (LaunchButton)
    {
        LaunchButton->SetRenderOpacity(LockReason.IsEmpty() ? 1.f : 0.f);
        LaunchButton->SetIsEnabled(!bPanelChanging && CanLaunch && Flow && !Flow->IsTravelPending());
    }
    UpdateLaunchLabel();
    // Rows built above need their sizes before this frame's perspective pass.
    ContentColumn->ForceLayoutPrepass();
}

void UKnightQuestMenuWidget::BeginLaunchHold()
{
	if (LaunchButton && LaunchButton->GetIsEnabled() && !bPanelChanging) bLaunchHeld = true;
}

void UKnightQuestMenuWidget::EndLaunchHold()
{
	bLaunchHeld = false;
}

void UKnightQuestMenuWidget::TickLaunchHold(float DeltaTime)
{
	// A quest change or lock under the held button cancels the charge.
	if (bLaunchHeld && (!LaunchButton || !LaunchButton->GetIsEnabled() || bPanelChanging)) bLaunchHeld = false;
	const float Step = FMath::Max(0.f, DeltaTime) / LaunchHoldTime;
	// Letting go drains three times faster than it fills.
	LaunchHold = FMath::Clamp(LaunchHold + (bLaunchHeld ? Step : -3.f * Step), 0.f, 1.f);
	if (bLaunchHeld && LaunchHold >= 1.f)
	{
		bLaunchHeld = false;
		LaunchHold = 0.f;
		HandleLaunchClicked();
	}
	if (LaunchBar) LaunchBar->Edit().Progress = LaunchHold;
	if (LaunchPercent)
	{
		LaunchPercent->SetVisibility(LaunchHold > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (LaunchHold > 0.f) LaunchPercent->SetText(FText::AsPercent(LaunchHold));
	}
}

void UKnightQuestMenuWidget::HandleLaunchClicked()
{
	const auto State = KnightOperationMapPresentation::Query(Catalog, Catalog ? Catalog->FindQuest(SelectedQuestId) : nullptr, GetGameInstance());
	const auto* Flow = GetGameInstance() ? GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	if (!bPanelChanging && DisplayedQuestId == SelectedQuestId && RegionQuestIds.Contains(SelectedQuestId)
		&& State.bCanLaunch && Flow && !Flow->IsTravelPending() && LaunchButton && LaunchButton->GetIsEnabled())
	{
		OnLaunchRequested.Broadcast(SelectedQuestId);
	}
}

#undef LOCTEXT_NAMESPACE
