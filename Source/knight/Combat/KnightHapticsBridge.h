#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KnightHapticsBridge.generated.h"

class APlayerController;
class UAnimInstance;
class UAnimSequenceBase;
class UGameplayAbility;
class UknightCoreAttributeSet;
class USkeletalMeshComponent;
struct FAnimNotifyEventReference;
struct FGameplayEffectContext;
struct FGameplayEffectSpec;
enum class EKnightHapticEvent : uint8;

// The damage attribute callback runs synchronously, before the guard outcome is emitted.
class FKnightHapticGuardScope final
{
public:
	explicit FKnightHapticGuardScope(const FGameplayEffectContext* Context);
	~FKnightHapticGuardScope();
	FKnightHapticGuardScope(const FKnightHapticGuardScope&) = delete;
	FKnightHapticGuardScope& operator=(const FKnightHapticGuardScope&) = delete;
private:
	const FGameplayEffectContext* Previous;
};

// Damage is applied before the hit reaction chooses and starts its montage.
class FKnightHapticKnockdownScope final
{
public:
	FKnightHapticKnockdownScope(AActor* Defender, const FGameplayEffectContext* Context);
	~FKnightHapticKnockdownScope();
	FKnightHapticKnockdownScope(const FKnightHapticKnockdownScope&) = delete;
	FKnightHapticKnockdownScope& operator=(const FKnightHapticKnockdownScope&) = delete;
	static void ConfirmMontageStarted(AActor* Defender, const FGameplayEffectContext* Context);
	static bool DeferDamage(AActor* Defender, AActor* Instigator, const FGameplayEffectContext* Context);

private:
	static FKnightHapticKnockdownScope* Find(AActor* Defender, const FGameplayEffectContext* Context);
	FKnightHapticKnockdownScope* Previous;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<AActor> DamageInstigator;
	const FGameplayEffectContext* EffectContext;
	bool bHasDamage = false;
	bool bStartedKnockdown = false;
};

UCLASS()
class UKnightHapticsBridge : public UActorComponent
{
	GENERATED_BODY()

public:
	void BindDamageSource(UknightCoreAttributeSet& Core);
	static void PlayKnightGroundContact(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& Reference, EKnightHapticEvent Event);
	static void PlayDefense(AActor* Defender, const AActor* Attacker, EKnightHapticEvent Event);
	static void PlayConfirmedAttack(AActor* Attacker, AActor* Target, const UGameplayAbility* Ability);
	static void PlayWorldEvent(const UObject* Source, EKnightHapticEvent Event);
	static void PlayRockLanding(const UObject* Source, EKnightHapticEvent Event, const FVector& LandingLocation);
	static void PlayMonsterRoar(const AActor* Monster);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void OnDamage(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldHealth, float NewHealth);
	bool IsNewContact(const UGameplayAbility& Ability, const AActor& Target, EKnightHapticEvent Event);

	TWeakObjectPtr<UknightCoreAttributeSet> BoundCore;
	TWeakObjectPtr<UAnimInstance> LastContactAnim;
	int32 LastContactInstance = INDEX_NONE;
	TWeakObjectPtr<const UGameplayAbility> LastAbility;
	TSet<TWeakObjectPtr<const AActor>> ContactTargets;
	int32 LastMontageInstance = INDEX_NONE;
	uint64 LastFallbackFrame = 0;
	EKnightHapticEvent LastEvent{};
};
