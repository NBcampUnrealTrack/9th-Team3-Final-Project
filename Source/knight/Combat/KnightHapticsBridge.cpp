#include "Combat/KnightHapticsBridge.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_BoostDash.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HitReact.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_StanceSwitch.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "KnightCombatHaptics.h"
#include "Engine/World.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "System/knightGameplayTags.h"
#include "UObject/Package.h"
#include "knightCharacter.h"

namespace
{
	thread_local const FGameplayEffectContext* GuardedContext = nullptr;
	thread_local FKnightHapticKnockdownScope* KnockdownScope = nullptr;

	APlayerController* LocalController(const AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		APlayerController* PC = Pawn ? Pawn->GetController<APlayerController>() : nullptr;
		return PC && PC->IsLocalController() ? PC : nullptr;
	}

	void ForEachLocalHapticsPlayer(const UObject* Source, TFunctionRef<void(APlayerController*)> Play)
	{
		UWorld* World = IsValid(Source) ? Source->GetWorld() : nullptr;
		if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer ||
			UknightCombatLibrary::IsShowcaseActor(Source)) return;

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalPlayerController()) Play(PC);
		}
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

FKnightHapticKnockdownScope::FKnightHapticKnockdownScope(AActor* Defender, const FGameplayEffectContext* Context)
	: Previous(KnockdownScope), Target(Defender), EffectContext(Context)
{
	KnockdownScope = this;
}

FKnightHapticKnockdownScope::~FKnightHapticKnockdownScope()
{
	KnockdownScope = Previous;
	if (bHasDamage && !bStartedKnockdown)
	{
		UKnightHapticsBridge::PlayDefense(Target.Get(), DamageInstigator.Get(), EKnightHapticEvent::Damaged);
	}
}

FKnightHapticKnockdownScope* FKnightHapticKnockdownScope::Find(AActor* Defender, const FGameplayEffectContext* Context)
{
	for (FKnightHapticKnockdownScope* Scope = KnockdownScope; Context && Scope; Scope = Scope->Previous)
	{
		if (Scope->EffectContext == Context && Scope->Target.Get() == Defender)
		{
			return Scope;
		}
	}
	return nullptr;
}

void FKnightHapticKnockdownScope::ConfirmMontageStarted(AActor* Defender, const FGameplayEffectContext* Context)
{
	if (FKnightHapticKnockdownScope* Scope = Find(Defender, Context))
	{
		Scope->bStartedKnockdown = true;
	}
}

bool FKnightHapticKnockdownScope::DeferDamage(AActor* Defender, AActor* Instigator, const FGameplayEffectContext* Context)
{
	if (FKnightHapticKnockdownScope* Scope = Find(Defender, Context))
	{
		Scope->bHasDamage = true;
		Scope->DamageInstigator = Instigator;
		return true;
	}
	return false;
}

