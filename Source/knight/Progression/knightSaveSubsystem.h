#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "Tasks/Task.h"
#include "Progression/KnightTutorialProgress.h"
#include "knightSaveSubsystem.generated.h"

class USaveGame;
class UknightSaveGame;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightSaveFinished, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightActiveSlotChanged, const FString&, SlotId);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FknightTutorialOutcomeSaved, const FString&, bool, int64 /* MoneyEarned */);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightSlotDeleted, int32, SlotNumber, bool, bSuccess);

/**
 * Loads the progress slot at startup and saves it asynchronously. Saves requested while one is in flight are
 * coalesced into a single follow-up save, so gameplay can call RequestSave freely.
 * The slot lives in Saved/SaveGames; Steam Auto-Cloud can sync that folder.
 */
UCLASS()
class KNIGHT_API UknightSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Null when the selected slot exists but cannot be safely loaded. */
	UFUNCTION(BlueprintPure, Category="Knight|Save")
	UknightSaveGame* GetSaveGame() const { return SaveGame; }

	/** Use before gameplay starts. IDs contain letters, digits, underscores or hyphens. */
	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	bool SelectSlot(const FString& SlotId);

	/** Presence only; a damaged slot may still report true and must be selected to validate it. */
	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool DoesSlotExist(const FString& SlotId) const;

	/** Fixed title slots: 1 = legacy Default, 2 = Slot2, 3 = Slot3. */
	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	bool SelectFixedSlot(int32 SlotNumber);

	/** Title-only. Drains an outstanding write before deleting exactly this fixed slot. */
	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	bool DeleteFixedSlot(int32 SlotNumber);
	bool IsSlotDeletionPending() const { return PendingDeleteSlotNumber != 0; }
	bool IsSavingTutorialOutcome() const { return PendingTutorialOutcome != EKnightTutorialProgress::Incomplete; }
	/** Shared read-only filename resolution, including isolated editor test namespaces. */
	FString GetFixedSlotFileName(int32 SlotNumber) const;
	UPROPERTY(BlueprintAssignable, Category="Knight|Save")
	FknightSlotDeleted OnSlotDeleted;

	/** Reads a disk snapshot without changing the active profile. */
	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	bool GetFixedSlotInfo(int32 SlotNumber, bool& bExists, bool& bReadable, float& PlayTimeSeconds) const;

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	int32 GetActiveFixedSlotNumber() const;

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool IsSaveInFlight() const { return bSaveInFlight; }

	/** Atomic inventory transactions wait for the previous snapshot and any failed-save recovery. */
	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool CanStartAtomicTransaction() const { return HasSelectedSlot() && !bSaveInFlight && !bSaveRecoveryPending && !IsSlotDeletionPending(); }

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool IsSaveRecoveryPending() const { return bSaveRecoveryPending; }

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	FString GetActiveSlotId() const { return ActiveSlotId; }

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool HasSelectedSlot() const { return bSlotSelected && !bLoadFailed && SaveGame != nullptr; }

	/** Completion in the loaded file or last successful immutable snapshot, never an unsaved live grant. */
	bool HasPersistedQuestCompletion(FName QuestId) const;

	UFUNCTION(BlueprintPure, Category="Knight|Save")
	bool DidLoadFail() const { return bLoadFailed; }

	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	void RequestSave();

	/** Deletes the slot and starts a fresh save. */
	UFUNCTION(BlueprintCallable, Category="Knight|Save")
	void ResetSave();

	UPROPERTY(BlueprintAssignable, Category="Knight|Save")
	FknightSaveFinished OnSaveFinished;

	/** Fired after a slot selection attempt, including an unreadable slot, so views can clear stale progress. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Save")
	FknightActiveSlotChanged OnActiveSlotChanged;

	/** Fires only for the staged tutorial transaction, after success is committed or failure discarded. */
	FknightTutorialOutcomeSaved OnTutorialOutcomeSaved;

	static const FString SlotName;
	static constexpr int32 UserIndex = 0;

#if WITH_EDITOR
	/** Test hook: the next N saves complete as failures without writing a file. */
	void DebugFailNextSaves(int32 Count) { DebugFailuresRemaining = FMath::Max(0, Count); }
	void DebugFailNextDelete() { bDebugFailDelete = true; }
#endif

