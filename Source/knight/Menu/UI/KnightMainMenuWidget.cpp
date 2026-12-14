#include "KnightMainMenuWidget.h"
#include "Menu/UI/KnightHoloSurface.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Menu/UI/KnightHoloButtonStyle.h"
#include "Input/KnightMenuHints.h"
#include "Menu/UI/KnightOperationMapStateSubsystem.h"
#include "Menu/UI/KnightOperationMapPresentation.h"
#include "KnightButtonFillExtension.h"
#include "Menu/UI/KnightMaintenancePresentation.h"

#include "GameFlow/KnightGameFlowSubsystem.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "InputCoreTypes.h"
#include "Input/knightInputGlyph.h"
#include "Menu/UI/KnightMaintenanceShortcuts.h"
#include "KnightStageMapWidget.h"
#include "Monster/knightMonsterDefinition.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "knight.h"
#include "Settings/KnightSettingsWidget.h"
#include "Codex/KnightCodexWidget.h"
#include "Codex/KnightCodexData.h"
#include "Menu/UI/KnightMenuGuideOverlay.h"
#include "Menu/UI/KnightHoloPanel.h"
#include "Input/knightInputPromptDevice.h"
#include "Quest/KnightProgressionIds.h"
#include "Menu/KnightMaintenanceCameraRig.h"
#include "Menu/UI/KnightMaintenanceWidget.h"
#include "Item/knightEquipmentData.h"
#include "Item/knightItemDefinitions.h"
#include "Menu/UI/KnightQuestMenuWidget.h"
#include "Quest/KnightQuestData.h"
#include "System/knightGameplayTags.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "EngineUtils.h"

#define LOCTEXT_NAMESPACE "KnightMainMenu"

namespace
{
	void SetMaintenanceButtonLabel(UCommonButtonBase* Button, const FText& Label)
	{
		if (!Button) return;
		if (UFunction* const Function = Button->FindFunction(TEXT("SetButtonText")))
		{
			struct FParams { FText Text; } Params { Label };
			Button->ProcessEvent(Function, &Params);
		}
	}

	/** "잔열 토벌 후 해금": what the player has to clear to open a locked quest. */
	FText MakeUnlockAfterText(const UKnightQuestCatalog* Catalog, const UKnightQuestDefinition* Gate)
	{
		if (!Gate) return FText::GetEmpty();
		if (Gate->Objective == EKnightQuestObjective::Tutorial) return LOCTEXT("UnlockAfterTutorial", "튜토리얼 완료 후 해금");
		// The boss name already has its own translations (codex override, else the monster's name).
		FText Boss;
		if (const UKnightCodexData* const Codex = Catalog ? Catalog->CodexData.LoadSynchronous() : nullptr)
		{
			if (const FKnightCodexBossEntry* const Entry = Codex->Bosses.FindByPredicate(
				[Gate](const FKnightCodexBossEntry& Row) { return Row.BossId == Gate->BossId; }))
			{
				Boss = !Entry->DisplayNameOverride.IsEmpty() ? Entry->DisplayNameOverride
					: Entry->MonsterDefinition ? Entry->MonsterDefinition->DisplayName : FText::GetEmpty();
			}
		}
		if (Boss.IsEmpty() && Gate->BossDefinition) Boss = Gate->BossDefinition->DisplayName;
		if (Boss.IsEmpty()) return FText::Format(LOCTEXT("UnlockAfterQuest", "{0} 완료 후 해금"), Gate->DisplayName);
		return Gate->Difficulty == EKnightQuestDifficulty::Hard
			? FText::Format(LOCTEXT("UnlockAfterHardHunt", "{0} 어려움 토벌 후 해금"), Boss)
			: FText::Format(LOCTEXT("UnlockAfterHunt", "{0} 토벌 후 해금"), Boss);
	}

	/** Tooltip reason for a quest that cannot launch. Mirrors the catalog gate order; falls back to the gate's own reason. */
	FText MakeQuestLockReason(const UKnightQuestCatalog* Catalog, const UKnightQuestDefinition* Quest, UGameInstance* Instance,
		const FKnightQuestPresentation& State)
	{
		const auto* Progress = Instance ? Instance->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
		const auto* Saves = Instance ? Instance->GetSubsystem<UknightSaveSubsystem>() : nullptr;
		if (!Catalog || !Quest) return State.Availability;
		if (Progress && Progress->RequiresTutorial() && Quest->Objective != EKnightQuestObjective::Tutorial)
			return LOCTEXT("UnlockAfterTutorial", "튜토리얼 완료 후 해금");
		if (!Quest->bContentEnabled) return LOCTEXT("UnlockNotReady", "준비 중인 작전");
		for (const FName Prerequisite : Quest->PrerequisiteQuestIds)
		{
			if (!Saves || !Saves->HasPersistedQuestCompletion(Prerequisite))
				return MakeUnlockAfterText(Catalog, Catalog->FindQuest(Prerequisite));
		}
		// Stage gate (also what exploration-only quests wait on).
		const auto* Flow = Instance->GetSubsystem<UKnightGameFlowSubsystem>();
		FKnightStageDefinition Stage;
		if (Flow && Flow->FindStageDefinition(Quest->StageId, Stage))
		{
			const UknightRaidDefinition* const Raid = Stage.RaidDefinition.LoadSynchronous();
			if (Raid && !Raid->RequiredCompletedQuestId.IsNone() && (!Saves || !Saves->HasPersistedQuestCompletion(Raid->RequiredCompletedQuestId)))
				return MakeUnlockAfterText(Catalog, Catalog->FindQuest(Raid->RequiredCompletedQuestId));
		}
		return State.Reason.IsEmpty() ? State.Availability : State.Reason;
	}
}

void UKnightMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ValidateRequiredWidget(Panel_Home, TEXT("Panel_Home"));
	ValidateRequiredWidget(Panel_Stage, TEXT("Panel_Stage"));
	ValidateRequiredWidget(Map_Stages, TEXT("Map_Stages"));
	ValidateRequiredWidget(Panel_StageInfo, TEXT("Panel_StageInfo"));
	ValidateRequiredWidget(Text_StageTitle, TEXT("Text_StageTitle"));
	ValidateRequiredWidget(Text_StageDescription, TEXT("Text_StageDescription"));
	ValidateRequiredWidget(Button_LaunchStage, TEXT("Button_LaunchStage"));
	ValidateRequiredWidget(Panel_Maintenance, TEXT("Panel_Maintenance"));
	ValidateRequiredWidget(Panel_Settings, TEXT("Panel_Settings"));
	ValidateRequiredWidget(Panel_Codex, TEXT("Panel_Codex"));
	ValidateRequiredWidget(Button_Stage, TEXT("Button_Stage"));
	ValidateRequiredWidget(Button_ReturnToTitle, TEXT("Button_ReturnToTitle"));
	ValidateRequiredWidget(Button_Maintenance, TEXT("Button_Maintenance"));
	ValidateRequiredWidget(Button_Settings, TEXT("Button_Settings"));
	ValidateRequiredWidget(Button_Codex, TEXT("Button_Codex"));
	if (!BuildHoloHome())
		for (UCommonButtonBase* Button : { Button_Stage.Get(), Button_ReturnToTitle.Get(), Button_Maintenance.Get(), Button_Settings.Get(),
			Button_Codex.Get() })
			UKnightButtonFillExtension::SetLabelFitted(Button, FLinearColor(FColor(36, 60, 88)));
	// The runtime menu depends on CommonUI, not the concrete knightUI button module.
	if (Button_Maintenance)
		if (UFunction* ConfigureInk = Button_Maintenance->FindFunction(TEXT("ConfigureDisabledLabelColor")))
		{
			// Slate also applies its disabled tint; this yields readable dark gray in the hangar.
			struct FParams { FLinearColor Color; } Params { FLinearColor(FColor(176, 176, 176)) };
			Button_Maintenance->ProcessEvent(ConfigureInk, &Params);
		}
	BuildMaintenanceFooterBack();
	if (auto* Row = Cast<UHorizontalBox>(GetWidgetFromName(TEXT("Panel_StageHints"))))
	{
		using namespace KnightMenuHints;
		// Holo keycaps and captions; the back button joins the end of this row (PlaceStageBack).
		auto* Style = Cast<UTextBlock>(GetWidgetFromName(TEXT("Panel_StageHints_Label0")));
		if (Style) Style->SetColorAndOpacity(FSlateColor(KnightHolo::Col(KnightHolo::Ink, .82f)));
		Fill(*this, *Row, {{{Left, Right}, LOCTEXT("StageRegionHint", "지역")},
			{{Up, Down}, LOCTEXT("StageDifficultyHint", "난이도")},
			{{Confirm}, LOCTEXT("LaunchHoldHint", "길게 눌러 출격")}}, Style, true);
	}
	StyleStageHeader();
	if (Button_Stage) Button_Stage->OnClicked().AddUObject(this, &ThisClass::HandleStageClicked);
	if (Button_ReturnToTitle) Button_ReturnToTitle->OnClicked().AddUObject(this, &ThisClass::HandleReturnToTitleClicked);
	if (Button_Maintenance) Button_Maintenance->OnClicked().AddUObject(this, &ThisClass::HandleMaintenanceClicked);
	if (Button_Settings) Button_Settings->OnClicked().AddUObject(this, &ThisClass::HandleSettingsClicked);
	if (Button_Codex) Button_Codex->OnClicked().AddUObject(this, &ThisClass::HandleCodexClicked);
	if (Button_LaunchStage) Button_LaunchStage->OnClicked().AddUObject(this, &ThisClass::HandleLaunchStageClicked);
	if (Map_Stages)
	{
		Map_Stages->OnStageClicked.AddUniqueDynamic(this, &ThisClass::HandleMapStageClicked);
		Map_Stages->OnQuestClicked.AddUniqueDynamic(this, &ThisClass::HandleMapQuestClicked);
		Map_Stages->SetLeaderTarget(Panel_StageInfo);
	}
}

void UKnightMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UknightProgressionSubsystem* Progress = GI->GetSubsystem<UknightProgressionSubsystem>())
			Progress->OnProgressionChanged.AddUniqueDynamic(this, &ThisClass::HandleQuestProgressChanged);
		if (UknightSaveSubsystem* Saves = GI->GetSubsystem<UknightSaveSubsystem>())
		{
			Saves->OnActiveSlotChanged.AddUniqueDynamic(this, &ThisClass::HandleQuestProfileChanged);
			Saves->OnSaveFinished.AddUniqueDynamic(this, &ThisClass::HandleMaintenanceSaveFinished);
		}
	}
	ApplyPage(EKnightMainMenuPage::Home, true);
	WarmUpMenuPages();
	// The in-raid result screen has already displayed the result before lobby travel.
	if (UknightRaidSubsystem* Session = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr)
		Session->ClearLastResult();
}

