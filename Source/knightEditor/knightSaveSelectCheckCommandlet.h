#pragma once
#include "Commandlets/Commandlet.h"
#include "knightSaveSelectCheckCommandlet.generated.h"

/** Renders the real save-page widgets against fresh, isolated save files. */
UCLASS()
class UknightSaveSelectCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
