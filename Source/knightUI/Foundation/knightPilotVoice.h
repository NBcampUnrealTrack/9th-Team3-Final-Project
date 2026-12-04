#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "Raid/knightRaidTypes.h"
#include "UObject/Object.h"
#include "knightPilotVoice.generated.h"

class AknightCharacter;
class UknightAudioSubsystem;
class AknightRaidGameState;
class AknightRaidGameMode;
class AknightMonsterCharacterBase;
class UknightGameplayAbility_JanyeolCoreOverload;
enum class EknightCoreOverloadStage : uint8;
class UAbilitySystemComponent;
class USoundBase;
struct FStreamableHandle;

/**
 * The pilot's voice lines (UknightUISettings, "Pilot Voice"), played through the audio subsystem's voice queue so they
 * never overlap:
 *   SystemActivated - once per raid, when the Knight is spawned and the loading screen is gone.
 *   EnemyDetected   - the first time the raid enters combat.
 *   CombatMode      - when the Knight draws the sword (CombatStateTag added), at most once per cooldown.
 *   HealthWarning   - once, when health first drops to the warning ratio or below. Jumps the queue.
 *   RaidSuccess     - 처치 연출의 토벌 확인 배너가 뜰 때(AknightRaidGameState 처치 연출 단계 Banner). 줄을 앞지른다.
 * Owned by UknightUISubsystem, which binds it with the possessed pawn and the raid like the HUD view models.
 */
UCLASS()
class KNIGHTUI_API UknightPilotVoice : public UObject
{
	GENERATED_BODY()

public:
	/** Loads every voice line in the background and keeps it, so the first play does not stall the game thread. */
	void Preload();
	static void PlayInWorld(const UWorld* World, const TSoftObjectPtr<USoundBase>& Voice, bool bUrgent, bool bCanExpire = true);

	void BindPawn(UAbilitySystemComponent* InASC);
	void BindRaid(AknightRaidGameState* InRaidState);
	void Unbind();

	/** Called at the view model refresh rate; plays SystemActivated once the raid is ready. */
	void Refresh();
	void NotifyWeaponSkillReady();

private:
	void UnbindPawn();
	void UnbindRaid();
	void HandleCombatStateChanged(const FGameplayTag Tag, int32 NewCount);
	bool CanAnnouncePlayerStatus() const;
	void HandleKitGained();
	void HandleKitCount(const FOnAttributeChangeData& Data);
	void HandleBoost(const FOnAttributeChangeData& Data);
	void HandlePoise(const FOnAttributeChangeData& Data);
	void HandleGroggy(const FGameplayTag Tag, int32 Count);
	void HandleEffectAdded(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	void HandleVoiceStarted(USoundBase* Voice);
	void TryRepairAdvice();
	void HandleHealthChanged(const FOnAttributeChangeData& Data);

	UFUNCTION()
	void HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase);
	UFUNCTION()
	void HandleUltimateRound(AknightMonsterCharacterBase* Boss, int32 Round);
	UFUNCTION()
	void HandleCoreStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring);
	void HandleExecutionOffered();
	void HandleTimeWarning(int32 RemainingMinutes);
	void HandleBossHint(const TSoftObjectPtr<USoundBase>& Voice);
	bool IsRaidOver() const;

	void Play(const TSoftObjectPtr<USoundBase>& Voice, bool bUrgent = false) const;

	TSharedPtr<FStreamableHandle> PreloadHandle;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TWeakObjectPtr<AknightRaidGameState> BoundRaidState;
	TWeakObjectPtr<AknightRaidGameMode> BoundRaidMode;
	TWeakObjectPtr<UknightGameplayAbility_JanyeolCoreOverload> BoundCore;
	int32 LastCoreExposedRound = INDEX_NONE;
	FGameplayTag BoundCombatTag;
	FDelegateHandle CombatStateHandle;
	FDelegateHandle HealthHandle;
	TWeakObjectPtr<AknightCharacter> BoundKnight;
	TWeakObjectPtr<UknightAudioSubsystem> BoundAudio;
	bool bBurnAnnounced = false;
	bool bSkillReadyAnnounced = false;
	bool bPoiseWarningArmed = true;
	bool bHealthWarningStarted = false;
	bool bRepairAdvicePending = false;
	double LastDebtTime = -TNumericLimits<double>::Max();
	double LastPoiseTime = -TNumericLimits<double>::Max();
	double LastGroggyTime = -TNumericLimits<double>::Max();
	double LastRepairAdviceTime = -TNumericLimits<double>::Max();

	bool bSystemActivatedPlayed = false;
	bool bEnemyDetectedPlayed = false;
	bool bHealthWarningPlayed = false;
	double LastCombatModeTime = -TNumericLimits<double>::Max();
};
