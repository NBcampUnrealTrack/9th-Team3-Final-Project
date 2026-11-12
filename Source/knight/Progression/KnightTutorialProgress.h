#pragma once

#include "CoreMinimal.h"
#include "KnightTutorialProgress.generated.h"

/** Explicit outcome for one save slot. Never inferred from map entry or boss/stage records. */
UENUM(BlueprintType)
enum class EKnightTutorialProgress : uint8
{
	Incomplete,
	Completed,
	Skipped
};
