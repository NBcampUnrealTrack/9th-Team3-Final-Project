#include "Foundation/knightHUD.h"

#include "CommonActivatableWidget.h"
#include "Engine/LocalPlayer.h"
#include "Foundation/knightPrimaryGameLayout.h"
#include "Foundation/knightPilotVoice.h"
#include "Foundation/knightUISettings.h"
#include "Foundation/knightUISubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "HUD/knightHUDFinishBanner.h"
#include "HUD/knightHUDLockOnMarker.h"
#include "HUD/knightHUDMessageLog.h"
#include "HUD/knightHUDUltimatePrompt.h"
#include "Monster/knightMonsterDefinition.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidGameMode.h"
#include "Tutorial/KnightTutorialGameMode.h"
#include "Engine/GameInstance.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightPauseMenu.h"
#include "Screens/knightRaidResultScreen.h"
#include "Screens/knightTutorialDefeatScreen.h"
#include "ViewModels/knightVM_Raid.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "knightPlayerController.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "knightUI.h"
#include "knightUIGameplayTags.h"

#define LOCTEXT_NAMESPACE "knightHUD"

namespace knightHUDResult
{
	/** HUD 레이아웃(WBP_KnightHUDLayout)에서 처치 연출 중에도 남기는 아래 대화창 이름. */
	const FName MessageLogName(TEXT("MessageLog"));
	/** 판독 창은 결과 화면(UI.Layer.Menu, 레이아웃은 플레이어 화면 1000)보다 위에 올린다. */
	constexpr int32 BannerZOrder = 1100;
}

AknightHUD::AknightHUD()
{
	RaidSuccessLine = LOCTEXT("RaidSuccessLine", "생명 반응 소실, 토벌 완료입니다.");
	KnightDestroyedLine = LOCTEXT("KnightDestroyedLine", "기체 손상 한계, 작전을 중단합니다.");
	TimeUpLine = LOCTEXT("TimeUpLine", "제한 시간 초과, 기지로 귀환합니다.");
}

void AknightHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* const PC = GetOwningPlayerController();
	const ULocalPlayer* const LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	if (!UI || !UI->GetOrCreateLayout(PC))
	{
		UE_LOG(LogknightUI, Warning, TEXT("%s: no UI layout; the HUD is not shown."), *GetName());
		return;
	}

	if (UClass* const LayoutClass = HUDLayoutClass.LoadSynchronous())
	{
		HUDLayout = UI->PushWidgetToLayer(knightUIGameplayTags::UI_Layer_Game, LayoutClass);
	}
	if (GetWorld()->GetAuthGameMode<AknightRaidGameMode>())
	{
		UltimatePrompt = CreateWidget<UknightHUDUltimatePrompt>(PC);
		if (UltimatePrompt)
		{
			UltimatePrompt->SetMessageLog(FindMessageLog());
			UltimatePrompt->AddToPlayerScreen(1001);
		}
	}

	if (AknightPlayerController* const KnightPC = Cast<AknightPlayerController>(PC))
	{
		KnightPC->PauseMenuRequestHandler.BindUObject(this, &ThisClass::TogglePauseMenu);
	}

	if (UknightVM_Raid* const VM = UI->GetRaidViewModel())
	{
		RaidViewModel = VM;
		VM->AddFieldValueChangedDelegate(UknightVM_Raid::FFieldNotificationClassDescriptor::Phase,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleRaidViewModelChanged));
	}

	if (AknightRaidGameState* const RaidState = GetWorld() ? GetWorld()->GetGameState<AknightRaidGameState>() : nullptr)
	{
		FinishStageHandle = RaidState->OnFinishStageChanged.AddUObject(this, &ThisClass::HandleFinishStageChanged);
		IntroHandle = RaidState->OnIntroChanged.AddUObject(this, &ThisClass::HandleIntroChanged);
		HandleIntroChanged(RaidState->IsIntroPlaying());
	}
	if (auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
	{
		Tutorial->OnEntranceChanged.AddUObject(this, &ThisClass::HandleIntroChanged);
		Tutorial->OnPlayerDefeated.AddUObject(this, &ThisClass::OpenTutorialDefeat);
		HandleIntroChanged(Tutorial->IsTutorialEntrancePlaying());
	}

	// 처음 죽거나 Esc를 누를 때 그 자리에서 읽느라 멈추지 않게, 로딩 화면이 떠 있는 지금 미리 읽어 둔다.
	const UknightUISettings* const Settings = GetDefault<UknightUISettings>();
	const bool bTutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() != nullptr;
	for (UClass* const ScreenClass : { static_cast<UClass*>(Settings->RaidResultScreenClass.LoadSynchronous()),
		static_cast<UClass*>(Settings->PauseMenuClass.LoadSynchronous()),
		bTutorial ? static_cast<UClass*>(Settings->TutorialDefeatScreenClass.LoadSynchronous()) : nullptr })
	{
		if (ScreenClass)
		{
			PreloadedScreenClasses.Add(ScreenClass);
		}
	}
	// 뷰포트 크기가 잡힌 다음 프레임에 한다. 이때는 아직 로딩 화면이 떠 있다.
	GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::WarmUpFonts);
}

