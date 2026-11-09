#pragma once
#include "Commandlets/Commandlet.h"
#include "knightMaintenanceCorrectionsCheckCommandlet.generated.h"

/** Opt-in isolated persistence checks and a targeted patch of the existing modal background. */
UCLASS()
class UknightMaintenanceCorrectionsCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
