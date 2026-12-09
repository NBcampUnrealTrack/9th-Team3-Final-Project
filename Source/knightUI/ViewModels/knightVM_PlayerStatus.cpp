#include "ViewModels/knightVM_PlayerStatus.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_DefenseDown.h"
#include "Combat/knightGroggyFeedbackComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "Monster/knightMonsterPartData.h"
#include "Monster/knightMonsterPartShellComponent.h"
#include "System/knightGameplayTags.h"

namespace
{
	const FGameplayTag& PerfectGuardEventTag()
	{
		static const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("Event.ParrySucceeded"), false);
		return Tag;
	}
}

void UknightVM_PlayerStatus::Bind(UAbilitySystemComponent* InASC, UknightTargetLockComponent* InTargetLock)
{
	Unbind();
	BoundASC = InASC;
	BoundTargetLock = InTargetLock;

	if (InASC)
	{
		const FGameplayAttribute Attributes[] = {
			UknightCoreAttributeSet::GetHealthAttribute(),
			UknightCoreAttributeSet::GetMaxHealthAttribute(),
			UknightAttributeSet::GetBoostGaugeAttribute(),
			UknightAttributeSet::GetMaxBoostGaugeAttribute(),
			UknightAttributeSet::GetHeadHealthAttribute(),
			UknightAttributeSet::GetMaxHeadHealthAttribute(),
			UknightAttributeSet::GetTorsoHealthAttribute(),
			UknightAttributeSet::GetMaxTorsoHealthAttribute(),
			UknightAttributeSet::GetArmsHealthAttribute(),
			UknightAttributeSet::GetMaxArmsHealthAttribute(),
			UknightAttributeSet::GetLegsHealthAttribute(),
			UknightAttributeSet::GetMaxLegsHealthAttribute(),
			UknightCoreAttributeSet::GetPoiseAttribute(),
			UknightCoreAttributeSet::GetMaxPoiseAttribute(),
			UknightAttributeSet::GetRepairKitCountAttribute(),
			UknightAttributeSet::GetMaxRepairKitCountAttribute(),
			UknightAttributeSet::GetRepairKitGaugeAttribute()
		};
		for (const FGameplayAttribute& Attribute : Attributes)
		{
			AttributeHandles.Emplace(Attribute, InASC->GetGameplayAttributeValueChangeDelegate(Attribute).AddUObject(this, &ThisClass::HandleAttributeChanged));
		}
		OverheatedHandle = InASC->RegisterGameplayTagEvent(knightGameplayTags::State_Overheated, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleOverheatedChanged);
		DefenseDownTagHandle = InASC->RegisterGameplayTagEvent(knightGameplayTags::GameplayCue_DefenseDown, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleDefenseDownTagChanged);
		DeadTagHandle = InASC->RegisterGameplayTagEvent(knightGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleDeadTagChanged);
		DefenseDownEffectAddedHandle = InASC->OnActiveGameplayEffectAddedDelegateToSelf
			.AddUObject(this, &ThisClass::HandleActiveGameplayEffectAdded);
		DefenseDownEffectRemovedHandle = InASC->OnAnyGameplayEffectRemovedDelegate()
			.AddUObject(this, &ThisClass::HandleActiveGameplayEffectRemoved);
		GroggyHandle = InASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Groggy, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleGroggyChanged);
		KnockdownHandle = InASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &ThisClass::HandleKnockdownChanged);
		if (PerfectGuardEventTag().IsValid())
			PerfectGuardHandle = InASC->GenericGameplayEventCallbacks.FindOrAdd(PerfectGuardEventTag())
				.AddUObject(this, &ThisClass::HandleGuardFeedback, true);
		GuardHandle = InASC->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Guarded)
			.AddUObject(this, &ThisClass::HandleGuardFeedback, false);
		if (const UknightCoreAttributeSet* Core = InASC->GetSet<UknightCoreAttributeSet>())
			DamageHandle = Core->OnDamaged.AddUObject(this, &ThisClass::HandlePlayerDamaged);
		if (UknightGroggyFeedbackComponent* const Feedback = InASC->GetAvatarActor() ? InASC->GetAvatarActor()->FindComponentByClass<UknightGroggyFeedbackComponent>() : nullptr)
		{
			BoundGroggyFeedback = Feedback;
			GroggyPresentationHandle = Feedback->OnPresentationEvent.AddWeakLambda(this, [this](bool bImpact) { OnGroggyPresentation.Broadcast(bImpact); });
		}
		for (int32 Index = 0; Index < static_cast<int32>(EknightBodyPart::Count); ++Index)
		{
			const EknightBodyPart Part = static_cast<EknightBodyPart>(Index);
			PartBrokenHandles[Index] = InASC->RegisterGameplayTagEvent(UknightPartHealthComponent::GetBrokenTag(Part), EGameplayTagEventType::NewOrRemoved)
				.AddUObject(this, &ThisClass::HandlePartBrokenChanged, Part);
		}
	}
	if (InTargetLock)
	{
		InTargetLock->OnLockOnTargetChanged.AddUniqueDynamic(this, &ThisClass::HandleLockOnChanged);
	}
	RefreshAll();
}

