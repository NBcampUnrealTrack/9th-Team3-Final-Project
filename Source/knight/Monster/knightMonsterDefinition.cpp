#include "Monster/knightMonsterDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"

#define LOCTEXT_NAMESPACE "knightMonsterDefinition"

EDataValidationResult UknightMonsterDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);
	auto Error = [&Context, &Result](const FText& Message)
	{
		Context.AddError(Message);
		Result = EDataValidationResult::Invalid;
	};

	if (DisplayName.IsEmpty())
	{
		Context.AddWarning(LOCTEXT("NoDisplayName", "DisplayName이 비어 있어 HUD·도감에 이름이 나오지 않습니다."));
	}
	if (AbilitySets.IsEmpty())
	{
		Context.AddWarning(LOCTEXT("NoAbilitySets", "AbilitySets가 비어 있어 공격과 능력치 초기화가 없습니다."));
	}
	for (int32 Index = 0; Index < AbilitySets.Num(); ++Index)
	{
		if (!AbilitySets[Index])
		{
			Error(FText::Format(LOCTEXT("EmptyAbilitySet", "AbilitySets[{0}]가 비어 있습니다."), Index));
		}
	}

	// 분노 문턱은 높은 체력에서 낮은 체력 순으로 하나씩 넘는다(knightMonsterCharacterBase). 0~1 밖이면 넘을 수 없다.
	for (int32 Index = 0; Index < EnrageThresholdHealthRatios.Num(); ++Index)
	{
		const float Ratio = EnrageThresholdHealthRatios[Index];
		if (Ratio <= 0.f || Ratio >= 1.f)
		{
			Error(FText::Format(LOCTEXT("ThresholdRange", "EnrageThresholdHealthRatios[{0}]({1})는 0과 1 사이여야 합니다."), Index, Ratio));
		}
		else if (Index > 0 && Ratio >= EnrageThresholdHealthRatios[Index - 1])
		{
			Context.AddWarning(FText::Format(LOCTEXT("ThresholdOrder", "EnrageThresholdHealthRatios[{0}]가 앞 칸보다 크거나 같습니다. 높은 비율부터 차례로 적어야 순서대로 넘습니다."), Index));
		}
	}
	if (RangedMinDistance > RangedMaxDistance)
	{
		Error(LOCTEXT("RangedDistance", "RangedMinDistance가 RangedMaxDistance보다 큽니다."));
	}
	if ((TurnLeftMontage || TurnRightMontage) && TurnMontageMinAngle > TurnMontageMaxAngle)
	{
		Error(LOCTEXT("TurnAngle", "TurnMontageMinAngle이 TurnMontageMaxAngle보다 큽니다."));
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
#endif
