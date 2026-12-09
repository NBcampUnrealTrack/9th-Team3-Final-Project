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
	/** 가드·구르기 안내가 시작된 실시간(FPlatformTime::Seconds). 안내 램프는 여기서부터 GuideRampSeconds 동안 진행된다. */
	double GetGuideStartedAt() const { return GuideStartedAt; }
	bool IsTutorialEntrancePlaying() const;
	bool IsPracticeInputBlocked() const;
	bool HasPracticeFeedback() const;
	bool FilterGuideInput(APlayerController& PC, const FInputKeyEventArgs& Event);
	void DispatchPendingGuideInput();
	void ResetHint();
	bool IsTeachingRoll(const AActor* Player) const;
	/** 가드·그로기·구르기 수업을 기다리지 않고 체력 하한·공격 제한·자세 조정을 푼다. */
	void ReleaseLessonGate();
	/** 플레이어가 좁은 곳(터널)에 있어 트레이너가 공터에서 기다리는 중인가. */
	bool IsTrainerWaitingOutside() const { return bWaitingOutsideTightSpace; }
	bool IsFinishingTutorial() const { return Lesson == EKnightLesson::Saving; }
	bool IsAwaitingWeaponFinisher() const;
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

	/** 플레이어가 죽어 게임을 멈추고 패배 창(재시작 / 로비로 돌아가기)을 기다리는 중. HUD가 받아 창을 연다. */
	FSimpleMulticastDelegate OnPlayerDefeated;
	bool IsDefeatPending() const { return bDefeatPending; }
	/** 패배 창의 재시작: 멈춤을 풀고 같은 레벨을 처음부터 다시 연다. */
	void RestartAfterDefeat();
	/** 패배 창의 로비로 돌아가기: 멈춤을 풀고 메인 메뉴로 나간다. 이동이 거절되면 false(창은 그대로 둔다). */
	bool ReturnToLobbyAfterDefeat();

private:
	void ScheduleRestart(float Delay);
	void ReleaseDefeatPause();
	bool RetainDefeatPause() const { return bDefeatPending; }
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
	/** 자유 전투에서 가드 → 그로기 → 구르기 수업이 모두 나오도록 트레이너를 맞춘다. */
	void UpdateLessonGate(APawn& Player);
	/** 철산 몸 폭으로 플레이어까지 곧게 갈 수 없는 좁은 곳(터널 안·입구)에 플레이어가 있는가. */
	bool IsPlayerInTightSpace(const APawn& Player) const;
	/** 가드 수업 전: 플레이어가 좁은 곳에 있으면 공격하지 않고 공터 쪽에서 기다린다. 공격이 벽에 막혀 헛치고 가드 안내도 안 나온다. */
	void UpdateTightSpaceWait(APawn& Player);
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
	/** 수업이 남아 있는 동안 트레이너 체력이 이 비율(최대 체력 기준) 아래로 내려가지 않는다. 남은 만큼이 수업 뒤 자유 전투다. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0", ClampMax="1"))
	float LessonHealthFloorFraction = 0.12f;
	/** 가드 수업 뒤 이 시간이 지나도 그로기가 안 나오면 다음 타격 한 번에 자세가 무너지게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0", Units="s"))
	float GroggyAssistDelay = 20.f;
	/** 자유 전투가 이만큼 이어지면 남은 수업을 기다리지 않는다(계속 가드만 하는 등 수업 조건을 못 만드는 경우). */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0", Units="s"))
	float LessonGateTimeout = 90.f;
	/** 아레나 교전 중 가드 안내가 이 시간 안에 뜨지 않으면(계속 피격·측후방 이동 등) 가드 수업 게이트를 해제해 다음 수업으로 넘긴다. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0", Units="s"))
	float GuardLessonTimeout = 35.f;
	/** 좁은 곳 판정에 쓰는 몸 폭(캡슐 반경의 배수). 공격하며 팔을 휘두르는 폭을 생각해 캡슐보다 넓게 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0.5"))
	float TightSpaceWidthScale = 1.5f;
	/** 좁은 곳에 있는 플레이어를 기다릴 때 떨어져 있을 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Tutorial", meta=(ClampMin="0", Units="cm"))
	float TightSpaceWaitDistance = 550.f;

	EKnightLesson Lesson = EKnightLesson::Tunnel;
	EKnightCombatHint CombatHint = EKnightCombatHint::None;
	bool bHasEnraged = false;
	FGameplayAbilitySpecHandle FirstRageLeap;
	double CheckLeapApproachAt = 0.;
	FVector LastLeapApproachLocation = FVector::ZeroVector;
	int32 LeapApproachAttempt = 0;
	/** 분노 첫 돌진 전에 뒤로 뛴 횟수. 한 번 약 1.1초라 두 번이면 2.2초다. */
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
	bool bLessonGateReleased = false;
	double PracticeStartedAt = 0.;
	double GuardGuideShownAt = 0.;
	float GuardLessonCombatSeconds = 0.f;
	double NextTightSpaceCheck = 0.;
	bool bWaitingOutsideTightSpace = false;
	bool bRestarting = false;
	bool bDefeatPending = false;
	bool bOwnsDefeatPause = false;
	TOptional<float> PreviousWalkSpeed;
	FTimerHandle RestartTimer;
	double NextSaveAttempt = 0.;
};
