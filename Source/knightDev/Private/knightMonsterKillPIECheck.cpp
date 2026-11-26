// Explicit opt-in regression for the development cheat overlay and raid settlement.
#if WITH_EDITOR
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Cheats/KnightCheatOverlayWidget.h"
#include "Cheats/KnightCheatSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "Screens/knightRaidResultScreen.h"
#include "UObject/StrongObjectPtr.h"
#include "knightFinalUltimateInteractionProbe.h"

namespace
{
struct FMonsterKillPIECheck
{
	enum class EStep { Setup, Launch, WaitForBoss, Submit, WaitForResult, NextRaid };

	TWeakObjectPtr<UGameInstance> Game;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TStrongObjectPtr<UknightFinalUltimateInteractionProbe> Probe;
	FString SaveNamespace;
	EStep Step = EStep::Setup;
	double Deadline = FPlatformTime::Seconds() + 240.;
	double NextActionAt = 0.;
	bool bHard = false;
	FGuid RunId;
	int64 MoneyBefore = 0;
	int32 ClearsBefore = 0;
	int32 RunsBefore = 0;
	TMap<FPrimaryAssetId, int32> ExpectedItems;

	FName QuestId() const { return bHard ? FName(TEXT("Quest_Janyeol_Hard")) : FName(TEXT("Quest_0001")); }

	bool Check(bool bPassed, const TCHAR* What) const
	{
		UE_LOG(LogTemp, Display, TEXT("MonsterKillPIE %s %s %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"),
			bHard ? TEXT("Hard") : TEXT("Normal"), What);
		if (!bPassed) UE_LOG(LogTemp, Display, TEXT("MonsterKillPIE COMPLETE failures=1"));
		return bPassed;
	}

	static bool Press(FKey Key)
	{
		auto& Slate = FSlateApplication::Get();
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		const bool bHandled = Slate.ProcessKeyDownEvent(Event);
		Slate.ProcessKeyUpEvent(Event);
		return bHandled;
	}

	static bool SubmitCommand(UKnightCheatOverlayWidget& Overlay)
	{
		Overlay.FocusInput();
		Overlay.SetCommandText(FText::GetEmpty());
		for (const TCHAR* Character = TEXT("MonsterKill"); *Character; ++Character)
		{
			FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(*Character, FModifierKeysState(), uint32(0), false));
		}
		return Overlay.GetCommandText() == TEXT("MonsterKill") && Press(EKeys::Enter);
	}

	template <typename T>
	static TArray<T*> Widgets(UWorld& World)
	{
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(&World, Found, T::StaticClass(), false);
		TArray<T*> Matches;
		for (auto* Widget : Found) Matches.Add(CastChecked<T>(Widget));
		return Matches;
	}

	bool CheckSettlement(const UknightSaveGame& Save, const FknightRaidResult& Result) const
	{
		return Check(Result.bSuccess && Result.RunId == RunId && Result.QuestContext.QuestId == QuestId()
			&& Save.CompletedQuestIds.Contains(QuestId()) && Save.AppliedRaidRuns.Contains(RunId)
			&& Save.AppliedRaidRuns.Num() == RunsBefore + 1
			&& Save.StageRecords.FindRef(Result.StageId).ClearCount == ClearsBefore + 1
			&& Result.MoneyEarned > 0 && Save.Money == MoneyBefore + Result.MoneyEarned
			&& !Result.Rewards.IsEmpty() && Save.ItemCounts.OrderIndependentCompareEqual(ExpectedItems)
			&& Save.bCheatsUsed, TEXT("exact payout, one clear and applied run on the isolated save"));
	}

