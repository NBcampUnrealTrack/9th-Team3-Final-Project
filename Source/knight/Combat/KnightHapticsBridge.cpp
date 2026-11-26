#include "Combat/KnightHapticsBridge.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_StanceSwitch.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "KnightCombatHaptics.h"
#include "UObject/Package.h"

namespace
{
	thread_local const FGameplayEffectContext* GuardedContext = nullptr;

	APlayerController* LocalController(const AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		APlayerController* PC = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
		return PC && PC->IsLocalController() ? PC : nullptr;
	}

	struct FStanceEvents
	{
		EKnightHapticEvent OneHanded;
		EKnightHapticEvent TwoHanded;
	};

	const FStanceEvents* FindAttack(const UGameplayAbility& Ability)
	{
		using E = EKnightHapticEvent;
		static const TMap<FName, FStanceEvents> Packages = {
			{TEXT("/Game/Knight/Abilities/GA_Knight_Attack_1"), {E::Light1H1, E::Light2H1}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_Attack_2"), {E::Light1H2, E::Light2H2}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_Attack_3"), {E::Light1H3, E::Light2H3}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_Attack_4"), {E::Light1H4, E::Light2H4}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_HeavyAttack"), {E::Charge1H, E::Charge2H}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_RunAttack"), {E::Run1H, E::Run2H}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_BoostLunge"), {E::Lunge1H, E::Lunge2H}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_JumpAttack"), {E::Jump1H, E::Jump2H}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_PlungeAttack"), {E::Plunge1H, E::Plunge2H}},
			{TEXT("/Game/Knight/Abilities/GA_Knight_ParryCounter"), {E::Counter1H, E::Counter2H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/Danjeol/Skills/GA_Skill_Danjeol_1H"), {E::Danjeol1H, E::Danjeol1H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/Danjeol/Skills/GA_Skill_Danjeol_2H"), {E::Danjeol2H, E::Danjeol2H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/JanyeolGreatsword/Skills/GA_Skill_Janyeol_1H"), {E::Janyeol1H, E::Janyeol1H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/JanyeolGreatsword/Skills/GA_Skill_Janyeol_2H"), {E::Janyeol2H, E::Janyeol2H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/JanhyangGreatsword/Skills/GA_Skill_Janhyang_1H"), {E::Janhyang1H, E::Janhyang1H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/JanhyangGreatsword/Skills/GA_Skill_Janhyang_2H"), {E::Janhyang2H, E::Janhyang2H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/HeukgwanGreatsword/Skills/GA_Skill_Heukgwan_1H"), {E::Heukgwan1H, E::Heukgwan1H}},
			{TEXT("/Game/Knight/Character/Knights/Weapons/HeukgwanGreatsword/Skills/GA_Skill_Heukgwan_2H"), {E::Heukgwan2H, E::Heukgwan2H}}
		};
		return Packages.Find(Ability.GetClass()->GetOutermost()->GetFName());
	}
}

FKnightHapticGuardScope::FKnightHapticGuardScope(const FGameplayEffectContext* Context)
	: Previous(GuardedContext)
{
	GuardedContext = Context;
}

FKnightHapticGuardScope::~FKnightHapticGuardScope()
{
	GuardedContext = Previous;
}

void UKnightHapticsBridge::BindDamageSource(UknightCoreAttributeSet& Core)
{
	BoundCore = &Core;
	Core.OnDamaged.AddUObject(this, &ThisClass::OnDamage);
}

void UKnightHapticsBridge::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (const UknightCoreAttributeSet* Core = BoundCore.Get())
	{
		Core->OnDamaged.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UKnightHapticsBridge::OnDamage(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec,
	float Magnitude, float OldHealth, float NewHealth)
{
	if (!Spec || !Spec->Def || Spec->Def->DurationPolicy != EGameplayEffectDurationType::Instant ||
		NewHealth >= OldHealth || (GuardedContext && GuardedContext == Spec->GetContext().Get()) ||
		UknightCombatLibrary::IsShowcaseActor(Causer))
	{
		return;
	}
	PlayDefense(GetOwner(), Instigator, EKnightHapticEvent::Damaged);
}

void UKnightHapticsBridge::PlayDefense(AActor* Defender, const AActor* Attacker, EKnightHapticEvent Event)
{
	APlayerController* PC = LocalController(Defender);
	if (PC && !UknightCombatLibrary::IsShowcaseActor(Defender) && !UknightCombatLibrary::IsShowcaseActor(Attacker))
	{
		FKnightCombatHaptics::Play(PC, Event);
	}
}

bool UKnightHapticsBridge::IsNewContact(const UGameplayAbility& Ability, const AActor& Target, EKnightHapticEvent Event)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	const UAnimMontage* Montage = Ability.GetCurrentMontage();
	const FAnimMontageInstance* Instance = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
	const int32 InstanceID = Instance ? Instance->GetInstanceID() : INDEX_NONE;
	if (LastAbility.Get() != &Ability || LastMontageInstance != InstanceID || LastEvent != Event ||
		(!Instance && LastFallbackFrame != GFrameCounter))
	{
		ContactTargets.Reset();
		LastAbility = &Ability;
		LastMontageInstance = InstanceID;
		LastEvent = Event;
		LastFallbackFrame = GFrameCounter;
	}
	bool bAlreadyHit = false;
	ContactTargets.Add(&Target, &bAlreadyHit);
	return !bAlreadyHit;
}

void UKnightHapticsBridge::PlayConfirmedAttack(AActor* Attacker, AActor* Target, const UGameplayAbility* Ability)
{
	APlayerController* PC = LocalController(Attacker);
	if (!PC || !Target || !Ability || !Ability->IsInstantiated() ||
		UknightCombatLibrary::IsShowcaseActor(Attacker) || UknightCombatLibrary::IsShowcaseActor(Target))
	{
		return;
	}
	const FStanceEvents* Events = FindAttack(*Ability);
	if (!Events)
	{
		return;
	}
	float ChargeAlpha = 1.f;
	if (const UknightGameplayAbility_HeavyAttack* Heavy = Cast<UknightGameplayAbility_HeavyAttack>(Ability))
	{
		if (!Heavy->GetHapticReleaseAlpha(ChargeAlpha))
		{
			return;
		}
	}
	const bool bTwoHanded = UknightGameplayAbility_StanceSwitch::IsTwoHanded(Ability->GetAbilitySystemComponentFromActorInfo());
	const EKnightHapticEvent Event = bTwoHanded ? Events->TwoHanded : Events->OneHanded;
	UKnightHapticsBridge* Bridge = Attacker->FindComponentByClass<UKnightHapticsBridge>();
	if (Bridge && Bridge->IsNewContact(*Ability, *Target, Event))
	{
		FKnightCombatHaptics::Play(PC, Event, ChargeAlpha);
	}
}
