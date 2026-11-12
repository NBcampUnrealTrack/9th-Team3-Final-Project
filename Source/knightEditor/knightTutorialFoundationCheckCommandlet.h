#pragma once

#include "Commandlets/Commandlet.h"
#include "knightTutorialFoundationCheckCommandlet.generated.h"

/** Phase-one asset authoring and isolated save compatibility checks. Never invokes tutorial gameplay. */
UCLASS()
class UknightTutorialFoundationCheckCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