void UKnightHapticsBridge::PlayKnightGroundContact(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& Reference, EKnightHapticEvent Event)
{
	AknightCharacter* Knight = Mesh ? Cast<AknightCharacter>(Mesh->GetOwner()) : nullptr;
	if (!Knight || Knight->GetMesh() != Mesh || !Knight->IsLocallyControlled()) return;

	const UAbilitySystemComponent* ASC = Knight->GetAbilitySystemComponent();
	const UGameplayAbility* Ability = ASC ? ASC->GetAnimatingAbility() : nullptr;
	const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
	if (!Montage || !Ability || !Ability->IsActive() || ASC->GetCurrentMontage() != Montage ||
		ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)) return;

	const bool bRoll = Event == EKnightHapticEvent::KnightRoll && Ability->IsA<UknightGameplayAbility_BoostDash>() &&
		ASC->HasMatchingGameplayTag(knightGameplayTags::State_Rolling);
	const bool bKnockdown = Event == EKnightHapticEvent::KnightKnockdown && Ability->IsA<UknightGameplayAbility_HitReact>() &&
		ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown);
	if (!bRoll && !bKnockdown) return;

	// An interrupted instance can leave a queued notify after the same montage has restarted.
	UAnimInstance* Anim = Mesh->GetAnimInstance();
	const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
	const auto* Source = Reference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
	if (!Instance || !Instance->IsPlaying() || !Source || Source->MontageInstanceID != Instance->GetInstanceID()) return;

	const UCharacterMovementComponent* Movement = Knight->GetCharacterMovement();
	if (!Movement || !Movement->IsMovingOnGround()) return;
	FFindFloorResult Floor;
	Movement->FindFloor(Knight->GetActorLocation(), Floor, false);
	if (!Floor.IsWalkableFloor() || Floor.GetDistanceToFloor() > UCharacterMovementComponent::MAX_FLOOR_DIST) return;

	UKnightHapticsBridge* Bridge = Knight->FindComponentByClass<UKnightHapticsBridge>();
	if (!Bridge || (Bridge->LastContactAnim.Get() == Anim && Bridge->LastContactInstance == Source->MontageInstanceID)) return;
	Bridge->LastContactAnim = Anim;
	Bridge->LastContactInstance = Source->MontageInstanceID;
	PlayDefense(Knight, nullptr, Event);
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
	if (NewHealth <= 0.f || !FKnightHapticKnockdownScope::DeferDamage(GetOwner(), Instigator, Spec->GetContext().Get()))
	{
		PlayDefense(GetOwner(), Instigator, EKnightHapticEvent::Damaged);
	}
}

void UKnightHapticsBridge::PlayDefense(AActor* Defender, const AActor* Attacker, EKnightHapticEvent Event)
{
	APlayerController* PC = LocalController(Defender);
	if (PC && !UknightCombatLibrary::IsShowcaseActor(Defender) && !UknightCombatLibrary::IsShowcaseActor(Attacker))
	{
		FKnightCombatHaptics::Play(PC, Event);
	}
}

void UKnightHapticsBridge::PlayWorldEvent(const UObject* Source, EKnightHapticEvent Event)
{
	if (Event >= EKnightHapticEvent::Count) return;
	ForEachLocalHapticsPlayer(Source, [Event](APlayerController* PC)
	{
		FKnightCombatHaptics::Play(PC, Event);
	});
}

void UKnightHapticsBridge::PlayRockLanding(const UObject* Source, EKnightHapticEvent Event, const FVector& LandingLocation)
{
	ForEachLocalHapticsPlayer(Source, [Event, &LandingLocation](APlayerController* PC)
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			// For a character, the navigation agent location is at the feet.
			const double DistanceMeters = FVector::Distance(LandingLocation, Pawn->GetNavAgentLocation()) / 100.0;
			FKnightCombatHaptics::PlayRockLanding(PC, Event, DistanceMeters);
		}
	});
}

void UKnightHapticsBridge::PlayMonsterRoar(const AActor* Monster)
{
	const AknightMonsterCharacterBase* Character = Cast<AknightMonsterCharacterBase>(Monster);
	const UknightMonsterDefinition* Definition = Character ? Character->GetMonsterDefinition() : nullptr;
	if (!Definition) return;

	using E = EKnightHapticEvent;
	static const TMap<FName, E> Roars = {
		{TEXT("/Game/Knight/Creatures/Janyeol/Data/DA_Janyeol"), E::JanyeolRoar},
		{TEXT("/Game/Knight/Creatures/Janhyang/Data/DA_Janhyang"), E::JanhyangRoar},
		{TEXT("/Game/Knight/Creatures/Heukgwan/Data/DA_Heukgwan"), E::HeukgwanRoar},
		{TEXT("/Game/Knight/Creatures/Minotaur/Data/DA_Minotaur"), E::MinotaurRoar}
	};
	if (const E* Event = Roars.Find(Definition->GetOutermost()->GetFName()))
	{
		PlayWorldEvent(Monster, *Event);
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
