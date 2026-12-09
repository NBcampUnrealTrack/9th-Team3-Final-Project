#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "knightGameMode.h"
#include "Raid/knightRaidTypes.h"
#include "Raid/knightRaidBossHold.h"
#include "knightRaidGameMode.generated.h"

class AknightMonsterCharacterBase;
class AknightRaidGameState;
class UAudioComponent;
class UknightGameplayAbility_JanyeolCoreOverload;
class UknightRaidDefinition;
class UknightAudioSubsystem;
class UknightRaidFinishPresentation;
class AknightRaidIntroDirector;
class AknightRaidIntroTrigger;
class AknightCharacter;
class USoundBase;
enum class EknightFinalUltimatePhase : uint8;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightRaidUltimateRoundChanged, AknightMonsterCharacterBase*, Boss, int32, Round);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FknightUltimateInteractionRequested, AknightMonsterCharacterBase*, Boss,
	int32, Round, EknightUltimateInteraction, Interaction, FGuid, RequestId);

/**
 * GameMode for raid maps: Deploy -> Explore <-> Combat -> Success / Failed -> Returning.
 *
 * The raid rules come from the stage the main menu launched (FKnightStageDefinition::RaidDefinition), or from
 * DefaultRaidDefinition when a raid map is played directly in the editor. Target monsters are the placed
 * monsters whose definition matches the raid's TargetMonster. Required but missing targets enter map-test mode.
 * On success or failure the result goes to UknightRaidSubsystem and the game returns to the main menu.
 */
UCLASS(abstract)
class KNIGHT_API AknightRaidGameMode : public AknightGameMode
{
	GENERATED_BODY()

public:
	AknightRaidGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;
	virtual void StartPlay() override;
	virtual void HandlePlayerDeath(AController* PlayerController) override;

	/** Explicit hooks for objectives and the player system. No monster dependency is required. */
	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	bool RequestStartRaid();

	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	void NotifyObjectiveCompleted();

	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	void NotifyPlayerDefeated();

	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	void RequestReturnToLobby();

	/** Heukgwan's successful quest reports wait for confirmation before the ending. */
	bool ShouldShowEndingCredits() const;

	/** Test hook; expose only in development builds and test content. */
	UFUNCTION(BlueprintCallable, Category="Knight|Raid|Development", meta=(DevelopmentOnly))
	void DebugFinishRaid(bool bSuccess);

#if !UE_BUILD_SHIPPING
	/** Defeats one current raid boss through its regular death handler. */
	bool CheatKillCurrentBoss();
	/**
	 * 개발용(치트창 stateult): 지금 레이드를 QuestId(어려움 퀘스트)의 출격 판으로 바꾸고 보스 체력을 0으로 만들어,
	 * 로비에서 출격한 것과 같은 실제 경로로 최후 궁극기를 시작한다(상호작용 찌르기·처형 컷·사망·결과·로비 복귀까지).
	 * 선택된 프로필이 없으면 1번 프로필을 고르고, 보상은 그 프로필에 치트 사용 표시와 함께 저장된다.
	 * 퀘스트의 스테이지가 지금 레이드와 다르거나, 이미 궁극기·정산 중이면 OutReason을 채우고 false.
	 */
	bool CheatStartHardUltimate(FName QuestId, FText& OutReason);
#endif

	/** Gives up the raid (pause menu "return to base"). */
	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	void AbandonRaid();

	/** A monster spawned after StartPlay (a second phase, a reinforcement) that also counts as a target. */
	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	void RegisterTargetMonster(AknightMonsterCharacterBase* Monster);

	/** True consumes the lethal signal, including repeat notifications while the final ultimate is pending. */
	bool TryHandleBossLethalDamage(AknightMonsterCharacterBase* Boss);

	/** Called by the intro cut owner after restoring player camera and input. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Raid|Final Ultimate")
	bool NotifyUltimateIntroFinished(AknightMonsterCharacterBase* Boss);

	/** The boss reports the round it has just started. Returns whether it was forwarded. */
	bool NotifyUltimateRoundChanged(AknightMonsterCharacterBase* Boss, int32 Round);

	UPROPERTY(BlueprintAssignable, Category="Knight|Raid|Final Ultimate")
	FknightRaidUltimateRoundChanged OnUltimateRoundChanged;

