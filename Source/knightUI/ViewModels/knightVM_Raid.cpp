#include "ViewModels/knightVM_Raid.h"

#include "Monster/knightMonsterDefinition.h"
#include "Raid/knightRaidDefinition.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UknightVM_Raid::Bind(AknightRaidGameState* InRaidState)
{
	Unbind();
	BoundRaidState = InRaidState;
	if (InRaidState)
	{
		InRaidState->OnRaidPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandlePhaseChanged);
	}
	UE_MVVM_SET_PROPERTY_VALUE(Phase, InRaidState ? InRaidState->GetRaidPhase() : EknightRaidPhase::None);
	RefreshTimer();
}

void UknightVM_Raid::Unbind()
{
	if (AknightRaidGameState* const RaidState = BoundRaidState.Get())
	{
		RaidState->OnRaidPhaseChanged.RemoveDynamic(this, &ThisClass::HandlePhaseChanged);
	}
	BoundRaidState.Reset();
}

void UknightVM_Raid::RefreshTimer()
{
	const AknightRaidGameState* const RaidState = BoundRaidState.Get();
	const float Remaining = RaidState ? RaidState->GetRemainingRaidTime() : -1.f;
	UE_MVVM_SET_PROPERTY_VALUE(bHasTimeLimit, Remaining >= 0.f);
	// Whole seconds only, so the HUD is notified once per second rather than every refresh.
	const float Rounded = Remaining >= 0.f ? FMath::CeilToFloat(Remaining) : -1.f;
	UE_MVVM_SET_PROPERTY_VALUE(RemainingTime, Rounded);

	FText Text;
	if (Rounded >= 0.f)
	{
		const int32 TotalSeconds = FMath::CeilToInt(Rounded);
		Text = FText::FromString(FString::Printf(TEXT("%02d:%02d"), TotalSeconds / 60, TotalSeconds % 60));
	}
	UE_MVVM_SET_PROPERTY_VALUE(RemainingTimeText, Text);

	// Refreshed with the timer because the GameMode may hand the definition to the GameState after the HUD binds.
	const UknightRaidDefinition* const Definition = RaidState ? RaidState->GetRaidDefinition() : nullptr;
	const UknightMonsterDefinition* const Target = Definition ? Definition->TargetMonster.Get() : nullptr;
	// 어려움 의뢰로 들어온 레이드는 목표 뒤에 난이도를 붙인다 (#1108). 보통은 그대로 둔다.
	const FKnightQuestRunContext* Quest = nullptr;
	if (const UGameInstance* const GameInstance = RaidState && RaidState->GetWorld() ? RaidState->GetWorld()->GetGameInstance() : nullptr)
	{
		const UknightRaidSubsystem* const Raids = GameInstance->GetSubsystem<UknightRaidSubsystem>();
		Quest = Raids ? Raids->FindQuestContextForDisplay(Raids->GetCurrentRunId()) : nullptr;
	}
	const bool bHard = Quest && Quest->Difficulty == EKnightQuestDifficulty::Hard;
	FText Objective;
	if (bHard && !Quest->DisplayName.IsEmpty())
		Objective = Quest->DisplayName;
	else if (Target && !Target->DisplayName.IsEmpty())
		Objective = FText::Format(bHard ? NSLOCTEXT("knightHUD", "HuntObjectiveHard", "{0} 토벌 (어려움)")
			: NSLOCTEXT("knightHUD", "HuntObjective", "{0} 토벌"), Target->DisplayName);
	if (!Objective.EqualTo(ObjectiveText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(ObjectiveText, Objective);
	}
}

void UknightVM_Raid::HandlePhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase)
{
	UE_MVVM_SET_PROPERTY_VALUE(Phase, NewPhase);
	RefreshTimer();
}
