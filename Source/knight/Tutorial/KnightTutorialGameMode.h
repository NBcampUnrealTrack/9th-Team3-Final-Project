#pragma once

#include "knightGameMode.h"
#include "GameplayTagContainer.h"
#include "KnightTutorialGameMode.generated.h"

class UknightTutorialMonsterComponent;
class UKnightTutorialLessonPopup;
class UKnightTutorialEntrance;
class AknightMonsterCharacterBase;
class ATriggerBox;
class UGameplayAbility;
class UAbilitySystemComponent;
struct FGameplayEventData;

enum class EKnightLesson : uint8
{
	Tunnel, LockOn, LightCombo, Guard, PerfectGuard, Counter, Groggy, Charge, Rage, Roll, Battle, Finisher, Saving
};

/** One transient director per visit. Only GameFlow may write a tutorial outcome. */
UCLASS()
class KNIGHT_API AKnightTutorialGameMode : public AknightGameMode
{
	GENERATED_BODY()

public:
	AKnightTutorialGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void HandlePlayerDeath(AController* PlayerController) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	EKnightLesson GetLesson() const { return Lesson; }
	void GetHint(FString& Body, TArray<FGameplayTag>& Inputs) const;
	bool IsLessonPopupOpen() const { return LessonPopup != nullptr; }
	bool IsTutorialEntrancePlaying() const;
	bool IsPracticeInputBlocked() const;
	bool HasPracticeFeedback() const;
	FSimpleMulticastDelegate OnLessonPopupChanged;
	DECLARE_MULTICAST_DELEGATE_OneParam(FEntranceChanged, bool);
	FEntranceChanged OnEntranceChanged;

private:
	void Advance(EKnightLesson Next);
	void FinishEntrance();
	void ShowLessonPopup();
	void StartPractice();
	void CloseLessonPopup(bool bReturnInput);
	bool CanReleaseLessonPause() const { return !IsLessonPopupOpen(); }
	void FlushPracticeInput(APlayerController& PC) const;
	UPROPERTY(Transient) TObjectPtr<UKnightTutorialLessonPopup> LessonPopup;
	UPROPERTY(VisibleAnywhere, Category="Tutorial") TObjectPtr<UKnightTutorialEntrance> Entrance;
	bool bNeedsBriefing = false;
	bool bCursorBeforeBriefing = false;
	void BindPlayer(APawn& Player);
	void UpdatePracticeApproach(APawn& Player);
	void StopPracticeApproach();
	TOptional<float> PreviousWalkSpeed;
	double NextApproachRequest = 0.;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Practice", meta=(ClampMin="1", Units="cm/s"))
	float PracticeWalkSpeed = 155.f;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Practice", meta=(ClampMin="1", Units="cm"))
	float PracticeDistance = 195.f;
	void TryExerciseAttack(APawn& Player);
	void OnDamage(const UGameplayAbility* Ability, float Damage);
	void OnGuard(const FGameplayEventData* Payload);
	void OnPlayerAction(FGameplayTag Tag, int32 Count);
	void OnPlayerAbility(UGameplayAbility* Ability);
	void OnPartBroken(const FGameplayEventData*);
	UFUNCTION() void OnAttackEnded(TSubclassOf<UGameplayAbility> Attack, bool bParried);
	UFUNCTION() void OnPause(TSubclassOf<UGameplayAbility> Attack, FName Point);
	UFUNCTION() void OnParry(TSubclassOf<UGameplayAbility> Attack);
	UFUNCTION() void OnPlayerHit(TSubclassOf<UGameplayAbility> Attack);
	UFUNCTION() void OnExhausted();
	UFUNCTION() void OnDied();

	/** Fraction of the trainer's normal health to fight through after the last guided exercise. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0.01", ClampMax="1"))
	float FreeCombatHealthFraction = 0.35f;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TSubclassOf<UGameplayAbility> GuardAttack;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TSubclassOf<UGameplayAbility> ParryAttack;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TSubclassOf<UGameplayAbility> LeapAttack;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TSubclassOf<UGameplayAbility> Knockdown;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TSubclassOf<UGameplayAbility> CounterAttack;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial") TArray<TSubclassOf<UGameplayAbility>> LightCombo;

	UPROPERTY(Transient) TObjectPtr<AknightMonsterCharacterBase> Monster;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialMonsterComponent> Trainer;
	UPROPERTY(Transient) TObjectPtr<ATriggerBox> Exit;
	TWeakObjectPtr<UAbilitySystemComponent> PlayerASC;
	EKnightLesson Lesson = EKnightLesson::Tunnel;
	int32 ComboHits = 0;
	bool bJumped = false;
	bool bReachedExit = false;
	bool bExerciseRunning = false;
	bool bWaitingForAction = false;
	bool bRolled = false;
	TSubclassOf<UGameplayAbility> ExerciseAttack;
	bool bPlayerHit = false;
	bool bLanded = false;
	bool bRestarting = false;
	FTimerHandle RestartTimer;
	bool bCounterWindow = false;
	bool bRageRequested = false;
	double EnteredAt = 0.0;
	double NextAttempt = 0.0;
	TArray<int32> BattleHints;
	int32 BattleHint = 0;
	uint8 QueuedHints = 0;
	double NextHint = 0.0;
};