void UKnightMainMenuWidget::NativeDestruct()
{
	if (OperationMapTransition) OperationMapTransition->Cancel();
	if (CodexTransition) CodexTransition->Cancel();
	// Leaving the menu midway (travel, quit) does not mark the guide: an unfinished guide shows again.
	if (GuideOverlay) GuideOverlay->RemoveFromParent();
	GuideOverlay = nullptr;
	GuideStep = EGuideStep::None;
	SaveOperationMapContext();
	ReturnSuppressedKeys.Reset();
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UknightProgressionSubsystem* Progress = GI->GetSubsystem<UknightProgressionSubsystem>())
			Progress->OnProgressionChanged.RemoveDynamic(this, &ThisClass::HandleQuestProgressChanged);
		if (UknightSaveSubsystem* Saves = GI->GetSubsystem<UknightSaveSubsystem>())
		{
			Saves->OnActiveSlotChanged.RemoveDynamic(this, &ThisClass::HandleQuestProfileChanged);
			Saves->OnSaveFinished.RemoveDynamic(this, &ThisClass::HandleMaintenanceSaveFinished);
		}
	}
	if (MaintenanceWidget) MaintenanceWidget->Close();
	if (MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->SetMaintenanceView(false);
	if (SettingsWidget)
	{
		SettingsWidget->OnClosed.RemoveDynamic(this, &ThisClass::HandleSettingsClosed);
		SettingsWidget->RemoveFromParent();
	}
	if (CodexWidget) CodexWidget->OnClosed.RemoveDynamic(this, &ThisClass::HandleCodexClosed);
	if (RaidDefinitionHandle.IsValid())
	{
		RaidDefinitionHandle->CancelHandle();
		RaidDefinitionHandle.Reset();
	}
	if (QuestWidget)
	{
		QuestWidget->OnLaunchRequested.RemoveAll(this);
		QuestWidget->OnSelectionChanged.RemoveAll(this);
		QuestWidget->OnPanelReady.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UKnightMainMenuWidget::HandleQuestProgressChanged()
{
	RefreshMaintenanceAccess();
	if (CurrentPage != EKnightMainMenuPage::Stage) return;
	RebuildMapMarkers();
	if (QuestWidget) QuestWidget->RefreshQuests();
}

void UKnightMainMenuWidget::HandleQuestProfileChanged(const FString& SlotId)
{
	// Never restore a screen/selection or delayed entrance callback belonging to another profile.
	if (MaintenanceWidget) MaintenanceWidget->Close();
	SetMaintenanceSubmenuOpen(false);
	bReturnToWeaponEquipment = bMaterialsShortcutEntry = bRestoreMaterialsShortcutFocus = false;
	FocusBeforeMaterialsShortcut.Reset();
	if (CurrentPage == EKnightMainMenuPage::Maintenance) ApplyPage(EKnightMainMenuPage::Home, true);
	RefreshMaintenanceAccess();
	SaveOperationMapContext();
	OperationMapProfile.Reset();
	SelectedStageId = NAME_None;
	if (Map_Stages) Map_Stages->ResetView();
	if (QuestWidget) QuestWidget->SelectQuest(NAME_None);
	if (CurrentPage == EKnightMainMenuPage::Stage)
	{
		RebuildMapMarkers();
		RestoreOperationMapContext();
		if (!bQuestMode) RefreshStageDetails();
		FocusCurrentPage();
	}
}

bool UKnightMainMenuWidget::ShowPage(EKnightMainMenuPage NewPage)
{
	if (IsTravelPending()) return false;
	if (NewPage == EKnightMainMenuPage::Home && CurrentPage == EKnightMainMenuPage::Codex)
	{
		if (!CodexTransition) CodexTransition = NewObject<UKnightCodexTransition>(this);
		CodexTransition->Exit(this); return true;
	}
	if (IsCodexTransitionActive()) return NewPage == CurrentPage;
	if (NewPage == EKnightMainMenuPage::Codex && CurrentPage == EKnightMainMenuPage::Codex) return true;
	if (NewPage == EKnightMainMenuPage::Codex && CurrentPage == EKnightMainMenuPage::Home && !IsOperationMapTransitionActive())
	{
		if (!ApplyPage(NewPage, false)) return false;
		if (!CodexTransition) CodexTransition = NewObject<UKnightCodexTransition>(this);
		CodexTransition->Enter(this); return true;
	}
	if (NewPage == EKnightMainMenuPage::Home && CurrentPage == EKnightMainMenuPage::Stage)
	{
		if (!OperationMapTransition) OperationMapTransition = NewObject<UKnightOperationMapTransition>(this);
		SaveOperationMapContext(); OperationMapTransition->Exit(this); return true;
	}
	if (IsOperationMapTransitionActive()) return NewPage == CurrentPage;
	if (NewPage == EKnightMainMenuPage::Stage && CurrentPage == EKnightMainMenuPage::Home)
	{
		if (!ApplyPage(NewPage, false)) return false;
		if (!OperationMapTransition) OperationMapTransition = NewObject<UKnightOperationMapTransition>(this);
		OperationMapTransition->Enter(this); return true;
	}
	if (NewPage == EKnightMainMenuPage::Inventory) return OpenMaterialsShortcut();
	if (NewPage == EKnightMainMenuPage::Maintenance)
	{
		if (IsTravelPending()) return false;
		ShowMaintenanceSelection();
		return CurrentPage == EKnightMainMenuPage::Home && MaintenanceSubmenu && (MaintenanceSubmenu->GetVisibility() == ESlateVisibility::Visible);
	}
	return ApplyPage(NewPage, false);
}

bool UKnightMainMenuWidget::IsOperationMapTransitionActive() const
{
	return OperationMapTransition && OperationMapTransition->IsActive();
}

bool UKnightMainMenuWidget::IsCodexTransitionActive() const
{
	return CodexTransition && CodexTransition->IsActive();
}

void UKnightMainMenuWidget::CompleteCodexTransition(bool bExited)
{
	if (bExited)
	{
		bRestoreCodexFocus = true;
		ApplyPage(EKnightMainMenuPage::Home, false);
		if (Panel_Codex) Panel_Codex->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (Button_Codex) Button_Codex->SetUserFocus(GetOwningPlayer());
	}
	else if (CurrentPage == EKnightMainMenuPage::Codex && CodexWidget && CodexWidget->GetFocusButton())
		CodexWidget->GetFocusButton()->SetUserFocus(GetOwningPlayer());
}

void UKnightMainMenuWidget::CompleteOperationMapTransition(bool bExited)
{
	if (bExited)
	{
		bRestoreMaintenanceFocus = bRestoreCodexFocus = bRestoreMaterialsShortcutFocus = false;
		ApplyPage(EKnightMainMenuPage::Home, false);
		// The switcher now hides Stage; restore its authored visibility for reopening.
		if (Panel_Stage) Panel_Stage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (Button_Stage) Button_Stage->SetUserFocus(GetOwningPlayer());
	}
	else FocusCurrentPage();
}

bool UKnightMainMenuWidget::OpenMaterialsShortcut()
{
	if (!CanOpenMaintenance()) return false;
	if (CurrentPage != EKnightMainMenuPage::Home || IsTravelPending()) return false;
	FocusBeforeMaterialsShortcut.Reset();
	for (UCommonButtonBase* Button : { Button_Stage.Get(), Button_Maintenance.Get(), Button_Settings.Get(),
		Button_Codex.Get(), Button_ReturnToTitle.Get() })
	{
		if (Button && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants()))
		{
			FocusBeforeMaterialsShortcut = Button;
			break;
		}
	}
	EnsureMaintenanceWidget();
	if (!MaintenanceWidget || !MaintenanceSwitcher) return false;
	OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting, true);
	return IsMaintenanceDestinationOpen() && MaintenanceWidget->IsMaterialsViewOpen();
}

bool UKnightMainMenuWidget::ToggleMaterialsShortcut()
{
	if (IsTravelPending()) return false;
	if (MaintenanceWidget && MaintenanceWidget->IsTransitionActive()) return true;
	if (CurrentPage == EKnightMainMenuPage::Home) return OpenMaterialsShortcut();
	if (CurrentPage != EKnightMainMenuPage::Maintenance || !IsMaintenanceDestinationOpen()
		|| !MaintenanceWidget || !MaintenanceWidget->IsMaterialsViewOpen()
		|| MaintenanceWidget->IsMaterialQuantityInputFocused()) return false;
	if (MaintenanceWidget->HandleBack()) return true;
	bRestoreMaterialsShortcutFocus = true;
	LeaveMaintenance(); return true;
}