	bool Tick(float)
	{
		const double Now = FPlatformTime::Seconds();
		if (!CheckTime(Now)) return false;
		UWorld* World = Game->GetWorld();
		if (!World || World->WorldType != EWorldType::PIE || !World->HasBegunPlay()) return true;
		const auto* Loading = Game->GetSubsystem<ULoadingScreenManager>();
		if (Loading && Loading->GetLoadingScreenDisplayStatus()) return true;
		auto* Saves = Game->GetSubsystem<UknightSaveSubsystem>();
		auto* Flow = Game->GetSubsystem<UKnightGameFlowSubsystem>();
		auto* Raid = Game->GetSubsystem<UknightRaidSubsystem>();
		auto* Cheats = Game->GetSubsystem<UKnightCheatSubsystem>();
		if (Saves->IsSaveInFlight() || Flow->IsTravelPending()) return true;
		if (Saves->IsSaveRecoveryPending()) return Check(false, TEXT("the isolated save wrote successfully"));
		auto* Save = Saves->GetSaveGame();
		if (Step == EStep::Setup)
		{
			if (!Check(!Saves->DoesSlotExist(TEXT("Default")) && Saves->SelectSlot(TEXT("Default")), TEXT("fresh PIE slot selected"))) return false;
			Save = Saves->GetSaveGame();
			Save->TutorialProgress = EKnightTutorialProgress::Completed;
			Saves->RequestSave();
			Step = EStep::Launch;
			return Check(Flow->RequestOpenMainMenu(), TEXT("opened the lobby using game flow"));
		}
		if (Step == EStep::Launch)
		{
			if (Flow->GetCurrentFlowState() != EKnightFlowState::MainMenu) return true;
			Probe.Reset(NewObject<UknightFinalUltimateInteractionProbe>());
			Raid->OnRaidResultRecorded.AddUniqueDynamic(Probe.Get(), &UknightFinalUltimateInteractionProbe::RecordResult);
			ExpectedItems = Save->ItemCounts;
			MoneyBefore = Save->Money;
			ClearsBefore = Save->StageRecords.FindRef(TEXT("Stage_0001")).ClearCount;
			RunsBefore = Save->AppliedRaidRuns.Num();
			FText Reason;
			const bool bAccepted = Flow->RequestStartQuest(QuestId(), Reason);
			if (!bAccepted) UE_LOG(LogTemp, Display, TEXT("Sortie rejected: %s"), *Reason.ToString());
			Step = EStep::WaitForBoss;
			return Check(bAccepted, TEXT("launched the selected quest from the lobby"));
		}
		auto* Mode = World->GetAuthGameMode<AknightRaidGameMode>();
		auto* State = World->GetGameState<AknightRaidGameState>();
		if (!Mode || !State) return true;
		if (Step == EStep::WaitForBoss)
		{
			if (Mode->IsBossEncounterPending())
			{
				Mode->SkipBossEntrance();
				return true;
			}
			if (State->GetRaidPhase() != EknightRaidPhase::Explore && State->GetRaidPhase() != EknightRaidPhase::Combat) return true;
			FKnightQuestRunContext Quest;
			if (!Check(Raid->GetActiveQuestRunContext(Quest) && Quest.QuestId == QuestId()
				&& Quest.Difficulty == (bHard ? EKnightQuestDifficulty::Hard : EKnightQuestDifficulty::Normal),
				TEXT("PIE is running the requested difficulty"))) return false;
			RunId = Quest.RunId;
			const auto& Targets = Mode->GetTargetMonsters();
			Boss = Targets.Num() == 1 ? Targets[0].Get() : nullptr;
			if (!Check(Boss.IsValid() && !Boss->IsDead() && !Mode->GetUltimateBoss(), TEXT("one live active boss before the cheat"))) return false;
			Boss->OnMonsterDefeated.AddUniqueDynamic(Probe.Get(), &UknightFinalUltimateInteractionProbe::RecordDefeat);
			if (!Check(Press(EKeys::Tilde) && Cheats->IsOverlayOpen(), TEXT("backtick opened the existing cheat console"))) return false;
			NextActionAt = Now + .3;
			Step = EStep::Submit;
			return true;
		}
		if (Step == EStep::Submit)
		{
			if (Now < NextActionAt) return true;
			const auto Overlays = Widgets<UKnightCheatOverlayWidget>(*World);
			if (!Check(Overlays.Num() == 1 && SubmitCommand(*Overlays[0]) && Overlays[0]->GetCommandText().IsEmpty(),
				TEXT("typed and submitted MonsterKill in Slate"))) return false;
			if (!Check(Boss.IsValid() && Boss->IsDead() && Boss->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Disabled
				&& !Mode->GetUltimateBoss() && State->GetRaidPhase() == EknightRaidPhase::Success
				&& Boss->GetAbilitySystemComponent()->GetNumericAttribute(UknightCoreAttributeSet::GetHealthAttribute()) == 0.f,
				TEXT("synchronous ordinary death, zero health, victory without ultimate or execution"))) return false;
			if (!Check(SubmitCommand(*Overlays[0]) && Overlays[0]->GetCommandText() == TEXT("MonsterKill"),
				TEXT("same command is rejected immediately after victory"))) return false;
			Press(EKeys::Escape);
			Step = EStep::WaitForResult;
			return true;
		}
		if (Step == EStep::WaitForResult)
		{
			int32 ActiveScreens = 0;
			for (auto* Widget : Widgets<UknightRaidResultScreen>(*World)) ActiveScreens += Widget->IsActivated();
			if (!ActiveScreens) return true;
			FknightRaidResult Result;
			if (!Check(ActiveScreens == 1 && Raid->GetLastResult(Result) && Probe->Results == 1 && Probe->Defeats == 1,
				TEXT("one active result screen, one result event and one death event"))) return false;
			for (const auto& Stack : Result.Rewards)
			{
				if (Stack.Item) ExpectedItems.FindOrAdd(Stack.Item->GetPrimaryAssetId()) += Stack.Count;
			}
			if (!CheckSettlement(*Save, Result)) return false;
			UE_LOG(LogTemp, Display, TEXT("MonsterKillPIE %s reward: gold=%lld stacks=%d"), bHard ? TEXT("Hard") : TEXT("Normal"),
				Result.MoneyEarned, Result.Rewards.Num());
			const FString SlotName = TEXT("KnightProgress_Test_") + SaveNamespace + TEXT("_Default");
			const auto* Disk = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UknightSaveSubsystem::UserIndex));
			if (!Check(Disk && CheckSettlement(*Disk, Result), TEXT("same payout loaded from disk"))) return false;
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / (bHard ? TEXT("Hard.png") : TEXT("Normal.png")), true, false);
			NextActionAt = Now + .5;
			Step = EStep::NextRaid;
			return true;
		}
		if (Now < NextActionAt) return true;
		if (bHard)
		{
			UE_LOG(LogTemp, Display, TEXT("MonsterKillPIE COMPLETE failures=0"));
			return false;
		}
		Raid->OnRaidResultRecorded.RemoveDynamic(Probe.Get(), &UknightFinalUltimateInteractionProbe::RecordResult);
		Mode->RequestReturnToLobby();
		bHard = true;
		Step = EStep::Launch;
		return true;
	}

	bool CheckTime(double Now) const
	{
		if (Game.IsValid() && Now < Deadline) return true;
		UE_LOG(LogTemp, Display, TEXT("MonsterKillPIE timed out at step %d"), static_cast<int32>(Step));
		return Check(false, TEXT("bounded PIE run"));
	}
};

FAutoConsoleCommandWithWorld MonsterKillPIECheck(TEXT("knight.MonsterKillPIECheck"), TEXT("Run the isolated PIE MonsterKill regression."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		FString SaveNamespace;
		if (!World || World->WorldType != EWorldType::PIE
			|| !FPaths::ProjectSavedDir().Contains(TEXT("MonsterKillPIE"))
			|| !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), SaveNamespace)
			|| !SaveNamespace.StartsWith(TEXT("MonsterKillPIE"))) return;
		auto Test = MakeShared<FMonsterKillPIECheck>();
		Test->SaveNamespace = SaveNamespace;
		Test->Game = World->GetGameInstance();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float Delta) { return Test->Tick(Delta); }), .1f);
	}));
}
#endif

