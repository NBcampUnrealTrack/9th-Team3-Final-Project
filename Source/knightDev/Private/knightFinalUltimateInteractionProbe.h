#pragma once

#include "CoreMinimal.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Raid/knightRaidTypes.h"
#include "knightFinalUltimateInteractionProbe.generated.h"

UCLASS()
class UknightFinalUltimateInteractionProbe : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void Capture(AknightMonsterCharacterBase* Boss, int32 Round, EknightUltimateInteraction Interaction, FGuid RequestId)
	{
		LastBoss = Boss;
		LastRound = Round;
		LastKind = Interaction;
		LastId = RequestId;
		++Requests;
	}

	TWeakObjectPtr<AknightMonsterCharacterBase> LastBoss;
	int32 LastRound = 0;
	int32 Requests = 0;
	EknightUltimateInteraction LastKind = EknightUltimateInteraction::None;
	FGuid LastId;
};