bool UKnightMainMenuWidget::ApplyPage(EKnightMainMenuPage NewPage, bool bAllowDuringTravel)
{
	if (NewPage == EKnightMainMenuPage::Maintenance && !CanOpenMaintenance()) return false;
	if (NewPage == EKnightMainMenuPage::Maintenance && MaintenanceWidget
		&& MaintenanceWidget->GetDestination() == EKnightMaintenanceDestination::Sockets
		&& (!GetFlow() || !GetFlow()->CanOpenSockets())) return false;
	if (!bAllowDuringTravel && IsTravelPending())
	{
		return false;
	}
	if (NewPage != EKnightMainMenuPage::Stage && OperationMapTransition) OperationMapTransition->Cancel();
	if (NewPage != EKnightMainMenuPage::Codex && CodexTransition) CodexTransition->Cancel();
	if (CurrentPage == EKnightMainMenuPage::Stage && NewPage != EKnightMainMenuPage::Stage)
	{
		SaveOperationMapContext();
		if (QuestWidget) QuestWidget->FinishPanelChange();
	}
	if (NewPage != EKnightMainMenuPage::Maintenance && MaintenanceWidget) MaintenanceWidget->CancelTransition();
	UPanelWidget* Page = nullptr;
	switch (NewPage)
	{
	case EKnightMainMenuPage::Home: Page = Panel_Home; break;
	case EKnightMainMenuPage::Stage: Page = Panel_Stage; break;
	case EKnightMainMenuPage::Maintenance: Page = Panel_Maintenance; break;
	case EKnightMainMenuPage::Settings: Page = Panel_Settings; break;
	case EKnightMainMenuPage::Codex: Page = Panel_Codex; break;
	case EKnightMainMenuPage::Inventory: return false; // ShowPage handles the serialized legacy value.
	default:
		UE_LOG(Logknight, Error, TEXT("Invalid main menu page %d."), static_cast<int32>(NewPage));
		return false;
	}
	if (!ActivatePage(Page))
	{
		return false;
	}
	for (UCommonButtonBase* Button : { Button_Stage.Get(), Button_ReturnToTitle.Get(), Button_Maintenance.Get(), Button_Settings.Get(),
		Button_Codex.Get() })
		UKnightButtonFillExtension::Reset(Button);
	SetMaintenanceSubmenuOpen(false);
	const bool bEnteringStage = NewPage == EKnightMainMenuPage::Stage && CurrentPage != EKnightMainMenuPage::Stage;
	const bool bLeavingMaintenance = CurrentPage == EKnightMainMenuPage::Maintenance && NewPage != CurrentPage;
	if (bLeavingMaintenance)
	{
		if (MaintenanceWidget) MaintenanceWidget->Close();
		if (MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->SetMaintenanceView(false);
		bRestoreMaintenanceFocus = NewPage == EKnightMainMenuPage::Home;
	}
	CurrentPage = NewPage;
	if (NewPage != EKnightMainMenuPage::Home) bRestoreCodexFocus = false;
	if (NewPage != EKnightMainMenuPage::Home) bRestoreMaintenanceFocus = false;
	if (NewPage != EKnightMainMenuPage::Home) bRestoreMaterialsShortcutFocus = false;
	bool bHasStages = true;
	if (bEnteringStage)
	{
		EnsureQuestWidget();
		bQuestMode = true;
		if (Panel_QuestHost) Panel_QuestHost->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (Map_Stages) Map_Stages->SetVisibility(ESlateVisibility::Visible);
		if (UWidget* const Header = WidgetTree ? WidgetTree->FindWidget(TEXT("VerticalBox_StageHeader")) : nullptr)
			Header->SetVisibility(ESlateVisibility::Visible);
		if (UWidget* const Hints = WidgetTree ? WidgetTree->FindWidget(TEXT("Panel_StageHints")) : nullptr)
			Hints->SetVisibility(ESlateVisibility::Visible);
		bStageLaunchAvailable = false;
		if (Panel_StageInfo) Panel_StageInfo->SetVisibility(ESlateVisibility::Collapsed);
		if (QuestWidget) QuestWidget->RefreshQuests();
		bHasStages = RebuildMapMarkers();
		RestoreOperationMapContext();
		PlaceQuestPanel();
	}
	if (NewPage == EKnightMainMenuPage::Settings)
	{
		EnsureSettingsWidget();
		// The settings screen is laid out for the whole screen, so it goes over the menu rather than into Panel_Settings.
		if (SettingsWidget && !SettingsWidget->IsInViewport()) SettingsWidget->AddToViewport(50);
		if (SettingsWidget) { SettingsWidget->SetReturnMenu(Panel_Home); SettingsWidget->Open(); }
	}
	else if (SettingsWidget && SettingsWidget->IsInViewport())
	{
		SettingsWidget->RemoveFromParent();
	}
	if (NewPage == EKnightMainMenuPage::Codex)
	{
		EnsureCodexWidget();
		if (CodexWidget) CodexWidget->Open();
	}
	if (NewPage == EKnightMainMenuPage::Maintenance)
	{
		EnsureMaintenanceWidget();
		if (!MaintenanceCameraRig.IsValid() && GetWorld())
		{
			for (TActorIterator<AKnightMaintenanceCameraRig> It(GetWorld()); It; ++It)
			{
				MaintenanceCameraRig = *It;
				break;
			}
		}
		if (MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->SetMaintenanceView(true);
	}
	// Settings and the codex bring their own close buttons.
	UpdateBackVisibility(NewPage == EKnightMainMenuPage::Home || NewPage == EKnightMainMenuPage::Settings || NewPage == EKnightMainMenuPage::Codex);
	ApplyMaintenanceBackPresentation(NewPage == EKnightMainMenuPage::Maintenance);
	RefreshTravelControls();
	if (!IsTravelPending() && GetFlow() && GetFlow()->GetCurrentFlowState() == EKnightFlowState::MainMenu)
	{
		ClearStatus();
	}
	if (NewPage == EKnightMainMenuPage::Stage && !bHasStages)
	{
		SetStatusText(LOCTEXT("NoStages", "표시할 스테이지가 없습니다. 카탈로그 설정을 확인해 주세요."));
	}
	FocusCurrentPage();
	if (NewPage == EKnightMainMenuPage::Settings && SettingsWidget) SettingsWidget->FocusSettings();
	if (NewPage == EKnightMainMenuPage::Codex && CodexWidget && CodexWidget->GetFocusButton())
	{
		CodexWidget->GetFocusButton()->SetUserFocus(GetOwningPlayer());
	}
	if (NewPage == EKnightMainMenuPage::Maintenance)
		if (UWidget* const Focus = GetPreferredFocusTarget()) Focus->SetUserFocus(GetOwningPlayer());
	return true;
}

bool UKnightMainMenuWidget::HandleBackRequested()
{
	if (CurrentPage == EKnightMainMenuPage::Stage) return ShowPage(EKnightMainMenuPage::Home);
	if (CurrentPage == EKnightMainMenuPage::Settings && SettingsWidget) { SettingsWidget->RequestClose(); return true; }
	if (CurrentPage == EKnightMainMenuPage::Codex) { HandleCodexClosed(); return true; }
	if (CurrentPage == EKnightMainMenuPage::Maintenance)
	{
		if (MaintenanceWidget && MaintenanceWidget->IsTransitionExiting()) return true;
		if (IsMaintenanceDestinationOpen() && MaintenanceWidget && MaintenanceWidget->HandleBack()) return true;
		if (bReturnToWeaponEquipment && IsMaintenanceDestinationOpen() && MaintenanceWidget
			&& MaintenanceWidget->GetDestination() == EKnightMaintenanceDestination::Enhancement)
		{
			if (MaintenanceWidget->IsEnhancementNavigationBlocked()) return true;
			OpenMaintenanceDestination(EKnightMaintenanceDestination::Crafting);
			MaintenanceWidget->RestoreWeaponEquipmentSelection();
			return true;
		}
		if (bMaterialsShortcutEntry)
		{
			bRestoreMaterialsShortcutFocus = true;
			LeaveMaintenance(); return true;
		}
		LeaveMaintenance();
		return true;
	}
	if (CurrentPage == EKnightMainMenuPage::Home && MaintenanceSubmenu && (MaintenanceSubmenu->GetVisibility() == ESlateVisibility::Visible))
	{
		SetMaintenanceSubmenuOpen(false);
		if (Button_Maintenance) Button_Maintenance->SetFocus();
		return true;
	}
	return CurrentPage == EKnightMainMenuPage::Home ? ShowPage(EKnightMainMenuPage::Settings) : ShowPage(EKnightMainMenuPage::Home);
}

FReply UKnightMainMenuWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsGuideActive() && HandleGuideKeyDown(InKeyEvent)) return FReply::Handled();
	if (InKeyEvent.IsRepeat() && KnightMenuHints::Back.Matches(InKeyEvent.GetKey())) return FReply::Handled();
	if (ReturnSuppressedKeys.Contains(InKeyEvent.GetKey()))
	{
		if (InKeyEvent.IsRepeat()) return FReply::Handled();
		// A fresh press also recovers if application focus loss swallowed key-up.
		ReturnSuppressedKeys.Remove(InKeyEvent.GetKey());
	}
	if (IsOperationMapTransitionActive() || IsCodexTransitionActive())
	{
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) RequestBack();
		ReturnSuppressedKeys.Add(Key); return FReply::Handled();
	}
	if ((CurrentPage == EKnightMainMenuPage::Stage || CurrentPage == EKnightMainMenuPage::Codex)
		&& (InKeyEvent.GetKey() == EKeys::Escape || InKeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right))
	{
		RequestBack(); ReturnSuppressedKeys.Add(InKeyEvent.GetKey()); return FReply::Handled();
	}
	if (IsMaintenanceDestinationOpen() && MaintenanceWidget && MaintenanceWidget->IsTransitionActive())
	{
		if (KnightMaintenanceShortcuts::Back.Matches(InKeyEvent.GetKey())) RequestBack();
		if (MaintenanceWidget->IsTransitionExiting()) ReturnSuppressedKeys.Add(InKeyEvent.GetKey());
		return FReply::Handled();
	}
	if (IsMaintenanceDestinationOpen() && KnightMaintenanceShortcuts::Back.Matches(InKeyEvent.GetKey()))
	{
		if (MaintenanceWidget) MaintenanceWidget->NotifyNavigationInput();
		const bool bClosesDialog = MaintenanceWidget && MaintenanceWidget->HasOpenDialog();
		RequestBack();
		if (bClosesDialog || (MaintenanceWidget && MaintenanceWidget->IsTransitionExiting())) ReturnSuppressedKeys.Add(InKeyEvent.GetKey());
		return FReply::Handled();
	}
	if (IsMaintenanceDestinationOpen() && MaintenanceWidget && MaintenanceWidget->IsCraftResultOpen())
		return MaintenanceWidget->HandleCraftResultKey(InKeyEvent);
	if (IsMaintenanceDestinationOpen() && MaintenanceWidget && MaintenanceWidget->HasOpenDialog())
	{
		if (InKeyEvent.GetKey() == EKeys::Enter || InKeyEvent.GetKey() == EKeys::SpaceBar || InKeyEvent.GetKey().IsGamepadKey())
			MaintenanceWidget->NotifyNavigationInput();
		return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	}
	if (InKeyEvent.GetKey() == EKeys::I && !InKeyEvent.IsRepeat() && !IsTravelPending())
	{
		// Preview handlers run before an editable quantity field receives its typed character.
		return ToggleMaterialsShortcut() ? FReply::Handled() : FReply::Unhandled();
	}
	if (CurrentPage == EKnightMainMenuPage::Maintenance && IsMaintenanceDestinationOpen() && MaintenanceWidget && !IsTravelPending())
	{
		const FKey Key = InKeyEvent.GetKey();
		// 방향키는 포커스 이동. Q/E 정보 탭, 목록 줄에서 Enter 실행.
		const bool bPreviousInfo = KnightMaintenanceShortcuts::PreviousInfo.Matches(Key);
		if (bPreviousInfo || KnightMaintenanceShortcuts::NextInfo.Matches(Key))
		{
			MaintenanceWidget->CycleInfoTab(bPreviousInfo ? -1 : 1);
			return FReply::Handled();
		}
		if ((Key == EKeys::Enter || Key == EKeys::Gamepad_FaceButton_Bottom) && !InKeyEvent.IsRepeat() && MaintenanceWidget->HandleConfirmKey())
		{
			return FReply::Handled();
		}
	}
	// Left / Right walk the regions on the map.
	if (CurrentPage == EKnightMainMenuPage::Stage && !IsTravelPending())
	{
		const FKey Key = InKeyEvent.GetKey();
		if (QuestWidget && KnightMenuHints::SocketRewardDetails.Matches(Key))
		{
			if (InKeyEvent.IsRepeat()) return FReply::Handled();
			if (QuestWidget->HasSocketRewardFocus())
			{
				FocusCurrentPage();
				return FReply::Handled();
			}
			if (QuestWidget->FocusSocketRewards()) return FReply::Handled();
		}
		if (QuestWidget && QuestWidget->HasSocketRewardFocus())
			return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
		// Confirm on a locked region under pad focus is refused here, before it reaches the focused quest panel button.
		if (Map_Stages && Map_Stages->IsStageLocked(Map_Stages->GetPadFocus())
			&& (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom))
		{
			if (!InKeyEvent.IsRepeat()) Map_Stages->PlayDenied();
			return FReply::Handled();
		}
		if (Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Right || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right)
		{
			CycleStage(Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Gamepad_DPad_Left ? -1 : 1);
			return FReply::Handled();
		}
		if ((Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down) && Map_Stages && !SelectedStageId.IsNone())
		{
			Map_Stages->CycleQuestMarker(Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up ? -1 : 1);
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

bool UKnightMainMenuWidget::NativeSupportsCustomNavigation() const
{
    return CurrentPage == EKnightMainMenuPage::Stage || Super::NativeSupportsCustomNavigation();
}

FNavigationReply UKnightMainMenuWidget::NativeOnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event, const FNavigationReply& DefaultReply)
{
	if (IsOperationMapTransitionActive() || IsGuideActive()) return FNavigationReply::Stop();
    if (CurrentPage == EKnightMainMenuPage::Stage && !IsTravelPending() && Map_Stages)
    {
        if (QuestWidget && QuestWidget->HasSocketRewardFocus()) return DefaultReply;
        const auto Direction = Event.GetNavigationType();
        if (Direction == EUINavigation::Left || Direction == EUINavigation::Right)
        { CycleStage(Direction == EUINavigation::Left ? -1 : 1); return FNavigationReply::Stop(); }
        if (Direction == EUINavigation::Up || Direction == EUINavigation::Down)
        { Map_Stages->CycleQuestMarker(Direction == EUINavigation::Up ? -1 : 1); return FNavigationReply::Stop(); }
    }
    return Super::NativeOnNavigation(Geometry,Event,DefaultReply);
}

FReply UKnightMainMenuWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsGuideActive() && InKeyEvent.GetKey() == EKeys::Gamepad_FaceButton_Right)
	{
		GuideSkipHeld = -1.f;
		return FReply::Handled();
	}
	if (ReturnSuppressedKeys.Remove(InKeyEvent.GetKey()) > 0) return FReply::Handled();
	return Super::NativeOnKeyUp(InGeometry, InKeyEvent);
}

bool UKnightMainMenuWidget::ShouldAllowEscapeToChild() const
{
	return CurrentPage == EKnightMainMenuPage::Settings && SettingsWidget;
}

void UKnightMainMenuWidget::EnsureSettingsWidget()
{
	if (SettingsWidget || !Panel_Settings || !GetOwningPlayer()) return;
	SettingsWidget = CreateWidget<UKnightSettingsWidget>(GetOwningPlayer(), UKnightSettingsWidget::GetSharedWidgetClass());
	if (!SettingsWidget) return;
	// The page stays as the menu's "settings" state but shows nothing; its placeholder would show through.
	Panel_Settings->ClearChildren();
	SettingsWidget->OnClosed.AddUniqueDynamic(this, &ThisClass::HandleSettingsClosed);
}

void UKnightMainMenuWidget::HandleSettingsClosed()
{
	if (ShowPage(EKnightMainMenuPage::Home) && Button_Settings)
		Button_Settings->SetUserFocus(GetOwningPlayer());
}

void UKnightMainMenuWidget::EnsureCodexWidget()
{
	if (CodexWidget || !Panel_Codex || !GetOwningPlayer()) return;
	CodexWidget = CreateWidget<UKnightCodexWidget>(GetOwningPlayer(), UKnightCodexWidget::GetSharedWidgetClass());
	if (!CodexWidget) return;
	Panel_Codex->ClearChildren();
	UPanelSlot* const AddedSlot = Panel_Codex->AddChild(CodexWidget);
	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(AddedSlot))
	{
		CanvasSlot->SetAnchors(FAnchors(0, 0, 1, 1));
		CanvasSlot->SetOffsets(FMargin(0, 0, 0, 0));
	}
	else if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(AddedSlot))
	{
		VerticalSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	else if (UHorizontalBoxSlot* HorizontalSlot = Cast<UHorizontalBoxSlot>(AddedSlot))
	{
		HorizontalSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	CodexWidget->OnClosed.AddUniqueDynamic(this, &ThisClass::HandleCodexClosed);
}

void UKnightMainMenuWidget::BuildMaintenanceFooterBack()
{
	// Reuse the already bound Back button: its mouse click and Escape both call RequestBack(),
	// including the Maintenance dialog/picker-first route. Only its Maintenance content changes.
	UUserWidget* const ButtonWidget = Cast<UUserWidget>(Button_Back);
	UOverlay* const Layers = ButtonWidget ? Cast<UOverlay>(ButtonWidget->GetWidgetFromName(TEXT("Overlay_Root"))) : nullptr;
	NormalBackContent = ButtonWidget ? ButtonWidget->GetWidgetFromName(TEXT("Txt_Label")) : nullptr;
	if (!Layers || !NormalBackContent || !ButtonWidget->WidgetTree) return;
	// Outside maintenance the back button takes the lobby hologram frame; maintenance keeps its own footer style.
	UKnightHoloButtonStyle::Apply(Button_Back, UKnightHoloBackButtonStyle::StaticClass());
	NormalBackStyle = UKnightHoloBackButtonStyle::StaticClass();
	if (const UCanvasPanelSlot* const BackSlot = Cast<UCanvasPanelSlot>(Button_Back->Slot))
	{
		NormalBackPosition = BackSlot->GetPosition();
		NormalBackAnchors = BackSlot->GetAnchors();
		NormalBackAlignment = BackSlot->GetAlignment();
	}

	const TSubclassOf<UCommonTextStyle> CaptionStyle = LoadClass<UCommonTextStyle>(nullptr,
		TEXT("/Game/Knight/UI/Style/TS_Knight_Caption.TS_Knight_Caption_C"));
	MaintenanceBackContent = ButtonWidget->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("MaintenanceBackFooter"));
	MaintenanceBackContent->SetVisibility(ESlateVisibility::Collapsed);
	UOverlaySlot* const ContentSlot = Layers->AddChildToOverlay(MaintenanceBackContent);
	ContentSlot->SetHorizontalAlignment(HAlign_Center);
	ContentSlot->SetVerticalAlignment(VAlign_Center);
	ContentSlot->SetPadding(FMargin(15.f, 8.f)); // Invisible click area beyond the visible keycap and label.

	auto* Keycap = ButtonWidget->WidgetTree->ConstructWidget<UknightInputGlyph>(UknightInputGlyph::StaticClass(), TEXT("MaintenanceBackKeycap"));
	Keycap->SetShortcut(KnightMaintenanceShortcuts::Back.Keyboard, KnightMaintenanceShortcuts::Back.Gamepad);
	MaintenanceBackContent->AddChildToHorizontalBox(Keycap)->SetVerticalAlignment(VAlign_Center);
	UCommonTextBlock* const Return = ButtonWidget->WidgetTree->ConstructWidget<UCommonTextBlock>(UCommonTextBlock::StaticClass(), TEXT("MaintenanceBackReturn"));
	Return->SetText(LOCTEXT("MaintenanceBackFooter", "돌아가기"));
	if (CaptionStyle) Return->SetStyle(CaptionStyle);
	Return->SetStyle(nullptr); // Keep the caption font without reapplying its old blue color.
	Return->SetColorAndOpacity(FSlateColor(KnightMaintenancePresentation::Secondary));
	UHorizontalBoxSlot* const ReturnSlot = MaintenanceBackContent->AddChildToHorizontalBox(Return);
	ReturnSlot->SetVerticalAlignment(VAlign_Center);
	ReturnSlot->SetPadding(FMargin(9.f, 0.f, 0.f, 0.f));
}

