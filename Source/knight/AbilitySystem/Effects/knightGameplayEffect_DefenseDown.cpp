#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Engine/World.h"
#include "GameplayEffectComponents/TargetTagRequirementsGameplayEffectComponent.h"
#include "System/knightGameplayTags.h"

namespace
{
	const FActiveGameplayEffect* FindActiveDefenseDown(const UAbilitySystemComponent* ASC)
	{
		if (!ASC)
		{
			return nullptr;
		}
		FGameplayEffectQuery Query;
		Query.CustomMatchDelegate.BindLambda([](const FActiveGameplayEffect& Effect)
		{
			return !Effect.IsPendingRemove && Effect.Spec.Def && Effect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>();
		});
		for (const FActiveGameplayEffectHandle Handle : ASC->GetActiveEffects(Query))
		{
			if (const FActiveGameplayEffect* const ActiveEffect = ASC->GetActiveGameplayEffect(Handle))
			{
				return ActiveEffect;
			}
		}
		return nullptr;
	}
}

float UknightMMC_DefenseDown::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	const int32 Stacks = FMath::Max(1, Spec.GetStackCount());
	const UknightGameplayEffect_DefenseDown* const Def = Cast<UknightGameplayEffect_DefenseDown>(Spec.Def);
	const float ReductionPerStack = Def ? Def->DefenseReductionPerStack : 0.25f;
	const float MinMultiplier = Def ? Def->MinDefenseMultiplier : 0.25f;
	return FMath::Clamp(1.f - ReductionPerStack * static_cast<float>(Stacks), MinMultiplier, 1.f);
}

bool UknightDefenseDownStackRefreshComponent::OnActiveGameplayEffectAdded(FActiveGameplayEffectsContainer& ActiveGEContainer, FActiveGameplayEffect& ActiveGE) const
{
	TWeakObjectPtr<UAbilitySystemComponent> WeakASC(ActiveGEContainer.Owner);
	ActiveGE.EventSet.OnStackChanged.AddLambda([WeakASC](FActiveGameplayEffectHandle Handle, int32 NewStackCount, int32 OldStackCount)
	{
		if (NewStackCount != OldStackCount && NewStackCount > 0)
		{
			if (UAbilitySystemComponent* const ASC = WeakASC.Get())
			{
				ASC->UpdateActiveGameplayEffectSetByCallerMagnitudes(Handle, {});
			}
		}
	});
	return true;
}

UknightGameplayEffect_DefenseDown::UknightGameplayEffect_DefenseDown(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(10.f));

	FCustomCalculationBasedFloat CustomCalc;
	CustomCalc.CalculationClassMagnitude = UknightMMC_DefenseDown::StaticClass();

	FGameplayModifierInfo Modifier;
	Modifier.Attribute = UknightCoreAttributeSet::GetDefenseAttribute();
	Modifier.ModifierOp = EGameplayModOp::MultiplyCompound;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(CustomCalc);
	Modifiers.Add(Modifier);

	// SetStackingType·bFactorInStackCount는 5.8에서 모듈 외부 공개가 제한되어 프로퍼티를 직접 설정한다.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	bFactorInStackCount = false;
	StackingType = EGameplayEffectStackingType::AggregateByTarget;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	StackLimitCount = 3;
	StackDurationRefreshPolicy = EGameplayEffectStackingDurationPolicy::RefreshOnSuccessfulApplication;
	StackPeriodResetPolicy = EGameplayEffectStackingPeriodPolicy::NeverReset;
	StackExpirationPolicy = EGameplayEffectStackingExpirationPolicy::RemoveSingleStackAndRefreshDuration;

	// 죽으면 즉시 해제되고 죽은 대상에는 새로 걸리지 않는다.
	UTargetTagRequirementsGameplayEffectComponent* const TagRequirements =
		CreateDefaultSubobject<UTargetTagRequirementsGameplayEffectComponent>(TEXT("TagRequirements"));
	TagRequirements->ApplicationTagRequirements.IgnoreTags.AddTag(knightGameplayTags::State_Dead);
	TagRequirements->RemovalTagRequirements.RequireTags.AddTag(knightGameplayTags::State_Dead);
	GEComponents.Add(TagRequirements);

	UknightDefenseDownStackRefreshComponent* const StackRefresh =
		CreateDefaultSubobject<UknightDefenseDownStackRefreshComponent>(TEXT("StackRefresh"));
	GEComponents.Add(StackRefresh);

	// 걸려 있는 동안 GameplayCue.DefenseDown 태그·큐가 유지된다(GCN_DefenseDown_Loop & StatusFeedback).
	GameplayCues.Add(FGameplayEffectCue(knightGameplayTags::GameplayCue_DefenseDown, 0.f, 3.f));
}

int32 UknightGameplayEffect_DefenseDown::GetActiveStackCount(const UAbilitySystemComponent* ASC)
{
	const FActiveGameplayEffect* const Active = FindActiveDefenseDown(ASC);
	return Active ? Active->Spec.GetStackCount() : 0;
}

int32 UknightGameplayEffect_DefenseDown::GetActiveStackAndTimeRemaining(const UAbilitySystemComponent* ASC, float& OutTimeRemaining)
{
	const FActiveGameplayEffect* const Active = FindActiveDefenseDown(ASC);
	if (!Active)
	{
		OutTimeRemaining = 0.f;
		return 0;
	}
	const UWorld* const World = ASC ? ASC->GetWorld() : nullptr;
	OutTimeRemaining = World ? FMath::Max(0.f, Active->GetTimeRemaining(static_cast<float>(World->GetTimeSeconds()))) : 0.f;
	return Active->Spec.GetStackCount();
}

bool UknightGameplayEffect_DefenseDown::RefreshActiveDurationOnly(UAbilitySystemComponent* TargetASC, float MinElapsedToRefresh)
{
	const FActiveGameplayEffect* const Active = FindActiveDefenseDown(TargetASC);
	const UWorld* const World = TargetASC ? TargetASC->GetWorld() : nullptr;
	if (!Active || !World)
	{
		return false;
	}
	const float Elapsed = FMath::Max(0.f, static_cast<float>(World->GetTimeSeconds()) - Active->StartWorldTime);
	if (Elapsed < MinElapsedToRefresh)
	{
		return false;
	}
	if (Elapsed > 0.f)
	{
		TargetASC->ModifyActiveEffectStartTime(Active->Handle, Elapsed);
	}
	return true;
}

bool UknightGameplayEffect_DefenseDown::IsWithinRecentApplicationGrace(const UAbilitySystemComponent* TargetASC, float GraceSeconds)
{
	const FActiveGameplayEffect* const Active = FindActiveDefenseDown(TargetASC);
	const UWorld* const World = TargetASC ? TargetASC->GetWorld() : nullptr;
	if (!Active || !World)
	{
		return false;
	}
	const float Elapsed = static_cast<float>(World->GetTimeSeconds()) - Active->StartWorldTime;
	return Elapsed >= 0.f && Elapsed < GraceSeconds;
}
