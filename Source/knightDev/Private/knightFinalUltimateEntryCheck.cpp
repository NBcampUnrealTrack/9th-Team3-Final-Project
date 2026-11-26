// Opt-in standalone editor check with an isolated save profile.
#if WITH_EDITOR
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemGlobals.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "System/knightGameplayTags.h"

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
	FGuid HardRunId;
	FDelegateHandle UltimateEventHandle;
	int32 UltimateEvents = 0;

	bool Check(bool bPassed, const TCHAR* Label)
	{
		if (!bPassed) ++Failures;
		UE_LOG(LogTemp, Display, TEXT("FinalUltimateEntryCheck %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"), Label);
		return bPassed;
	}

	bool Finish()
	{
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
			NormalWallet = Saves->GetSaveGame()->Money;
			Saves->RequestSave();
			if (!Check(Flow->RequestOpenMainMenu(), TEXT("opens the lobby"))) return Finish();
			++Step;
			return true;
		}
		if (Step == 1 || Step == 4 || Step == 10)
		{
			if (Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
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
			FknightRaidResult Result;
			Check(HardBoss.IsValid() && !HardBoss->IsDead() && HardBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing
				&& UltimateEvents == 0, TEXT("waiting for the intro callback does not activate the ultimate or kill the boss"));
			Check((Phase == EknightRaidPhase::Explore || Phase == EknightRaidPhase::Combat)
				&& (!Raid->GetLastResult(Result) || Result.RunId != HardRunId)
				&& !Saves->GetSaveGame()->CompletedQuestIds.Contains(TEXT("Quest_Janyeol_Hard"))
				&& Saves->GetSaveGame()->Money == HardWallet, TEXT("no hard result, completion or payment during preparation"));
			Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f)
				&& State->GetElapsedRaidTime() > RawAtLethal + .25f && State->GetRemainingRaidTime() < RemainingAtLethal - .25f,
				TEXT("record is frozen throughout intro waiting while the HUD deadline still counts down"));
			AknightMonsterCharacterBase* Boss = HardBoss.Get();
			if (!Boss) return Finish();
			Check(!Mode->NotifyUltimateIntroFinished(nullptr) && !Mode->NotifyUltimateRoundChanged(Boss, 1),
				TEXT("no boss and a premature round are rejected"));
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
			Check(Round == LastStabbedRound + 1 && Mode->GetUltimateRound() == Round && Boss->GetFinalUltimateRound() == Round,
				*FString::Printf(TEXT("actual core exposure follows forwarded round %d"), Round));
			Check(FMath::IsNearlyEqual(State->GetRecordedRaidTime(), PausedRecord, .005f), TEXT("record stays paused at core exposure"));
			APawn* Player = World->GetFirstPlayerController()->GetPawn();
			Player->SetActorLocation(Boss->GetActorLocation() + FVector(180, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
			if (!Check(Ability->ConfirmCoreStab(Player, Round), TEXT("simulated interaction confirms an exposed core in range"))) return Finish();
			LastStabbedRound = Round;
			if (Round == UknightGameplayAbility_JanyeolCoreOverload::RoundCount)
			{
				Check(Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing, TEXT("third core stab enters execution directly"));
				RawAtExecution = State->GetElapsedRaidTime();
				++Step;
			}
			return true;
		}
		if (Step == 9)
		{
			if (State->GetElapsedRaidTime() < RawAtExecution + 1.f) return true;
			const float RecordAtAbandon = State->GetRecordedRaidTime();
			Check(RecordAtAbandon > PausedRecord + .9f && State->GetElapsedRaidTime() > RecordAtAbandon + 2.f,
				TEXT("record resumes at execution entry without adding the excluded duration"));
			++Step;
			Mode->AbandonRaid();
			// The lobby clears the result on construction, so inspect it before the queued travel.
			FknightRaidResult Result;
			Check(Raid->GetLastResult(Result) && Result.RunId == HardRunId && !Result.bSuccess
				&& Result.FailReason == EknightRaidFailReason::Abandoned && FMath::IsNearlyEqual(Result.ElapsedTime, RecordAtAbandon, .005f)
				&& Saves->GetSaveGame()->Money == HardWallet, TEXT("abandon records the adjusted time without rewards"));
			return true;
		}

		if (Mode->IsBossEntranceBlocking()) Mode->SkipBossEntrance();
		if (Mode->IsBossEncounterPending() || (Phase != EknightRaidPhase::Explore && Phase != EknightRaidPhase::Combat)) return true;
		if (Step == 11)
		{
			if (RetryStart < 0.f) { RetryStart = State->GetElapsedRaidTime(); return true; }
			if (State->GetElapsedRaidTime() < RetryStart + 1.f) return true;
			const auto* NewBoss = Mode->GetTargetMonsters().IsEmpty() ? nullptr : Mode->GetTargetMonsters()[0].Get();
			Check(Raid->GetCurrentRunId() != HardRunId && NewBoss && NewBoss != HardBoss.Get() && Mode->GetUltimateRound() == 0
				&& NewBoss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled,
				TEXT("retry has a fresh run, boss and round state"));
			Check(!Mode->NotifyUltimateIntroFinished(HardBoss.Get()) && FMath::IsNearlyEqual(State->GetRecordedRaidTime(), State->GetElapsedRaidTime(), .005f),
				TEXT("stale intro is rejected and the retry record clock runs normally"));
			return Finish();
		}
		const bool bHard = Step == 5;
		FKnightQuestRunContext Context;
		if (!Check(Raid->GetActiveQuestRunContext(Context) && Context.StageId == TEXT("Stage_0001")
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
			HardBoss = Boss;
			HardRunId = Context.RunId;
			HardWallet = Saves->GetSaveGame()->Money;
			PausedRecord = State->GetRecordedRaidTime();
			RawAtLethal = State->GetElapsedRaidTime();
			RemainingAtLethal = State->GetRemainingRaidTime();
			UltimateEventHandle = ASC->AddGameplayEventTagContainerDelegate(FGameplayTagContainer(knightMonsterTags::Event_FinalUltimate),
				FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda([this](FGameplayTag, const FGameplayEventData*) { ++UltimateEvents; }));
		}
		// Inject the Damage meta attribute so the real attribute/monster/game mode callbacks decide the result.
		UGameplayEffect* Effect = NewObject<UGameplayEffect>();
		FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = UknightCoreAttributeSet::GetDamageAttribute();
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(Stats->GetHealth() + 1.f);
		auto DamageContext = ASC->MakeEffectContext();
		APawn* Player = World->GetFirstPlayerController()->GetPawn();
		DamageContext.AddInstigator(Player, Player);
		ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, DamageContext, 1.f));
		Check(Stats->GetHealth() == 0.f, TEXT("gameplay effect takes the boss to zero health"));
		if (bHard)
		{
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing
				&& ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable), TEXT("hard lethal damage enters protected preparation"));
			Check(Mode->TryHandleBossLethalDamage(Boss) && Mode->TryHandleBossLethalDamage(Boss), TEXT("duplicate game mode calls consume lethal damage"));
			Stats->OnOutOfHealth.Broadcast(Player, Player, nullptr, 1.f, 0.f, 0.f);
			Check(!Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Preparing,
				TEXT("repeated attribute zero signal does not enter the original death path"));
			Check(!Boss->CompleteFinalExecution(Player), TEXT("out-of-order execution callback is rejected"));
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
		Run->Deadline = FPlatformTime::Seconds() + 650.;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DT) { return Run->Tick(DT); }), .1f);
	}));
}
#endif
