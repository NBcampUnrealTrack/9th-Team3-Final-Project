#include "Quest/KnightQuestData.h"
#include "Quest/KnightProgressionIds.h"

#include "Engine/GameInstance.h"
#include "Codex/KnightCodexData.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "GameFlow/KnightStageCatalog.h"
#include "Monster/knightMonsterDefinition.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveSubsystem.h"
#include "knightItemDefinition.h"
#include "Item/knightItemDefinitions.h"
#include "System/knightGameplayTags.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "KnightQuestData"

bool UKnightQuestDefinition::HasValidConfiguration(FText& OutReason) const
{
	if (Objective == EKnightQuestObjective::Tutorial)
	{
		// The placed tutorial encounter grants only its configured clear gold.
		if (QuestId.IsNone() || StageId.IsNone() || DisplayName.IsEmpty()
			|| !BossId.IsNone() || BossDefinition || !HardBossClass.IsNull()
			|| Difficulty != EKnightQuestDifficulty::Normal || bMapExplorationOnly
			|| MoneyReward < 0 || FirstBossSocketSlots != 0
			|| !ClearRewards.IsEmpty() || !PartBreakRewards.IsEmpty() || !HardSocketRewardPool.IsEmpty() || !PrerequisiteQuestIds.IsEmpty())
		{
			OutReason = LOCTEXT("InvalidTutorialConfiguration", "튜토리얼 퀘스트와 골드 보상 설정을 확인하세요.");
			return false;
		}
		OutReason = FText::GetEmpty();
		return true;
	}
	if (QuestId.IsNone() || BossId.IsNone() || StageId.IsNone() || DisplayName.IsEmpty()
		|| !BossDefinition || Objective != EKnightQuestObjective::DefeatBoss)
	{
		OutReason = LOCTEXT("MissingTarget", "퀘스트 ID, 스테이지 또는 보스 연결이 미완성입니다.");
		return false;
	}
	if (Difficulty == EKnightQuestDifficulty::Hard)
	{
		TSet<FPrimaryAssetId> SocketIds;
		for (const UknightSocketItemDefinition* Socket : HardSocketRewardPool)
		{
			if (!Socket || Socket->ItemType != knightGameplayTags::Item_Type_Socket
				|| !Socket->GetPrimaryAssetId().IsValid() || SocketIds.Contains(Socket->GetPrimaryAssetId()))
			{
				OutReason = LOCTEXT("InvalidHardSocket", "어려움 보상 소켓은 서로 달라야 합니다.");
				return false;
			}
			SocketIds.Add(Socket->GetPrimaryAssetId());
		}
		if (SocketIds.Num() != 2)
		{
			OutReason = LOCTEXT("InvalidHardSocketCount", "어려움 소켓 보상을 정확히 2종 지정하세요.");
			return false;
		}
	}
	else if (!HardSocketRewardPool.IsEmpty())
	{
		OutReason = LOCTEXT("NormalSocketPool", "일반 퀘스트에는 어려움 소켓 보상을 지정할 수 없습니다.");
		return false;
	}
	if (MoneyReward < 0 || FirstBossSocketSlots < 0 || ClearRewards.IsEmpty())
	{
		OutReason = LOCTEXT("MissingRewards", "클리어 보상 설정이 미완성입니다.");
		return false;
	}
	for (const FName Prerequisite : PrerequisiteQuestIds)
	{
		if (Prerequisite.IsNone() || KnightProgressionIds::Quest(Prerequisite) == KnightProgressionIds::Quest(QuestId))
		{
			OutReason = LOCTEXT("BadPrerequisite", "선행 퀘스트 ID가 올바르지 않습니다.");
			return false;
		}
	}
	auto ValidReward = [this](const FknightRaidReward& Reward, bool bPartBreak)
	{
		const auto* Material = Cast<UknightMaterialItemDefinition>(Reward.Item);
		return Reward.Item && Reward.Item->GetPrimaryAssetId().IsValid()
			&& !Reward.Item->IsA<UknightSocketItemDefinition>()
			&& !(Difficulty == EKnightQuestDifficulty::Normal && Material && Material->bHardModeExclusive)
			&& Reward.MinCount > 0 && Reward.MaxCount >= Reward.MinCount
			&& FMath::IsFinite(Reward.Chance) && Reward.Chance >= 0.f && Reward.Chance <= 1.f
			&& (Reward.RequiredBrokenPart.IsValid() == bPartBreak);
	};
	for (const FknightRaidReward& Reward : ClearRewards)
	{
		if (!ValidReward(Reward, false))
		{
			OutReason = LOCTEXT("BadClearReward", "일반 클리어 보상의 아이템, 수량 또는 확률이 올바르지 않습니다.");
			return false;
		}
	}
	for (const FKnightQuestPartBreakReward& Entry : PartBreakRewards)
	{
		if (!ValidReward(Entry.Reward, true))
		{
			OutReason = LOCTEXT("BadPartReward", "부위 파괴 보상의 태그, 아이템, 수량 또는 확률이 올바르지 않습니다.");
			return false;
		}
	}
	OutReason = FText::GetEmpty();
	return true;
}