void UKnightMainMenuWidget::ApplyMaintenanceBackPresentation(bool bMaintenance)
{
	if (!Button_Back || !MaintenanceBackContent || !NormalBackContent) return;
	NormalBackContent->SetVisibility(ESlateVisibility::Collapsed);
	MaintenanceBackContent->SetVisibility(ESlateVisibility::HitTestInvisible);
	const bool bCrafting = bMaintenance && MaintenanceWidget
		&& MaintenanceWidget->GetDestination() == EKnightMaintenanceDestination::Crafting;
	if (bMaintenance)
	{
		const TSubclassOf<UCommonButtonStyle> FooterStyle = LoadClass<UCommonButtonStyle>(nullptr,
			TEXT("/Game/Knight/UI/Style/BS_Knight_MaintenanceFooterBack.BS_Knight_MaintenanceFooterBack_C"));
		if (FooterStyle) Button_Back->SetStyle(FooterStyle);
	}
	else if (NormalBackStyle) Button_Back->SetStyle(NormalBackStyle);
	// Outside maintenance the keycap and label match the operation map's hint row.
	if (UUserWidget* const ButtonWidget = Cast<UUserWidget>(Button_Back))
	{
		if (auto* const Keycap = Cast<UknightInputGlyph>(ButtonWidget->GetWidgetFromName(TEXT("MaintenanceBackKeycap")))) Keycap->SetHoloLook(!bMaintenance);
		if (auto* const Return = Cast<UTextBlock>(ButtonWidget->GetWidgetFromName(TEXT("MaintenanceBackReturn"))))
			Return->SetColorAndOpacity(FSlateColor(bMaintenance ? KnightMaintenancePresentation::Secondary : KnightHolo::Col(KnightHolo::Ink, .82f)));
	}
	if (UCanvasPanelSlot* const BackSlot = Cast<UCanvasPanelSlot>(Button_Back->Slot))
	{
		BackSlot->SetAlignment(NormalBackAlignment);
		const float PanelWidth = bCrafting ? .29f : bMaintenance && MaintenanceWidget
			&& MaintenanceWidget->GetDestination() == EKnightMaintenanceDestination::Sockets ? .23f : .30f;
		const float Shift = bMaintenance ? PanelWidth * KnightMaintenancePresentation::PanelArtworkInset : 0.f;
		BackSlot->SetAnchors(FAnchors(NormalBackAnchors.Minimum.X + Shift, NormalBackAnchors.Minimum.Y,
			NormalBackAnchors.Maximum.X + Shift, NormalBackAnchors.Maximum.Y));
		BackSlot->SetPosition(bMaintenance ? FVector2D(bCrafting ? -56.f : -48.f, -40.f) : NormalBackPosition);
	}
}

void UKnightMainMenuWidget::PlaceStageBack()
{
	if (CurrentPage != EKnightMainMenuPage::Stage || !Button_Back) return;
	const UWidget* const Hints = GetWidgetFromName(TEXT("Panel_StageHints"));
	const UCanvasPanelSlot* const HintSlot = Hints ? Cast<UCanvasPanelSlot>(Hints->Slot) : nullptr;
	// The map's entry transition wraps the button in a retainer for its fade; move whatever sits on the canvas.
	UWidget* Placed = Button_Back;
	if (Placed && !Cast<UCanvasPanelSlot>(Placed->Slot) && Placed->GetParent()) Placed = Placed->GetParent();
	UCanvasPanelSlot* const BackSlot = Cast<UCanvasPanelSlot>(Placed->Slot);
	if (!HintSlot || !BackSlot) return;
	// Vertically centred on the row, one hint gap after its last caption (the button's own padding adds the rest).
	const FVector2D Size = Hints->GetDesiredSize(), Align = HintSlot->GetAlignment();
	const FVector2D Target(HintSlot->GetPosition().X + Size.X * (1.0 - Align.X) + 4.0, HintSlot->GetPosition().Y + Size.Y * (.5 - Align.Y));
	if (BackSlot->GetAnchors().Minimum != HintSlot->GetAnchors().Minimum) BackSlot->SetAnchors(HintSlot->GetAnchors());
	if (BackSlot->GetAlignment() != FVector2D(0.0, .5)) BackSlot->SetAlignment(FVector2D(0.0, .5));
	if (!BackSlot->GetPosition().Equals(Target, .5)) BackSlot->SetPosition(Target);
}

void UKnightMainMenuWidget::StyleStageHeader()
{
	// "OPERATION" over a ruler, as in the hangar hologram; the big Korean heading is dropped with the old flat page.
	using namespace KnightHolo;
	if (auto* const Caption = Cast<UTextBlock>(GetWidgetFromName(TEXT("Txt_StageCaption"))))
	{
		if (auto* const Common = Cast<UCommonTextBlock>(Caption)) Common->SetStyle(nullptr);
		Caption->SetText(INVTEXT("OPERATION"));
		Caption->SetFont(FKnightHoloSurface::MakeFont(TEXT("Regular"), 14, 700));
		Caption->SetColorAndOpacity(FSlateColor(Col(Accent, .85f)));
	}
	if (UWidget* const Heading = GetWidgetFromName(TEXT("Txt_StageHeading"))) Heading->SetVisibility(ESlateVisibility::Collapsed);
	UWidget* const OldAccent = GetWidgetFromName(TEXT("Img_StageAccent"));
	UVerticalBox* const Header = OldAccent ? Cast<UVerticalBox>(OldAccent->GetParent()) : nullptr;
	if (!Header) return;
	OldAccent->SetVisibility(ESlateVisibility::Collapsed);
	UKnightHoloDecor* const Ruler = UKnightHoloDecor::Make(WidgetTree, EKnightHoloDecor::Ruler, Col(Line, .6f), FVector2f(440.f, 8.f));
	if (UVerticalBoxSlot* const RulerSlot = Cast<UVerticalBoxSlot>(Header->InsertChildAt(Header->GetChildIndex(OldAccent) + 1, Ruler)))
	{
		RulerSlot->SetHorizontalAlignment(HAlign_Left);
		RulerSlot->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}
}

void UKnightMainMenuWidget::EnsureMaintenanceWidget()
{
	if (MaintenanceWidget || !Panel_Maintenance || !GetOwningPlayer() || !WidgetTree) return;
	MaintenanceSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("Switcher_MaintenanceRuntime"));
	// A child of Home, not another page or a popup window. Its position follows
	// the actual menu item's geometry (including DPI), never a screen pixel offset.
	UCanvasPanel* const Home = Cast<UCanvasPanel>(Panel_Home);
	if (!Home) return;
	MaintenanceSubmenu = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Panel_MaintenanceSubmenu"));
	// With the hologram home the choices stand on a small glass panel of their own beside it; otherwise a flat card.
	const bool bHolo = HoloPanel != nullptr;
	const FVector2f HoloSize(340.f, 324.f);
	if (bHolo)
	{
		MaintenanceSubmenu->SetBrush(FSlateNoResource());
		MaintenanceSubmenu->SetPadding(FMargin(0.f));
	}
	else
	{
		MaintenanceSubmenu->SetBrush(FSlateRoundedBoxBrush(KnightHolo::Col(KnightHolo::Glass, .9f), 0.f, KnightHolo::Col(KnightHolo::Line, .7f), 1.f));
		MaintenanceSubmenu->SetPadding(FMargin(10.f));
	}
	UCanvasPanelSlot* const CardSlot = Home->AddChildToCanvas(MaintenanceSubmenu);
	CardSlot->SetSize(bHolo ? FVector2D(HoloSize) : FVector2D(260.f, 212.f));
	CardSlot->SetZOrder(10);
	MaintenanceSubmenu->SetVisibility(ESlateVisibility::Collapsed);
	UVerticalBox* const Options = WidgetTree->ConstructWidget<UVerticalBox>();
	if (bHolo)
	{
		UOverlay* const Layers = WidgetTree->ConstructWidget<UOverlay>();
		MaintenanceSubmenu->SetContent(Layers);
		MaintenanceHolo = WidgetTree->ConstructWidget<UKnightHoloPanel>(UKnightHoloPanel::StaticClass(), TEXT("Panel_MaintenanceHolo"));
		MaintenanceHolo->ConfigureSubPanel(HoloSize, 2);
		MaintenanceHolo->SetCaption(INVTEXT("MAINTENANCE"));
		MaintenanceHolo->SetLockedLabel(LOCTEXT("SocketLocked", "잠김"));
		UOverlaySlot* const GlassSlot = Layers->AddChildToOverlay(MaintenanceHolo);
		GlassSlot->SetHorizontalAlignment(HAlign_Fill); GlassSlot->SetVerticalAlignment(VAlign_Fill);
		UOverlaySlot* const OptionsSlot = Layers->AddChildToOverlay(Options);
		OptionsSlot->SetHorizontalAlignment(HAlign_Left); OptionsSlot->SetVerticalAlignment(VAlign_Top);
		const FVector2f Origin = MaintenanceHolo->GetContentOrigin();
		OptionsSlot->SetPadding(FMargin(Origin.X, Origin.Y, 0.f, 0.f));
	}
	else MaintenanceSubmenu->SetContent(Options);
	const TSubclassOf<UCommonButtonBase> ButtonClass = LoadClass<UCommonButtonBase>(nullptr,
		TEXT("/Game/Knight/UI/Common/WBP_KnightButton.WBP_KnightButton_C"));
	auto AddChoice = [this, Options, ButtonClass, bHolo](FName Name, const FText& Label, EKnightMaintenanceDestination Destination) -> UCommonButtonBase*
	{
		if (!ButtonClass) return nullptr;
		UCommonButtonBase* const Button = CreateWidget<UCommonButtonBase>(GetOwningPlayer(), ButtonClass, Name);
		if (!Button) return nullptr;
		SetMaintenanceButtonLabel(Button, Label);
		// Navigation actions are not a persistent selection group.
		Button->SetIsSelectable(false);
		if (bHolo)
		{
			// Same plain text entry as the home menu; the sub panel paints the selection, fill and lock box.
			if (const UCommonButtonStyle* const HomeStyle = Button_Stage ? Button_Stage->GetStyle() : nullptr) Button->SetStyle(HomeStyle->GetClass());
			if (UFunction* const Configure = Button->FindFunction(TEXT("ConfigureHoloMenuItem"))) Button->ProcessEvent(Configure, nullptr);
			const float Gap = Options->GetChildrenCount() == 0 ? 0.f : 22.f; // the home column's 11 + 11
			// Left-aligned at its own width like the home column. Stretched to the widest label, a shorter label would sit
			// centred and every row would re-centre when the selected one turns bold and widens (worst in English).
			UVerticalBoxSlot* const ChoiceSlot = Options->AddChildToVerticalBox(Button);
			ChoiceSlot->SetPadding(FMargin(0.f, Gap, 0.f, 0.f));
			ChoiceSlot->SetHorizontalAlignment(HAlign_Left);
			Button->SetNavigationRuleExplicit(EUINavigation::Left, Button_Maintenance);
			Button->OnClicked().AddWeakLambda(this, [this, Destination]() { OpenMaintenanceDestination(Destination); });
			return Button;
		}
		KnightMaintenancePresentation::ConfigureButton(Button, false);
		UKnightHoloButtonStyle::Apply(Button); // Lobby hologram frame instead of the maintenance screen's plates.
		USizeBox* const Height = WidgetTree->ConstructWidget<USizeBox>();
		Height->SetHeightOverride(60.f);
		if (Destination == EKnightMaintenanceDestination::Sockets)
		{
			auto* Layers = WidgetTree->ConstructWidget<UOverlay>();
			Height->AddChild(Layers);
			auto* ButtonCell = Layers->AddChildToOverlay(Button);
			ButtonCell->SetHorizontalAlignment(HAlign_Fill); ButtonCell->SetVerticalAlignment(VAlign_Fill);
			SocketAccessLock = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SocketAccessLock"));
			SocketAccessLock->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, .3f));
			auto* ShadeCell = Layers->AddChildToOverlay(SocketAccessLock);
			ShadeCell->SetHorizontalAlignment(HAlign_Fill); ShadeCell->SetVerticalAlignment(VAlign_Fill);
			SocketAccessLockLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SocketAccessLockLabel"));
			SocketAccessLockLabel->SetText(LOCTEXT("SocketLocked", "잠김"));
			FSlateFontInfo Font = SocketAccessLockLabel->GetFont(); Font.Size = 13; SocketAccessLockLabel->SetFont(Font);
			SocketAccessLockLabel->SetColorAndOpacity(FLinearColor(.65f, .65f, .65f));
			auto* BadgeCell = Layers->AddChildToOverlay(SocketAccessLockLabel);
			BadgeCell->SetHorizontalAlignment(HAlign_Right); BadgeCell->SetVerticalAlignment(VAlign_Center);
			BadgeCell->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
		}
		else Height->AddChild(Button);
		Options->AddChildToVerticalBox(Height)->SetPadding(FMargin(0.f, 2.f));
		Button->SetNavigationRuleExplicit(EUINavigation::Left, Button_Maintenance);
		Button->OnClicked().AddWeakLambda(this, [this, Destination]() { OpenMaintenanceDestination(Destination); });
		return Button;
	};
	MaintenanceCraftingButton = AddChoice(TEXT("MaintenanceChoiceCrafting"), LOCTEXT("MaintenanceChoiceCrafting", "제작"), EKnightMaintenanceDestination::Crafting);
	MaintenanceEnhancementButton = AddChoice(TEXT("MaintenanceChoiceEnhancement"), LOCTEXT("MaintenanceChoiceEnhancement", "강화"), EKnightMaintenanceDestination::Enhancement);
	MaintenanceSocketsButton = AddChoice(TEXT("MaintenanceChoiceSockets"), LOCTEXT("MaintenanceChoiceSockets", "소켓"), EKnightMaintenanceDestination::Sockets);
	if (MaintenanceHolo) MaintenanceHolo->SetItems({ MaintenanceCraftingButton.Get(), MaintenanceEnhancementButton.Get(), MaintenanceSocketsButton.Get() }, nullptr);
	RefreshSocketAccess();
	MaintenanceWidget = CreateWidget<UKnightMaintenanceWidget>(GetOwningPlayer(), UKnightMaintenanceWidget::GetSharedWidgetClass());
	if (!MaintenanceWidget) return;
	MaintenanceWidget->OnDialogVisibilityChanged.BindWeakLambda(this, [this]()
	{
		// This footer is outside the maintenance widget, above its full-screen shield.
		// Keep only the dialog visible/interactive while it owns input, including on reuse.
		if (CurrentPage == EKnightMainMenuPage::Maintenance)
			UpdateBackVisibility(MaintenanceWidget->HasOpenDialog());
	});
	MaintenanceSwitcher->AddChild(MaintenanceWidget);
	Panel_Maintenance->ClearChildren();
	UPanelSlot* AddedSlot = Panel_Maintenance->AddChild(MaintenanceSwitcher);
	if (UVerticalBoxSlot* MaintenanceSlot = Cast<UVerticalBoxSlot>(AddedSlot))
		MaintenanceSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	else if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(AddedSlot))
	{
		CanvasSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		CanvasSlot->SetOffsets(FMargin(0.f));
	}
	MaintenanceWidget->OnSlotFocused.BindWeakLambda(this, [this](FGameplayTag FocusedSlot)
	{
		if (CanOpenMaintenance() && IsMaintenanceDestinationOpen() && MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->FocusSlot(FocusedSlot);
	});
	MaintenanceWidget->OnEnhancementShortcutRequested.BindWeakLambda(this, [this](FPrimaryAssetId WeaponId)
	{
		if (!IsMaintenanceDestinationOpen() || MaintenanceWidget->GetDestination() != EKnightMaintenanceDestination::Crafting) return;
		OpenMaintenanceDestination(EKnightMaintenanceDestination::Enhancement);
		if (IsMaintenanceDestinationOpen() && MaintenanceWidget->OpenEnhancementWeapon(WeaponId))
			bReturnToWeaponEquipment = true;
	});
}

