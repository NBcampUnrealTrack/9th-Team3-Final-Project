#include "Raid/knightRaidIntroDefinition.h"
#include "Animation/AnimSequence.h"

float UknightRaidIntroDefinition::TravelDuration() const
{
	return Flight ? Flight->GetPlayLength() : WalkDuration;
}