	int32 GetUltimateRound() const { return UltimateRound; }
	FName GetUltimateBossId() const { return UltimateBossId; }
	UknightGameplayAbility_JanyeolCoreOverload* GetActiveCoreOverload() const;
	FSimpleMulticastDelegate OnUltimateExecutionOffered;
	DECLARE_MULTICAST_DELEGATE_OneParam(FTimeWarning, int32 /* RemainingMinutes */);
	FTimeWarning OnTimeWarning;

	/** Same authoritative range and state query for the HUD and the Interact ability. */
	UFUNCTION(BlueprintPure, Category="Knight|Raid|Final Ultimate")
	EknightUltimateInteraction GetAvailableUltimateInteraction(APawn* Player) const;
	/** 보스 쪽 조건만 본 처형 가능 여부(처형 대기 자세·단계). 거리는 보지 않아 처형 자리 바닥 표시에 쓴다. */
	bool IsUltimateExecutionOffered() const;
	AknightMonsterCharacterBase* GetUltimateBoss() const { return UltimateBoss.Get(); }
	float GetUltimateInteractionRadius(EknightUltimateInteraction Interaction) const;

	bool TryRequestUltimateInteraction(APawn* Player);

	/**
	 * 잔열 노심 폭주: 노심을 강하게 친 공격(능력이 판정)으로 찌르기 컷(1·2회차) 또는 처형(3회차)을 요청한다.
	 * 잔열은 F 상호작용이 없고 이 경로로만 넘어간다. 거리·단계·회차 조건은 능력의 CanStabCore가 그대로 본다.
	 */
	bool TryRequestCoreBreak(APawn* Player);
	/** 처형을 열 수 있는 다운 자세(Loop)에 들어갔는지. */
	bool IsUltimateDownReady() const { return bUltimateDownReady; }

	/** A down animation can notify when the held floor pose becomes safe to approach. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Raid|Final Ultimate")
	bool NotifyUltimateDownReady(AknightMonsterCharacterBase* Boss, int32 Round);

	/** Called once the approved round 1/2 core stab animation ends and the cut has restored control. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Raid|Final Ultimate")
	bool NotifyUltimateCoreStabFinished(AknightMonsterCharacterBase* Boss, int32 Round, FGuid RequestId);

	/** Called by the final execution cut owner after the approved cut finishes. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Raid|Final Ultimate")
	bool NotifyUltimateExecutionFinished(AknightMonsterCharacterBase* Boss, FGuid RequestId);

	UPROPERTY(BlueprintAssignable, Category="Knight|Raid|Final Ultimate")
	FknightUltimateInteractionRequested OnUltimateInteractionRequested;

	/** Accepts a confirmed broken part on this run's target once. Head/tail rewards read the resulting tags. */
	UFUNCTION(BlueprintCallable, Category="Knight|Raid")
	bool RecordBrokenPart(FGuid RunId, FName BossId, AknightMonsterCharacterBase* Monster, FGameplayTag PartTag);

	const UknightRaidDefinition* GetRaidDefinition() const { return RaidDefinition; }
	/** Only the cinematic blocks player controls; approaching the hidden boss does not. */
	bool IsBossEntranceBlocking() const;
	bool IsBossEncounterPending() const;
	bool IsEntrancePendingFor(const AActor* Actor) const;
	bool TryStartBossEntrance(AknightRaidIntroTrigger* Trigger, AknightCharacter* Player);
	bool SkipBossEntrance();
	FVector GetEntranceCombatLocation() const { return EntranceCombatTransform.GetLocation(); }
	AknightRaidIntroDirector* GetBossEntrance() const { return EntranceDirector; }

	/** Map exploration only: no run, boss binding, timer, result or progression until the required target is configured. */
	UFUNCTION(BlueprintPure, Category="Knight|Raid")
	bool IsMapTestMode() const;