void UknightVM_PlayerStatus::Unbind()
{
	if (UAbilitySystemComponent* const ASC = BoundASC.Get())
	{
		for (const TPair<FGameplayAttribute, FDelegateHandle>& Entry : AttributeHandles)
		{
			ASC->GetGameplayAttributeValueChangeDelegate(Entry.Key).Remove(Entry.Value);
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Overheated, EGameplayTagEventType::NewOrRemoved).Remove(OverheatedHandle);
		ASC->RegisterGameplayTagEvent(knightGameplayTags::GameplayCue_DefenseDown, EGameplayTagEventType::NewOrRemoved).Remove(DefenseDownTagHandle);
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved).Remove(DeadTagHandle);
		ASC->OnActiveGameplayEffectAddedDelegateToSelf.Remove(DefenseDownEffectAddedHandle);
		ASC->OnAnyGameplayEffectRemovedDelegate().Remove(DefenseDownEffectRemovedHandle);
		if (BoundDefenseDownHandle.IsValid() && DefenseDownStackChangeHandle.IsValid())
		{
			if (FOnActiveGameplayEffectStackChange* const StackDelegate = ASC->OnGameplayEffectStackChangeDelegate(BoundDefenseDownHandle))
			{
				StackDelegate->Remove(DefenseDownStackChangeHandle);
			}
		}
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Groggy, EGameplayTagEventType::NewOrRemoved).Remove(GroggyHandle);
		ASC->RegisterGameplayTagEvent(knightGameplayTags::State_HitReact_Knockdown, EGameplayTagEventType::NewOrRemoved).Remove(KnockdownHandle);
		if (auto* Callbacks = ASC->GenericGameplayEventCallbacks.Find(PerfectGuardEventTag()))
			Callbacks->Remove(PerfectGuardHandle);
		if (auto* Callbacks = ASC->GenericGameplayEventCallbacks.Find(knightGameplayTags::Event_Guarded))
			Callbacks->Remove(GuardHandle);
		if (const UknightCoreAttributeSet* Core = ASC->GetSet<UknightCoreAttributeSet>())
			Core->OnDamaged.Remove(DamageHandle);
		for (int32 Index = 0; Index < static_cast<int32>(EknightBodyPart::Count); ++Index)
		{
			ASC->RegisterGameplayTagEvent(UknightPartHealthComponent::GetBrokenTag(static_cast<EknightBodyPart>(Index)), EGameplayTagEventType::NewOrRemoved)
				.Remove(PartBrokenHandles[Index]);
		}
	}
	if (UknightTargetLockComponent* const TargetLock = BoundTargetLock.Get())
	{
		TargetLock->OnLockOnTargetChanged.RemoveDynamic(this, &ThisClass::HandleLockOnChanged);
	}
	if (UknightGroggyFeedbackComponent* const Feedback = BoundGroggyFeedback.Get())
	{
		Feedback->OnPresentationEvent.Remove(GroggyPresentationHandle);
	}
	BoundGroggyFeedback.Reset();
	GroggyPresentationHandle.Reset();
	KnockdownHandle.Reset();
	PerfectGuardHandle.Reset();
	GuardHandle.Reset();
	DamageHandle.Reset();
	BindParts(nullptr);
	AttributeHandles.Reset();
	OverheatedHandle.Reset();
	DefenseDownTagHandle.Reset();
	DeadTagHandle.Reset();
	DefenseDownEffectAddedHandle.Reset();
	DefenseDownEffectRemovedHandle.Reset();
	DefenseDownStackChangeHandle.Reset();
	BoundDefenseDownHandle.Invalidate();
	GroggyHandle.Reset();
	for (FDelegateHandle& Handle : PartBrokenHandles)
	{
		Handle.Reset();
	}
	BoundASC.Reset();
	BoundTargetLock.Reset();
}

