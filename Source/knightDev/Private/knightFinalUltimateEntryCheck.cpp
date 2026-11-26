// Opt-in standalone editor check with an isolated save profile.
#if WITH_EDITOR
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemGlobals.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "HUD/knightHUDUltimatePrompt.h"
#include "Input/knightInputConfig.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "knightItemDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroTrigger.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightRaidResultScreen.h"
#include "System/knightGameplayTags.h"
#include "UnrealClient.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "knightCharacter.h"
#include "knightFinalUltimateInteractionProbe.h"

namespace
{
struct FFinalUltimateEntryCheck
{
	TWeakObjectPtr<UGameInstance> Game;
	TWeakObjectPtr<AknightMonsterCharacterBase> HardBoss;
	int32 Step = 0;
	int32 Failures = 0;
	double Deadline = 0.;
	double ReadySince = 0.;
	float PausedRecord = 0.f;
	float RawAtLethal = 0.f;
	float RemainingAtLethal = 0.f;
	float RawAtStart = 0.f;
	float RawAtExecution = 0.f;
	float RetryStart = -1.f;
	int32 LastStabbedRound = 0;
	int64 NormalWallet = 0;
	int64 HardWallet = 0;
	int32 HardClearCount = 0;
	TMap<FPrimaryAssetId, int32> HardItems;
	FGuid HardRunId;
	FName HardQuestId;
	FName FailureRoute;
	FString SaveNamespace;
	TWeakObjectPtr<UknightRaidDefinition> ShortenedRaid;
	float OriginalTimeLimit = 0.f;
	FDelegateHandle UltimateEventHandle;
	int32 UltimateEvents = 0;
	TStrongObjectPtr<UknightFinalUltimateInteractionProbe> InteractionProbe;
	FName DownQuest;
	bool bStartedApproach = false;
	bool bDownSignalInjected = false;
	int32 InputStep = 0;
	int32 RequestsBefore = 0;
	double InputAt = 0.;
	FKey InteractionKey;

