#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "KnightHapticsBridge.generated.h"

class APlayerController;
class UGameplayAbility;
class UknightCoreAttributeSet;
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

UCLASS()
class UKnightHapticsBridge : public UActorComponent
{
	GENERATED_BODY()

public:
	void BindDamageSource(UknightCoreAttributeSet& Core);
	static void PlayDefense(AActor* Defender, const AActor* Attacker, EKnightHapticEvent Event);
	static void PlayConfirmedAttack(AActor* Attacker, AActor* Target, const UGameplayAbility* Ability);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void OnDamage(AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldHealth, float NewHealth);
	bool IsNewContact(const UGameplayAbility& Ability, const AActor& Target, EKnightHapticEvent Event);

	TWeakObjectPtr<UknightCoreAttributeSet> BoundCore;
	TWeakObjectPtr<const UGameplayAbility> LastAbility;
	TSet<TWeakObjectPtr<const AActor>> ContactTargets;
	int32 LastMontageInstance = INDEX_NONE;
	uint64 LastFallbackFrame = 0;
	EKnightHapticEvent LastEvent{};
};
