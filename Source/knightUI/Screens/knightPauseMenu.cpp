#include "Screens/knightPauseMenu.h"
#include "Input/KnightMenuHints.h"

#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Raid/knightRaidGameMode.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Screens/knightConfirmModal.h"
#include "Widgets/knightButtonBase.h"
#include "knightPlayerController.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Engine/GameInstance.h"
#include "Blueprint/WidgetTree.h"
#include "Settings/KnightSettingsWidget.h"

UknightPauseMenu::UknightPauseMenu(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputMode = EknightWidgetInputMode::Menu;
}

bool UknightPauseMenu::CanOpen(const UWorld* World)
{
	if (const auto* Tutorial = World ? World->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr; Tutorial && Tutorial->IsPracticeInputBlocked()) return false;
	if (const AknightRaidGameMode* Raid = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr)
		if (Raid->IsBossEntranceBlocking()) return false;
	const AknightRaidGameState* const RaidState = World ? World->GetGameState<AknightRaidGameState>() : nullptr;
	if (!RaidState)
	{
		// Test maps without a raid still get the menu (Abandon is locked there).
		return World != nullptr;
	}
	const EknightRaidPhase Phase = RaidState->GetRaidPhase();
	return Phase != EknightRaidPhase::Success && Phase != EknightRaidPhase::Failed && Phase != EknightRaidPhase::Returning;
}

void UknightPauseMenu::Resume()
{
	// The active CommonUI menu still owns the pause while settings owns the visible UI.
	// Reject stale button actions and HUD/controller shortcuts during that suspension.
	if (bSettingsOpen) return;
	DeactivateWidget();
}

void UknightPauseMenu::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	KnightMenuHints::ReplaceLabel(*this, TEXT("Txt_Hint"), {{{KnightMenuHints::Pause}, NSLOCTEXT("knightUI","ResumeHint","계속하기")}});
	Btn_Resume->OnClicked().AddUObject(this, &ThisClass::Resume);
	Btn_Settings->OnClicked().AddUObject(this, &ThisClass::HandleSettingsClicked);
	Btn_Abandon->OnClicked().AddUObject(this, &ThisClass::HandleAbandonClicked);
}

void UknightPauseMenu::NativeOnActivated()
{
	Super::NativeOnActivated();
	bSettingsOpen = false;
	ReturnFocus.Reset();
	SetIsEnabled(true);
	SetVisibility(ESlateVisibility::Visible);

	APlayerController* const PC = GetOwningPlayer();
	if (AknightPlayerController* const KnightPC = Cast<AknightPlayerController>(PC))
	{
		KnightPC->CancelKnockdownPresentation();
	}
	bPausedGame = PC && !UGameplayStatics::IsGamePaused(this) && PC->SetPause(true);
	RefreshAbandonLock();
	Btn_Resume->SetFocus();

	// Fade in. FTSTicker keeps running while the game is paused.
	StopIntro();
	IntroTime = 0.f;
	SetRenderOpacity(IntroDuration > 0.f ? 0.f : 1.f);
	if (IntroDuration > 0.f)
	{
		IntroTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickIntro));
	}
}

void UknightPauseMenu::NativeOnDeactivated()
{
	StopIntro();
	if (bSettingsOpen && WidgetTree && WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget->SetVisibility(ContentVisibilityBeforeSettings);
	}
	SetRenderOpacity(1.f);
	if (AknightPlayerController* const PC = Cast<AknightPlayerController>(GetOwningPlayer()))
	{
		PC->OnSettingsClosed.Remove(SettingsClosedHandle);
	}
	SettingsClosedHandle.Reset();
	bSettingsOpen = false;
	if (bPausedGame)
	{
		if (APlayerController* const PC = GetOwningPlayer())
		{
			PC->SetPause(false);
		}
		bPausedGame = false;
	}
	Super::NativeOnDeactivated();
}

void UknightPauseMenu::NativeDestruct()
{
	StopIntro();
	if (AknightPlayerController* const PC = Cast<AknightPlayerController>(GetOwningPlayer()))
	{
		PC->OnSettingsClosed.Remove(SettingsClosedHandle);
	}
	SettingsClosedHandle.Reset();
	Super::NativeDestruct();
}

UWidget* UknightPauseMenu::NativeGetDesiredFocusTarget() const
{
	if (bSettingsOpen)
	{
		const auto* PC = Cast<AknightPlayerController>(GetOwningPlayer());
		return PC ? PC->GetOpenSettingsWidget() : nullptr;
	}
	return ReturnFocus.IsValid() ? ReturnFocus.Get() : Btn_Resume.Get();
}