void UknightVM_PlayerStatus::HandleGuardFeedback(const FGameplayEventData* Payload, bool bPerfect)
{
	const UAbilitySystemComponent* ASC = BoundASC.Get();
	if (Payload && ASC && Payload->Target.Get() && Payload->Target.Get() == ASC->GetAvatarActor())
		OnGuardFeedback.Broadcast(bPerfect);
}

void UknightVM_PlayerStatus::HandlePlayerDamaged(AActor*, AActor*, const FGameplayEffectSpec* Spec, float Damage, float, float)
{
	const UAbilitySystemComponent* ASC = BoundASC.Get();
	const AActor* Pawn = ASC ? ASC->GetAvatarActor() : nullptr;
	const auto* Parts = Pawn ? Pawn->FindComponentByClass<UknightPartHealthComponent>() : nullptr;
	const FHitResult* Hit = Spec ? Spec->GetContext().GetHitResult() : nullptr;
	if (!Parts || !Hit || Damage <= 0.f) return;

	const FGameplayTag HitPart = Parts->ResolveHitPartTag(*Hit);
	if (!HitPart.IsValid()) return;
	for (int32 Index = 0; Index < static_cast<int32>(EknightBodyPart::Count); ++Index)
	{
		const auto Part = static_cast<EknightBodyPart>(Index);
		if (HitPart == UknightPartHealthComponent::GetPartTag(Part))
		{
			OnPlayerPartHit.Broadcast(Part);
			break;
		}
	}
}

void UknightVM_PlayerStatus::RefreshAll()
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	bool bFound = false;
	UE_MVVM_SET_PROPERTY_VALUE(Health, ASC ? ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetHealthAttribute(), bFound) : 0.f);
	UE_MVVM_SET_PROPERTY_VALUE(MaxHealth, ASC ? ASC->GetGameplayAttributeValue(UknightCoreAttributeSet::GetMaxHealthAttribute(), bFound) : 0.f);
	// 스테미너 가불로 음수가 될 수 있다. 화면에는 0으로 보인다.
	RawBoostGauge = ASC ? ASC->GetGameplayAttributeValue(UknightAttributeSet::GetBoostGaugeAttribute(), bFound) : 0.f;
	UE_MVVM_SET_PROPERTY_VALUE(BoostGauge, FMath::Max(0.f, RawBoostGauge));
	UE_MVVM_SET_PROPERTY_VALUE(MaxBoostGauge, ASC ? ASC->GetGameplayAttributeValue(UknightAttributeSet::GetMaxBoostGaugeAttribute(), bFound) : 0.f);
	UE_MVVM_SET_PROPERTY_VALUE(bOverheated, ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Overheated));
	BindExistingDefenseDownEffect();
	RefreshDefenseDownStacks();
	UE_MVVM_SET_PROPERTY_VALUE(bGroggy, ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Groggy));
	int32 Broken = 0;
	for (int32 Index = 0; Index < static_cast<int32>(EknightBodyPart::Count); ++Index)
	{
		if (ASC && ASC->HasMatchingGameplayTag(UknightPartHealthComponent::GetBrokenTag(static_cast<EknightBodyPart>(Index))))
		{
			Broken |= 1 << Index;
		}
	}
	UE_MVVM_SET_PROPERTY_VALUE(BrokenParts, Broken);
	RefreshPercents();
	RefreshKnightParts();

	const UknightTargetLockComponent* const TargetLock = BoundTargetLock.Get();
	HandleLockOnChanged(TargetLock ? TargetLock->GetLockedTarget() : nullptr, TargetLock ? TargetLock->GetLockedPartTag() : FGameplayTag());
}

void UknightVM_PlayerStatus::RefreshPercents()
{
	UE_MVVM_SET_PROPERTY_VALUE(HealthPercent, MaxHealth > 0.f ? Health / MaxHealth : 0.f);
	UE_MVVM_SET_PROPERTY_VALUE(BoostPercent, MaxBoostGauge > 0.f ? BoostGauge / MaxBoostGauge : 0.f);
	UE_MVVM_SET_PROPERTY_VALUE(BoostDebtPercent, MaxBoostGauge > 0.f ? FMath::Clamp(-RawBoostGauge / MaxBoostGauge, 0.f, 1.f) : 0.f);
}