void UKnightQuestCatalog::GetQuestDefinitions(TArray<UKnightQuestDefinition*>& OutQuests) const
{
	OutQuests.Reset();
	TMap<FName, int32> Counts;
	for (const UKnightQuestDefinition* Quest : Quests)
	{
		if (Quest && !Quest->QuestId.IsNone()) ++Counts.FindOrAdd(KnightProgressionIds::Quest(Quest->QuestId));
	}
	for (UKnightQuestDefinition* Quest : Quests)
	{
		if (Quest && !Quest->QuestId.IsNone() && Counts.FindRef(KnightProgressionIds::Quest(Quest->QuestId)) == 1) OutQuests.Add(Quest);
	}
}

UKnightQuestDefinition* UKnightQuestCatalog::FindQuest(FName QuestId) const
{
	QuestId = KnightProgressionIds::Quest(QuestId);
	if (QuestId.IsNone()) return nullptr;
	UKnightQuestDefinition* Found = nullptr;
	for (UKnightQuestDefinition* Quest : Quests)
	{
		if (!Quest || KnightProgressionIds::Quest(Quest->QuestId) != QuestId) continue;
		if (Found) return nullptr;
		Found = Quest;
	}
	return Found;
}

bool UKnightQuestCatalog::IsQuestVisibleForProfile(FName QuestId, UGameInstance* GameInstance) const
{
	const auto* Quest = FindQuest(QuestId);
	const auto* Progress = GameInstance ? GameInstance->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
	if (!Quest || !Progress) return false;
	const bool bTutorial = Quest->Objective == EKnightQuestObjective::Tutorial;
	return bTutorial ? Quest->QuestId == KnightProgressionIds::TutorialQuest && Progress->RequiresTutorial() : !Progress->RequiresTutorial();
}

