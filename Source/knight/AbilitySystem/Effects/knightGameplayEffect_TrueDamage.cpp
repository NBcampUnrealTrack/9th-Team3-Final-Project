#include "AbilitySystem/Effects/knightGameplayEffect_TrueDamage.h"

#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "System/knightGameplayTags.h"

UknightGameplayEffect_TrueDamage::UknightGameplayEffect_TrueDamage(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FSetByCallerFloat Damage;
	Damage.DataTag = knightGameplayTags::SetByCaller_Damage;
	FGameplayModifierInfo Modifier;
	Modifier.Attribute = UknightCoreAttributeSet::GetDamageAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Damage);
	Modifiers.Add(Modifier);
}
