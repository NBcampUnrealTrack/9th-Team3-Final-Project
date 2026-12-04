#pragma once

#include "knightGameMode.h"
#include "GameplayAbilitySpecHandle.h"
#include "Raid/knightRaidDefinition.h"
#include "KnightTutorialGameMode.generated.h"

class UknightTutorialMonsterComponent;
class UPostProcessComponent;
class UMaterialInterface;
class UAbilitySystemComponent;
class UKnightTutorialEntrance;
class UKnightTutorialLessonPopup;
class UknightRaidFinishPresentation;
class AknightMonsterCharacterBase;
class ATriggerBox;
class UBoxComponent;
struct FInputKeyEventArgs;
class USoundBase;
class UGameplayAbility;
enum class EKnightCombatHint : uint8
{
	None, Attack, Guard, Roll, Groggy, Counter, WeaponSkill
};

enum class EKnightLesson : uint8
{
	Tunnel, Battle, Saving
};

/** One encounter per visit. Only GameFlow may write a tutorial outcome. */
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
	EKnightCombatHint GetCombatHint() const;
	bool IsTutorialEntrancePlaying() const;
	bool IsPracticeInputBlocked() const;
	bool HasPracticeFeedback() const;
	bool FilterGuideInput(APlayerController& PC, const FInputKeyEventArgs& Event);
	void DispatchPendingGuideInput();
	void ResetHint();
	bool IsTeachingRoll(const AActor* Player) const;
	bool IsFinishingTutorial() const { return Lesson == EKnightLesson::Saving; }
	AknightMonsterCharacterBase* GetTrainerMonster() const;
	const UknightMonsterDefinition* GetTrainerDefinition() const;
	const FknightRaidFinishSettings& GetFinishSettings() const { return FinishSettings; }
	/** The committed result can be shown once the death presentation also finishes. */
	void MarkResultReady();
	FSimpleMulticastDelegate OnHintChanged;
	/** Both presentations describe the same lesson. A reopened popup still needs its localized text. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FWeaponSkillGuide, UKnightTutorialLessonPopup*, bool /*bAnnounce*/);
	FWeaponSkillGuide OnWeaponSkillGuide;
	void PresentWeaponSkillGuide(UKnightTutorialLessonPopup* Popup);
	DECLARE_MULTICAST_DELEGATE_OneParam(FEntranceChanged, bool);
	FEntranceChanged OnEntranceChanged;

private:
	void UpdateArenaGates(const APawn& Player);
	void OpenArenaGates();
	void FinishEntrance();
	UFUNCTION() void HandlePracticeAttack(TSubclassOf<UGameplayAbility> AttackClass);
	void SetHint(EKnightCombatHint Hint, float SecondsToImpact = 0.f);
	void UpdateFirstRageLeap(APawn& Player);
	struct FGameplayAbilitySpec* FindBackHop() const;
	void TickHint(float RealDelta);
	bool RetainGuidePause() const { return false; }
	void ReleaseGuidePause();
	void OnPlayerAbilityCommitted(UGameplayAbility* Ability);
	UFUNCTION() void HandleAttackEnded(TSubclassOf<UGameplayAbility> AttackClass, bool bParried);
	UFUNCTION() void HandleRage();
	UFUNCTION() void HandleAttackPoint(TSubclassOf<UGameplayAbility> AttackClass, FName Point);
	void StartPractice();
	void FlushPracticeInput(APlayerController& PC) const;
	void StartApproach(APawn& Player);
	void StopApproach();
	UFUNCTION() void OnDied();

	UPROPERTY(Transient) TObjectPtr<UPostProcessComponent> GuideGrading;
	UPROPERTY() TObjectPtr<UMaterialInterface> GuideMaterial;
	TWeakObjectPtr<UAbilitySystemComponent> PracticePlayerASC;
	UPROPERTY(VisibleAnywhere, Category="Tutorial") TObjectPtr<UKnightTutorialEntrance> Entrance;
	UPROPERTY(Transient) TObjectPtr<AknightMonsterCharacterBase> Monster;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialMonsterComponent> Trainer;
	UPROPERTY(Transient) TObjectPtr<ATriggerBox> Exit;
	// Map gates A (entrance), B (side passage) and C (far passage). A's local +X points into the arena.
	TWeakObjectPtr<UBoxComponent> ArenaGates[3];
	TOptional<FVector> PreviousEntrySample;
	bool bPlayerClearedEntry = false;
	bool bArenaGatesClosed = false;
	UPROPERTY(Transient) TObjectPtr<UknightRaidFinishPresentation> FinishPresentation;

	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Finish")
	FknightRaidFinishSettings FinishSettings;

	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Audio")
	TObjectPtr<USoundBase> ExplorationMusic;

	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Audio")
	TObjectPtr<USoundBase> CombatMusic;

	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Practice", meta=(ClampMin="1", Units="cm/s"))
	float PracticeWalkSpeed = 155.f;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial|Practice", meta=(ClampMin="1", Units="cm"))
	float PracticeDistance = 195.f;
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0.01", ClampMax="1"))
	float FreeCombatHealthFraction = 0.35f;

	EKnightLesson Lesson = EKnightLesson::Tunnel;
	EKnightCombatHint CombatHint = EKnightCombatHint::None;
	bool bHasEnraged = false;
	FGameplayAbilitySpecHandle FirstRageLeap;
	double CheckLeapApproachAt = 0.;
	FVector LastLeapApproachLocation = FVector::ZeroVector;
	int32 LeapApproachAttempt = 0;
	/** 분노 첫 돌진 전에 뒤로 뛴 횟수. 한 번 약 1.5초라 두 번이면 3초다. */
	int32 BackHops = 0;
	static constexpr int32 MaxBackHops = 2;
	bool bSkipRollLesson = false;
	bool bTeachingLeap = false;
	bool bRollGuideShown = false;
	float HintAge = 0.f;
	float FocusAmount = 0.f;
	double GuideStartedAt = 0.;
	float GuideStartSpeed = 1.f;
	float GuideSpeed = 1.f;
	bool bOwnsGuidePause = false;
	bool bOwnsTrainerHold = false;
	bool bGuideInputPending = false;
	TOptional<float> PreviousCinematicSpeed;
	bool bGuardGuideShown = false;
	bool bGroggyGuideShown = false;
	bool bWeaponGuideShown = false;
	bool bWeaponGuideAnnounced = false;
	bool bRestarting = false;
	TOptional<float> PreviousWalkSpeed;
	FTimerHandle RestartTimer;
	double NextSaveAttempt = 0.;
};
