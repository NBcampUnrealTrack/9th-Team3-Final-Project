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
#include "Progression/knightSaveSubsystem.h"
#include "Components/PanelWidget.h"
#include "Components/VerticalBoxSlot.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
	/** 종료 전에 진행 중인 저장을 기다리는 최대 시간(초). 바뀔 수 있는 값. */
	constexpr float QuitSaveWaitSeconds = 3.f;
}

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
	EnsureQuitButton();
	if (Btn_Quit) Btn_Quit->OnClicked().AddUObject(this, &ThisClass::HandleQuitClicked);
}

void UknightPauseMenu::EnsureQuitButton()
{
	UPanelWidget* const Panel = Btn_Quit || !Btn_Abandon ? nullptr : Btn_Abandon->GetParent();
	if (!Panel) return;
	// WBP를 고치지 않아도 되게, 포기 버튼과 같은 버튼 클래스·스타일로 바로 아래에 끼운다.
	Btn_Quit = WidgetTree->ConstructWidget<UknightButtonBase>(Btn_Abandon->GetClass(), TEXT("Btn_Quit"));
	if (!Btn_Quit) return;
	if (const UCommonButtonStyle* const Style = Btn_Abandon->GetStyle()) Btn_Quit->SetStyle(Style->GetClass());
	Btn_Quit->SetButtonText(NSLOCTEXT("knightUI", "PauseQuit", "게임 종료"));
	UPanelSlot* const NewSlot = Panel->InsertChildAt(Panel->GetChildIndex(Btn_Abandon) + 1, Btn_Quit);
	const UVerticalBoxSlot* const From = Cast<UVerticalBoxSlot>(Btn_Abandon->Slot);
	if (UVerticalBoxSlot* const To = Cast<UVerticalBoxSlot>(NewSlot); To && From)
	{
		To->SetPadding(From->GetPadding());
		To->SetHorizontalAlignment(From->GetHorizontalAlignment());
		To->SetVerticalAlignment(From->GetVerticalAlignment());
		To->SetSize(From->GetSize());
	}
}

void UknightPauseMenu::HandleQuitClicked()
{
	if (bSettingsOpen || !IsActivated() || QuitTicker.IsValid()) return;
	FknightConfirmRequest Request;
	Request.Title = NSLOCTEXT("knightUI", "PauseQuitTitle", "게임 종료");
	Request.Message = NSLOCTEXT("knightUI", "PauseQuitMessage", "진행 중인 레이드는 기록되지 않습니다.\n게임을 종료하시겠습니까?");
	Request.ConfirmText = NSLOCTEXT("knightUI", "PauseQuitConfirm", "종료");
	UknightConfirmModal::Show(GetOwningPlayer(), Request, FknightConfirmResultDelegate::CreateUObject(this, &ThisClass::HandleQuitAnswered));
}

void UknightPauseMenu::HandleQuitAnswered(EknightConfirmResult Result)
{
	if (Result != EknightConfirmResult::Confirmed)
	{
		ReturnFocus = Btn_Quit;
		if (Btn_Quit) Btn_Quit->SetFocus();
		return;
	}
	SetIsEnabled(false);
	QuitWaitTime = 0.f;
	// 게임이 멈춰 있어도 도는 코어 티커로, 저장이 끝나기를 기다렸다가 종료한다.
	QuitTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) { return TickQuit(DeltaTime); }));
}

bool UknightPauseMenu::TickQuit(float DeltaTime)
{
	QuitWaitTime += DeltaTime;
	const UGameInstance* const GameInstance = GetGameInstance();
	const UknightSaveSubsystem* const Saves = GameInstance ? GameInstance->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (Saves && Saves->IsSaveInFlight() && QuitWaitTime < QuitSaveWaitSeconds) return true;
	QuitTicker.Reset();
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
	return false;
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
	if (QuitTicker.IsValid())
	{
		FTSTicker::RemoveTicker(QuitTicker);
		QuitTicker.Reset();
	}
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