	bool Check(bool bPassed, const TCHAR* Label)
	{
		if (!bPassed) ++Failures;
		UE_LOG(LogTemp, Display, TEXT("FinalUltimateEntryCheck %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), Label);
		return bPassed;
	}

	bool Finish()
	{
		if (auto* Definition = ShortenedRaid.Get()) Definition->TimeLimit = OriginalTimeLimit;
		if (HardBoss.IsValid() && UltimateEventHandle.IsValid())
		{
			HardBoss->GetAbilitySystemComponent()->RemoveGameplayEventTagContainerDelegate(
				FGameplayTagContainer(knightMonsterTags::Event_FinalUltimate), UltimateEventHandle);
		}
		UE_LOG(LogTemp, Display, TEXT("FinalUltimateEntryCheck COMPLETE failures=%d"), Failures);
		FPlatformMisc::RequestExit(false);
		return false;
	}

	bool Launch(UKnightGameFlowSubsystem& Flow, FName QuestId)
	{
		FText Reason;
		if (!Check(Flow.RequestStartQuest(QuestId, Reason), TEXT("quest accepted by the lobby travel path")))
		{
			UE_LOG(LogTemp, Error, TEXT("%s: %s"), *QuestId.ToString(), *Reason.ToString());
			return Finish();
		}
		++Step;
		return true;
	}

	static UknightHUDUltimatePrompt* FindPrompt(UWorld* World)
	{
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightHUDUltimatePrompt::StaticClass(), true);
		return Widgets.IsEmpty() ? nullptr : Cast<UknightHUDUltimatePrompt>(Widgets[0]);
	}

	static void ApplyLethalDamage(UAbilitySystemComponent& ASC, AActor* Instigator)
	{
		// Inject the Damage meta attribute so the real damage, death and raid callbacks decide the result.
		UGameplayEffect* Effect = NewObject<UGameplayEffect>();
		FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = UknightCoreAttributeSet::GetDamageAttribute();
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(ASC.GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) + 1.f);
		auto DamageContext = ASC.MakeEffectContext();
		DamageContext.AddInstigator(Instigator, Instigator);
		ASC.ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, DamageContext, 1.f));
	}

	bool IsHardUnsettled(const UknightRaidSubsystem& Raid, const UknightSaveGame& Save) const
	{
		FknightRaidResult Result;
		return (!Raid.GetLastResult(Result) || Result.RunId != HardRunId) && InteractionProbe->Results == 0
			&& Save.Money == HardWallet && Save.ItemCounts.OrderIndependentCompareEqual(HardItems)
			&& !Save.CompletedQuestIds.Contains(HardQuestId) && !Save.AppliedRaidRuns.Contains(HardRunId);
	}

	void CheckFinalSettlement(const FknightRaidResult& Result, const UknightSaveGame& Save)
	{
		auto ExpectedItems = HardItems;
		for (const auto& Stack : Result.Rewards)
		{
			if (Stack.Item) ExpectedItems.FindOrAdd(Stack.Item->GetPrimaryAssetId()) += Stack.Count;
		}
		Check(Result.MoneyEarned > 0 && !Result.Rewards.IsEmpty() && Save.Money == HardWallet + Result.MoneyEarned
			&& Save.ItemCounts.OrderIndependentCompareEqual(ExpectedItems), TEXT("wallet and inventory exactly match the result payout"));
		Check(Save.CompletedQuestIds.Contains(HardQuestId) && Save.AppliedRaidRuns.Contains(HardRunId)
			&& Save.StageRecords.FindRef(Result.StageId).ClearCount == HardClearCount + 1,
			TEXT("hard quest and one clear are recorded for this run"));
	}

	void CheckRejectedAfterFailure(const UknightRaidSubsystem& Raid, const UknightSaveGame& Save,
		AknightRaidGameMode& Mode, AknightMonsterCharacterBase& Boss, EknightRaidFailReason Reason)
	{
		// Inspect before queued travel because the lobby clears the last raid result.
		const FGuid Id = InteractionProbe->LastId;
		FknightRaidResult Result;
		Check(!Mode.NotifyUltimateExecutionFinished(&Boss, Id) && InteractionProbe->Results == 1
			&& InteractionProbe->Defeats == 0 && !Boss.IsDead() && Raid.GetLastResult(Result) && Result.RunId == HardRunId
			&& !Result.bSuccess && Result.FailReason == Reason && Result.Rewards.IsEmpty() && Result.MoneyEarned == 0,
			*FString::Printf(TEXT("%s stays final after the matching execution callback arrives late"), *UEnum::GetValueAsString(Reason)));
		const auto* Prompt = FindPrompt(Mode.GetWorld());
		Check(!Save.CompletedQuestIds.Contains(HardQuestId) && Save.Money == HardWallet
			&& Save.ItemCounts.OrderIndependentCompareEqual(HardItems) && Save.StageRecords.FindRef(Result.StageId).ClearCount == HardClearCount
			&& Mode.GetUltimateRound() == 0 && (!Prompt || Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None),
			TEXT("failure preserves gold, items and clear count and clears ultimate tracking"));
	}

	static void SendKey(APlayerController& PC, FKey Key, EInputEvent Event)
	{
		PC.InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.f : 1.f));
	}

	static void SelectPromptDevice(bool bPad)
	{
		auto& Slate = FSlateApplication::Get();
		if (bPad)
		{
			Slate.ProcessAnalogInputEvent(FAnalogInputEvent(EKeys::Gamepad_RightY, FModifierKeysState(), 0, false, 0, 0, .6f));
			Slate.ProcessAnalogInputEvent(FAnalogInputEvent(EKeys::Gamepad_RightY, FModifierKeysState(), 0, false, 0, 0, 0.f));
		}
		else
		{
			const FKeyEvent Key(EKeys::Insert, FModifierKeysState(), 0, false, 0, 0);
			Slate.ProcessKeyDownEvent(Key);
			Slate.ProcessKeyUpEvent(Key);
		}
	}

	bool RemapKeyboard(UEnhancedInputLocalPlayerSubsystem& Input, const UInputAction* Action)
	{
		const auto* Context = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Knight/Input/IMC_Knight_Combat.IMC_Knight_Combat"));
		if (!Context || !Input.GetUserSettings()) return false;
		for (const auto& Mapping : Context->GetMappings())
		{
			if (Mapping.Action != Action || Mapping.Key.IsGamepadKey() || !Mapping.IsPlayerMappable()) continue;
			FMapPlayerKeyArgs Args;
			Args.MappingName = Mapping.GetMappingName();
			Args.NewKey = EKeys::K;
			Args.Slot = EPlayerMappableKeySlot::First;
			FGameplayTagContainer Failure;
			Input.GetUserSettings()->MapPlayerKey(Args, Failure);
			Input.GetUserSettings()->ApplySettings();
			return Failure.IsEmpty();
		}
		return false;
	}

	// A real input press/release reaches Enhanced Input and GA_Knight_Interact. Position and cut completion are fixtures.
	TOptional<bool> ExerciseInput(AknightRaidGameMode& Mode, AknightMonsterCharacterBase& Boss, int32 Round,
		EknightUltimateInteraction PromptKind, EknightUltimateInteraction RequestKind, bool bPad, bool bRebind)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now < InputAt + .20) return {};
		UWorld* World = Mode.GetWorld();
		APlayerController* PC = World->GetFirstPlayerController();
		auto* Player = CastChecked<AknightCharacter>(PC->GetPawn());
		auto* Prompt = FindPrompt(World);
		auto* Input = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		const auto* Action = Player->GetKnightInputConfig()->FindAbilityInputActionForTag(knightGameplayTags::InputTag_Interact, false);
		const auto Move = [&Boss, Player](double Offset)
		{
			Player->SetActorLocation(Boss.GetActorLocation() + FVector(Offset, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
		};
		switch (InputStep)
		{
		case 0:
			RequestsBefore = InteractionProbe->Requests;
			if (bRebind && !Check(RemapKeyboard(*Input, Action), TEXT("existing user-settings path remaps the interact key"))) return false;
			Move(180.);
			SelectPromptDevice(bPad);
			break;
		case 1:
			for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				if (Key.IsGamepadKey() == bPad) { InteractionKey = Key; break; }
			if (!Check(Prompt && Prompt->GetDisplayedInteraction() == PromptKind && InteractionKey.IsValid()
				&& Prompt->GetActivePromptKey() == InteractionKey && (!bRebind || InteractionKey == EKeys::K),
				*FString::Printf(TEXT("in-range HUD shows the current %s binding %s in round %d"), bPad ? TEXT("pad") : TEXT("keyboard"), *InteractionKey.ToString(), Round))) return false;
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("UltimatePrompt_%s_%d.png"),
				*DownQuest.ToString(), Round), true, false);
			break;
		case 2:
			if (FScreenshotRequest::IsScreenshotRequested()) return {};
			Move(5000.);
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 3:
			SendKey(*PC, InteractionKey, IE_Released);
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None
				&& InteractionProbe->Requests == RequestsBefore, TEXT("leaving range hides HUD and a real press cannot approve"));
			Move(180.);
			break;
		case 4:
			if (!Check(Prompt && Prompt->GetDisplayedInteraction() == PromptKind, TEXT("returning to range restores the prompt"))) return false;
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 5:
			SendKey(*PC, InteractionKey, IE_Released);
			if (!Check(InteractionProbe->Requests == RequestsBefore + 1 && InteractionProbe->LastBoss.Get() == &Boss
				&& InteractionProbe->LastRound == Round && InteractionProbe->LastKind == RequestKind && InteractionProbe->LastId.IsValid(),
				TEXT("the mapped gameplay key emits one approved boss/round/kind request"))) return false;
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None, TEXT("approval immediately hides the prompt"));
			break;
		case 6:
			SendKey(*PC, InteractionKey, IE_Pressed);
			break;
		case 7:
			SendKey(*PC, InteractionKey, IE_Released);
			Check(InteractionProbe->Requests == RequestsBefore + 1, TEXT("another gameplay press cannot duplicate the pending request"));
			if (RequestKind == EknightUltimateInteraction::CoreStab)
			{
				const auto Id = InteractionProbe->LastId;
				Check(!Mode.NotifyUltimateCoreStabFinished(&Boss, Round, FGuid::NewGuid()), TEXT("wrong completion token cannot end the stab"));
				// The accepted input owns the token even if the presentation repositioned the player.
				Move(900.);
				if (!Check(Mode.GetUltimateRound() == Round && Mode.NotifyUltimateCoreStabFinished(&Boss, Round, Id)
					&& !Mode.NotifyUltimateCoreStabFinished(&Boss, Round, Id), TEXT("only the matching cut completion advances the approved stab"))) return false;
			}
			else Check(Boss.GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing && !Boss.IsDead(),
				TEXT("execution requested without lethal settlement"));
			InputStep = 0;
			InteractionKey = FKey();
			return true;
		default:
			return false;
		}
		++InputStep;
		InputAt = Now;
		return {};
	}

	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Game.IsValid() || Now > Deadline)
		{
			Check(false, *FString::Printf(TEXT("runtime timeout at step %d"), Step));
			return Finish();
		}
		UWorld* World = Game->GetWorld();
		if (!World || !World->HasBegunPlay()) return true;
		auto* Flow = Game->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Saves = Game->GetSubsystem<UknightSaveSubsystem>();
		auto* Raid = Game->GetSubsystem<UknightRaidSubsystem>();
		if (Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		if (Step == 0)
		{
			if (!Check(!Saves->DoesSlotExist(TEXT("FinalUltimate")) && Saves->SelectSlot(TEXT("FinalUltimate")),
				TEXT("fresh isolated save selected"))) return Finish();
			Saves->GetSaveGame()->bHasTutorialProgressData = true;
			Saves->GetSaveGame()->TutorialProgress = EKnightTutorialProgress::Completed;
			if (!DownQuest.IsNone())
			{
				for (FName Id : {FName(TEXT("Quest_0001")), FName(TEXT("Quest_0002")), FName(TEXT("Quest_0003"))})
					Saves->GetSaveGame()->CompletedQuestIds.Add(Id);
			}
			NormalWallet = Saves->GetSaveGame()->Money;
			Saves->RequestSave();
			if (!Check(Flow->RequestOpenMainMenu(), TEXT("opens the lobby"))) return Finish();
			++Step;
			return true;
		}
		if (Step == 1 || Step == 4 || Step == 10)
		{
			if (Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
			if (!DownQuest.IsNone()) return Launch(*Flow, DownQuest);
			return Launch(*Flow, Step == 1 ? KnightProgressionIds::JanyeolNormalQuest : FName(TEXT("Quest_Janyeol_Hard")));
		}

		auto* Mode = World->GetAuthGameMode<AknightRaidGameMode>();
		const auto* State = World->GetGameState<AknightRaidGameState>();
		if (!Mode || !State) return true;
		const auto Phase = State->GetRaidPhase();
		if (Step == 3)
		{
			FknightRaidResult Result;
			Check(Phase == EknightRaidPhase::Success && Raid->GetLastResult(Result) && Result.bSuccess
				&& Result.QuestContext.Difficulty == EKnightQuestDifficulty::Normal, TEXT("normal death settles the actual normal quest result"));
			Check(Saves->GetSaveGame()->CompletedQuestIds.Contains(KnightProgressionIds::JanyeolNormalQuest)
				&& Result.MoneyEarned > 0 && Saves->GetSaveGame()->Money == NormalWallet + Result.MoneyEarned,
				TEXT("normal clear saves completion and pays the reported gold"));
			if (Phase != EknightRaidPhase::Success) return Finish();
			++Step;
			Mode->RequestReturnToLobby();
			return true;
		}
		if (Step == 6)
		{
			if (Now < ReadySince + 2.) return true;
			Check(HardBoss.IsValid() && !HardBoss->IsDead() && HardBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing
				&& UltimateEvents == 0, TEXT("waiting for the intro callback does not activate the ultimate or kill the boss"));
			Check((Phase == EknightRaidPhase::Explore || Phase == EknightRaidPhase::Combat)
				&& IsHardUnsettled(*Raid, *Saves->GetSaveGame()), TEXT("no hard result, completion or payment during preparation"));
			Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f)
				&& State->GetElapsedRaidTime() > RawAtLethal + .25f && State->GetRemainingRaidTime() < RemainingAtLethal - .25f,
				TEXT("record is frozen throughout intro waiting while the HUD deadline still counts down"));
			AknightMonsterCharacterBase* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			Check(!Mode->NotifyUltimateIntroFinished(nullptr) && !Mode->NotifyUltimateRoundChanged(Boss, 1),
				TEXT("no boss and a premature round are rejected"));
			if (!DownQuest.IsNone())
			{
				APawn* Player = World->GetFirstPlayerController()->GetPawn();
				if (auto* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player))
					PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
				if (!Check(Mode->NotifyUltimateIntroFinished(Boss) && Boss->StartFinalUltimateRound(1) && Boss->FinishFinalUltimate(),
					TEXT("development finishes the pattern and starts the registered boss down reaction"))) return Finish();
				Player->SetActorLocation(Boss->GetActorLocation() + FVector(180, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
				Check(Mode->GetAvailableUltimateInteraction(Player) == EknightUltimateInteraction::None,
					TEXT("initial knockdown is not yet approach-ready"));
				ReadySince = Now;
				Step = 20;
				return true;
			}
			auto* ASC = Boss->GetAbilitySystemComponent();
			if (!ASC->FindAbilitySpecFromClass(UknightGameplayAbility_JanyeolCoreOverload::StaticClass()))
			{
				ASC->GiveAbility(FGameplayAbilitySpec(UknightGameplayAbility_JanyeolCoreOverload::StaticClass(), 1));
			}
			if (auto* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(World->GetFirstPlayerController()->GetPawn()))
			{
				PlayerASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
			}
			RawAtStart = State->GetElapsedRaidTime();
			if (!Check(Mode->NotifyUltimateIntroFinished(Boss) && UltimateEvents == 1,
				TEXT("simulated camera completion starts exactly one GAS attack event"))) return Finish();
			Check(!Mode->NotifyUltimateIntroFinished(Boss) && UltimateEvents == 1, TEXT("repeated completion cannot restart the attack"));
			Check(Mode->GetUltimateRound() == 1, TEXT("actual Janyeol pattern starts and forwards round one"));
			Check(!Mode->NotifyUltimateRoundChanged(Boss, 0) && !Mode->NotifyUltimateRoundChanged(Boss, 1)
				&& !Mode->NotifyUltimateRoundChanged(Boss, 3), TEXT("zero, duplicate and forged future rounds are rejected"));
			++Step;
			return true;
		}
		if (Step == 7 || Step == 8)
		{
			AknightMonsterCharacterBase* Boss = HardBoss.Get();
			if (!Boss) { Check(false, TEXT("hard boss survives to execution")); return Finish(); }
			if (Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing)
			{
				Step = 21;
				return true;
			}
			if (Step == 7)
			{
				if (State->GetElapsedRaidTime() < RawAtStart + 2.f) return true;
				Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f),
					TEXT("record remains frozen while the real ultimate runs"));
				++Step;
			}
			const auto* Spec = Boss->GetAbilitySystemComponent()->FindAbilitySpecFromClass(UknightGameplayAbility_JanyeolCoreOverload::StaticClass());
			auto* Ability = Spec ? Cast<UknightGameplayAbility_JanyeolCoreOverload>(Spec->GetPrimaryInstance()) : nullptr;
			if (!Ability || !Ability->IsActive())
			{
				Check(false, TEXT("Janyeol ultimate ability ended before execution"));
				return Finish();
			}
			if (Ability->Stage != EknightCoreOverloadStage::CoreExposed || Ability->Round <= LastStabbedRound) return true;
			const int32 Round = Ability->Round;
			if (InputStep == 0)
			{
				Check(Round == LastStabbedRound + 1 && Mode->GetUltimateRound() == Round && Boss->GetFinalUltimateRound() == Round,
					*FString::Printf(TEXT("actual core exposure follows forwarded round %d"), Round));
				Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f), TEXT("record stays paused at core exposure"));
			}
			const bool bFinal = Round == UknightGameplayAbility_JanyeolCoreOverload::RoundCount;
			const auto Expected = bFinal ? EknightUltimateInteraction::Execution : EknightUltimateInteraction::CoreStab;
			const auto InputResult = ExerciseInput(*Mode, *Boss, Round, EknightUltimateInteraction::CoreStab, Expected, Round == 2, bFinal);
			if (!InputResult.IsSet()) return true;
			if (!InputResult.GetValue()) return Finish();
			if (!bFinal)
			{
				Check(!Mode->NotifyUltimateExecutionFinished(Boss, InteractionProbe->LastId)
					&& !Boss->IsDead() && IsHardUnsettled(*Raid, *Saves->GetSaveGame()),
					*FString::Printf(TEXT("round %d core stab leaves gold, items and clear unchanged"), Round));
			}
			LastStabbedRound = Round;
			return true;
		}
		if (Step == 20 || Step == 21)
		{
			auto* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			const bool bDown = Step == 20;
			if (bDown && InputStep == 0)
			{
				APawn* Player = World->GetFirstPlayerController()->GetPawn();
				Player->SetActorLocation(Boss->GetActorLocation() + FVector(180, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
				if (Mode->GetAvailableUltimateInteraction(Player) != EknightUltimateInteraction::Execution)
				{
					if (Now >= ReadySince + 7. && !bDownSignalInjected)
					{
						bDownSignalInjected = true;
						Check(Mode->NotifyUltimateDownReady(Boss, 1), TEXT("simulated down-ready callback opens execution"));
					}
					return true;
				}
				UE_LOG(LogTemp, Display, TEXT("Execution window ready, injected=%d boss=%s"), bDownSignalInjected, *Boss->GetName());
			}
			const auto InputResult = ExerciseInput(*Mode, *Boss, bDown ? 1 : 3,
				bDown ? EknightUltimateInteraction::Execution : EknightUltimateInteraction::CoreStab, EknightUltimateInteraction::Execution,
				bDown && DownQuest == TEXT("Quest_Heukgwan_Hard"), false);
			if (!InputResult.IsSet()) return true;
			if (!InputResult.GetValue()) return Finish();
			if (!bDown) Check(Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing, TEXT("third core stab enters execution directly"));
			Check(IsHardUnsettled(*Raid, *Saves->GetSaveGame()), TEXT("execution request alone has no result or reward"));
			RawAtExecution = State->GetElapsedRaidTime();
			Step = 9;
			return true;
		}
		if (Step == 9)
		{
			auto* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			const FGuid Id = InteractionProbe->LastId;
			if (FailureRoute == TEXT("TimeUp"))
			{
				if (Phase != EknightRaidPhase::Failed) return true;
				CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *Boss, EknightRaidFailReason::TimeUp);
				return Finish();
			}
			if (State->GetElapsedRaidTime() < RawAtExecution + 1.f) return true;
			if (!FailureRoute.IsNone())
			{
				if (FailureRoute == TEXT("Death"))
				{
					auto* PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(
						World->GetFirstPlayerController()->GetPawn());
					PlayerASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
					ApplyLethalDamage(*PlayerASC, Boss);
					Check(PlayerASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead), TEXT("player enters the real GAS death path"));
				}
				else Mode->AbandonRaid();
				CheckRejectedAfterFailure(*Raid, *Saves->GetSaveGame(), *Mode, *Boss,
					FailureRoute == TEXT("Death") ? EknightRaidFailReason::KnightDestroyed : EknightRaidFailReason::Abandoned);
				return Finish();
			}
			const float RecordAtFinish = State->GetRecordedRaidTime();
			Check(RecordAtFinish > PausedRecord + .9f && State->GetElapsedRaidTime() > RecordAtFinish + 1.f,
				TEXT("record resumes at execution entry without adding the excluded duration"));
			Check(!Mode->NotifyUltimateExecutionFinished(nullptr, Id)
				&& !Mode->NotifyUltimateExecutionFinished(Boss, FGuid())
				&& !Mode->NotifyUltimateExecutionFinished(Boss, FGuid::NewGuid())
				&& !Mode->NotifyUltimateCoreStabFinished(Boss, Mode->GetUltimateRound(), Id)
				&& IsHardUnsettled(*Raid, *Saves->GetSaveGame()),
				TEXT("missing boss, missing or wrong ID and the core-stab callback do not consume execution"));

			// A listener in Die can synchronously report failure even before OnMonsterDefeated.
			auto& DeathEvent = Boss->GetAbilitySystemComponent()->RegisterGameplayTagEvent(knightGameplayTags::State_Dead);
			const FDelegateHandle ReentrantFailure = DeathEvent.AddLambda([Mode](FGameplayTag, int32 Count)
			{
				if (Count > 0) Mode->NotifyPlayerDefeated();
			});
			const bool bAccepted = Mode->NotifyUltimateExecutionFinished(Boss, Id);
			DeathEvent.Remove(ReentrantFailure);
			if (!Check(bAccepted && Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Finished
				&& InteractionProbe->Defeats == 1, TEXT("matching cut completion uses the real death path once"))) return Finish();
			Check(!Mode->NotifyUltimateExecutionFinished(Boss, Id), TEXT("duplicate execution completion is rejected"));
			Boss->OnMonsterDefeated.Broadcast(Boss, World->GetFirstPlayerController()->GetPawn());
			Mode->NotifyObjectiveCompleted();
			FknightRaidResult Result;
			if (!Check(InteractionProbe->Results == 1 && Raid->GetLastResult(Result) && Result.RunId == HardRunId
				&& Result.bSuccess && Result.QuestContext.QuestId == HardQuestId
				&& FMath::IsNearlyEqual(Result.ElapsedTime, RecordAtFinish, .005f),
				TEXT("reentrant failure, repeated death and repeated objective leave one success at the recorded time"))) return Finish();
			CheckFinalSettlement(Result, *Saves->GetSaveGame());
			Step = 22;
			return true;
		}
		if (Step == 22)
		{
			TArray<UUserWidget*> Widgets;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Widgets, UknightRaidResultScreen::StaticClass(), false);
			const int32 ActiveResults = Widgets.FilterByPredicate([](const UUserWidget* Widget)
			{
				return CastChecked<UknightRaidResultScreen>(Widget)->IsActivated();
			}).Num();
			Check(ActiveResults == 1, TEXT("one normal raid result widget is active"));
			const FString SlotName = TEXT("KnightProgress_Test_") + SaveNamespace + TEXT("_FinalUltimate");
			const auto* Disk = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UknightSaveSubsystem::UserIndex));
			const auto* Live = Saves->GetSaveGame();
			Check(Disk && Saves->HasPersistedQuestCompletion(HardQuestId) && Disk->AppliedRaidRuns.Contains(HardRunId)
				&& Disk->Money == Live->Money && Disk->ItemCounts.OrderIndependentCompareEqual(Live->ItemCounts),
				TEXT("isolated slot on disk contains the single payout"));
			if (!DownQuest.IsNone()) return Finish();
			Step = 10;
			Mode->RequestReturnToLobby();
			return true;
		}

		if (FailureRoute == TEXT("TimeUp") && !ShortenedRaid.IsValid())
		{
			if (auto* Definition = const_cast<UknightRaidDefinition*>(Mode->GetRaidDefinition()))
			{
				// This is the loaded process-local definition. No package is saved or marked dirty.
				ShortenedRaid = Definition;
				OriginalTimeLimit = Definition->TimeLimit;
				Definition->TimeLimit = 24.f;
			}
		}
		if (Mode->IsBossEntranceBlocking()) Mode->SkipBossEntrance();
		if (DownQuest == TEXT("Quest_Heukgwan_Hard") && Mode->IsBossEncounterPending() && !bStartedApproach
			&& Phase == EknightRaidPhase::Approach)
		{
			APawn* Pawn = World->GetFirstPlayerController()->GetPawn();
			for (TActorIterator<AknightRaidIntroTrigger> It(World); It; ++It)
			{
				Pawn->SetActorLocation(It->GetActorLocation(), false, nullptr, ETeleportType::TeleportPhysics);
				if (Mode->TryStartBossEntrance(*It, Cast<AknightCharacter>(Pawn))) { bStartedApproach = true; break; }
			}
		}
		if (Mode->IsBossEncounterPending() || (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)) return true;
		if (Step == 11)
		{
			if (RetryStart < 0.f) { RetryStart = State->GetElapsedRaidTime(); return true; }
			if (State->GetElapsedRaidTime() < RetryStart + 1.f) return true;
			auto* NewBoss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
			Check(Raid->GetCurrentRunId() != HardRunId && NewBoss && NewBoss != HardBoss.Get() && Mode->GetUltimateRound() == 0
				&& NewBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled,
				TEXT("retry has a fresh run, boss and round state"));
			Check(!Mode->NotifyUltimateIntroFinished(HardBoss.Get()) && FMath::IsNearlyEqual(State->GetRecordedRaidTime(), State->GetElapsedRaidTime(), .005f),
				TEXT("stale intro is rejected and the retry record clock runs normally"));
			Check(!Mode->NotifyUltimateExecutionFinished(NewBoss, InteractionProbe->LastId),
				TEXT("the previous run's execution ID is rejected even with the new boss"));
			const auto* Prompt = FindPrompt(World);
			Check(Prompt && Prompt->GetDisplayedInteraction() == EknightUltimateInteraction::None,
				TEXT("retry displays no stale interaction prompt"));
			return Finish();
		}
		if (!DownQuest.IsNone() && Step == 2) Step = 5;
		const bool bHard = Step == 5;
		FKnightQuestRunContext Context;
		if (!Check(Raid->GetActiveQuestRunContext(Context) && (DownQuest.IsNone() ? Context.StageId == TEXT("Stage_0001") : Context.QuestId == DownQuest)
			&& Context.Difficulty == (bHard ? EKnightQuestDifficulty::Hard : EKnightQuestDifficulty::Normal),
			TEXT("normal and hard travel use the same map with distinct accepted difficulty"))) return Finish();
		AknightMonsterCharacterBase* Boss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
		if (!Check(Boss && !Boss->IsDead(), TEXT("active raid target is alive"))) return Finish();
		auto* ASC = Boss->GetAbilitySystemComponent();
		const auto* Stats = ASC->GetSet<UknightCoreAttributeSet>();
		if (!Check(Stats && Stats->GetHealth() > 0.f && !Mode->TryHandleBossLethalDamage(Boss),
			TEXT("non-lethal call cannot start final ultimate"))) return Finish();
		if (bHard)
		{
			InteractionProbe.Reset(NewObject<UknightFinalUltimateInteractionProbe>());
			Mode->OnUltimateInteractionRequested.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::Capture);
			Raid->OnRaidResultRecorded.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::RecordResult);
			Boss->OnMonsterDefeated.AddUniqueDynamic(InteractionProbe.Get(), &UknightFinalUltimateInteractionProbe::RecordDefeat);
			HardBoss = Boss;
			HardRunId = Context.RunId;
			HardQuestId = Context.QuestId;
			HardWallet = Saves->GetSaveGame()->Money;
			HardItems = Saves->GetSaveGame()->ItemCounts;
			HardClearCount = Saves->GetSaveGame()->StageRecords.FindRef(Context.StageId).ClearCount;
			PausedRecord = State->GetRecordedRaidTime();
			RawAtLethal = State->GetElapsedRaidTime();
			RemainingAtLethal = State->GetRemainingRaidTime();
			UltimateEventHandle = ASC->AddGameplayEventTagContainerDelegate(FGameplayTagContainer(knightMonsterTags::Event_FinalUltimate),
				FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda([this](FGameplayTag, const FGameplayEventData*) { ++UltimateEvents; }));
		}
		APawn* Player = World->GetFirstPlayerController()->GetPawn();
		ApplyLethalDamage(*ASC, Player);
		Check(Stats->GetHealth() == 0.f, TEXT("gameplay effect takes the boss to zero health"));
		if (bHard)
		{
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing
				&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable), TEXT("hard lethal damage enters protected preparation"));
			Check(Mode->TryHandleBossLethalDamage(Boss) && Mode->TryHandleBossLethalDamage(Boss), TEXT("duplicate game mode calls consume lethal damage"));
			Stats->OnOutOfHealth.Broadcast(Player, Player, nullptr, 1.f, 0.f, 0.f);
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing,
				TEXT("repeated attribute zero signal does not enter the original death path"));
			Check(!Mode->NotifyUltimateExecutionFinished(Boss, FGuid::NewGuid()), TEXT("out-of-order execution callback is rejected"));
			Mode->NotifyObjectiveCompleted();
			ReadySince = Now;
		}
		else
		{
			Check(Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled,
				TEXT("normal lethal damage runs the original boss death"));
		}
		++Step;
		return true;
	}
};

FAutoConsoleCommandWithWorld FinalUltimateEntryCheck(TEXT("knight.FinalUltimateEntryCheck"), TEXT("Checks normal and hard raid lethal damage in a fresh test profile."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		FString SaveNamespace;
		if (!World || !FPaths::ProjectSavedDir().Contains(TEXT("FinalUltimateEntryCheck"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), SaveNamespace)
			|| !SaveNamespace.StartsWith(TEXT("FinalUltimateEntryCheck"))) return;
		auto Run = MakeShared<FFinalUltimateEntryCheck>();
		Run->Game = World->GetGameInstance();
		Run->SaveNamespace = SaveNamespace;
		FString Down;
		if (FParse::Value(FCommandLine::Get(), TEXT("KnightUltimateDownQuest="), Down)) Run->DownQuest = FName(*Down);
		FString Failure;
		if (FParse::Value(FCommandLine::Get(), TEXT("KnightUltimateFailure="), Failure)) Run->FailureRoute = FName(*Failure);
		Run->Deadline = FPlatformTime::Seconds() + 650.;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }), .1f);
	}));
}
#endif
