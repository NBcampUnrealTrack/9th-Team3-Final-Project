#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "KnightQuestMenuWidget.generated.h"

class UCommonButtonBase;
class UCommonTextBlock;
class UButton;
class UScrollBox;
class UImage;
class UKnightQuestCatalog;
class UKnightQuestDefinition;
class UVerticalBox;
class UKnightHoloGlass;
class UKnightHoloDecor;
class UOverlay;
class UWidget;
class UTextBlock;
class UVerticalBoxSlot;
struct FknightRaidReward;

DECLARE_MULTICAST_DELEGATE_OneParam(FKnightQuestLaunchRequested, FName);
DECLARE_MULTICAST_DELEGATE_OneParam(FKnightQuestSelectionChanged, FName);

/** Decorative cut-corner frame; children alone provide interaction. */
UCLASS()
class KNIGHT_API UKnightQuestPanelFrame : public UBorder
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

/** One difficulty line of the briefing panel. Mouse only: keys and pads switch difficulty through the menu. */
UCLASS()
class KNIGHT_API UKnightQuestRowButton : public UButton
{
	GENERATED_BODY()

public:
	UKnightQuestRowButton() { InitIsFocusable(false); }
	FName QuestId;
	TFunction<void(FName)> OnPicked;
	void Bind() { OnClicked.AddUniqueDynamic(this, &ThisClass::HandleClicked); }

private:
	UFUNCTION()
	void HandleClicked() { if (OnPicked) OnPicked(QuestId); }
};

/**
 * Briefing panel of the main-menu stage page: a glass hologram standing on the right, hinged at its right edge.
 * Rows are laid out flat and projected one by one. No raid state changes while browsing.
 */
UCLASS()
class KNIGHT_API UKnightQuestMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Flat layout size in Slate units; the owner sizes the host to this. */
	static constexpr float PanelWidth = 530.f;
	static constexpr float PanelHeight = 920.f;

	void RefreshQuests();
	/** Bind the valid map choices for this region; only the map-selected quest is displayed. */
	void SetRegionQuests(FName RegionId, const FText& RegionName, const TArray<FName>& QuestIds, bool bAnimate = true);
	bool IsPanelChanging() const { return bPanelChanging; }
	void FinishPanelChange();
	bool SelectQuest(FName QuestId);
	FName GetSelectedQuestId() const { return SelectedQuestId; }
	UWidget* GetFocusButton() const;
	bool FocusSocketRewards();
	bool HasSocketRewardFocus() const;
	/** Where the leaning panel's visible edges sit inside its flat rectangle, for the map's leader line. */
	FMargin GetLeaderInset() const;
	/** Launch is a hold: mouse, Enter and the pad's confirm charge the bar; letting go early drains it. */
	static constexpr float LaunchHoldTime = .7f;
	float GetLaunchHoldProgress() const { return LaunchHold; }
	FKnightQuestLaunchRequested OnLaunchRequested;
	FKnightQuestSelectionChanged OnSelectionChanged;
	FSimpleMulticastDelegate OnPanelReady;

protected:
	friend class UknightOperationMapCheckCommandlet;
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	virtual void NativeDestruct() override;
	UPROPERTY(EditAnywhere, Category="Knight|Quest|Presentation", meta=(ClampMin="0.15", ClampMax="0.20"))
	float PanelFadeDuration = .18f;

private:
	void BuildLayout();
	void RebuildRegionContent();
	void RefreshDetails();
	/** Launches at once when everything allows it; the hold calls it when the bar is full. */
	void HandleLaunchClicked();
	void BeginLaunchHold();
	void EndLaunchHold();
	void TickLaunchHold(float DeltaTime);
	FText GetAvailability(const UKnightQuestDefinition* Quest, bool& bCanLaunch) const;
	void TickPanelFade(float DeltaTime);
	void RebuildDifficultyRows(const UKnightQuestDefinition* Selected);
	void HandleRowPicked(FName QuestId);
	/** Adds a child that gets its own perspective transform; everything inside it rides along. */
	UVerticalBoxSlot* AddRow(UVerticalBox* Column, UWidget* Row, const FMargin& RowPadding);
	void AddCaption(const FText& Label, float Top);
	UWidget* MakeRewardTile(const FknightRaidReward& Reward, int32 RewardIndex, float Size, const FText& Name);
	void AddSocketRewards(const UKnightQuestDefinition& Quest);
	void UpdateSocketRewardTooltip();
	static void SetButtonLabel(UCommonButtonBase* Button, const FText& Label);

	UPROPERTY(Transient)
	TObjectPtr<const UKnightQuestCatalog> Catalog;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> RegionHeading;
	UPROPERTY(Transient) TObjectPtr<UKnightHoloGlass> Glass;
	UPROPERTY(Transient) TObjectPtr<UWidget> HeaderRuler;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> TargetCaption;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailTitle;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DifficultyCaption;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> DifficultyRows;
	UPROPERTY(Transient) TObjectPtr<UWidget> HeaderDivider;
	/** Shown instead of the launch bar when the quest cannot launch: "잠김" and the reason. */
	UPROPERTY(Transient) TObjectPtr<UWidget> LockedBar;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> LockedWord;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LaunchLabel;
	UPROPERTY(Transient) TObjectPtr<UKnightHoloDecor> LaunchBar;
	/** Hold progress on the right of the bar, shown only while charging. */
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> LaunchPercent;
	/** Label of the selected difficulty row (or a hidden placeholder): "일반", "어려움", "튜토리얼", "맵 탐색". */
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DifficultyBadge;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> BadgePlaceholder;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> DetailAvailability;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> RewardScroll;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> RewardRows;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> CurrencyText;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> RewardIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCommonTextBlock>> RewardValues;
	UPROPERTY(Transient) TArray<TObjectPtr<UButton>> SocketRewardButtons;
	UPROPERTY(Transient) TObjectPtr<UBorder> SocketTooltipFrame;
	UPROPERTY(Transient) TObjectPtr<UCommonTextBlock> SocketTooltipText;
	TArray<FText> SocketRewardDetails;
	int32 ShownSocketReward = INDEX_NONE;
	TSet<FString> ReportedMissingIcons;
	TArray<TWeakObjectPtr<UWidget>> ProjectedRows;
	/** Row clicks are applied next tick: the click handler must not rebuild the row that is still dispatching it. */
	FName PendingRowPick;
	UPROPERTY(Transient)
	TObjectPtr<UCommonButtonBase> LaunchButton;
	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> ContentColumn;
	TArray<FName> RegionQuestIds;
	FName ActiveRegionId;
	FText ActiveRegionName;
	FName SelectedQuestId;
	FName DisplayedQuestId;
	float LaunchHold = 0.f;
	bool bLaunchHeld = false;
	bool bPanelChanging = false;
	bool bFadingOut = false;
	float FadeElapsed = 0.f;
	float FadeStartOpacity = 1.f;
};
