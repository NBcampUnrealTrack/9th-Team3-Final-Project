#include "AbilitySystem/Effects/knightGameplayEffect_DamageTick.h"

#include "AbilitySystem/Executions/knightDamageExecution.h"

UknightGameplayEffect_DamageTick::UknightGameplayEffect_DamageTick(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 걸리는 순간 한 번 실행하고(주기가 지속 시간보다 길다) 바로 끝난다. 지속 효과라 피격 반응은 나가지 않는다.
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(0.05f));
	Period = FScalableFloat(1.f);
	bExecutePeriodicEffectOnApplication = true;

	FGameplayEffectExecutionDefinition Execution;
	Execution.CalculationClass = UknightDamageExecution::StaticClass();
	Executions.Add(Execution);
}
