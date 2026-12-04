#include "Cheats/KnightCheatSubsystem.h"

#include "Cheats/KnightCheatOverlayWidget.h"
#include "knightCharacter.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "knightPlayerController.h"
#include "Menu/KnightMenuPlayerController.h"
#include "Menu/UI/KnightMenuWidgetBase.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Raid/knightRaidGameMode.h"

#define LOCTEXT_NAMESPACE "KnightCheats"

class FKnightCheatInputProcessor final : public IInputProcessor
{
public:
	explicit FKnightCheatInputProcessor(UKnightCheatSubsystem* InOwner) : Owner(InOwner) {}
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& Event) override
	{
		return Owner.IsValid() && Owner->HandleGlobalKeyDown(Event);
	}
	virtual const TCHAR* GetDebugName() const override { return TEXT("KnightCheatInput"); }
private:
	TWeakObjectPtr<UKnightCheatSubsystem> Owner;
};

bool UKnightCheatSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return Super::ShouldCreateSubsystem(Outer);
#endif
}

void UKnightCheatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
#if !UE_BUILD_SHIPPING
	Collection.InitializeDependency<UknightSaveSubsystem>();
	Super::Initialize(Collection);
	if (UknightSaveSubsystem* const Saves = GetGameInstance()->GetSubsystem<UknightSaveSubsystem>())
		Saves->OnActiveSlotChanged.AddUniqueDynamic(this, &ThisClass::HandleActiveSlotChanged);
	if (TryRegisterInputProcessor(0.f))
		RegistrationTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &ThisClass::TryRegisterInputProcessor));
#else
	Super::Initialize(Collection);
#endif
}

void UKnightCheatSubsystem::Deinitialize()
{
	CloseOverlay();
	if (UknightSaveSubsystem* const Saves = GetGameInstance()->GetSubsystem<UknightSaveSubsystem>())
		Saves->OnActiveSlotChanged.RemoveDynamic(this, &ThisClass::HandleActiveSlotChanged);
	if (RegistrationTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(RegistrationTicker);
	if (FeedbackTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(FeedbackTicker);
	if (FSlateApplication::IsInitialized() && InputProcessor.IsValid())
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	InputProcessor.Reset();
	Super::Deinitialize();
}

bool UKnightCheatSubsystem::TryRegisterInputProcessor(float)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!FSlateApplication::IsInitialized()) return true;
	InputProcessor = MakeShared<FKnightCheatInputProcessor>(this);
	FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor, 0);
	RegistrationTicker.Reset();
	return false;
#endif
}

void UKnightCheatSubsystem::HandleActiveSlotChanged(const FString&)
{
	bInvulnerable = false;
	CloseOverlay();
}

bool UKnightCheatSubsystem::IsOverlayOpen() const
{
	return Overlay && Overlay->IsInViewport();
}

bool UKnightCheatSubsystem::HandleGlobalKeyDown(const FKeyEvent& Event)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Event.GetKey() == EKeys::Tilde)
	{
		if (!Event.IsRepeat() && !IsOverlayOpen()) OpenOverlay();
		return true;
	}
	return HandleOverlayKey(Event);
#endif
}

bool UKnightCheatSubsystem::HandleOverlayKey(const FKeyEvent& Event)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!IsOverlayOpen()) return false;
	if (Event.GetKey() == EKeys::Tilde) return true;
	if (Event.GetKey() == EKeys::Escape)
	{
		if (!Event.IsRepeat()) CloseOverlay();
		return true;
	}
	if (Event.GetKey() == EKeys::Enter)
	{
		if (!Event.IsRepeat()) SubmitCurrentText();
		return true;
	}
	return false;
#endif
}

void UKnightCheatSubsystem::OpenOverlay()
{
#if UE_BUILD_SHIPPING
	return;
#else
	if (IsOverlayOpen()) return;
	APlayerController* const PC = GetGameInstance() ? GetGameInstance()->GetFirstLocalPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController() || !FSlateApplication::IsInitialized()) return;
	PreviousController = PC;
	PreviousFocus = FSlateApplication::Get().GetUserFocusedWidget(0);
	bCursorBeforeOverlay = PC->bShowMouseCursor;
	Overlay = CreateWidget<UKnightCheatOverlayWidget>(PC, UKnightCheatOverlayWidget::StaticClass());
	if (!Overlay) return;
	Overlay->AddToViewport(10000);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Overlay->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	// The opening key's character event must land before the text field gets focus.
	FocusTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::FocusOverlayNextTick));
#endif
}

bool UKnightCheatSubsystem::FocusOverlayNextTick(float)
{
	FocusTicker.Reset();
	if (IsOverlayOpen()) Overlay->FocusInput();
	return false;
}

