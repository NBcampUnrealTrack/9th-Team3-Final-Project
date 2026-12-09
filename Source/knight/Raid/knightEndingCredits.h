#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace KnightEndingCredits
{
	/** Covers the current viewport through lobby travel. OnFinished requests the existing return. */
	bool Play(UGameInstance& GameInstance, TFunction<void()> OnFinished);
}
