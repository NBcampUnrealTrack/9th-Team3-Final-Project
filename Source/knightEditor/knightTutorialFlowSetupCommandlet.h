#pragma once
#include "Commandlets/Commandlet.h"
#include "knightTutorialFlowSetupCommandlet.generated.h"

UCLASS()
class UknightTutorialFlowSetupCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UknightTutorialFlowSetupCommandlet() { IsClient = false; IsServer = false; IsEditor = true; LogToConsole = true; }
	virtual int32 Main(const FString& Params) override;
};