void AknightHUD::WarmUpFonts()
{
	// 글꼴의 굵기(Bold 등)는 처음 그려질 때 읽히고, 그 순간 화면의 글자 전체를 다시 계산해 한 프레임이 크게 멈춘다
	// (판독 창의 "임무 실패" Bold, 설정 창의 Regular·Light). 로딩 화면이 떠 있는 지금 모든 굵기를 한 번씩 재서 미리 읽어 둔다.
	// 측정 글자에 한글·영문·숫자·한자를 넣어 대체 글꼴(중국어 등)까지 같이 읽힌다.
	const UFont* const Font = LoadObject<UFont>(nullptr, TEXT("/Game/Knight/UI/Style/Fonts/F_Knight_PlexKR.F_Knight_PlexKR"));
	const FCompositeFont* const Composite = Font ? Font->GetCompositeFont() : nullptr;
	if (!Composite || !FSlateApplication::IsInitialized()) return;
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FString Sample = TEXT("가나다 ABC 0123 中文");
	const double StartSeconds = FPlatformTime::Seconds();
	int32 Count = 0;
	for (const FTypefaceEntry& Entry : Composite->DefaultTypeface.Fonts)
	{
		Measure->Measure(Sample, FSlateFontInfo(Font, 16, Entry.Name));
		++Count;
	}
	UE_LOG(LogknightUI, Log, TEXT("Warmed up %d font typefaces in %.0f ms."), Count, (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
}

void AknightHUD::HandleRaidViewModelChanged(UObject* InViewModel, UE::FieldNotification::FFieldId FieldId)
{
	const UknightVM_Raid* const VM = RaidViewModel.Get();
	const EknightRaidPhase Phase = VM ? VM->GetPhase() : EknightRaidPhase::None;
	if (Phase != EknightRaidPhase::Success && Phase != EknightRaidPhase::Failed)
	{
		return;
	}
	// 전투가 끝났다. 대화창에 남은 전투 대사를 지우고 종료 대사만 받는다(처치 연출이 있으면 Slow에서 이미 했다).
	if (UknightHUDMessageLog* const Log = FindMessageLog())
	{
		Log->BeginFinish();
	}
	// 처치 연출 중이면 결과 화면은 연출이 끝날 때(Done) 연다.
	const AknightRaidGameState* const RaidState = GetWorld() ? GetWorld()->GetGameState<AknightRaidGameState>() : nullptr;
	if (RaidState && RaidState->IsFinishPresentationPlaying())
	{
		return;
	}
	// Abandoning travels back in the same frame; the menu shows that result instead.
	const UGameInstance* const GameInstance = GetGameInstance();
	const UknightRaidSubsystem* const RaidSubsystem = GameInstance ? GameInstance->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	FknightRaidResult Result;
	const bool bHasResult = RaidSubsystem && RaidSubsystem->GetLastResult(Result);
	if (bHasResult && Result.FailReason == EknightRaidFailReason::Abandoned)
	{
		return;
	}
	if (Phase == EknightRaidPhase::Failed && !FinishBanner && !FailBannerTicker.IsValid() && FailBannerHoldTime > 0.f)
	{
		// 실패: 빨간 판독 창을 먼저 혼자 보여 주고 결과 화면을 연다. 귀환 타이머는 지금부터 돈다.
		FailWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : -1.0;
		ShowFinishBanner(true, bHasResult ? Result.FailReason : EknightRaidFailReason::KnightDestroyed);
		FailBannerTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			FailBannerTicker.Reset();
			OpenRaidResult();
			return false;
		}), FailBannerHoldTime);
		return;
	}
	// Execution victories can open the result directly, without a finish banner.
	if (Phase == EknightRaidPhase::Success || bHasResult)
	{
		AnnounceRaidResult(Phase == EknightRaidPhase::Success ? EknightRaidFailReason::None : Result.FailReason);
	}
	OpenRaidResult();
}