bool UKnightMainMenuWidget::IsMaintenanceDestinationOpen() const
{
	return CurrentPage == EKnightMainMenuPage::Maintenance && MaintenanceSwitcher && MaintenanceWidget
		&& MaintenanceSwitcher->GetActiveWidget() == MaintenanceWidget;
}

bool UKnightMainMenuWidget::CanOpenMaintenance() const
{
	const auto* Flow = GetFlow();
	return Flow && Flow->CanOpenMaintenance();
}

void UKnightMainMenuWidget::RefreshMaintenanceAccess()
{
	RefreshSocketAccess();
	RefreshHoloHome();
	const auto* Progress = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	const bool bUnlocked = Progress && Progress->IsMaintenanceUnlocked();
	if (Button_Maintenance)
	{
		Button_Maintenance->SetIsEnabled(bMaintenanceTravelControlsEnabled && CanOpenMaintenance());
		if (!bUnlocked) UKnightButtonFillExtension::Reset(Button_Maintenance);
	}
	if (!bUnlocked)
	{
		SetMaintenanceSubmenuOpen(false);
		if (CurrentPage == EKnightMainMenuPage::Maintenance) ApplyPage(EKnightMainMenuPage::Home, true);
	}
}

bool UKnightMainMenuWidget::BuildHoloHome()
{
	UCanvasPanel* const Home = Cast<UCanvasPanel>(Panel_Home);
	UWidget* const Menu = WidgetTree ? WidgetTree->FindWidget(TEXT("VerticalBox_Menu")) : nullptr;
	UCanvasPanelSlot* const MenuSlot = Menu ? Cast<UCanvasPanelSlot>(Menu->Slot) : nullptr;
	UVerticalBox* const Column = Cast<UVerticalBox>(Menu);
	if (!Home || !MenuSlot || !Column) return false;

	// Panel on the left of the hangar floor, vertically a little below centre (1920x1080 layout units).
	const FVector2D PanelPosition(108.f, 48.f);
	HoloPanel = WidgetTree->ConstructWidget<UKnightHoloPanel>(UKnightHoloPanel::StaticClass(), TEXT("Panel_HomeHolo"));
	UWidget* const Fade = WidgetTree->FindWidget(TEXT("Img_Fade"));
	const int32 Index = Fade && Fade->GetParent() == Home ? Home->GetChildIndex(Fade) + 1 : 0;
	UCanvasPanelSlot* const PanelSlot = Cast<UCanvasPanelSlot>(Home->InsertChildAt(Index, HoloPanel));
	if (!PanelSlot) { HoloPanel = nullptr; return false; }
	PanelSlot->SetAnchors(FAnchors(0.f, 0.5f));
	PanelSlot->SetAlignment(FVector2D(0.f, 0.5f));
	PanelSlot->SetPosition(PanelPosition);
	PanelSlot->SetSize(FVector2D(UKnightHoloPanel::PanelWidth, UKnightHoloPanel::PanelHeight));

	// The menu column keeps its buttons (and every name the checks look up); it just moves inside the panel.
	MenuSlot->SetAnchors(FAnchors(0.f, 0.5f));
	MenuSlot->SetAlignment(FVector2D::ZeroVector);
	MenuSlot->SetPosition(PanelPosition + FVector2D(89.f, 104.f - UKnightHoloPanel::PanelHeight * 0.5f));
	if (UWidget* const Header = WidgetTree->FindWidget(TEXT("VerticalBox_HomeHeader"))) Header->SetVisibility(ESlateVisibility::Collapsed);

	TArray<UUserWidget*> Numbered;
	for (UCommonButtonBase* Button : { Button_Stage.Get(), Button_Maintenance.Get(), Button_Codex.Get(), Button_Settings.Get(), Button_ReturnToTitle.Get() })
	{
		if (!Button) continue;
		// knightUI's button; this module only knows CommonUI, so call it by name like ConfigureDisabledLabelColor.
		if (UFunction* const Configure = Button->FindFunction(TEXT("ConfigureHoloMenuItem"))) Button->ProcessEvent(Configure, nullptr);
		if (UVerticalBoxSlot* const ItemSlot = Cast<UVerticalBoxSlot>(Button->Slot))
			ItemSlot->SetPadding(Button == Button_ReturnToTitle ? FMargin(0.f, 24.f, 0.f, 0.f) : FMargin(0.f, 11.f));
		if (Button != Button_ReturnToTitle) Numbered.Add(Button);
	}
	HoloPanel->SetItems(Numbered, Button_ReturnToTitle);
	HoloPanel->SetCaption(INVTEXT("HANGAR"));
	HoloPanel->SetLockedLabel(LOCTEXT("SocketLocked", "잠김"));
	RefreshHoloHome();
	return true;
}

void UKnightMainMenuWidget::RefreshHoloHome()
{
	if (!HoloPanel) return;
	const UGameInstance* const Instance = GetGameInstance();
	const auto* Progress = Instance ? Instance->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	const auto* Saves = Instance ? Instance->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	// Maintenance opens once the tutorial is done (IsMaintenanceUnlocked); say so instead of only greying the row.
	HoloPanel->SetLockReason(Button_Maintenance, Progress && Progress->IsMaintenanceUnlocked() ? FText::GetEmpty()
		: LOCTEXT("UnlockAfterTutorial", "튜토리얼 완료 후 해금"));
	const int32 SlotNumber = Saves ? Saves->GetActiveFixedSlotNumber() : 0;
	HoloPanel->SetFooter(SlotNumber > 0 ? FText::AsCultureInvariant(FString::Printf(TEXT("SLOT %02d"), SlotNumber)) : FText::GetEmpty());
}

void UKnightMainMenuWidget::HandleMaintenanceSaveFinished(bool bSuccess)
{
	// Completion is not eligible until the corresponding immutable save snapshot succeeds.
	if (bSuccess) HandleQuestProgressChanged();
}