bool UKnightQuestCatalog::CanSelectQuest(FName QuestId, UGameInstance* GameInstance, FText& OutReason) const
{
	UKnightQuestDefinition* const Quest = FindQuest(QuestId);
	if (!Quest)
	{
		OutReason = LOCTEXT("UnknownQuest", "퀘스트가 없거나 ID가 중복됐습니다.");
		return false;
	}
	if (!IsQuestVisibleForProfile(QuestId, GameInstance))
	{
		OutReason = LOCTEXT("TutorialProgressGate", "현재 저장 슬롯에서 선택할 수 없는 퀘스트입니다.");
		return false;
	}
	if (!Quest->bContentEnabled)
	{
		OutReason = LOCTEXT("DisabledQuest", "이 퀘스트의 전투 연결이 아직 준비되지 않았습니다.");
		return false;
	}
	if (Quest->Objective == EKnightQuestObjective::Tutorial)
	{
		const auto* Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
		return Quest->HasValidConfiguration(OutReason) && Flow && Quest->StageId == KnightProgressionIds::TutorialStage
			&& Flow->CanLaunchStage(Quest->StageId, OutReason);
	}
	if (Quest->bMapExplorationOnly)
	{
		const UKnightGameFlowSubsystem* const Flow = GameInstance ? GameInstance->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
		const UknightProgressionSubsystem* const Progress = GameInstance ? GameInstance->GetSubsystem<UknightProgressionSubsystem>() : nullptr;
		FKnightStageDefinition Stage;
		const UknightRaidDefinition* Raid = Flow && Flow->FindStageDefinition(Quest->StageId, Stage)
			? Stage.RaidDefinition.LoadSynchronous() : nullptr;
		if (!Flow || !Progress || !Raid || Stage.bDevelopmentOnly || !Stage.bAllowMapExploration || Quest->Difficulty != EKnightQuestDifficulty::Normal
			|| Quest->QuestId.IsNone() || Quest->StageId.IsNone() || Quest->DisplayName.IsEmpty()
			|| !Quest->BossId.IsNone() || Quest->BossDefinition || !Quest->HardBossClass.IsNull()
			|| Quest->MoneyReward != 0 || Quest->FirstBossSocketSlots != 0
			|| !Quest->ClearRewards.IsEmpty() || !Quest->PartBreakRewards.IsEmpty()
			|| !Raid->IsWaitingForTargetMonster() || Raid->RequiredCompletedQuestId != TEXT("Quest_0002"))
		{
			OutReason = LOCTEXT("ExplorationNotReady", "맵 탐색 설정을 확인할 수 없습니다.");
			return false;
		}
		const auto* Saves = GameInstance->GetSubsystem<UknightSaveSubsystem>();
		if (!Saves || !Saves->HasPersistedQuestCompletion(Raid->RequiredCompletedQuestId))
		{
			OutReason = LOCTEXT("ExplorationLocked", "잔향 일반 퀘스트 클리어 후 맵 탐색 가능");
			return false;
		}
		return Flow->CanLaunchStage(Quest->StageId, OutReason);
	}
	if (!Quest->HasValidConfiguration(OutReason)) return false;
	const UKnightCodexData* const Codex = CodexData.LoadSynchronous();
	const FKnightCodexBossEntry* const CodexBoss = Codex
		? Codex->Bosses.FindByPredicate([Quest](const FKnightCodexBossEntry& Entry) { return Entry.BossId == Quest->BossId; })
		: nullptr;
	if (!CodexBoss || CodexBoss->MonsterDefinition != Quest->BossDefinition)
	{
		OutReason = LOCTEXT("CodexMismatch", "도감의 보스 ID와 몬스터 정의가 퀘스트와 다릅니다.");
		return false;
	}
	if (!GameInstance)
	{
		OutReason = LOCTEXT("NoGameInstance", "게임 진행 정보를 확인할 수 없습니다.");
		return false;
	}
	const UKnightGameFlowSubsystem* const Flow = GameInstance->GetSubsystem<UKnightGameFlowSubsystem>();
	const UknightProgressionSubsystem* const Progression = GameInstance->GetSubsystem<UknightProgressionSubsystem>();
	FKnightStageDefinition Stage;
	if (!Flow || !Progression || !Flow->FindStageDefinition(Quest->StageId, Stage)
		|| Stage.bDevelopmentOnly || Stage.RaidDefinition.IsNull())
	{
		OutReason = LOCTEXT("MissingStage", "스테이지 또는 레이드 정의가 연결되지 않았습니다.");
		return false;
	}
	const UknightRaidDefinition* const Raid = Stage.RaidDefinition.LoadSynchronous();
	if (!Raid || Raid->TargetMonster != Quest->BossDefinition)
	{
		OutReason = LOCTEXT("BossMismatch", "스테이지의 실제 레이드 대상이 퀘스트 보스와 다릅니다.");
		return false;
	}
	if (Quest->Difficulty == EKnightQuestDifficulty::Hard && !HasValidHardSocketPools(OutReason)) return false;
	// Both map availability and RequestStartQuest use this gate. Live settlement can
	// precede (or fail) its async save; only a successfully persisted quest unlocks content.
	const auto* Saves = GameInstance->GetSubsystem<UknightSaveSubsystem>();
	for (const FName Prerequisite : Quest->PrerequisiteQuestIds)
	{
		if (!FindQuest(Prerequisite) || !Saves || !Saves->HasPersistedQuestCompletion(Prerequisite))
		{
			OutReason = LOCTEXT("QuestLocked", "선행 퀘스트를 완료해야 합니다.");
			return false;
		}
	}
	if (!Quest->bRepeatable && Progression->IsQuestCompleted(Quest->QuestId))
	{
		OutReason = LOCTEXT("QuestComplete", "이미 완료한 퀘스트입니다.");
		return false;
	}
	return Flow->CanLaunchStage(Quest->StageId, OutReason);
}