void AknightHUD::OpenTutorialDefeat()
{
	if (UCommonActivatableWidget* const Open = TutorialDefeat.Get(); Open && Open->IsActivated()) return;
	APlayerController* const PC = GetOwningPlayerController();
	const ULocalPlayer* const LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightPrimaryGameLayout* const Layout = UI ? UI->GetLayout() : nullptr;
	UCommonActivatableWidgetContainerBase* const MenuLayer = Layout ? Layout->GetLayer(knightUIGameplayTags::UI_Layer_Menu) : nullptr;
	UClass* const ScreenClass = GetDefault<UknightUISettings>()->TutorialDefeatScreenClass.LoadSynchronous();
	if (!ScreenClass || !MenuLayer)
	{
		UE_LOG(LogknightUI, Error, TEXT("Tutorial defeat screen not opened: no TutorialDefeatScreenClass in Knight UI settings or no menu layer."));
		return;
	}
	if (UCommonActivatableWidget* const Menu = PauseMenu.Get()) Menu->DeactivateWidget();
	// 창이 자기 등장(검은 막·블러)을 맡는다. 레이어의 페이드가 겹치면 멈춘 동안 진행되지 않을 수 있다.
	const float MenuTransitionDuration = MenuLayer->GetTransitionDuration();
	MenuLayer->SetTransitionDuration(0.f);
	TutorialDefeat = MenuLayer->AddWidget(ScreenClass);
	MenuLayer->SetTransitionDuration(MenuTransitionDuration);
}

