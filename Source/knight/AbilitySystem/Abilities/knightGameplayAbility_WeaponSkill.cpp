#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_StanceSwitch.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Item/knightPartsComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightWeaponSkill
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Skill, "InputTag.Skill", "Weapon skill (E). Fires the equipped weapon's skill for the current stance.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack_Skill, "Ability.Attack.Skill", "Weapon skill. Granted by the weapon's ability set, one per stance.");
}

TMap<UknightGameplayAbility_WeaponSkill::FCooldownKey, TPair<double, float>> UknightGameplayAbility_WeaponSkill::CooldownEnds;

UknightGameplayAbility_WeaponSkill::FCooldownKey UknightGameplayAbility_WeaponSkill::MakeCooldownKey(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo)
{
	UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const FGameplayAbilitySpec* const Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const UObject* const Source = Spec ? Spec->SourceObject.Get() : nullptr;
	// 같은 무기(SourceObject)에서 받은 한손·양손 스킬은 같은 키를 쓴다. 무기가 없으면 스킬마다 따로.
	return FCooldownKey(FObjectKey(ASC), Source ? Source->GetPathName() : Handle.ToString());
}

UknightGameplayAbility_WeaponSkill::UknightGameplayAbility_WeaponSkill(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ActivationPolicy = EknightAbilityActivationPolicy::OnInputTriggered;
	// 일반 공격과 같은 규칙: 공격 중에 누르면 입력 버퍼에서 기다렸다가 캔슬 창에서 나간다.
	ActivationGroup = EknightAbilityActivationGroup::Exclusive_Replaceable;
	SetAssetTags(FGameplayTagContainer(knightWeaponSkill::Ability_Attack_Skill));
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Dead);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_HitReact);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Airborne);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Overheated);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Repairing);
	ActivationBlockedTags.AddTag(knightGameplayTags::State_Stance_Switching);
	// 사용 조건의 행동 에너지 쪽: 다 남아 있어야 쓴다(가불 없음).
	StaminaCost = 30.f;
	bRequireFullStaminaCost = true;
}

double UknightGameplayAbility_WeaponSkill::GetWorldTime(const FGameplayAbilityActorInfo* ActorInfo)
{
	const AActor* const Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	const UWorld* const World = Avatar ? Avatar->GetWorld() : nullptr;
	return World ? World->GetTimeSeconds() : 0.0;
}

bool UknightGameplayAbility_WeaponSkill::IsStanceMatching(const UAbilitySystemComponent* ASC) const
{
	const bool bTwoHanded = UknightGameplayAbility_StanceSwitch::IsTwoHanded(ASC);
	return (SkillStance == EknightSkillStance::TwoHanded) == bTwoHanded;
}

bool UknightGameplayAbility_WeaponSkill::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UAbilitySystemComponent* const ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	// 같은 E 키에 한손·양손 스킬이 같이 묶여 있다. 지금 스탠스의 것만 나간다.
	if (!ASC || !IsStanceMatching(ASC))
	{
		return false;
	}
	// 스탠스는 칼을 든 동안에만 있다. 칼이 등에 있으면 스킬 대신 아무것도 하지 않는다(뽑기는 공격 키가 한다).
	if (!IsWeaponInHandFor(ActorInfo->AvatarActor.Get(), WeaponHandSocket, WeaponComponentTag))
	{
		return false;
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UknightGameplayAbility_WeaponSkill::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	UE_LOG(LogknightAbility, Log, TEXT("%s: weapon skill '%s' (%s, level %d, cooldown %.1fs, cost %.0f)"), *GetName(), *SkillName.ToString(),
		SkillStance == EknightSkillStance::TwoHanded ? TEXT("two-handed") : TEXT("one-handed"), GetAbilityLevel(Handle, ActorInfo),
		GetCooldownDurationForLevel(GetAbilityLevel(Handle, ActorInfo)), GetEffectiveStaminaCost(ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr));
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (IsActive())
	{
		SetWeaponAuraActive(ActorInfo, true);
	}
}