FReply UknightPauseMenu::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (bSettingsOpen) return FReply::Handled();
	// Caught here rather than by the controller's Esc binding, which only sees Esc when no widget handles it.
	if (KnightMenuHints::Pause.Matches(InKeyEvent.GetKey()) || InKeyEvent.GetKey() == KnightMenuHints::Back.Gamepad)
	{
		if (InKeyEvent.IsRepeat()) return FReply::Handled();
		if (ResumeSound)
		{
			UGameplayStatics::PlaySound2D(this, ResumeSound);
		}
		Resume();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UknightPauseMenu::NativeOnHandleBackAction()
{
	// CommonUI back actions must not deactivate the hidden pause owner either.
	return bSettingsOpen || Super::NativeOnHandleBackAction();
}

void UknightPauseMenu::HandleSettingsClicked()
{
	AknightPlayerController* const PC = Cast<AknightPlayerController>(GetOwningPlayer());
	if (!PC || !IsActivated() || bSettingsOpen)
	{
		return;
	}
	SettingsClosedHandle = PC->OnSettingsClosed.AddUObject(this, &ThisClass::HandleSettingsClosed);
	bSettingsOpen = true;
	StopIntro();
	// Hide the ENTIRE designer tree, including its dimmer, before attaching settings.
	// Keep the empty activatable shell in CommonUI's input tree: collapsing/disabling the shell
	// makes the router select the gameplay HUD next tick and steal settings' focus/cursor.
	ContentVisibilityBeforeSettings = WidgetTree->RootWidget->GetVisibility();
	WidgetTree->RootWidget->SetVisibility(ESlateVisibility::Collapsed);
	SetRenderOpacity(0.f);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (!PC->OpenSettingsFromMenu()) HandleSettingsClosed();
}

void UknightPauseMenu::HandleSettingsClosed()
{
	if (AknightPlayerController* const PC = Cast<AknightPlayerController>(GetOwningPlayer()))
	{
		PC->OnSettingsClosed.Remove(SettingsClosedHandle);
	}
	SettingsClosedHandle.Reset();
	if (!bSettingsOpen || !IsActivated()) return;
	bSettingsOpen = false;
	ReturnFocus = Btn_Settings;
	WidgetTree->RootWidget->SetVisibility(ContentVisibilityBeforeSettings);
	SetRenderOpacity(1.f);
	SetIsEnabled(true);
	SetVisibility(ESlateVisibility::Visible);
	if (APlayerController* const PC = GetOwningPlayer())
	{
		FInputModeGameAndUI Mode;
		Mode.SetWidgetToFocus(Btn_Settings->TakeWidget());
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = true;
	}
	Btn_Settings->SetFocus();
}

void UknightPauseMenu::HandleAbandonClicked()
{
	if (bSettingsOpen || !IsActivated()) return;
	FknightConfirmRequest Request;
	Request.Title = NSLOCTEXT("knightUI", "AbandonTitle", "레이드 포기");
	Request.Message = NSLOCTEXT("knightUI", "AbandonMessage", "지금 포기하면 이번 레이드는 실패로 처리됩니다.\n기지로 돌아가시겠습니까?");
	if (const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>(); Flow && Flow->IsInTutorial())
	{
		Request.Title = NSLOCTEXT("knightUI", "LeaveTutorialTitle", "튜토리얼 나가기");
		Request.Message = NSLOCTEXT("knightUI", "LeaveTutorialMessage", "튜토리얼은 미완료 상태로 유지됩니다.\n기지로 돌아가시겠습니까?");
	}
	Request.ConfirmText = NSLOCTEXT("knightUI", "AbandonConfirm", "포기");
	UknightConfirmModal::Show(GetOwningPlayer(), Request, FknightConfirmResultDelegate::CreateUObject(this, &ThisClass::HandleAbandonAnswered));
}

void UknightPauseMenu::HandleAbandonAnswered(EknightConfirmResult Result)
{
	if (Result != EknightConfirmResult::Confirmed)
	{
		ReturnFocus = Btn_Abandon;
		Btn_Abandon->SetFocus();
		return;
	}
	UWorld* const World = GetWorld();
	AknightRaidGameMode* const RaidMode = World ? World->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
	// Unpause first: the raid's return-to-base timers do not run while the game is paused.
	Resume();
	if (RaidMode)
	{
		RaidMode->AbandonRaid();
	}
	else if (auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>(); Flow && Flow->IsInTutorial())
	{
		Flow->RequestOpenMainMenu();
	}
}

void UknightPauseMenu::RefreshAbandonLock()
{
	const UWorld* const World = GetWorld();
	const bool bInRaid = World && World->GetAuthGameMode<AknightRaidGameMode>() && CanOpen(World);
	const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
	const bool bTutorial = Flow && Flow->IsInTutorial() && !Flow->IsTutorialOutcomePending();
	Btn_Abandon->SetLockedWithReason(!bInRaid && !bTutorial, NSLOCTEXT("knightUI", "AbandonLocked", "레이드 중에만 포기할 수 있습니다."));
}

bool UknightPauseMenu::TickIntro(float DeltaTime)
{
	IntroTime += DeltaTime;
	const float Alpha = FMath::Clamp(IntroTime / IntroDuration, 0.f, 1.f);
	SetRenderOpacity(1.f - FMath::Square(1.f - Alpha));
	if (Alpha >= 1.f)
	{
		IntroTicker.Reset();
		return false;
	}
	return true;
}

void UknightPauseMenu::StopIntro()
{
	if (IntroTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(IntroTicker);
		IntroTicker.Reset();
	}
}