	/** Monsters that must be defeated. Filled in StartPlay, after actors begin play. */
	const TArray<TWeakObjectPtr<AknightMonsterCharacterBase>>& GetTargetMonsters() const { return TargetMonsters; }

protected:
	/** Extra horizontal reach from the boss's target radius when it is down. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid|Final Ultimate", meta=(ClampMin=0, Units="cm"))
	float UltimateExecutionReachMargin = 350.f;

	/** Raid rules for direct play in the editor, when no stage was launched from the menu. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid")
	TObjectPtr<const UknightRaidDefinition> DefaultRaidDefinition;

	/**
	 * 레이드에 들어갈 때 월드가 안정될 때까지 로딩 화면(레이드 단계 None)을 유지하고 게임을 일시정지해 둔다.
	 * 전에는 맵이 올라온 프레임에 바로 출격해서, 텍스처·셰이더가 덜 준비된 채 로딩 화면이 걷히고 몬스터가 먼저 움직였다
	 * ('로딩이 끝나기 전에 시작'). 끝 = MinLoadingHoldTime이 지나고, 스트리밍을 기다리는 텍스처가 MaxStreamingResources 이하이고,
	 * (에디터만) 셰이더 컴파일과 추적 가능한 PSO 준비가 끝나고, 진행 중인 비동기 로드(미리 불러오는 큐·화면 효과·전투 음악)가 없을 때. 시간 초과 시 미완성 레이드를 시작하지 않고 로비로 돌아간다.
	 * Path Tracing RTPSO 같은 독립적인 배경 컴파일은 이 카운터로 추적되지 않는다.
	 * 확인: 출력 로그 Logknight의 "raid loading hold" 줄.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid|Loading")
	bool bHoldLoadingUntilReady = true;

	/** 로딩 화면을 최소한 이만큼(실제 초) 더 유지한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid|Loading", meta=(ClampMin=0, Units="s", EditCondition="bHoldLoadingUntilReady"))
	float MinLoadingHoldTime = 0.5f;

	/** 준비가 끝나지 않으면 이 시간(실제 초)에 레이드를 중단한다. 무한 로딩 방지용. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid|Loading", meta=(ClampMin=0, Units="s", EditCondition="bHoldLoadingUntilReady"))
	float MaxLoadingHoldTime = 90.f;

	/** 스트리밍을 기다리는 텍스처 등이 이 개수 이하면 준비된 것으로 본다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Raid|Loading", meta=(ClampMin=0, EditCondition="bHoldLoadingUntilReady"))
	int32 MaxStreamingResources = 0;

private:
	void CheckUltimateDownPose();
	bool IsUltimatePlayer(const APawn* Player) const;
	bool bUltimateDownReady = false;
	bool bUltimateInteractionPending = false;
	FGuid PendingCoreStabId;
	TWeakObjectPtr<APawn> PendingCoreStabPlayer;
	FGuid PendingExecutionId;
	TWeakObjectPtr<APawn> PendingExecutionPlayer;
	bool bCompletingBossDefeat = false;
	bool bRaidResultCommitted = false;
	FTimerHandle UltimateDownPoseTimer;
	bool IsCurrentUltimateBoss(const AknightMonsterCharacterBase* Boss) const;
	/** 확인을 마친 상호작용(찌르기·처형) 요청을 보낸다. F 상호작용과 노심 타격이 함께 쓴다. */
	bool RequestUltimateInteraction(APawn* Player, EknightUltimateInteraction Available, bool bCoreStabCutEveryRound = false);
	UFUNCTION()
	void HandleUltimatePhaseChanged(AknightMonsterCharacterBase* Boss, EknightFinalUltimatePhase Phase, int32 Round);
	void ClearUltimateTracking();
	TWeakObjectPtr<AknightMonsterCharacterBase> UltimateBoss;
	FGuid UltimateRunId;
	FName UltimateBossId;
	int32 UltimateRound = 0;

	UPROPERTY(Transient) TObjectPtr<AknightRaidIntroDirector> EntranceDirector;
	UPROPERTY(Transient) TObjectPtr<AknightRaidIntroTrigger> EntranceTrigger;
	TArray<FknightRaidBossHold> HeldBosses;
	FTransform EntranceCombatTransform;
	FTimerHandle EntranceLandingRetry;
	bool ResolvePlayerFacingLanding(const AknightCharacter& Player, const AknightMonsterCharacterBase& Boss);
	void RetryEntranceLanding();
	bool bEntranceConsumed = false;
	void HandleEntranceDone();
	void StopEntrance();
	/** 로딩 유지 중 0.1초마다(일시정지와 상관없는 코어 틱): 준비됐으면 일시정지를 풀고 출격한다. 계속 기다리면 true. */
	bool TickLoadingHold(float DeltaTime);

	/** Deploy 단계로 들어가고 출격 시간 뒤 탐색을 시작한다. */
	bool IsAutomaticEntranceReady() const;
	void BeginDeploy();
	bool StartBossEntrance(APlayerController& PC);
	void RecaptureSceneSkyLights();