private:
	friend class FKnightOperationMapGuideSaveTest;
	friend class UKnightGameFlowSubsystem;
	bool SaveTutorialOutcome(EKnightTutorialProgress Outcome, FName QuestId, int64 MoneyReward);
	EKnightTutorialProgress PendingTutorialOutcome = EKnightTutorialProgress::Incomplete;
	FName PendingTutorialQuestId;
	bool LoadSlot(const FString& Slot);
	UknightSaveGame* ReadExistingSlot(const FString& Slot) const;
	/** 본 파일을 읽고, 깨졌으면 백업 파일을 읽는다. bOutFromBackup은 백업에서 읽었는지. */
	UknightSaveGame* ReadSlotOrBackup(const FString& Slot, bool& bOutFromBackup) const;
	/** 세이브 백업 슬롯 이름(<슬롯>_Backup). 저장 직전의 정상 파일을 담는다 (#764). */
	static FString MakeBackupSlotName(const FString& Slot) { return Slot + TEXT("_Backup"); }
	/**
	 * 백업을 먼저 지운다(없으면 성공). 실패하면 본 파일도 지우지 않도록 false를 돌려준다.
	 * 백업만 남으면 슬롯은 비어 보이는데, 새 본 파일이 깨졌을 때 지운 프로필이 백업에서 되살아난다.
	 */
	static bool DeleteBackupSlot(const FString& Slot);
	/** 백그라운드에서도 부르는 쓰기: bRotate면 지금 본 파일을 백업으로 옮긴 뒤 새 내용을 쓴다. */
	static bool WriteSlotBytes(const FString& Slot, const TArray<uint8>& Bytes, bool bRotate);
	/** 게임 종료 때 진행 중인 쓰기를 기다리고, 아직 디스크에 없는 최신 상태를 동기 저장한다. */
	void FlushSavesForShutdown();
	bool MigrateSave(UknightSaveGame& Save) const;
	static bool MakeSlotName(const FString& SlotId, FString& OutSlotName);
	static FString FixedSlotId(int32 SlotNumber);
	bool TickPlayTime(float DeltaTime);
	void AccumulatePlayTime();
	bool CanCountPlayTime() const;
	void StartAsyncSave();
	void LaunchSaveAttempt();
	bool RetryFailedSave(float DeltaTime);
	void HandleAsyncSaveFinished(const FString& Slot, int32 User, bool bSuccess);
	void FinishSlotDeletion();
	int32 PendingDeleteSlotNumber = 0;
	FString PendingDeleteSlotName;

	UPROPERTY(Transient)
	TObjectPtr<UknightSaveGame> SaveGame;

	/** Holds the immutable serialized version until completion. */
	UPROPERTY(Transient)
	TObjectPtr<UknightSaveGame> SaveSnapshot;

	// Runtime view of existing completion records. Not another persisted unlock flag.
	TSet<FName> PersistedCompletedQuestIds;

	FString ActiveSlotId = TEXT("Default");
	FString ActiveSlotName = SlotName;
	bool bLoadFailed = false;
	bool bSlotSelected = false;
	bool bWasCountingPlayTime = false;
	double LastPlayTimeSample = 0.0;
	double SecondsSincePeriodicSave = 0.0;
	FTSTicker::FDelegateHandle PlayTimeTickerHandle;

	bool bSaveInFlight = false;
	/** 활성 슬롯의 디스크 파일이 정상으로 확인됐는지(불러오기 성공 또는 저장 성공). 깨진 파일은 백업으로 옮기지 않는다. */
	bool bActiveFileVerified = false;
	/** 진행 중인 백그라운드 쓰기. 종료 때 끝나기를 기다린다. */
	UE::Tasks::FTask SaveWriteTask;
	/** 종료 저장을 마친 뒤에는 늦게 온 완료 알림이 새 쓰기를 시작하지 않게 한다(종료와 겹치면 파일이 잘릴 수 있음). */
	bool bShuttingDown = false;
	/** Keep an unsaved settlement in memory until a retry succeeds; never switch or reset this slot. */
	bool bSaveRecoveryPending = false;
	bool bSavePending = false;
	FString InFlightSlotName;
	int32 SaveRetryCount = 0;
	FTSTicker::FDelegateHandle SaveRetryTickerHandle;
#if WITH_EDITOR
	int32 DebugFailuresRemaining = 0;
	bool bDebugFailDelete = false;
	FTimerHandle DebugFailureTimer;
	void HandleDebugSaveFailure();
#endif
};
