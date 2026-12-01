#include "GameFlow/KnightStageCatalog.h"

#if WITH_EDITORONLY_DATA
void UKnightStageCatalog::Serialize(FArchive& Ar)
{
	if (Ar.IsCooking() && Ar.IsSaving())
	{
		// Keep editor test destinations out of the serialized travel catalog and its soft dependencies.
		TArray<FKnightStageDefinition> Playable = Stages.FilterByPredicate(
			[](const FKnightStageDefinition& Stage) { return !Stage.bDevelopmentOnly; });
		Swap(Stages, Playable);
		Super::Serialize(Ar);
		Swap(Stages, Playable);
		return;
	}
	Super::Serialize(Ar);
}
#endif
