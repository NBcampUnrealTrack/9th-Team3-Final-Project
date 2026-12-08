#pragma once

#include "CoreMinimal.h"
#include "KnightQuestTypes.generated.h"

UENUM(BlueprintType)
enum class EKnightQuestDifficulty : uint8
{
	Normal,
	Hard
};

/** One accepted quest request paired with the raid's existing RunId. Never persisted as completion state. */
USTRUCT(BlueprintType)
struct KNIGHT_API FKnightQuestRunContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid RunId;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FName QuestId;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FName StageId;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FName BossId;

	/** Save slot selected when the launch was accepted. Never infer it from the result screen. */
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FString SlotId;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EKnightQuestDifficulty Difficulty = EKnightQuestDifficulty::Normal;

	/** Authored, localized title of the accepted quest, carried through settlement with this run. */
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText DisplayName;

	bool IsValid() const
	{
		return RunId.IsValid() && !QuestId.IsNone() && !StageId.IsNone() && !BossId.IsNone() && !SlotId.IsEmpty();
	}
};