void UknightVM_PlayerStatus::HandleAttributeChanged(const FOnAttributeChangeData& Data)
{
	if (Data.Attribute == UknightCoreAttributeSet::GetHealthAttribute())
	{
		UE_MVVM_SET_PROPERTY_VALUE(Health, Data.NewValue);
	}
	else if (Data.Attribute == UknightCoreAttributeSet::GetMaxHealthAttribute())
	{
		UE_MVVM_SET_PROPERTY_VALUE(MaxHealth, Data.NewValue);
	}
	else if (Data.Attribute == UknightAttributeSet::GetBoostGaugeAttribute())
	{
		RawBoostGauge = Data.NewValue;
		UE_MVVM_SET_PROPERTY_VALUE(BoostGauge, FMath::Max(0.f, Data.NewValue));
	}
	else if (Data.Attribute == UknightAttributeSet::GetMaxBoostGaugeAttribute())
	{
		UE_MVVM_SET_PROPERTY_VALUE(MaxBoostGauge, Data.NewValue);
	}
	else
	{
		RefreshKnightParts();
	}
	RefreshPercents();
}

void UknightVM_PlayerStatus::HandleGroggyChanged(const FGameplayTag Tag, int32 NewCount)
{
	UE_MVVM_SET_PROPERTY_VALUE(bGroggy, NewCount > 0);
}

void UknightVM_PlayerStatus::HandleKnockdownChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		OnPlayerKnockdown.Broadcast();
	}
}

bool UknightVM_PlayerStatus::IsGroggyPresentationActive() const
{
	const UknightGroggyFeedbackComponent* const Feedback = BoundGroggyFeedback.Get();
	return Feedback && Feedback->IsPresentationActive();
}

void UknightVM_PlayerStatus::HandlePartBrokenChanged(const FGameplayTag Tag, int32 NewCount, EknightBodyPart Part)
{
	// Follows the part health component's tag instead of re-checking health: a broken part stays broken
	// until it is repaired to 1 or more, so health dipping back to 0 in between is not a new break.
	const int32 Bit = 1 << static_cast<int32>(Part);
	UE_MVVM_SET_PROPERTY_VALUE(BrokenParts, NewCount > 0 ? BrokenParts | Bit : BrokenParts & ~Bit);
	if (NewCount > 0)
	{
		OnPlayerPartBroken.Broadcast(Part);
	}
}

float UknightVM_PlayerStatus::GetPartHealthPercent(EknightBodyPart Part) const
{
	switch (Part)
	{
	case EknightBodyPart::Head: return HeadHealthPercent;
	case EknightBodyPart::Torso: return TorsoHealthPercent;
	case EknightBodyPart::Arms: return ArmsHealthPercent;
	case EknightBodyPart::Legs: return LegsHealthPercent;
	default: return 1.f;
	}
}

void UknightVM_PlayerStatus::RefreshKnightParts()
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	const auto Value = [ASC](const FGameplayAttribute& Attribute)
	{
		bool bFound = false;
		return ASC ? ASC->GetGameplayAttributeValue(Attribute, bFound) : 0.f;
	};
	// A part with no maximum (no attribute set yet) reads as intact rather than broken.
	const auto Percent = [&Value](const FGameplayAttribute& Current, const FGameplayAttribute& Max)
	{
		const float MaxValue = Value(Max);
		return MaxValue > 0.f ? FMath::Clamp(Value(Current) / MaxValue, 0.f, 1.f) : 1.f;
	};
	UE_MVVM_SET_PROPERTY_VALUE(HeadHealthPercent, Percent(UknightAttributeSet::GetHeadHealthAttribute(), UknightAttributeSet::GetMaxHeadHealthAttribute()));
	UE_MVVM_SET_PROPERTY_VALUE(TorsoHealthPercent, Percent(UknightAttributeSet::GetTorsoHealthAttribute(), UknightAttributeSet::GetMaxTorsoHealthAttribute()));
	UE_MVVM_SET_PROPERTY_VALUE(ArmsHealthPercent, Percent(UknightAttributeSet::GetArmsHealthAttribute(), UknightAttributeSet::GetMaxArmsHealthAttribute()));
	UE_MVVM_SET_PROPERTY_VALUE(LegsHealthPercent, Percent(UknightAttributeSet::GetLegsHealthAttribute(), UknightAttributeSet::GetMaxLegsHealthAttribute()));

	// Poise counts down to the stagger; the gauge shows how much has been taken.
	const float MaxPoise = Value(UknightCoreAttributeSet::GetMaxPoiseAttribute());
	UE_MVVM_SET_PROPERTY_VALUE(Stagger, MaxPoise > 0.f ? FMath::Clamp(1.f - Value(UknightCoreAttributeSet::GetPoiseAttribute()) / MaxPoise, 0.f, 1.f) : 0.f);

	UE_MVVM_SET_PROPERTY_VALUE(RepairKitCount, FMath::RoundToInt(Value(UknightAttributeSet::GetRepairKitCountAttribute())));
	UE_MVVM_SET_PROPERTY_VALUE(MaxRepairKitCount, FMath::RoundToInt(Value(UknightAttributeSet::GetMaxRepairKitCountAttribute())));
	UE_MVVM_SET_PROPERTY_VALUE(RepairKitGaugePercent, FMath::Clamp(Value(UknightAttributeSet::GetRepairKitGaugeAttribute()) / UknightAttributeSet::RepairKitGaugeFull, 0.f, 1.f));
}