void UknightGameplayAbility_WeaponSkill::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 끝났거나 회피·피격으로 끊겨도 오라는 끈다.
	SetWeaponAuraActive(ActorInfo, false);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_WeaponSkill::SetWeaponAuraActive(const FGameplayAbilityActorInfo* ActorInfo, const bool bActive) const
{
	if (!bShowWeaponAura)
	{
		return;
	}
	const AActor* const Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	if (UknightPartsComponent* const Parts = Avatar ? Avatar->FindComponentByClass<UknightPartsComponent>() : nullptr)
	{
		Parts->SetWeaponAuraActive(bActive);
	}
}

float UknightGameplayAbility_WeaponSkill::GetCooldownDurationForLevel(const int32 AbilityLevel) const
{
	if (Cooldown <= 0.f)
	{
		return 0.f;
	}
	const int32 UpgradeSteps = FMath::Max(AbilityLevel - 1, 0);
	return FMath::Max(Cooldown - CooldownReductionPerLevel * UpgradeSteps, FMath::Min(MinCooldown, Cooldown));
}

bool UknightGameplayAbility_WeaponSkill::CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CheckCooldown(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}
	const TPair<double, float>* const Entry = CooldownEnds.Find(MakeCooldownKey(Handle, ActorInfo));
	if (Entry && GetWorldTime(ActorInfo) < Entry->Key)
	{
		if (OptionalRelevantTags)
		{
			OptionalRelevantTags->AddTag(knightGameplayTags::Ability_ActivateFail_Cooldown);
		}
		return false;
	}
	return true;
}

void UknightGameplayAbility_WeaponSkill::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	Super::ApplyCooldown(Handle, ActorInfo, ActivationInfo);
	const float Duration = GetCooldownDurationForLevel(GetAbilityLevel(Handle, ActorInfo));
	const FCooldownKey Key = MakeCooldownKey(Handle, ActorInfo);
	if (Duration <= 0.f)
	{
		CooldownEnds.Remove(Key);
		return;
	}
	CooldownEnds.Add(Key, TPair<double, float>(GetWorldTime(ActorInfo) + Duration, Duration));
}

void UknightGameplayAbility_WeaponSkill::GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	float& TimeRemaining, float& CooldownDuration) const
{
	TimeRemaining = 0.f;
	CooldownDuration = 0.f;
	if (const TPair<double, float>* const Entry = CooldownEnds.Find(MakeCooldownKey(Handle, ActorInfo)))
	{
		TimeRemaining = FMath::Max(static_cast<float>(Entry->Key - GetWorldTime(ActorInfo)), 0.f);
		CooldownDuration = Entry->Value;
	}
}

float UknightGameplayAbility_WeaponSkill::GetCooldownRemainingSeconds() const
{
	float Remaining = 0.f;
	float Duration = 0.f;
	GetCooldownTimeRemainingAndDuration(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), Remaining, Duration);
	return Remaining;
}

UTexture2D* UknightGameplayAbility_WeaponSkill::GetSkillIcon() const
{
	return SkillIcon;
}

float UknightGameplayAbility_WeaponSkill::GetSkillStaminaCost() const
{
	return GetEffectiveStaminaCost(GetAbilitySystemComponentFromActorInfo());
}

UknightGameplayAbility_WeaponSkill* UknightGameplayAbility_WeaponSkill::GetSkillForStance(UAbilitySystemComponent* ASC, const EknightSkillStance Stance)
{
	if (!ASC)
	{
		return nullptr;
	}
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		const UknightGameplayAbility_WeaponSkill* const SkillCDO = Cast<UknightGameplayAbility_WeaponSkill>(Spec.Ability);
		if (SkillCDO && SkillCDO->GetSkillStance() == Stance)
		{
			return Cast<UknightGameplayAbility_WeaponSkill>(Spec.GetPrimaryInstance());
		}
	}
	return nullptr;
}

UknightGameplayAbility_WeaponSkill* UknightGameplayAbility_WeaponSkill::GetCurrentSkill(UAbilitySystemComponent* ASC)
{
	return GetSkillForStance(ASC, UknightGameplayAbility_StanceSwitch::IsTwoHanded(ASC) ? EknightSkillStance::TwoHanded : EknightSkillStance::OneHanded);
}
