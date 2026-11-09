#pragma once
#include "Commandlets/Commandlet.h"
#include "knightSaveSelectAssetsCommandlet.generated.h"

/** Targeted save-page rebuild. Does not rebuild Home, Settings, intro or save data. */
UCLASS()
class UknightSaveSelectAssetsCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
