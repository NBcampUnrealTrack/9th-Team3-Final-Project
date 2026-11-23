#pragma once

#include "knightGameMode.h"
#include "Raid/knightRaidDefinition.h"
#include "KnightTutorialGameMode.generated.h"

class UknightTutorialMonsterComponent;
class UKnightTutorialLessonPopup;
class UKnightTutorialEntrance;
class UknightRaidFinishPresentation;
class AknightMonsterCharacterBase;
class ATriggerBox;
class USoundBase;
class UGameplayAbility;
enum class EKnightTutorialNotice : uint8;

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
	bool IsLessonPopupOpen() const { return LessonPopup != nullptr; }
	bool IsTutorialEntrancePlaying() const;
	bool IsPracticeInputBlocked() const;
	bool HasPracticeFeedback() const;
	bool ShouldShowRollHint() const;
	bool IsFinishingTutorial() const { return Lesson == EKnightLesson::Saving; }
	AknightMonsterCharacterBase* GetTrainerMonster() const;
	const UknightMonsterDefinition* GetTrainerDefinition() const;
	const FknightRaidFinishSettings& GetFinishSettings() const { return FinishSettings; }
	/** The committed result can be shown once the death presentation also finishes. */
	void MarkResultReady();
	FSimpleMulticastDelegate OnLessonPopupChanged;
	DECLARE_MULTICAST_DELEGATE_OneParam(FEntranceChanged, bool);
	FEntranceChanged OnEntranceChanged;

private:
	void FinishEntrance();
	UFUNCTION() void HandlePracticeAttack(TSubclassOf<UGameplayAbility> AttackClass);
	void ShowLessonPopup(EKnightTutorialNotice Notice);
	UFUNCTION() void HandleGuardWindup(TSubclassOf<UGameplayAbility> AttackClass, FName Point);
	void StartPractice();
	void CloseLessonPopup(bool bReturnInput);
	bool CanReleaseLessonPause() const { return !IsLessonPopupOpen(); }
	void FlushPracticeInput(APlayerController& PC) const;
	void StartApproach(APawn& Player);
	void StopApproach();
	UFUNCTION() void OnDied();

	UPROPERTY(Transient) TObjectPtr<UKnightTutorialLessonPopup> LessonPopup;
	UPROPERTY(VisibleAnywhere, Category="Tutorial") TObjectPtr<UKnightTutorialEntrance> Entrance;
	UPROPERTY(Transient) TObjectPtr<AknightMonsterCharacterBase> Monster;
	UPROPERTY(Transient) TObjectPtr<UknightTutorialMonsterComponent> Trainer;
	UPROPERTY(Transient) TObjectPtr<ATriggerBox> Exit;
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
	bool bNeedsBriefing = false;
	bool bGuardGuideShown = false;
	bool bGroggyGuideShown = false;
	bool bWeaponGuideShown = false;
	double RollHintUntil = -1.;
	bool bCursorBeforeBriefing = false;
	bool bRestarting = false;
	TOptional<float> PreviousWalkSpeed;
	FTimerHandle RestartTimer;
	double NextSaveAttempt = 0.;
};