bool UKnightQuestCatalog::HasValidHardSocketPools(FText& OutReason) const
{
	TSet<FPrimaryAssetId> Seen;
	for (const UKnightQuestDefinition* Quest : Quests)
	{
		if (!Quest || !Quest->bContentEnabled || Quest->Difficulty != EKnightQuestDifficulty::Hard) continue;
		if (!Quest->HasValidConfiguration(OutReason)) return false;
		for (const UknightSocketItemDefinition* Socket : Quest->HardSocketRewardPool)
		{
			if (Seen.Contains(Socket->GetPrimaryAssetId()))
			{
				OutReason = LOCTEXT("RepeatedHardSocket", "어려움 퀘스트 사이에 소켓 보상 배정이 중복됐습니다.");
				return false;
			}
			Seen.Add(Socket->GetPrimaryAssetId());
		}
	}
	OutReason = FText::GetEmpty();
	return true;
}

const UKnightQuestCatalog* UKnightQuestSettings::LoadCatalog()
{
	const TSoftObjectPtr<UKnightQuestCatalog>& Reference = GetDefault<UKnightQuestSettings>()->Catalog;
	return Reference.IsNull() ? nullptr : Reference.LoadSynchronous();
}

#undef LOCTEXT_NAMESPACE

#if WITH_EDITOR
#define LOCTEXT_NAMESPACE "KnightQuestData"

EDataValidationResult UKnightQuestDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);
	auto Error = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};
	if (QuestId.IsNone())
	{
		Error(LOCTEXT("ValidateNoQuestId", "QuestId가 비어 있습니다. 진행 저장과 선행 조건이 이 키를 씁니다."));
	}
	// 선행 조건이 자기 자신을 가리키면 영원히 열리지 않는다.
	TSet<FName> Prerequisites;
	for (const FName Prerequisite : PrerequisiteQuestIds)
	{
		if (Prerequisite.IsNone())
		{
			Error(LOCTEXT("ValidateEmptyPrerequisite", "PrerequisiteQuestIds에 빈 칸이 있습니다."));
		}
		else if (Prerequisite == QuestId)
		{
			Error(LOCTEXT("ValidateSelfPrerequisite", "PrerequisiteQuestIds에 자기 자신이 들어 있어 퀘스트가 열리지 않습니다."));
		}
		else if (Prerequisites.Contains(Prerequisite))
		{
			Context.AddWarning(FText::Format(LOCTEXT("ValidateDuplicatePrerequisite", "PrerequisiteQuestIds에 {0}이(가) 두 번 들어 있습니다."), FText::FromName(Prerequisite)));
		}
		Prerequisites.Add(Prerequisite);
	}
	for (int32 Index = 0; Index < ClearRewards.Num(); ++Index)
	{
		if (!ValidateknightRaidReward(ClearRewards[Index], FString::Printf(TEXT("ClearRewards[%d]"), Index), Context))
		{
			Result = EDataValidationResult::Invalid;
		}
	}
	for (int32 Index = 0; Index < PartBreakRewards.Num(); ++Index)
	{
		if (!ValidateknightRaidReward(PartBreakRewards[Index].Reward, FString::Printf(TEXT("PartBreakRewards[%d]"), Index), Context))
		{
			Result = EDataValidationResult::Invalid;
		}
	}
	// 켜진 보스 퀘스트만 실행 조건을 그대로 검사한다. 꺼진 퀘스트와 맵 탐색 전용은 미완성이어도 된다.
	FText Reason;
	if (bContentEnabled && !bMapExplorationOnly && !HasValidConfiguration(Reason))
	{
		Error(FText::Format(LOCTEXT("ValidateConfiguration", "켜진 퀘스트인데 실행 조건이 맞지 않습니다: {0}"), Reason));
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
#endif