void UKnightMainMenuWidget::RefreshSocketAccess()
{
	const auto* Progress = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	const bool bUnlocked = Progress && Progress->IsSocketUnlocked();
	if (SocketAccessLock) SocketAccessLock->SetVisibility(bUnlocked ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (SocketAccessLockLabel) SocketAccessLockLabel->SetVisibility(bUnlocked ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (MaintenanceSocketsButton)
	{
		MaintenanceSocketsButton->SetIsEnabled(bMaintenanceTravelControlsEnabled && GetFlow() && GetFlow()->CanOpenSockets());
		MaintenanceSocketsButton->SetToolTipText(bUnlocked ? FText::GetEmpty() : LOCTEXT("SocketUnlockHint", "잔열 토벌 후 해금"));
		if (MaintenanceHolo) MaintenanceHolo->SetLockReason(MaintenanceSocketsButton, bUnlocked ? FText::GetEmpty() : LOCTEXT("SocketUnlockHint", "잔열 토벌 후 해금"));
	}
}

void UKnightMainMenuWidget::ShowMaintenanceSelection()
{
	if (!CanOpenMaintenance()) return;
	EnsureMaintenanceWidget();
	if (!ApplyPage(EKnightMainMenuPage::Home, false)) return;
	SetMaintenanceSubmenuOpen(true);
	FocusCurrentPage();
}

void UKnightMainMenuWidget::SetMaintenanceSubmenuOpen(bool bOpen)
{
	RefreshSocketAccess();
	bOpen = bOpen && CanOpenMaintenance();
	if (!MaintenanceSubmenu) return;
	MaintenanceSubmenu->SetVisibility(bOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Button_Maintenance)
	{
		if (bOpen) Button_Maintenance->SetNavigationRuleExplicit(EUINavigation::Right, MaintenanceCraftingButton);
		else Button_Maintenance->SetNavigationRuleBase(EUINavigation::Right, EUINavigationRule::Escape);
	}
	// The home entry stays selected (and its panel upright) while its choices are showing.
	if (HoloPanel) HoloPanel->SetPinnedItem(bOpen ? Button_Maintenance.Get() : nullptr);
	if (bOpen) { ForceLayoutPrepass(); PlaceMaintenanceSubmenu(); }
}

void UKnightMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (OperationMapTransition) OperationMapTransition->Tick(InDeltaTime);
	if (CodexTransition) CodexTransition->Tick(InDeltaTime);
	if (MaintenanceWidget) MaintenanceWidget->TickExit(InDeltaTime);
	UpdateGuide(InDeltaTime);
	PlaceStageBack();
	if (CurrentPage == EKnightMainMenuPage::Home && MaintenanceSubmenu && (MaintenanceSubmenu->GetVisibility() == ESlateVisibility::Visible))
		PlaceMaintenanceSubmenu();
}

void UKnightMainMenuWidget::PlaceMaintenanceSubmenu()
{
	if (!Panel_Home || !Button_Maintenance || !MaintenanceSubmenu) return;
	UCanvasPanelSlot* const SubmenuSlot = Cast<UCanvasPanelSlot>(MaintenanceSubmenu->Slot);
	if (!SubmenuSlot) return;
	const FGeometry& Home = Panel_Home->GetCachedGeometry();
	const FGeometry& Item = Button_Maintenance->GetCachedGeometry();
	if (Home.GetLocalSize().IsNearlyZero() || Item.GetLocalSize().IsNearlyZero()) return;
	if (HoloPanel && MaintenanceHolo)
	{
		// The choices are the part of the home panel's glass just past its right edge, first choice level with 정비, so
		// they share its camera (smaller with depth, leaning with it). Every value here is layout, never a position
		// measured on screen: those trail by a frame and would feed this placement back into itself.
		const float HostMid = HoloPanel->GetItemMidY(Button_Maintenance);
		if (HostMid < 0.f) return;
		const float FirstRowHeight = MaintenanceCraftingButton ? MaintenanceCraftingButton->GetDesiredSize().Y : 59.f;
		const FVector2f Offset(HoloPanel->GetPanelSize().X + 40.f, HostMid - (MaintenanceHolo->GetContentOrigin().Y + FirstRowHeight * 0.5f));
		MaintenanceHolo->SetPlaneHost(HoloPanel, Offset);
		const FVector2D HostTopLeft = Home.AbsoluteToLocal(HoloPanel->GetCachedGeometry().LocalToAbsolute(FVector2D::ZeroVector));
		SubmenuSlot->SetPosition(HostTopLeft + FVector2D(Offset));
		return;
	}
	const FVector2D Right = Home.AbsoluteToLocal(Item.LocalToAbsolute(FVector2D(Item.GetLocalSize().X, 0.f)));
	const FVector2D Size = SubmenuSlot->GetSize();
	SubmenuSlot->SetPosition(FVector2D(
		FMath::Clamp(Right.X + 12.f, 0.f, FMath::Max(0.f, Home.GetLocalSize().X - Size.X - 16.f)),
		FMath::Clamp(Right.Y, 16.f, FMath::Max(16.f, Home.GetLocalSize().Y - Size.Y - 16.f))));
}

void UKnightMainMenuWidget::OpenMaintenanceDestination(EKnightMaintenanceDestination Destination, bool bStartInMaterials)
{
	if (!CanOpenMaintenance()) return;
	if (Destination == EKnightMaintenanceDestination::Sockets && (!GetFlow() || !GetFlow()->CanOpenSockets())) return;
	if (IsTravelPending() || !MaintenanceSwitcher || !MaintenanceWidget) return;
	if (MaintenanceWidget->IsTransitionActive()) return;
	const bool bEntranceFromHome = CurrentPage == EKnightMainMenuPage::Home;
	if (CurrentPage != EKnightMainMenuPage::Home && CurrentPage != EKnightMainMenuPage::Maintenance) return;
	if (!MaintenanceWidget->Open(Destination, bStartInMaterials)) return;
	if (!ApplyPage(EKnightMainMenuPage::Maintenance, false)) return;
	bReturnToWeaponEquipment = false;
	bMaterialsShortcutEntry = bStartInMaterials;
	ApplyMaintenanceBackPresentation(true);
	MaintenanceSwitcher->SetActiveWidget(MaintenanceWidget);
	if (MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->FocusSlot(
		Destination == EKnightMaintenanceDestination::Enhancement ? knightGameplayTags::Equipment_Slot_Weapon : FGameplayTag());
	FocusCurrentPage();
	if (bEntranceFromHome)
	{
		SetFocus();
		MaintenanceWidget->BeginEntrance(Button_Back, FSimpleDelegate::CreateWeakLambda(this, [this]()
		{
			if (CanOpenMaintenance() && IsMaintenanceDestinationOpen() && MaintenanceWidget && !MaintenanceWidget->IsTransitionActive())
				if (UWidget* Focus = MaintenanceWidget->GetFocusButton()) Focus->SetFocus();
		}));
	}
}

void UKnightMainMenuWidget::LeaveMaintenance()
{
	if (!MaintenanceWidget || MaintenanceWidget->IsTransitionExiting()) return;
	// Start the existing camera return concurrently; its path/target are unchanged.
	if (MaintenanceCameraRig.IsValid()) MaintenanceCameraRig->SetMaintenanceView(false);
	SetFocus();
	SetMaintenanceSubmenuOpen(false);
	MaintenanceWidget->BeginExit(Button_Back, Cast<UCanvasPanel>(Panel_Home), FSimpleDelegate::CreateWeakLambda(this, [this]()
	{
		if (CurrentPage != EKnightMainMenuPage::Maintenance) return;
		bRestoreMaterialsShortcutFocus = false; FocusBeforeMaterialsShortcut.Reset();
		ShowPage(EKnightMainMenuPage::Home);
		if (Button_Maintenance) Button_Maintenance->SetUserFocus(GetOwningPlayer());
	}));
}

void UKnightMainMenuWidget::WarmUpMenuPages()
{
	// 화면은 지금 만들어도 각 페이지가 열릴 때까지 숨겨져 있다(정비 하위 메뉴는 접힘, 출격 패널은 Stage 페이지 안).
	EnsureMaintenanceWidget();
	EnsureQuestWidget();
	// 설정도 처음 누를 때 위젯 클래스를 읽고 만드느라 멈추던 것을 여기서 미리 한다.
	EnsureSettingsWidget();
	if (MenuPreloadHandle.IsValid()) return;

	// 정비 제작 목록이 처음 열릴 때 LoadSynchronous로 읽던 파츠·재료 아이콘과 출격 화면의 스테이지 썸네일.
	TArray<FSoftObjectPath> Paths;
	auto AddIcon = [&Paths](const UknightItemDefinition* Item)
	{
		if (Item && !Item->Icon.IsNull()) Paths.AddUnique(Item->Icon.ToSoftObjectPath());
	};
	if (const UknightMaintenanceCatalog* const Catalog = UknightEquipmentSettings::LoadCatalog())
	{
		for (const UknightCraftRecipeDefinition* const Recipe : Catalog->Recipes)
		{
			if (!Recipe) continue;
			AddIcon(Recipe->Result);
			for (const FknightItemCost& Cost : Recipe->Costs) AddIcon(Cost.Item);
		}
	}
	TArray<FKnightStageDefinition> Stages;
	if (const UKnightGameFlowSubsystem* const Flow = GetFlow(); Flow && Flow->GetStageDefinitions(Stages))
	{
		for (const FKnightStageDefinition& Stage : Stages)
			if (!Stage.Thumbnail.IsNull()) Paths.AddUnique(Stage.Thumbnail.ToSoftObjectPath());
	}
	if (!Paths.IsEmpty())
	{
		MenuPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(),
			FStreamableManager::AsyncLoadHighPriority, true, false, TEXT("KnightMenuWarmUp"));
	}
}

void UKnightMainMenuWidget::EnsureQuestWidget()
{
	if (QuestWidget || !Panel_QuestHost || !GetOwningPlayer()) return;
	QuestWidget = CreateWidget<UKnightQuestMenuWidget>(GetOwningPlayer(), UKnightQuestMenuWidget::StaticClass());
	if (!QuestWidget) return;
	UCanvasPanelSlot* const QuestSlot = Panel_QuestHost->AddChildToCanvas(QuestWidget);
	QuestSlot->SetAnchors(FAnchors(0, 0, 1, 1));
	QuestSlot->SetOffsets(FMargin(0));
	QuestWidget->OnPanelReady.AddWeakLambda(this, [this]()
	{
		if (CurrentPage == EKnightMainMenuPage::Stage && !IsOperationMapTransitionActive() && Map_Stages
			&& Map_Stages->HasUserFocus(GetOwningPlayer()) && QuestWidget->GetFocusButton()) FocusCurrentPage();
	});
	QuestWidget->OnLaunchRequested.AddUObject(this, &ThisClass::HandleQuestLaunchRequested);
	QuestWidget->OnSelectionChanged.AddUObject(this, &ThisClass::HandleQuestSelectionChanged);
	if (Map_Stages)
	{
		Map_Stages->SetLeaderTarget(QuestWidget);
		Map_Stages->SetLeaderTargetInset(QuestWidget->GetLeaderInset());
	}
}

bool UKnightMainMenuWidget::SelectQuest(FName QuestId)
{
	if (IsTravelPending()) return false;
	if (CurrentPage != EKnightMainMenuPage::Stage && !ShowPage(EKnightMainMenuPage::Stage)) return false;
	if (!QuestWidget) return false;
	if (QuestId.IsNone()) return QuestWidget->SelectQuest(NAME_None);
	const FName* const RegionId = QuestRegionById.Find(QuestId);
	if (!RegionId || !SelectStage(*RegionId)) return false;
	const bool bSelected = QuestWidget->SelectQuest(QuestId);
	if (bSelected && QuestWidget->GetFocusButton()) FocusCurrentPage();
	return bSelected;
}

void UKnightMainMenuWidget::HandleCodexClosed()
{
	bRestoreCodexFocus = true;
	ShowPage(EKnightMainMenuPage::Home);
}

UWidget* UKnightMainMenuWidget::GetPreferredFocusTarget() const
{
	if (IsOperationMapTransitionActive() || IsCodexTransitionActive()) return const_cast<UKnightMainMenuWidget*>(this);
	if (CurrentPage == EKnightMainMenuPage::Home && MaintenanceSubmenu && (MaintenanceSubmenu->GetVisibility() == ESlateVisibility::Visible))
		return MaintenanceCraftingButton;
	if (CurrentPage == EKnightMainMenuPage::Home && bRestoreMaterialsShortcutFocus && FocusBeforeMaterialsShortcut.IsValid())
		return FocusBeforeMaterialsShortcut.Get();
	if (CurrentPage == EKnightMainMenuPage::Home && bRestoreMaintenanceFocus && CanFocusButton(Button_Maintenance)) return Button_Maintenance;
	if (CurrentPage == EKnightMainMenuPage::Maintenance)
		return IsMaintenanceDestinationOpen() && MaintenanceWidget ? MaintenanceWidget->GetFocusButton() : MaintenanceCraftingButton.Get();
	if (CurrentPage == EKnightMainMenuPage::Home && bRestoreCodexFocus && Button_Codex)
	{
		return Button_Codex;
	}
	if (CurrentPage == EKnightMainMenuPage::Codex && CodexWidget)
	{
		return CodexWidget->GetFocusButton();
	}
	if (CurrentPage == EKnightMainMenuPage::Stage && QuestWidget)
		return QuestWidget->GetFocusButton() ? QuestWidget->GetFocusButton() : Map_Stages.Get();
	if (CurrentPage == EKnightMainMenuPage::Stage && Map_Stages) return Map_Stages;
	if (CurrentPage == EKnightMainMenuPage::Stage && !SelectedStageId.IsNone() && CanFocusButton(Button_LaunchStage))
	{
		return Button_LaunchStage;
	}
	if (CurrentPage != EKnightMainMenuPage::Home)
	{
		return Button_Back;
	}
	for (UCommonButtonBase* Button : { Button_Stage.Get(), Button_Maintenance.Get(), Button_Settings.Get(), Button_Codex.Get(), Button_ReturnToTitle.Get() })
	{
		if (CanFocusButton(Button))
		{
			return Button;
		}
	}
	return nullptr;
}

void UKnightMainMenuWidget::SetTravelControlsEnabled(bool bEnabled)
{
	bMaintenanceTravelControlsEnabled = bEnabled;
	Super::SetTravelControlsEnabled(bEnabled);
	if (Button_Stage) Button_Stage->SetIsEnabled(bEnabled);
	if (Button_ReturnToTitle) Button_ReturnToTitle->SetIsEnabled(bEnabled);
	if (Button_Maintenance) Button_Maintenance->SetIsEnabled(bEnabled && CanOpenMaintenance());
	if (Button_Settings) Button_Settings->SetIsEnabled(bEnabled);
	if (Button_Codex) Button_Codex->SetIsEnabled(bEnabled);
	if (Button_LaunchStage) Button_LaunchStage->SetIsEnabled(bEnabled && bStageLaunchAvailable && !SelectedStageId.IsNone());
	if (Map_Stages) Map_Stages->SetIsEnabled(bEnabled);
	if (QuestWidget) QuestWidget->SetIsEnabled(bEnabled);
	if (MaintenanceSubmenu) MaintenanceSubmenu->SetIsEnabled(bEnabled);
	RefreshMaintenanceAccess();
}

void UKnightMainMenuWidget::HandleStageClicked()
{
	ShowPage(EKnightMainMenuPage::Stage);
}

void UKnightMainMenuWidget::HandleReturnToTitleClicked()
{
	if (IsOperationMapTransitionActive()) return;
	SetMaintenanceSubmenuOpen(false);
	if (UKnightGameFlowSubsystem* const Flow = GetFlow()) Flow->RequestOpenTitle();
}

void UKnightMainMenuWidget::HandleMaintenanceClicked()
{
	if (!CanOpenMaintenance()) return;
	if (IsOperationMapTransitionActive()) return;
	if (IsTravelPending()) return;
	if (CurrentPage == EKnightMainMenuPage::Home && MaintenanceSubmenu && (MaintenanceSubmenu->GetVisibility() == ESlateVisibility::Visible))
	{
		SetMaintenanceSubmenuOpen(false);
		if (Button_Maintenance) Button_Maintenance->SetFocus();
	}
	else ShowMaintenanceSelection();
}

void UKnightMainMenuWidget::HandleSettingsClicked()
{
	ShowPage(EKnightMainMenuPage::Settings);
}

void UKnightMainMenuWidget::HandleCodexClicked()
{
	ShowPage(EKnightMainMenuPage::Codex);
}

bool UKnightMainMenuWidget::RebuildMapMarkers()
{
	StageOrder.Reset();
	QuestRegionById.Reset();
	RegionNames.Reset();
	MapQuestCatalog = UKnightQuestSettings::LoadCatalog();
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	TArray<FKnightStageDefinition> Stages;
	if (!Map_Stages)
	{
		return false;
	}
	if (Flow) Flow->GetStageDefinitions(Stages);
	TArray<FKnightMapMarker> Markers;
	for (const FKnightStageDefinition& Stage : Stages)
	{
		if (Markers.Num() >= 8) break; // The existing UI material has eight region parameters.
		FKnightMapMarker& Marker = Markers.AddDefaulted_GetRef();
		Marker.StageId = Stage.StageId;
		const FText& Name = Stage.RegionName.IsEmpty() ? Stage.DisplayName : Stage.RegionName;
		Marker.Label = Stage.bDevelopmentOnly ? FText::Format(LOCTEXT("DevStageName", "[DEV] {0}"), Name) : Name;
		Marker.Location = Stage.GlobeLocation;
		Marker.RegionRadius = Stage.GlobeRegionRadius;
		Marker.bLocked = true;
		StageOrder.Add(Stage.StageId);
		RegionNames.Add(Stage.StageId, Marker.Label);
	}
	if (MapQuestCatalog)
	{
		for (const FKnightQuestMapRegion& Region : MapQuestCatalog->AdditionalMapRegions)
		{
			if (const auto* Progress = GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>(); Progress && Progress->RequiresTutorial()) continue;
			if (Region.RegionId.IsNone() || StageOrder.Contains(Region.RegionId) || Markers.Num() >= 8)
			{
				UE_LOG(Logknight, Error, TEXT("Invalid or excess quest map region %s."), *Region.RegionId.ToString());
				continue;
			}
			FKnightMapMarker& Marker = Markers.AddDefaulted_GetRef();
			Marker.StageId = Region.RegionId;
			Marker.Label = Region.DisplayName;
			Marker.Location = Region.GlobeLocation;
			Marker.RegionRadius = Region.GlobeRegionRadius;
			Marker.bLocked = true;
			StageOrder.Add(Region.RegionId);
			RegionNames.Add(Region.RegionId, Region.DisplayName);
		}
	}
	TArray<FKnightMapQuestMarker> QuestMarkers;
	if (MapQuestCatalog)
	{
		for (const FKnightQuestMapPlacement& Placement : MapQuestCatalog->MapPlacements)
		{
			if (!MapQuestCatalog->IsQuestVisibleForProfile(Placement.QuestId, GetGameInstance())) continue;
			const UKnightQuestDefinition* const Quest = MapQuestCatalog->FindQuest(Placement.QuestId);
			const FKnightMapMarker* const Region = Markers.FindByPredicate(
				[&Placement](const FKnightMapMarker& Entry) { return Entry.StageId == Placement.RegionId; });
			if (!Quest || !Region || QuestRegionById.Contains(Placement.QuestId))
			{
				UE_LOG(Logknight, Error, TEXT("Invalid or duplicate quest map placement %s -> %s."),
					*Placement.QuestId.ToString(), *Placement.RegionId.ToString());
				continue;
			}
			const auto State = KnightOperationMapPresentation::Query(MapQuestCatalog, Quest, GetGameInstance());
			const bool bCanLaunch = State.bCanLaunch;
			FKnightMapQuestMarker& Pin = QuestMarkers.AddDefaulted_GetRef();
			Pin.QuestId = Quest->QuestId;
			Pin.RegionId = Placement.RegionId;
			Pin.Label = Quest->Objective == EKnightQuestObjective::Tutorial ? LOCTEXT("MapTutorial", "튜토리얼") : Quest->bMapExplorationOnly ? LOCTEXT("MapExplore", "일반 · 탐색")
				: (Quest->Difficulty == EKnightQuestDifficulty::Hard ? LOCTEXT("MapHard", "어려움") : LOCTEXT("MapNormal", "일반"));
			Pin.Location = Region->Location + Placement.MarkerOffset;
			Pin.bLocked = !bCanLaunch;
			if (Pin.bLocked) Pin.LockReason = MakeQuestLockReason(MapQuestCatalog, Quest, GetGameInstance(), State);
			Pin.bCompleted = State.bCompleted;
			QuestRegionById.Add(Quest->QuestId, Placement.RegionId);
			if (bCanLaunch)
			{
				for (FKnightMapMarker& MapRegion : Markers)
				{
					if (MapRegion.StageId == Placement.RegionId) { MapRegion.bLocked = false; break; }
				}
			}
		}
	}
	const auto* const Progress = GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>();
	for (auto& Marker : Markers)
	{
		bool bCombatReady = false, bExploreReady = false, bLocked = false;
		const FKnightMapQuestMarker* ReasonPin = nullptr;
		for (const auto& Pin : QuestMarkers)
		{
			if (Pin.RegionId != Marker.StageId) continue;
			const auto* Quest = MapQuestCatalog->FindQuest(Pin.QuestId);
			const auto State = KnightOperationMapPresentation::Query(MapQuestCatalog, Quest, GetGameInstance());
			bCombatReady |= State.bCanLaunch && !Quest->bMapExplorationOnly;
			bExploreReady |= State.bCanLaunch && Quest->bMapExplorationOnly;
			bLocked |= State.bProgressionLocked;
			// The region opens with its first (normal) quest, so explain that one rather than the hard follow-up.
			if (Pin.bLocked && (!ReasonPin || (Quest && Quest->Difficulty == EKnightQuestDifficulty::Normal))) ReasonPin = &Pin;
		}
		Marker.Availability = bCombatReady ? LOCTEXT("RegionReady", "출격 가능")
			: bExploreReady ? LOCTEXT("RegionExploreReady", "탐색 가능")
			: bLocked ? LOCTEXT("RegionLocked", "잠김") : LOCTEXT("RegionUnavailable", "출격 불가");
		if (Marker.bLocked)
		{
			// Regions with no quest yet (before the tutorial every raid region is empty) wait on the tutorial.
			Marker.LockReason = ReasonPin ? ReasonPin->LockReason
				: Progress && Progress->RequiresTutorial() ? LOCTEXT("UnlockAfterTutorial", "튜토리얼 완료 후 해금") : Marker.Availability;
		}
        Marker.ClearHistory = FText::GetEmpty();
	}
	Map_Stages->SetMarkers(Markers);
	Map_Stages->SetQuestMarkers(QuestMarkers);
	return !StageOrder.IsEmpty();
}

void UKnightMainMenuWidget::ShowSelectedRegionQuests(bool bAnimate)
{
	if (!QuestWidget) return;
	TArray<FName> QuestIds;
	if (MapQuestCatalog)
	{
		for (const FKnightQuestMapPlacement& Placement : MapQuestCatalog->MapPlacements)
		{
			if (Placement.RegionId == SelectedStageId && QuestRegionById.Contains(Placement.QuestId))
				QuestIds.Add(Placement.QuestId);
		}
	}
	QuestWidget->SetRegionQuests(SelectedStageId, RegionNames.FindRef(SelectedStageId), QuestIds, bAnimate);
	if (Map_Stages) Map_Stages->SetSelectedQuest(QuestWidget->GetSelectedQuestId());
}

void UKnightMainMenuWidget::SaveOperationMapContext()
{
	if (OperationMapProfile.IsEmpty() || !Map_Stages || !GetGameInstance()) return;
	if (auto* State = GetGameInstance()->GetSubsystem<UKnightOperationMapStateSubsystem>())
	{
		auto& Context = State->Profiles.FindOrAdd(OperationMapProfile);
		// Esc may clear the current inspection before leaving the map. Retain the
		// last meaningful selection for a later visit, independently of that UI clear.
		if (!SelectedStageId.IsNone())
		{
			if (Context.RegionId != SelectedStageId) Context.QuestId = NAME_None;
			Context.RegionId = SelectedStageId;
			if (QuestWidget && !QuestWidget->GetSelectedQuestId().IsNone()) Context.QuestId = QuestWidget->GetSelectedQuestId();
		}
		Context.Center = Map_Stages->GetViewCenter();
		Context.VisibleLatitude = Map_Stages->GetVisibleLatitude();
	}
}

void UKnightMainMenuWidget::RestoreOperationMapContext()
{
	const auto* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	OperationMapProfile = Saves && Saves->HasSelectedSlot() ? Saves->GetActiveSlotId() : FString();
	const auto* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UKnightOperationMapStateSubsystem>() : nullptr;
	const auto* Context = State ? State->Profiles.Find(OperationMapProfile) : nullptr;
	SelectedStageId = Context && StageOrder.Contains(Context->RegionId)
		&& !(Map_Stages && Map_Stages->IsStageLocked(Context->RegionId)) ? Context->RegionId : NAME_None;
	if (Map_Stages)
	{
		Map_Stages->ResetView();
		if (Context) Map_Stages->RestoreView(Context->Center, Context->VisibleLatitude);
		Map_Stages->RestoreSelection(SelectedStageId);
	}
	ShowSelectedRegionQuests(false);
	if (QuestWidget)
	{
		const FName Quest = Context && QuestRegionById.FindRef(Context->QuestId) == SelectedStageId ? Context->QuestId : NAME_None;
		QuestWidget->SelectQuest(Quest);
		if (Map_Stages) Map_Stages->SetSelectedQuest(QuestWidget->GetSelectedQuestId());
	}
}

void UKnightMainMenuWidget::PlaceQuestPanel()
{
	if (!QuestWidget) return;
	if (UCanvasPanelSlot* const QuestCanvasSlot = Cast<UCanvasPanelSlot>(QuestWidget->Slot))
	{
		// Briefing hologram standing at the right of the hangar, hinged on its right edge (sortie layout at 1920x1080),
		// ending above the back button. The host is inset from the screen, so its anchor is converted to put the panel
		// against the screen's right edge. The empty host area passes clicks to the map.
		FAnchors Host(0.f, 0.f, 1.f, 1.f);
		if (const UCanvasPanelSlot* const HostSlot = Panel_QuestHost ? Cast<UCanvasPanelSlot>(Panel_QuestHost->Slot) : nullptr) Host = HostSlot->GetAnchors();
		const auto ScreenToHost = [](float Screen, float Min, float Max) { return Max > Min ? (Screen - Min) / (Max - Min) : Screen; };
		const FVector2D Anchor(ScreenToHost(1.f, Host.Minimum.X, Host.Maximum.X), ScreenToHost(0.5f, Host.Minimum.Y, Host.Maximum.Y));
		QuestCanvasSlot->SetAutoSize(false);
		QuestCanvasSlot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
		QuestCanvasSlot->SetAlignment(FVector2D(1.f, 0.5f));
		QuestCanvasSlot->SetOffsets(FMargin(-96.f, -40.f, UKnightQuestMenuWidget::PanelWidth, UKnightQuestMenuWidget::PanelHeight));
	}
}

bool UKnightMainMenuWidget::SelectStage(FName StageId)
{
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	if (!Flow || Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu || IsTravelPending())
	{
		SetStatusText(LOCTEXT("CannotSelectNow", "지금 스테이지를 선택할 수 없습니다."));
		return false;
	}
	if (!StageId.IsNone() && !StageOrder.Contains(StageId))
	{
		SetStatusText(LOCTEXT("UnknownRegion", "지도 구역 정보를 확인할 수 없습니다."));
		return false;
	}
	// Locked regions only explain themselves (tooltip); nothing may select them, including deferred or scripted calls.
	if (!StageId.IsNone() && Map_Stages && Map_Stages->IsStageLocked(StageId))
	{
		return false;
	}
	if (CurrentPage != EKnightMainMenuPage::Stage && !ShowPage(EKnightMainMenuPage::Stage))
	{
		return false;
	}
	if (Map_Stages) Map_Stages->SetPadFocus(NAME_None);
	SelectedStageId = StageId;
	if (Map_Stages) Map_Stages->SetSelectedStage(StageId);
	ClearStatus();
	ShowSelectedRegionQuests();
	SaveOperationMapContext();
	FocusCurrentPage();
	return true;
}

bool UKnightMainMenuWidget::CycleStage(int32 Direction)
{
	if (StageOrder.IsEmpty())
	{
		return false;
	}
	// Walk from the pad-focused locked region if there is one, else from the selection. Locked regions are visited
	// (focus shows why they are locked) but not selected; the open region and its quest panel stay as they were.
	const FName From = Map_Stages && !Map_Stages->GetPadFocus().IsNone() ? Map_Stages->GetPadFocus() : SelectedStageId;
	const int32 Current = StageOrder.IndexOfByKey(From);
	const int32 Next = Current == INDEX_NONE ? (Direction > 0 ? 0 : StageOrder.Num() - 1) : (Current + Direction + StageOrder.Num()) % StageOrder.Num();
	if (Map_Stages) Map_Stages->FocusStage(StageOrder[Next]);
	if (Map_Stages && Map_Stages->IsStageLocked(StageOrder[Next]))
	{
		Map_Stages->SetPadFocus(StageOrder[Next]);
		return true;
	}
	return SelectStage(StageOrder[Next]);
}

void UKnightMainMenuWidget::PlaceStageInfo()
{
	if (!Panel_StageInfo)
	{
		return;
	}
	Panel_StageInfo->SetVisibility(SelectedStageId.IsNone() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanelSlot* const InfoSlot = Cast<UCanvasPanelSlot>(Panel_StageInfo->Slot);
	const UCanvasPanelSlot* const MapSlot = Map_Stages ? Cast<UCanvasPanelSlot>(Map_Stages->Slot) : nullptr;
	if (!InfoSlot || !MapSlot)
	{
		return;
	}
	// Both are anchored to the screen centre; the panel hangs off the map's right edge.
	InfoSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	InfoSlot->SetAlignment(FVector2D(0.f, 0.5f));
	InfoSlot->SetPosition(FVector2D(MapSlot->GetPosition().X + MapSlot->GetSize().X * 0.5f + StageInfoGap, MapSlot->GetPosition().Y));
}

namespace
{
	FText FormatMinutes(float Seconds)
	{
		const int32 Whole = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Whole / 60, Whole % 60));
	}

}

