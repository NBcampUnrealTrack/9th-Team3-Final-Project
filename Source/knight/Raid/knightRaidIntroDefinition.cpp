#include "Raid/knightRaidIntroDefinition.h"
#include "Animation/AnimSequence.h"

float UknightRaidIntroDefinition::TravelDuration() const
{
	return Flight ? LandingTime() + (Flight->GetPlayLength() - TouchdownTime) : WalkDuration;
}

bool UknightRaidIntroDefinition::HasValidFlightCurve() const
{
	const auto& Keys = FlightProgress.GetRichCurveConst()->GetConstRefOfKeys();
	if (Keys.Num() < 2 || Keys[0].Time != 0.f || Keys[0].Value != 0.f ||
		Keys.Last().Time != 1.f || Keys.Last().Value != 1.f) return false;

	for (int32 Index = 1; Index < Keys.Num(); ++Index)
	{
		const FRichCurveKey& A = Keys[Index - 1];
		const FRichCurveKey& B = Keys[Index];
		if (!(B.Time > A.Time && B.Value > A.Value)) return false;
		if (A.InterpMode == RCIM_Linear) continue;
		// Ordered Bezier handles guarantee every cubic segment moves forward between its keys.
		const float Slope = (B.Value - A.Value) / (B.Time - A.Time);
		if (A.InterpMode != RCIM_Cubic || A.TangentWeightMode != RCTWM_WeightedNone || B.TangentWeightMode != RCTWM_WeightedNone ||
			!(A.LeaveTangent > 0.f && B.ArriveTangent > 0.f && A.LeaveTangent + B.ArriveTangent <= 3.f * Slope)) return false;
	}
	return true;
}