void AknightHUD::OpenRaidResult()
{
	if (UCommonActivatableWidget* const Open = RaidResult.Get(); Open && Open->IsActivated())
	{
		return;
	}
	APlayerController* const PC = GetOwningPlayerController();
	const ULocalPlayer* const LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	UknightPrimaryGameLayout* const Layout = UI ? UI->GetLayout() : nullptr;
	UCommonActivatableWidgetContainerBase* const MenuLayer = Layout ? Layout->GetLayer(knightUIGameplayTags::UI_Layer_Menu) : nullptr;
	if (!MenuLayer)
	{
		return;
	}
	if (UClass* const ScreenClass = GetDefault<UknightUISettings>()->RaidResultScreenClass.LoadSynchronous())
	{
		if (GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>())
		{
			const auto* State = GetWorld()->GetGameState<AknightRaidGameState>();
			if (!State || State->GetRaidPhase() != EknightRaidPhase::Success || State->IsFinishPresentationPlaying()) return;
			RestoreHUDAfterFinish();
			if (!FinishBanner) ShowFinishBanner(false);
		}
		// 첫 사망 때 멈춤을 확인하려고 여는 데 걸린 시간을 남긴다.
		const double StartSeconds = FPlatformTime::Seconds();
		// The result owns its entrance. A second fade on the CommonUI stack would stay
		// visible after skipping the report's reveal and would block early pointer input.
		const float MenuTransitionDuration = MenuLayer->GetTransitionDuration();
		MenuLayer->SetTransitionDuration(0.f);
		if (UCommonActivatableWidget* const Menu = PauseMenu.Get())
		{
			Menu->DeactivateWidget();
		}
		RaidResult = MenuLayer->AddWidget(ScreenClass);
		MenuLayer->SetTransitionDuration(MenuTransitionDuration);
		UE_LOG(LogknightUI, Log, TEXT("Raid result screen opened in %.0f ms."), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
		if (UCommonActivatableWidget* const Screen = RaidResult.Get())
		{
			if (UknightRaidResultScreen* const ResultScreen = Cast<UknightRaidResultScreen>(Screen))
			{
				ResultScreen->SetFinishBanner(FinishBanner.Get());
				if (FailWorldTime >= 0.0)
				{
					ResultScreen->SetReturnStartTime(FailWorldTime);
				}
			}
			// 판독 창은 결과 화면의 제목으로 남았다가 같이 닫힌다.
			Screen->OnDeactivated().AddUObject(this, &ThisClass::RemoveFinishBanner);
		}
	}
	else
	{
		UE_LOG(LogknightUI, Error, TEXT("Knight UI settings have no RaidResultScreenClass."));
	}
}

void AknightHUD::HandleFinishStageChanged(EknightRaidFinishStage Stage)
{
	switch (Stage)
	{
	case EknightRaidFinishStage::Slow:
		// 슬로모션 컷과 쓰러지는 장면은 화면만 보이게 한다(대화창만 남기고, 그 안의 전투 대사는 지운다).
		if (UknightHUDMessageLog* const Log = FindMessageLog())
		{
			Log->BeginFinish();
		}
		HideHUDForFinish();
		break;
	case EknightRaidFinishStage::Banner:
		ShowFinishBanner(false);
		break;
	case EknightRaidFinishStage::Done:
		// 판독 창은 지우지 않는다. 결과 화면이 열리면 위로 올라가 제목이 된다.
		if (!GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>()) RestoreHUDAfterFinish();
		// Tutorial settlement commits after the death sequence; Success opens its report.
		if (!GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>()) OpenRaidResult();
		break;
	default:
		break;
	}
}

void AknightHUD::ShowFinishBanner(bool bFailure, EknightRaidFailReason FailReason)
{
	APlayerController* const PC = GetOwningPlayerController();
	const AknightRaidGameState* const RaidState = GetWorld() ? GetWorld()->GetGameState<AknightRaidGameState>() : nullptr;
	if (!PC || FinishBanner)
	{
		return;
	}
	const UknightRaidDefinition* const Raid = RaidState ? RaidState->GetRaidDefinition() : nullptr;
	const auto* Tutorial = GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>();
	const UknightMonsterDefinition* const Target = Tutorial ? Tutorial->GetTrainerDefinition() : (Raid ? Raid->TargetMonster.Get() : nullptr);
	const FText FailStatus = FailReason == EknightRaidFailReason::TimeUp ? LOCTEXT("TimeUpStatus", "TIME OVER") : LOCTEXT("KnightDownStatus", "KNIGHT DOWN");
	// 시간은 레이드가 끝날 때 확정해 기록한 값(결과 화면·저장과 같은 값)을 쓴다. 기록이 없을 때만 시계를 읽는다.
	const UknightRaidSubsystem* const RaidSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr;
	FknightRaidResult Result;
	const float ClearTime = !Tutorial && RaidSubsystem && RaidSubsystem->GetLastResult(Result) ? Result.ElapsedTime
		: RaidState ? RaidState->GetElapsedRaidTime() : 0.f;
	FinishBanner = CreateWidget<UknightHUDFinishBanner>(PC, UknightHUDFinishBanner::StaticClass());
	if (FinishBanner)
	{
		const float SuccessHold = Tutorial ? Tutorial->GetFinishSettings().BannerTime : (Raid ? Raid->FinishPresentation.BannerTime : 3.5f);
		FinishBanner->Setup(Target ? Target->DisplayName : FText::GetEmpty(), ClearTime,
			bFailure ? FailBannerHoldTime : SuccessHold, bFailure, FailStatus,
			Tutorial ? LOCTEXT("TutorialHuntComplete", "토벌 완료") : FText::GetEmpty());
		FinishBanner->AddToPlayerScreen(knightHUDResult::BannerZOrder);
	}

	AnnounceRaidResult(bFailure ? FailReason : EknightRaidFailReason::None);
}

void AknightHUD::AnnounceRaidResult(EknightRaidFailReason Reason)
{
	if (bRaidResultAnnounced || Reason == EknightRaidFailReason::Abandoned)
	{
		return;
	}
	const UknightUISettings* const Settings = GetDefault<UknightUISettings>();
	const FText* Line = nullptr;
	const TSoftObjectPtr<USoundBase>* Voice = nullptr;
	switch (Reason)
	{
	case EknightRaidFailReason::None:
		Line = &RaidSuccessLine;
		Voice = &Settings->RaidSuccessVoice;
		break;
	case EknightRaidFailReason::KnightDestroyed:
		Line = &KnightDestroyedLine;
		Voice = &Settings->RaidDestroyedVoice;
		break;
	case EknightRaidFailReason::TimeUp:
		Line = &TimeUpLine;
		Voice = &Settings->RaidTimeUpVoice;
		break;
	default:
		return;
	}
	bRaidResultAnnounced = true;
	UknightPilotVoice::PlayInWorld(GetWorld(), *Voice, true);
	if (UknightHUDMessageLog* const Log = FindMessageLog(); Log && !Line->IsEmpty())
	{
		Log->AddFinishLine(*Line, false);
	}
}

UknightHUDMessageLog* AknightHUD::FindMessageLog() const
{
	const UUserWidget* const Layout = HUDLayout.Get();
	return Layout ? Cast<UknightHUDMessageLog>(Layout->GetWidgetFromName(knightHUDResult::MessageLogName)) : nullptr;
}

void AknightHUD::HideHUDForFinish()
{
	UCommonActivatableWidget* const Layout = HUDLayout.Get();
	UPanelWidget* const Root = Layout ? Cast<UPanelWidget>(Layout->GetRootWidget()) : nullptr;
	if (!Root || bHiddenForFinish)
	{
		return;
	}
	bHiddenForFinish = true;
	for (UWidget* const Child : Root->GetAllChildren())
	{
		if (Child && Child->GetFName() != knightHUDResult::MessageLogName && Child->GetVisibility() != ESlateVisibility::Collapsed)
		{
			HiddenForFinish.Emplace(Child, Child->GetVisibility());
			Child->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void AknightHUD::RestoreHUDAfterFinish()
{
	for (const TPair<TWeakObjectPtr<UWidget>, ESlateVisibility>& Entry : HiddenForFinish)
	{
		if (UWidget* const Child = Entry.Key.Get())
		{
			Child->SetVisibility(Entry.Value);
		}
	}
	HiddenForFinish.Reset();
	bHiddenForFinish = false;
	// 숨길 때 저장한 가시성을 그대로 되돌리면, 그 사이 스스로 꺼진 위젯(보스가 죽어 풀린 락온 표시)이 다시 켜진다.
	// 락온 표시는 지금 락온 상태로 다시 정하게 한다.
	if (const UUserWidget* const Layout = HUDLayout.Get(); Layout && Layout->WidgetTree)
	{
		Layout->WidgetTree->ForEachWidget([](UWidget* Widget)
		{
			if (UknightHUDLockOnMarker* const Marker = Cast<UknightHUDLockOnMarker>(Widget))
			{
				Marker->RefreshLockState();
			}
		});
	}
}

void AknightHUD::StopFailBannerTicker()
{
	if (FailBannerTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FailBannerTicker);
		FailBannerTicker.Reset();
	}
}

void AknightHUD::RemoveFinishBanner()
{
	if (FinishBanner)
	{
		FinishBanner->RemoveFromParent();
		FinishBanner = nullptr;
	}
}

void AknightHUD::TogglePauseMenu()
{
	if (AknightRaidGameMode* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr)
		if (Raid->IsBossEntranceBlocking()) return;
	APlayerController* const PC = GetOwningPlayerController();
	const ULocalPlayer* const LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	UknightUISubsystem* const UI = LocalPlayer ? LocalPlayer->GetSubsystem<UknightUISubsystem>() : nullptr;
	const UknightPrimaryGameLayout* const Layout = UI ? UI->GetLayout() : nullptr;
	if (!Layout)
	{
		return;
	}

	// A confirm modal answers its own Esc. This only runs when focus left it, and must not close the menu beneath.
	const UCommonActivatableWidgetContainerBase* const ModalLayer = Layout->GetLayer(knightUIGameplayTags::UI_Layer_Modal);
	if (ModalLayer && ModalLayer->GetActiveWidget())
	{
		return;
	}

	if (UknightPauseMenu* const OpenMenu = Cast<UknightPauseMenu>(PauseMenu.Get()); OpenMenu && OpenMenu->IsActivated())
	{
		OpenMenu->Resume();
		return;
	}
	if (!UknightPauseMenu::CanOpen(GetWorld()))
	{
		return;
	}
	if (UClass* const MenuClass = GetDefault<UknightUISettings>()->PauseMenuClass.LoadSynchronous())
	{
		PauseMenu = UI->PushWidgetToLayer(knightUIGameplayTags::UI_Layer_Menu, MenuClass);
	}
	else
	{
		UE_LOG(LogknightUI, Error, TEXT("Knight UI settings have no PauseMenuClass."));
	}
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs GknightUITogglePauseCommand(
	TEXT("knight.UI.TogglePause"),
	TEXT("Same as pressing Esc in gameplay: opens or closes the pause menu."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AknightPlayerController* const PC = Cast<AknightPlayerController>(World ? World->GetFirstPlayerController() : nullptr))
		{
			PC->PauseMenuRequestHandler.ExecuteIfBound();
		}
	}));
#endif

void AknightHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UltimatePrompt) UltimatePrompt->RemoveFromParent();
	if (auto* Tutorial = GetWorld() ? GetWorld()->GetAuthGameMode<AKnightTutorialGameMode>() : nullptr)
	{
		Tutorial->OnEntranceChanged.RemoveAll(this);
		Tutorial->OnPlayerDefeated.RemoveAll(this);
	}
	if (AknightRaidGameState* State = GetWorld() ? GetWorld()->GetGameState<AknightRaidGameState>() : nullptr) State->OnIntroChanged.Remove(IntroHandle);
	HandleIntroChanged(false);
	if (AknightPlayerController* const KnightPC = Cast<AknightPlayerController>(GetOwningPlayerController()))
	{
		KnightPC->PauseMenuRequestHandler.Unbind();
	}
	if (UknightVM_Raid* const VM = RaidViewModel.Get())
	{
		VM->RemoveAllFieldValueChangedDelegates(this);
	}
	RaidViewModel.Reset();
	if (AknightRaidGameState* const RaidState = GetWorld() ? GetWorld()->GetGameState<AknightRaidGameState>() : nullptr)
	{
		RaidState->OnFinishStageChanged.Remove(FinishStageHandle);
	}
	FinishStageHandle.Reset();
	StopFailBannerTicker();
	RemoveFinishBanner();
	RestoreHUDAfterFinish();
	if (UCommonActivatableWidget* const Screen = RaidResult.Get())
	{
		Screen->DeactivateWidget();
	}
	RaidResult.Reset();
	if (UCommonActivatableWidget* const Menu = PauseMenu.Get())
	{
		Menu->DeactivateWidget();
	}
	PauseMenu.Reset();
	if (UCommonActivatableWidget* const Widget = HUDLayout.Get())
	{
		Widget->DeactivateWidget();
	}
	HUDLayout.Reset();
	Super::EndPlay(EndPlayReason);
}

#undef LOCTEXT_NAMESPACE

void AknightHUD::HandleIntroChanged(bool bPlaying)
{
	if (bPlaying == bHiddenForIntro) return;
	bHiddenForIntro = bPlaying;
	if (UCommonActivatableWidget* Layout = HUDLayout.Get())
	{
		if (bPlaying) { BeforeIntroVisibility = Layout->GetVisibility(); Layout->SetVisibility(ESlateVisibility::Collapsed); }
		else Layout->SetVisibility(BeforeIntroVisibility);
	}
}
