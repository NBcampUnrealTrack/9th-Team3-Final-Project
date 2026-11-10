#pragma once
#include "Commandlets/Commandlet.h"
#include "knightCraftUnlockCheckCommandlet.generated.h"

/** Explicit recipe migration and isolated quest/crafting regression checks. */
UCLASS()
class UknightCraftUnlockCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
