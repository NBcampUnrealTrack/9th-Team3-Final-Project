#pragma once
#include "Commandlets/Commandlet.h"
#include "knightPreIntegrationCleanupCommandlet.generated.h"

UCLASS()
class UknightPreIntegrationCleanupCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UknightPreIntegrationCleanupCommandlet() { IsClient = false; IsServer = false; IsEditor = true; LogToConsole = true; }
	virtual int32 Main(const FString& Params) override;
};