void UknightVM_PlayerStatus::HandleOverheatedChanged(const FGameplayTag Tag, int32 NewCount)
{
	UE_MVVM_SET_PROPERTY_VALUE(bOverheated, NewCount > 0);
}

float UknightVM_PlayerStatus::GetDefenseDownTimeRemaining() const
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	if (!ASC)
	{
		return 0.f;
	}
	float TimeRemaining = 0.f;
	UknightGameplayEffect_DefenseDown::GetActiveStackAndTimeRemaining(ASC, TimeRemaining);
	return TimeRemaining;
}

void UknightVM_PlayerStatus::HandleDefenseDownTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0 && !BoundDefenseDownHandle.IsValid())
	{
		BindExistingDefenseDownEffect();
	}
	RefreshDefenseDownStacks();
}

void UknightVM_PlayerStatus::HandleDeadTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		UE_MVVM_SET_PROPERTY_VALUE(DefenseDownStacks, 0);
	}
	else
	{
		RefreshDefenseDownStacks();
	}
}

void UknightVM_PlayerStatus::HandleActiveGameplayEffectAdded(UAbilitySystemComponent* Target, const FGameplayEffectSpec& SpecApplied, FActiveGameplayEffectHandle ActiveHandle)
{
	if (SpecApplied.Def && SpecApplied.Def->IsA<UknightGameplayEffect_DefenseDown>())
	{
		BindDefenseDownStackDelegate(ActiveHandle);
		RefreshDefenseDownStacks();
	}
}

void UknightVM_PlayerStatus::HandleActiveGameplayEffectRemoved(const FActiveGameplayEffect& RemovedEffect)
{
	if (RemovedEffect.Spec.Def && RemovedEffect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>())
	{
		if (BoundDefenseDownHandle == RemovedEffect.Handle)
		{
			if (UAbilitySystemComponent* const ASC = BoundASC.Get(); ASC && DefenseDownStackChangeHandle.IsValid())
			{
				if (FOnActiveGameplayEffectStackChange* const StackDelegate = ASC->OnGameplayEffectStackChangeDelegate(BoundDefenseDownHandle))
				{
					StackDelegate->Remove(DefenseDownStackChangeHandle);
				}
			}
			DefenseDownStackChangeHandle.Reset();
			BoundDefenseDownHandle.Invalidate();
		}
		RefreshDefenseDownStacks();
	}
}

void UknightVM_PlayerStatus::HandleDefenseDownStackChanged(FActiveGameplayEffectHandle Handle, int32 NewStackCount, int32 PreviousStackCount)
{
	RefreshDefenseDownStacks();
}

void UknightVM_PlayerStatus::BindDefenseDownStackDelegate(FActiveGameplayEffectHandle ActiveHandle)
{
	UAbilitySystemComponent* const ASC = BoundASC.Get();
	if (!ASC || !ActiveHandle.IsValid())
	{
		return;
	}
	if (BoundDefenseDownHandle == ActiveHandle && DefenseDownStackChangeHandle.IsValid())
	{
		return;
	}
	if (BoundDefenseDownHandle.IsValid() && DefenseDownStackChangeHandle.IsValid())
	{
		if (FOnActiveGameplayEffectStackChange* const OldDelegate = ASC->OnGameplayEffectStackChangeDelegate(BoundDefenseDownHandle))
		{
			OldDelegate->Remove(DefenseDownStackChangeHandle);
		}
	}
	DefenseDownStackChangeHandle.Reset();
	BoundDefenseDownHandle = ActiveHandle;
	if (FOnActiveGameplayEffectStackChange* const StackDelegate = ASC->OnGameplayEffectStackChangeDelegate(ActiveHandle))
	{
		DefenseDownStackChangeHandle = StackDelegate->AddUObject(this, &ThisClass::HandleDefenseDownStackChanged);
	}
}