	FTSTicker::FDelegateHandle LoadingHoldTicker;
	FTimerHandle SkyLightRecaptureTimer;
	double LoadingHoldStartTime = 0.0;
	bool bPausedForLoading = false;

	/** Holds combat music and the attack warning effects from the loading screen through the fight. */
	TSharedPtr<FStreamableHandle> CombatPreloadHandle;

	void ResolveRaidDefinition();
	void BindPlacedTargetMonsters();
	bool IsTargetMonster(const AknightMonsterCharacterBase* Monster) const;
	void BeginExploration();
	void HandleTimeUp();
	void ScheduleTimeWarning(FTimerHandle& Handle, float TimeLimit, int32 RemainingMinutes);
	/**
	 * 레이드 결과를 확정하는 단 한 곳. 시계 정지, 결과(시간·부위·보상) 기록, 전투 음성 정리를 먼저 끝내고, 마지막 대상 몬스터를
	 * 처치했으면(FinishedMonster) 그다음에 처치 연출을 시작한 뒤 단계를 바꾼다. 연출·HUD가 무엇을 읽어도 확정된 값이다.
	 */
	void FinishRaid(bool bSuccess, EknightRaidFailReason FailReason, AknightMonsterCharacterBase* FinishedMonster = nullptr);
	void SetPhase(EknightRaidPhase NewPhase);
	AknightRaidGameState* GetRaidGameState() const;

	UFUNCTION()
	void HandleMonsterDefeated(AknightMonsterCharacterBase* Monster, AActor* Killer);

	UFUNCTION()
	void HandleMonsterTargetChanged(AActor* OldTarget, AActor* NewTarget);

	UFUNCTION()
	void HandlePartBroken(FGameplayTag PartTag, AActor* BreakInstigator, AActor* BrokenMonster);

	void HandleMonsterEnragedChanged(const FGameplayTag Tag, int32 NewCount);

	/** Picks the music state from the raid phase and the target monsters' rage, and the combat track (see CombatMusic). */
	void UpdateMusic();
	void UpdateCombatMusic(EknightRaidPhase Phase);
	/** 보스 BGM(bCombatMusicDynamic): 대상 몬스터가 2페이즈나 분노면 Enrage 곡으로, 아니면 Normal로 크로스페이드한다. */
	void UpdateCombatMusicIntensity(UknightAudioSubsystem& Audio);
	void HandleMonsterHealthChanged(const FOnAttributeChangeData& Data);

	/** 마지막 대상이 쓰러지면 처치 연출(RaidDefinition->FinishPresentation)을 시작한다. 연출 중에는 결과 화면·귀환 타이머·BGM 엔딩을 미룬다. */
	void StartFinishPresentation(AknightMonsterCharacterBase& Monster);
	void HandleFinishImpact();
	void HandleFinishDone();
	bool IsFinishPresentationPlaying() const;

	UPROPERTY(Transient)
	TObjectPtr<UknightRaidFinishPresentation> FinishPresentation;

	/** RaidDefinition->Ambience를 틀고(맵 테스트 모드 포함) 레이드가 끝날 때까지 둔다. */
	void StartAmbience();

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> AmbienceAudio;

	/** 처치 연출이 끝나면 걸 귀환 타이머(초). */
	float PendingReturnDelay = 0.f;

	virtual void ReturnToMainMenu() override;
	bool bEndingCreditsStarted = false;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY()
	TObjectPtr<const UknightRaidDefinition> RaidDefinition;

	UPROPERTY()
	TArray<TWeakObjectPtr<AknightMonsterCharacterBase>> TargetMonsters;

	TSet<TWeakObjectPtr<AActor>> MonstersFightingPlayer;

	/** Combat track playing now; null before the first fight and after the raid ends. */
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> PlayingCombatTrack;
	bool bCombatMusicLowHealth = false;
	bool bCombatMusicEnded = false;
	bool bCombatMusicSuspendedForUltimate = false;
	/** 보스 BGM MetaSound에 마지막으로 보낸 Intensity. -1이면 아직 안 보냄. */
	float CombatMusicIntensity = -1.f;
	FGameplayTagContainer BrokenParts;
	FTimerHandle PhaseTimer;
	FTimerHandle TimeLimitTimer;
	FTimerHandle FiveMinuteWarningTimer;
	FTimerHandle OneMinuteWarningTimer;
};