void UKnightMainMenuWidget::RefreshStageDetails()
{
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	FKnightStageDefinition Stage;
	if (SelectedStageId.IsNone() || !Flow || !Flow->FindStageDefinition(SelectedStageId, Stage))
	{
		bStageLaunchAvailable = false;
		if (Button_LaunchStage) Button_LaunchStage->SetIsEnabled(false);
		return;
	}
	if (Text_StageTitle) Text_StageTitle->SetText(Stage.bDevelopmentOnly ? FText::Format(LOCTEXT("DevStageName", "[DEV] {0}"), Stage.DisplayName) : Stage.DisplayName);
	if (Text_StageDescription) Text_StageDescription->SetText(Stage.Description);
	if (Text_StageRegion) Text_StageRegion->SetText(Stage.RegionName.IsEmpty() ? LOCTEXT("NoRegion", "-") : Stage.RegionName);

	const UknightProgressionSubsystem* const Progression = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	const float Best = Progression ? Progression->GetBestClearTime(SelectedStageId) : 0.f;
	if (Text_StageRecord) Text_StageRecord->SetText(Best > 0.f ? knightRaidTime::FormatClearTime(Best) : LOCTEXT("NoRecord", "기록 없음"));

	if (Img_StageThumbnail)
	{
		UTexture2D* const Thumbnail = Stage.Thumbnail.LoadSynchronous();
		Img_StageThumbnail->SetBrushFromTexture(Thumbnail);
		Img_StageThumbnail->SetVisibility(Thumbnail ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	FText Reason;
	bStageLaunchAvailable = Flow->CanLaunchStage(SelectedStageId, Reason);
	if (Button_LaunchStage) Button_LaunchStage->SetIsEnabled(bStageLaunchAvailable && !IsTravelPending());
	if (Text_StageLock)
	{
		Text_StageLock->SetText(Reason);
		Text_StageLock->SetVisibility(bStageLaunchAvailable || Reason.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	// Target and time limit live in the raid definition.
	if (RaidDefinitionHandle.IsValid())
	{
		RaidDefinitionHandle->CancelHandle();
		RaidDefinitionHandle.Reset();
	}
	if (Stage.RaidDefinition.IsNull() || Stage.RaidDefinition.Get())
	{
		RefreshRaidDetails();
		return;
	}
	if (Text_StageTarget) Text_StageTarget->SetText(LOCTEXT("Loading", "..."));
	if (Text_StageTimeLimit) Text_StageTimeLimit->SetText(LOCTEXT("Loading", "..."));
	RaidDefinitionHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Stage.RaidDefinition.ToSoftObjectPath(),
		FStreamableDelegate::CreateWeakLambda(this, [this]() { RefreshRaidDetails(); }));
}

void UKnightMainMenuWidget::RefreshRaidDetails()
{
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	FKnightStageDefinition Stage;
	if (!Flow || !Flow->FindStageDefinition(SelectedStageId, Stage))
	{
		return;
	}
	const UknightRaidDefinition* const Raid = Stage.RaidDefinition.Get();
	const UknightMonsterDefinition* const Monster = Raid ? Raid->TargetMonster.Get() : nullptr;
	if (Text_StageTarget) Text_StageTarget->SetText(Monster && !Monster->DisplayName.IsEmpty() ? Monster->DisplayName : LOCTEXT("NoTarget", "-"));
	if (Text_StageTimeLimit)
	{
		Text_StageTimeLimit->SetText(!Raid ? LOCTEXT("NoTimeInfo", "-")
			: (Raid->TimeLimit > 0.f ? FormatMinutes(Raid->TimeLimit) : LOCTEXT("NoTimeLimit", "제한 없음")));
	}
}

void UKnightMainMenuWidget::HandleMapStageClicked(FName StageId)
{
	if (IsOperationMapTransitionActive()) return;
	SelectStage(StageId);
}

void UKnightMainMenuWidget::HandleMapQuestClicked(FName QuestId)
{
	if (IsOperationMapTransitionActive()) return;
	SelectQuest(QuestId);
}

void UKnightMainMenuWidget::HandleQuestSelectionChanged(FName QuestId)
{
	if (Map_Stages) Map_Stages->SetSelectedQuest(QuestId);
	SaveOperationMapContext();
}

void UKnightMainMenuWidget::HandleLaunchStageClicked()
{
	if (IsOperationMapTransitionActive()) return;
	if (bQuestMode) return;
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	if (!Flow || IsTravelPending() || !bStageLaunchAvailable || SelectedStageId.IsNone())
	{
		return;
	}
	const bool bAccepted = Flow->RequestStartStage(SelectedStageId);
	RefreshTravelControls();
	if (bAccepted && Flow->IsTravelPending())
	{
		SetStatusText(LOCTEXT("LaunchingStage", "스테이지로 이동 중입니다."));
	}
}

void UKnightMainMenuWidget::HandleQuestLaunchRequested(FName QuestId)
{
	// Reject stale programmatic/deferred actions as well as blocked UI clicks.
	if (IsOperationMapTransitionActive() || CurrentPage != EKnightMainMenuPage::Stage || !QuestWidget || QuestWidget->IsPanelChanging()
		|| QuestId != QuestWidget->GetSelectedQuestId() || QuestRegionById.FindRef(QuestId) != SelectedStageId) return;
	SaveOperationMapContext();
	UKnightGameFlowSubsystem* const Flow = GetFlow();
	if (!Flow) return;
	FText Reason;
	const bool bAccepted = Flow->RequestStartQuest(QuestId, Reason);
	RefreshTravelControls();
	if (bAccepted)
	{
		if (IsGuideActive() && QuestId == KnightProgressionIds::TutorialQuest) EndGuide(true);
		const UKnightQuestDefinition* const Quest = MapQuestCatalog ? MapQuestCatalog->FindQuest(QuestId) : nullptr;
		SetStatusText(Quest && Quest->bMapExplorationOnly ? LOCTEXT("LaunchingExploration", "맵으로 이동 중입니다.")
			: LOCTEXT("LaunchingQuest", "퀘스트 출격 준비 중입니다."));
	}
	else if (!Reason.IsEmpty()) SetStatusText(Reason);
}

void UKnightMainMenuWidget::UpdateGuide(float DeltaTime)
{
	const auto* const Progress = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	if (!IsGuideActive())
	{
		if (CurrentPage == EKnightMainMenuPage::Home && !IsTravelPending() && !IsOperationMapTransitionActive() && !IsCodexTransitionActive()
			&& Progress && Progress->RequiresTutorial() && !Progress->HasShownOperationMapGuide())
			StartGuide();
		return;
	}
	// The tutorial was reached some other way: nothing left to guide.
	if (!Progress || !Progress->RequiresTutorial()) { EndGuide(true); return; }
	if (!GuideOverlay) return;
	if (GuideSkipHeld >= 0.f)
	{
		GuideSkipHeld += DeltaTime;
		if (GuideSkipHeld >= 1.f) { EndGuide(true); return; }
	}
	GuideOverlay->SetSkipProgress(FMath::Max(0.f, GuideSkipHeld));
	if (IsTravelPending()) { GuideOverlay->ClearTarget(); return; }

	const bool bMapReady = CurrentPage == EKnightMainMenuPage::Stage && !IsOperationMapTransitionActive();
	const FName Tutorial = KnightProgressionIds::TutorialStage;
	if (CurrentPage == EKnightMainMenuPage::Home && GuideStep != EGuideStep::Sortie && !IsOperationMapTransitionActive()) SetGuideStep(EGuideStep::Sortie);
	if (GuideStep == EGuideStep::Sortie && bMapReady) SetGuideStep(EGuideStep::Region);
	if (GuideStep == EGuideStep::Region && bMapReady && SelectedStageId == Tutorial)
	{
		if (QuestWidget && QuestWidget->GetSelectedQuestId() != KnightProgressionIds::TutorialQuest) SelectQuest(KnightProgressionIds::TutorialQuest);
		SetGuideStep(EGuideStep::Launch);
	}
	if (GuideStep == EGuideStep::Launch && bMapReady && SelectedStageId != Tutorial) SetGuideStep(EGuideStep::Region);

	auto RectOf = [](const UWidget* Widget)
	{
		if (!Widget || !Widget->IsVisible()) return FSlateRect(0, 0, 0, 0);
		const FGeometry& Geometry = Widget->GetCachedGeometry();
		const FVector2D TopLeft = Geometry.LocalToAbsolute(FVector2D::ZeroVector), BottomRight = Geometry.LocalToAbsolute(Geometry.GetLocalSize());
		return FSlateRect(TopLeft.X, TopLeft.Y, BottomRight.X, BottomRight.Y);
	};
	FSlateRect Target(0, 0, 0, 0);
	FText Message;
	int32 Index = 0;
	switch (GuideStep)
	{
	case EGuideStep::Sortie:
		if (CurrentPage == EKnightMainMenuPage::Home && !IsOperationMapTransitionActive()) Target = RectOf(Button_Stage);
		Message = LOCTEXT("GuideStepSortie", "출격을 눌러 작전 지도를 엽니다");
		break;
	case EGuideStep::Region:
		if (bMapReady && Map_Stages) Map_Stages->GetMarkerScreenRect(Tutorial, Target);
		Message = LOCTEXT("GuideStepRegion", "튜토리얼 지역을 선택하세요");
		Index = 1;
		break;
	case EGuideStep::Launch:
		if (bMapReady && QuestWidget) Target = RectOf(QuestWidget->GetFocusButton());
		Message = LOCTEXT("GuideStepLaunch", "출격을 길게 눌러 훈련을 시작합니다");
		Index = 2;
		break;
	default: break;
	}
	// Between steps (page or panel still moving) nothing is highlighted and nothing is blocked.
	if (!Target.IsValid() || Target.GetArea() <= 1.f) { GuideOverlay->ClearTarget(); return; }

	const ULocalPlayer* const Player = GetOwningLocalPlayer();
	const auto* const Device = Player ? Player->GetSubsystem<UknightInputPromptDevice>() : nullptr;
	const bool bPad = Device && Device->ShouldShowGamepad();
	const FName Pad = Device ? Device->GetGamepadName() : NAME_None;
	const FText PadKey = UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_FaceButton_Bottom, Pad);
	const FText Confirm = GuideStep == EGuideStep::Launch
		? (bPad ? FText::Format(LOCTEXT("GuideHoldPad", "{0} 길게 누르기"), PadKey) : LOCTEXT("GuideHoldMouse", "클릭 또는 Enter 길게 누르기"))
		: bPad ? FText::Format(LOCTEXT("GuideConfirmPad", "{0} 선택"), PadKey) : LOCTEXT("GuideConfirmMouse", "클릭 또는 Enter");
	const FText Skip = bPad ? FText::Format(LOCTEXT("GuideSkipPad", "{0} 길게 눌러 건너뛰기"), UknightInputGlyph::GetKeyLabel(EKeys::Gamepad_FaceButton_Right, Pad))
		: FText::Format(LOCTEXT("GuideSkipKey", "{0} 건너뛰기"), INVTEXT("Esc"));
	GuideOverlay->SetTarget(Target, Index, 3, Message, Confirm, Skip);
}

void UKnightMainMenuWidget::StartGuide()
{
	if (IsGuideActive() || !GetOwningPlayer()) return;
	GuideOverlay = CreateWidget<UKnightMenuGuideOverlay>(GetOwningPlayer(), UKnightMenuGuideOverlay::StaticClass());
	if (!GuideOverlay) return;
	// Above the menu (settings use 50), below nothing else the menu opens while the guide runs.
	GuideOverlay->AddToViewport(60);
	GuideSkipHeld = -1.f;
	UE_LOG(Logknight, Log, TEXT("Operation map guide started (first launch on this slot)."));
	SetGuideStep(EGuideStep::Sortie);
}

void UKnightMainMenuWidget::EndGuide(bool bMarkShown)
{
	if (!IsGuideActive()) return;
	if (bMarkShown)
		if (auto* const Progress = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>() : nullptr)
			Progress->MarkOperationMapGuideShown();
	if (GuideOverlay) GuideOverlay->RemoveFromParent();
	GuideOverlay = nullptr;
	GuideStep = EGuideStep::None;
	GuideSkipHeld = -1.f;
	if (Map_Stages) Map_Stages->SetGuideLock(false);
	UE_LOG(Logknight, Log, TEXT("Operation map guide ended (marked=%d)."), bMarkShown ? 1 : 0);
}

void UKnightMainMenuWidget::SetGuideStep(EGuideStep Step)
{
	if (Step == GuideStep) return;
	GuideStep = Step;
	if (Map_Stages) Map_Stages->SetGuideLock(Step == EGuideStep::Region);
	// Keyboard and gamepad start on the target, so the confirm button works without hunting for it.
	if (Step == EGuideStep::Sortie && Button_Stage) Button_Stage->SetUserFocus(GetOwningPlayer());
	if (Step == EGuideStep::Region && Map_Stages) Map_Stages->FocusStage(KnightProgressionIds::TutorialStage);
	if (Step == EGuideStep::Launch && QuestWidget && QuestWidget->GetFocusButton()) QuestWidget->GetFocusButton()->SetUserFocus(GetOwningPlayer());
}

bool UKnightMainMenuWidget::HandleGuideKeyDown(const FKeyEvent& KeyEvent)
{
	const FKey Key = KeyEvent.GetKey();
	if (Key == EKeys::Escape)
	{
		if (!KeyEvent.IsRepeat()) EndGuide(true);
		return true;
	}
	if (Key == EKeys::Gamepad_FaceButton_Right)
	{
		if (!KeyEvent.IsRepeat() && GuideSkipHeld < 0.f) GuideSkipHeld = 0.f;
		return true;
	}
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		if (KeyEvent.IsRepeat()) return true;
		switch (GuideStep)
		{
		case EGuideStep::Sortie:
			if (CurrentPage == EKnightMainMenuPage::Home && !IsOperationMapTransitionActive()) HandleStageClicked();
			return true;
		case EGuideStep::Region:
			if (CurrentPage == EKnightMainMenuPage::Stage && !IsOperationMapTransitionActive()) SelectStage(KnightProgressionIds::TutorialStage);
			return true;
		case EGuideStep::Launch:
			// The launch button itself takes the confirm, so the quest panel's own checks still run.
			if (UWidget* const Launch = QuestWidget ? QuestWidget->GetFocusButton() : nullptr)
			{
				if (!Launch->HasUserFocus(GetOwningPlayer())) Launch->SetUserFocus(GetOwningPlayer());
				return false;
			}
			return true;
		default:
			return true;
		}
	}
	// Everything else (navigation, shortcuts, other pages) waits until the guide is done or skipped.
	return true;
}

#undef LOCTEXT_NAMESPACE