void UKnightCheatSubsystem::CloseOverlay()
{
	if (FocusTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(FocusTicker);
	if (FeedbackTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(FeedbackTicker);
	FocusTicker.Reset();
	FeedbackTicker.Reset();
	if (Overlay) Overlay->RemoveFromParent();
	Overlay = nullptr;
	APlayerController* const PC = PreviousController.Get();
	PreviousController.Reset();
	if (!PC || !PC->IsLocalController()) return;
	if (bCursorBeforeOverlay)
	{
		TSharedPtr<SWidget> Focus = PreviousFocus.Pin();
		if (!Focus.IsValid())
			if (AKnightMenuPlayerController* const Menu = Cast<AKnightMenuPlayerController>(PC))
				if (UKnightMenuWidgetBase* const Root = Menu->GetMenuWidget()) Focus = Root->TakeWidget();
		if (Cast<AknightPlayerController>(PC))
		{
			// Raid settings opened from CommonUI use GameAndUI so their close path can resume gameplay.
			FInputModeGameAndUI Mode;
			if (Focus.IsValid()) Mode.SetWidgetToFocus(Focus);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			Mode.SetHideCursorDuringCapture(false);
			PC->SetInputMode(Mode);
		}
		else
		{
			FInputModeUIOnly Mode;
			if (Focus.IsValid()) Mode.SetWidgetToFocus(Focus);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(Mode);
		}
		PC->bShowMouseCursor = true;
	}
	else
	{
		FInputModeGameOnly Mode;
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = false;
	}
	PreviousFocus.Reset();
}

bool UKnightCheatSubsystem::ExecuteCommand(const FString& Command, FText& OutFeedback)
{
#if UE_BUILD_SHIPPING
	OutFeedback = LOCTEXT("UnknownCommand", "알 수 없는 명령입니다.");
	return false;
#else
	FString Lower = Command.ToLower();
	TArray<FString> Words;
	Lower.ParseIntoArrayWS(Words);
	const FString Normalized = FString::Join(Words, TEXT(" "));
	if (Normalized == TEXT("knight.skiptutorial"))
	{
		auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		const bool bAccepted = Flow && Flow->SkipTutorial();
		OutFeedback = bAccepted ? LOCTEXT("TutorialSaving", "튜토리얼 진행 상태 저장 중")
			: LOCTEXT("TutorialSkipRejected", "진행 중인 미완료 튜토리얼에서만 사용할 수 있습니다. 저장 중에는 잠시 기다려 주세요.");
		return bAccepted;
	}
	if (Normalized == TEXT("monsterkill"))
	{
		auto* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
		const bool bKilled = Raid && Raid->CheatKillCurrentBoss();
		OutFeedback = bKilled ? LOCTEXT("MonsterKillDefeated", "레이드 보스를 처치했습니다.")
			: LOCTEXT("MonsterKillUnavailable", "현재 처치할 레이드 보스가 없습니다.");
		return bKilled;
	}
	// stateult 01/02/03: 잔열·잔향·흑관 레이드에서 어려움 최후 궁극기를 실제 경로(상호작용·처형 컷·결과·로비 복귀)로 바로 본다.
	if (Words.Num() == 2 && Words[0] == TEXT("stateult"))
	{
		static const TMap<FString, FName> UltimateQuests = {
			{ TEXT("01"), TEXT("Quest_Janyeol_Hard") },
			{ TEXT("02"), TEXT("Quest_Janhyang_Hard") },
			{ TEXT("03"), TEXT("Quest_Heukgwan_Hard") },
		};
		const FName* const QuestId = UltimateQuests.Find(Words[1]);
		auto* Raid = GetWorld() ? GetWorld()->GetAuthGameMode<AknightRaidGameMode>() : nullptr;
		if (!QuestId)
		{
			OutFeedback = LOCTEXT("UltimateNumber", "stateult 01(잔열) / 02(잔향) / 03(흑관)");
			return false;
		}
		if (!Raid)
		{
			OutFeedback = LOCTEXT("UltimateNoRaid", "레이드에서만 쓸 수 있습니다.");
			return false;
		}
		const bool bStarted = Raid->CheatStartHardUltimate(*QuestId, OutFeedback);
		if (bStarted) OutFeedback = LOCTEXT("UltimateStarted", "어려움 최후 궁극기를 시작합니다.");
		return bStarted;
	}
	// repairkit: 수리 키트 하나를 실제 지급처럼(개수 +1, 획득 이펙트·소리) 준다. 이미 가득이면 개수는 그대로 두고 이펙트·소리만 낸다(연출 확인용).
	if (Normalized == TEXT("repairkit"))
	{
		const APlayerController* const PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		AknightCharacter* const Knight = PC ? Cast<AknightCharacter>(PC->GetPawn()) : nullptr;
		UAbilitySystemComponent* const ASC = Knight ? Knight->GetAbilitySystemComponent() : nullptr;
		if (!ASC || !ASC->HasAttributeSetForAttribute(UknightAttributeSet::GetRepairKitCountAttribute()))
		{
			OutFeedback = LOCTEXT("RepairKitNoKnight", "조종 중인 기체가 없습니다.");
			return false;
		}
		const float Count = ASC->GetNumericAttribute(UknightAttributeSet::GetRepairKitCountAttribute());
		const float Max = ASC->GetNumericAttribute(UknightAttributeSet::GetMaxRepairKitCountAttribute());
		if (Count < Max)
		{
			ASC->SetNumericAttributeBase(UknightAttributeSet::GetRepairKitCountAttribute(), Count + 1.f);
		}
		Knight->PlayRepairKitGainEffect(Count < Max);
		OutFeedback = Count < Max
			? FText::Format(LOCTEXT("RepairKitGranted", "수리 키트 +1 ({0} / {1})"), FText::AsNumber(Count + 1.f), FText::AsNumber(Max))
			: FText::Format(LOCTEXT("RepairKitFull", "이미 가득입니다({0}). 획득 이펙트·소리만 냅니다."), FText::AsNumber(Max));
		return true;
	}
	if (Normalized != TEXT("show me the money") && Normalized != TEXT("power overwhelming"))
	{
		OutFeedback = LOCTEXT("UnknownCommand", "알 수 없는 명령입니다.");
		return false;
	}
	UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	if (!Saves || !Saves->HasSelectedSlot())
	{
		OutFeedback = LOCTEXT("NoProfile", "먼저 프로필을 선택하세요.");
		return false;
	}
	if (Normalized == TEXT("power overwhelming"))
	{
		if (UknightSaveGame* const Save = Saves->GetSaveGame(); Save && !Save->bCheatsUsed)
		{
			Save->bCheatsUsed = true;
			Saves->RequestSave();
		}
		bInvulnerable = true;
		OutFeedback = LOCTEXT("Invulnerable", "무적이 활성화되었습니다.");
		return true;
	}
	UknightProgressionSubsystem* const Progression = GetGameInstance()->GetSubsystem<UknightProgressionSubsystem>();
	int32 MaterialKinds = 0;
	int32 SocketKinds = 0;
	if (!Progression || !Progression->GrantCheatResources(MaterialKinds, &SocketKinds))
	{
		OutFeedback = LOCTEXT("GrantBlocked", "지급할 수 없습니다. 저장 상태와 아이템 데이터를 확인하세요.");
		return false;
	}
	OutFeedback = FText::Format(LOCTEXT("GrantedWithSockets", "돈 999,999 · 소재 {0}종 각 99개 · 소켓 {1}종 각 1개 지급"),
		FText::AsNumber(MaterialKinds), FText::AsNumber(SocketKinds));
	return true;
#endif
}

void UKnightCheatSubsystem::SubmitCurrentText()
{
	if (!IsOverlayOpen() || bSubmitting) return;
	bSubmitting = true;
	FText Feedback;
	const bool bSuccess = ExecuteCommand(Overlay->GetCommandText(), Feedback);
	// 명령이 프로필을 바꾸면(stateult가 1번 프로필 자동 선택) 창이 이미 닫혀 있다.
	if (bSuccess && IsOverlayOpen()) Overlay->SetCommandText(FText::GetEmpty());
	DisplayFeedback(Feedback);
	bSubmitting = false;
}

void UKnightCheatSubsystem::DisplayFeedback(const FText& Message)
{
	if (!IsOverlayOpen()) return;
	Overlay->ShowFeedback(Message);
	if (FeedbackTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(FeedbackTicker);
	FeedbackTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::ClearFeedbackAfterDelay), 2.5f);
}

bool UKnightCheatSubsystem::ClearFeedbackAfterDelay(float)
{
	FeedbackTicker.Reset();
	if (IsOverlayOpen()) Overlay->ClearFeedback();
	return false;
}

bool UKnightCheatSubsystem::IsPlayerInvulnerable(const AActor* Actor) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!bInvulnerable || !Cast<AknightCharacter>(Actor)) return false;
	const UknightSaveSubsystem* const Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UknightSaveSubsystem>() : nullptr;
	const APlayerController* const PC = GetGameInstance() ? GetGameInstance()->GetFirstLocalPlayerController() : nullptr;
	return Saves && Saves->HasSelectedSlot() && PC && PC->GetPawn() == Actor;
#endif
}

#undef LOCTEXT_NAMESPACE