void UknightVM_PlayerStatus::BindExistingDefenseDownEffect()
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	if (!ASC)
	{
		return;
	}
	FGameplayEffectQuery Query;
	Query.CustomMatchDelegate.BindLambda([](const FActiveGameplayEffect& Effect)
	{
		return !Effect.IsPendingRemove && Effect.Spec.Def && Effect.Spec.Def->IsA<UknightGameplayEffect_DefenseDown>();
	});
	for (const FActiveGameplayEffectHandle Handle : ASC->GetActiveEffects(Query))
	{
		BindDefenseDownStackDelegate(Handle);
		break;
	}
}

void UknightVM_PlayerStatus::RefreshDefenseDownStacks()
{
	const UAbilitySystemComponent* const ASC = BoundASC.Get();
	const int32 NewStacks = (ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
		? UknightGameplayEffect_DefenseDown::GetActiveStackCount(ASC)
		: 0;
	UE_MVVM_SET_PROPERTY_VALUE(DefenseDownStacks, NewStacks);
}

void UknightVM_PlayerStatus::HandleLockOnChanged(AActor* NewTarget, FGameplayTag PartTag)
{
	FText Name;
	FText PartName;
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(NewTarget);
	if (const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr)
	{
		Name = Definition->DisplayName;
		if (Definition->PartData && PartTag.IsValid())
		{
			const FknightMonsterPartDefinition* const Part = Definition->PartData->Parts.FindByPredicate(
				[&PartTag](const FknightMonsterPartDefinition& Each) { return Each.PartTag == PartTag; });
			PartName = Part ? Part->DisplayName : FText::GetEmpty();
		}
	}
	if (Name.IsEmpty() && NewTarget)
	{
		Name = FText::FromString(NewTarget->GetActorNameOrLabel());
	}

	UknightMonsterPartComponent* const Parts = Monster && PartTag.IsValid() ? Monster->FindComponentByClass<UknightMonsterPartComponent>() : nullptr;
	BindParts(Parts);
	LockedPartTag = Parts ? PartTag : FGameplayTag();

	// 부위 셸은 락온한 부위 하나만 몸 위에 그린다.
	UknightMonsterPartShellComponent* const Shell = Monster ? Monster->GetPartShell() : nullptr;
	if (UknightMonsterPartShellComponent* const OldShell = ShellTarget.Get(); OldShell && OldShell != Shell)
	{
		OldShell->SetLockedPart(FGameplayTag());
	}
	ShellTarget = Shell;
	if (Shell)
	{
		Shell->SetLockedPart(LockedPartTag);
	}

	// Part fields first: widgets refresh on bLockedOn and should already see the new part.
	UE_MVVM_SET_PROPERTY_VALUE(LockedPartCondition, Parts ? Parts->GetPartCondition(PartTag) : EknightPartCondition::Unbreakable);
	UE_MVVM_SET_PROPERTY_VALUE(LockedPartName, PartName);
	UE_MVVM_SET_PROPERTY_VALUE(bHasLockedPart, Parts != nullptr);
	UE_MVVM_SET_PROPERTY_VALUE(LockedTargetName, Name);
	UE_MVVM_SET_PROPERTY_VALUE(bLockedOn, NewTarget != nullptr);
}

void UknightVM_PlayerStatus::BindParts(UknightMonsterPartComponent* InParts)
{
	if (BoundParts.Get() == InParts)
	{
		return;
	}
	if (UknightMonsterPartComponent* const Old = BoundParts.Get())
	{
		Old->OnPartConditionChanged.RemoveDynamic(this, &ThisClass::HandlePartConditionChanged);
	}
	BoundParts = InParts;
	if (InParts)
	{
		InParts->OnPartConditionChanged.AddUniqueDynamic(this, &ThisClass::HandlePartConditionChanged);
	}
}

void UknightVM_PlayerStatus::HandlePartConditionChanged(FGameplayTag PartTag, EknightPartCondition NewCondition)
{
	if (PartTag != LockedPartTag || NewCondition == LockedPartCondition)
	{
		return;
	}
	UE_MVVM_SET_PROPERTY_VALUE(LockedPartCondition, NewCondition);
	OnLockedPartConditionChanged.Broadcast(NewCondition);
}
