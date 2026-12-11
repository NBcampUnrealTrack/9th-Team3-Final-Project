#include "Progression/knightSaveSubsystem.h"

#include "Kismet/GameplayStatics.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "GameFlow/KnightGameFlowSubsystem.h"
#include "Menu/UI/KnightOperationMapStateSubsystem.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Progression/knightSaveGame.h"
#include "Quest/KnightProgressionIds.h"
#include "Raid/knightRaidSubsystem.h"
#include "knight.h"

const FString UknightSaveSubsystem::SlotName = TEXT("KnightProgress");

void UknightSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	MakeSlotName(ActiveSlotId, ActiveSlotName);
	LoadSlot(ActiveSlotName);
	LastPlayTimeSample = FPlatformTime::Seconds();
	PlayTimeTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::TickPlayTime), 0.25f);
}

void UknightSaveSubsystem::Deinitialize()
{
	FlushSavesForShutdown();
	FTSTicker::GetCoreTicker().RemoveTicker(PlayTimeTickerHandle);
	if (SaveRetryTickerHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(SaveRetryTickerHandle);
	Super::Deinitialize();
}

FString UknightSaveSubsystem::FixedSlotId(int32 SlotNumber)
{
	switch (SlotNumber)
	{
	case 1: return TEXT("Default");
	case 2: return TEXT("Slot2");
	case 3: return TEXT("Slot3");
	default: return FString();
	}
}

bool UknightSaveSubsystem::SelectFixedSlot(int32 SlotNumber)
{
	return SelectSlot(FixedSlotId(SlotNumber));
}

FString UknightSaveSubsystem::GetFixedSlotFileName(int32 SlotNumber) const
{
	FString Name;
	MakeSlotName(FixedSlotId(SlotNumber), Name);
	return Name;
}

bool UknightSaveSubsystem::DeleteFixedSlot(int32 SlotNumber)
{
	const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
	const auto* Raid = GetGameInstance()->GetSubsystem<UknightRaidSubsystem>();
	const FString Name = GetFixedSlotFileName(SlotNumber);
	if (Name.IsEmpty() || IsSlotDeletionPending() || !Flow || Flow->IsTravelPending()
		|| Flow->GetCurrentFlowState() != EKnightFlowState::Title
		|| (Raid && Raid->GetCurrentRunId().IsValid())
		|| PendingTutorialOutcome != EKnightTutorialProgress::Incomplete
		|| !UGameplayStatics::DoesSaveGameExist(Name, UserIndex)) return false;
	PendingDeleteSlotNumber = SlotNumber;
	PendingDeleteSlotName = Name;
	// AsyncSaveGameToSlot cannot be cancelled once dispatched. Keep its callback alive;
	// that callback deletes AFTER the write completes, without starting a queued save.
	if (!bSaveInFlight || InFlightSlotName != Name) FinishSlotDeletion();
	return true;
}

void UknightSaveSubsystem::FinishSlotDeletion()
{
	const int32 Number = PendingDeleteSlotNumber;
	const FString Name = PendingDeleteSlotName;
	bool bSuccess = false;
#if WITH_EDITOR
	if (bDebugFailDelete) bDebugFailDelete = false;
	else
#endif
	bSuccess = DeleteBackupSlot(Name) && UGameplayStatics::DeleteGameInSlot(Name, UserIndex);
	if (bSuccess)
	{
		if (auto* Context = GetGameInstance()->GetSubsystem<UKnightOperationMapStateSubsystem>())
			Context->Profiles.Remove(FixedSlotId(Number));
	}
	if (bSuccess && Name == ActiveSlotName)
	{
		// No fresh SaveGame here: only an explicit subsequent slot selection creates one.
		bSlotSelected = false;
		bLoadFailed = false;
		bSavePending = false;
		bSaveRecoveryPending = false;
		bWasCountingPlayTime = false;
		SecondsSincePeriodicSave = 0.0;
		SaveGame = nullptr;
		SaveSnapshot = nullptr;
		PersistedCompletedQuestIds.Reset();
		ActiveSlotId.Reset();
		ActiveSlotName.Reset();
		if (SaveRetryTickerHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(SaveRetryTickerHandle);
		SaveRetryTickerHandle.Reset();
	}
	PendingDeleteSlotNumber = 0;
	PendingDeleteSlotName.Reset();
	if (bSuccess && ActiveSlotName.IsEmpty()) OnActiveSlotChanged.Broadcast(ActiveSlotId);
	OnSlotDeleted.Broadcast(Number, bSuccess);
}

int32 UknightSaveSubsystem::GetActiveFixedSlotNumber() const
{
	for (int32 Number = 1; Number <= 3; ++Number)
	{
		if (ActiveSlotId == FixedSlotId(Number)) return Number;
	}
	return 0;
}

bool UknightSaveSubsystem::GetFixedSlotInfo(int32 SlotNumber, bool& bExists, bool& bReadable, float& PlayTimeSeconds) const
{
	bExists = false;
	bReadable = false;
	PlayTimeSeconds = 0.f;
	FString Name;
	if (!MakeSlotName(FixedSlotId(SlotNumber), Name)) return false;
	bExists = UGameplayStatics::DoesSaveGameExist(Name, UserIndex);
	if (!bExists)
	{
		bReadable = true;
		return true;
	}
	bool bFromBackup = false;
	if (UknightSaveGame* const Loaded = ReadSlotOrBackup(Name, bFromBackup))
	{
		bReadable = true;
		PlayTimeSeconds = Loaded->TotalPlayTime;
	}
	return true;
}

bool UknightSaveSubsystem::CanCountPlayTime() const
{
	if (!bSlotSelected || !SaveGame || bLoadFailed) return false;
	const UWorld* const World = GetWorld();
	const UKnightGameFlowSubsystem* const Flow = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>() : nullptr;
	return World && World->IsGameWorld() && !World->IsPaused() && Flow && !Flow->IsTravelPending()
		&& (Flow->GetCurrentFlowState() == EKnightFlowState::MainMenu
			|| Flow->GetCurrentFlowState() == EKnightFlowState::Gameplay);
}

void UknightSaveSubsystem::AccumulatePlayTime()
{
	const double Now = FPlatformTime::Seconds();
	const bool bCounting = CanCountPlayTime();
	if (bCounting && bWasCountingPlayTime && LastPlayTimeSample > 0.0)
	{
		const double Elapsed = FMath::Max(0.0, Now - LastPlayTimeSample);
		SaveGame->TotalPlayTime += static_cast<float>(Elapsed);
		SecondsSincePeriodicSave += Elapsed;
	}
	LastPlayTimeSample = Now;
	bWasCountingPlayTime = bCounting;
}

bool UknightSaveSubsystem::TickPlayTime(float DeltaTime)
{
	AccumulatePlayTime();
	if (SecondsSincePeriodicSave >= 60.0 && !bSaveInFlight && CanCountPlayTime())
	{
		SecondsSincePeriodicSave = 0.0;
		RequestSave();
	}
	return true;
}

UknightSaveGame* UknightSaveSubsystem::ReadExistingSlot(const FString& Slot) const
{
	TArray<uint8> RawSave;
	const bool bReadable = UGameplayStatics::LoadDataFromSlot(RawSave, Slot, UserIndex);
	// UE's legacy/no-header path tries to deserialize arbitrary bytes and can assert on an invalid FName.
	// This project only writes the versioned GVAS format used by UE 5.8.
	const bool bValidHeader = bReadable && RawSave.Num() >= 64 && RawSave.Num() <= 32 * 1024 * 1024
		&& RawSave[0] == 'G' && RawSave[1] == 'V' && RawSave[2] == 'A' && RawSave[3] == 'S';
	UknightSaveGame* const Loaded = bValidHeader
		? Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromMemory(RawSave)) : nullptr;
	return Loaded && MigrateSave(*Loaded) ? Loaded : nullptr;
}

UknightSaveGame* UknightSaveSubsystem::ReadSlotOrBackup(const FString& Slot, bool& bOutFromBackup) const
{
	bOutFromBackup = false;
	if (UknightSaveGame* const Loaded = ReadExistingSlot(Slot)) return Loaded;
	// 더 새 버전의 게임이 쓴 정상 파일이면 백업(옛 내용)으로 돌아가지 않는다. 돌아가면 다음 저장이 새 세이브를 덮는다.
	TArray<uint8> RawSave;
	if (UGameplayStatics::LoadDataFromSlot(RawSave, Slot, UserIndex) && RawSave.Num() >= 64 && RawSave.Num() <= 32 * 1024 * 1024
		&& RawSave[0] == 'G' && RawSave[1] == 'V' && RawSave[2] == 'A' && RawSave[3] == 'S')
	{
		const UknightSaveGame* const Newer = Cast<UknightSaveGame>(UGameplayStatics::LoadGameFromMemory(RawSave));
		if (Newer && Newer->SaveVersion > UknightSaveGame::CurrentVersion) return nullptr;
	}
	const FString Backup = MakeBackupSlotName(Slot);
	UknightSaveGame* const FromBackup = UGameplayStatics::DoesSaveGameExist(Backup, UserIndex) ? ReadExistingSlot(Backup) : nullptr;
	bOutFromBackup = FromBackup != nullptr;
	return FromBackup;
}

bool UknightSaveSubsystem::LoadSlot(const FString& Slot)
{
	PersistedCompletedQuestIds.Reset();
	UknightSaveGame* Loaded = nullptr;
	if (UGameplayStatics::DoesSaveGameExist(Slot, UserIndex))
	{
		bool bFromBackup = false;
		Loaded = ReadSlotOrBackup(Slot, bFromBackup);
		if (!Loaded)
		{
			UE_LOG(Logknight, Error, TEXT("Save slot %s exists but is unreadable or invalid; writes are blocked."), *Slot);
			bLoadFailed = true;
			bActiveFileVerified = false;
			SaveGame = nullptr;
			return false;
		}
		// 백업에서 살렸으면 본 파일은 아직 깨진 채라 다음 저장 때 백업으로 옮기지 않는다(정상 백업을 덮지 않게).
		if (bFromBackup) UE_LOG(Logknight, Warning, TEXT("Save slot %s was unreadable; restored from backup %s."), *Slot, *MakeBackupSlotName(Slot));
		bActiveFileVerified = !bFromBackup;
	}
	else bActiveFileVerified = false;
	if (!Loaded)
	{
		Loaded = Cast<UknightSaveGame>(UGameplayStatics::CreateSaveGameObject(UknightSaveGame::StaticClass()));
		if (Loaded) Loaded->bHasTutorialProgressData = true;
	}
	SaveGame = Loaded;
	if (Loaded) PersistedCompletedQuestIds = Loaded->CompletedQuestIds;
	bLoadFailed = false;
	return SaveGame != nullptr;
}

bool UknightSaveSubsystem::HasPersistedQuestCompletion(FName QuestId) const
{
	return HasSelectedSlot() && PersistedCompletedQuestIds.Contains(KnightProgressionIds::Quest(QuestId));
}

bool UknightSaveSubsystem::MigrateSave(UknightSaveGame& Save) const
{
	if (Save.SaveVersion < 1 || Save.SaveVersion > UknightSaveGame::CurrentVersion)
	{
		UE_LOG(Logknight, Error, TEXT("Unsupported save version %d (current %d)."), Save.SaveVersion, UknightSaveGame::CurrentVersion);
		return false;
	}
	// One block per version bump, oldest first.
	if (Save.SaveVersion < 10)
	{
		// Keep absence distinguishable from a newly created incomplete slot, even after resaving.
		// This is provenance only: no completion, skip, maintenance or socket access is inferred.
		Save.TutorialProgress = EKnightTutorialProgress::Incomplete;
		Save.bHasTutorialProgressData = false;
	}
	// SaveVersion may itself be omitted in old default-valued tagged saves. This explicit
	// non-default new-slot marker distinguishes them without parsing bytes or inferring progress.
	if (!Save.bHasTutorialProgressData) Save.TutorialProgress = EKnightTutorialProgress::Incomplete;
	if (Save.SaveVersion < 11)
	{
		Save.bCheatsUsed = false;
	}
	if (Save.SaveVersion < 13)
	{
		// Older slots never saw the guide. Slots past the tutorial never show it anyway (RequiresTutorial gate).
		Save.bOperationMapGuideShown = false;
	}
	if (Save.TutorialProgress != EKnightTutorialProgress::Incomplete
		&& Save.TutorialProgress != EKnightTutorialProgress::Completed
		&& Save.TutorialProgress != EKnightTutorialProgress::Skipped) return false;
	if (Save.SaveVersion < 2)
	{
		// Version 1 keyed items by bare FName. Accept "Item:Name" strings and plain asset names.
		auto ToItemId = [](FName Name)
		{
			const FPrimaryAssetId Parsed = FPrimaryAssetId::FromString(Name.ToString());
			return Parsed.IsValid() ? Parsed : FPrimaryAssetId(TEXT("Item"), Name);
		};
		for (const TPair<FName, int32>& Entry : Save.Materials)
		{
			Save.ItemCounts.FindOrAdd(ToItemId(Entry.Key)) += Entry.Value;
		}
		for (const TPair<FName, int32>& Entry : Save.UpgradeLevels)
		{
			Save.ItemUpgradeLevels.Add(ToItemId(Entry.Key), Entry.Value);
		}
		Save.Materials.Reset();
		Save.UpgradeLevels.Reset();
		UE_LOG(Logknight, Log, TEXT("Migrated save from version 1 to 2."));
		Save.SaveVersion = 2;
	}
	// 지운 시험 아이템(#1113)이 예전 세이브에 남아 있으면 보유 목록이 '불완전'이 되므로 불러올 때 뺀다.
	// 치트로 소재를 받은 세이브에는 DA_CoreTestMaterial이 들어 있다. 버전을 올리지 않고 다음 저장 때 반영된다.
	{
		static const TCHAR* const RemovedTestItems[] = {
			TEXT("DA_CoreTestMaterial"), TEXT("DA_Part_Test_OtherHead"), TEXT("DA_Weapon_TestOther"), TEXT("DA_Weapon_TestSet"),
			TEXT("DA_Part_Test_Arms"), TEXT("DA_Part_Test_Head"), TEXT("DA_Part_Test_HeavyTorso"),
			TEXT("DA_Part_Test_JanyeolHelmet"), TEXT("DA_Part_Test_Legs"), TEXT("DA_Part_Test_Torso") };
		for (const TCHAR* Name : RemovedTestItems)
		{
			const FPrimaryAssetId Id(TEXT("Item"), Name);
			Save.ItemCounts.Remove(Id);
			Save.ItemUpgradeLevels.Remove(Id);
			Save.WeaponUpgradeFailures.Remove(Id);
			Save.WeaponUpgradeBonusPoints.Remove(Id);
			for (auto It = Save.EquippedItems.CreateIterator(); It; ++It)
				if (It->Value == Id) It.RemoveCurrent();
		}
	}
	for (const TPair<FPrimaryAssetId, int32>& Entry : Save.ItemCounts)
	{
		if (!Entry.Key.IsValid() || Entry.Value < 0) return false;
	}
	for (const TPair<FPrimaryAssetId, int32>& Entry : Save.ItemUpgradeLevels)
	{
		if (!Entry.Key.IsValid() || Entry.Value < 0) return false;
	}
	for (const TPair<FPrimaryAssetId, int32>& Entry : Save.WeaponUpgradeFailures)
	{
		if (!Entry.Key.IsValid() || Entry.Value < 0) return false;
	}
	Save.CompletedQuestIds.Remove(NAME_None);
	// Old saves have no random bonus. Do not invent past rolls from their legacy failure count.
	if (Save.SaveVersion < 9) Save.WeaponUpgradeBonusPoints.Reset();
	for (const TPair<FPrimaryAssetId, int32>& Entry : Save.WeaponUpgradeBonusPoints)
	{
		if (!Entry.Key.IsValid() || Entry.Value < 0 || Entry.Value > 100) return false;
	}
	// ID-only compatibility, not new progress: normalize in the loaded snapshot and let
	// the existing save commit persist it. Never award rewards or infer quest success from stage clears.
	TSet<FName> Completed;
	for (FName Id : Save.CompletedQuestIds) Completed.Add(KnightProgressionIds::Quest(Id));
	Save.CompletedQuestIds = MoveTemp(Completed);
	TSet<FName> Unlocked;
	for (FName Id : Save.UnlockedStages) Unlocked.Add(KnightProgressionIds::Stage(Id));
	Save.UnlockedStages = MoveTemp(Unlocked);
	TMap<FName, FknightStageRecord> Records;
	for (const auto& Entry : Save.StageRecords)
	{
		const FName Id = KnightProgressionIds::Stage(Entry.Key);
		if (FknightStageRecord* Existing = Records.Find(Id))
		{
			// Old/canonical keys describe the same history; summing would double-count it.
			Existing->ClearCount = FMath::Max(Existing->ClearCount, Entry.Value.ClearCount);
			if (Entry.Value.BestClearTime > 0.f && (Existing->BestClearTime <= 0.f
				|| Entry.Value.BestClearTime < Existing->BestClearTime))
				Existing->BestClearTime = Entry.Value.BestClearTime;
			for (const TPair<EKnightQuestDifficulty, float>& Time : Entry.Value.BestClearTimes)
			{
				Existing->RecordClearTime(Time.Key, Time.Value);
			}
		}
		else Records.Add(Id, Entry.Value);
	}
	Save.StageRecords = MoveTemp(Records);
	Save.FirstDefeatedBossIds.Remove(NAME_None);
	if (Save.Money < 0 || Save.UnlockedSharedSocketSlots < 0) return false;
	if (Save.EquippedSocketItems.Num() > Save.UnlockedSharedSocketSlots) return false;
	TMap<FPrimaryAssetId, int32> EquippedSocketCounts;
	for (const FPrimaryAssetId& Id : Save.EquippedSocketItems)
	{
		if (!Id.IsValid()) continue; // Empty slot.
		const int32 Used = ++EquippedSocketCounts.FindOrAdd(Id);
		if (Save.ItemCounts.FindRef(Id) < Used) return false;
	}
	if (!FMath::IsFinite(Save.TotalPlayTime) || Save.TotalPlayTime < 0.f) return false;
	Save.SaveVersion = UknightSaveGame::CurrentVersion;
	return true;
}

bool UknightSaveSubsystem::DeleteBackupSlot(const FString& Slot)
{
	const FString Backup = MakeBackupSlotName(Slot);
	if (!UGameplayStatics::DoesSaveGameExist(Backup, UserIndex) || UGameplayStatics::DeleteGameInSlot(Backup, UserIndex)) return true;
	UE_LOG(Logknight, Warning, TEXT("Could not delete save backup %s; keeping %s too."), *Backup, *Slot);
	return false;
}

bool UknightSaveSubsystem::MakeSlotName(const FString& SlotId, FString& OutSlotName)
{
	OutSlotName.Reset();
	if (SlotId.IsEmpty() || SlotId.Len() > 48) return false;
	// <슬롯>_Backup은 백업 이름이라 슬롯 ID로 쓰지 않는다 (KnightProgress + _Backup = Backup 슬롯과 겹침).
	if (SlotId == TEXT("Backup") || SlotId.EndsWith(TEXT("_Backup"))) return false;
	for (const TCHAR Character : SlotId)
	{
		if (!FChar::IsAlnum(Character) && Character != TEXT('_') && Character != TEXT('-')) return false;
	}
	OutSlotName = SlotId == TEXT("Default") ? SlotName : TEXT("KnightProgress_") + SlotId;
#if WITH_EDITOR
	FString TestNamespace;
	if (FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), TestNamespace))
	{
		if (TestNamespace.IsEmpty() || TestNamespace.Len() > 32) return false;
		for (const TCHAR Character : TestNamespace)
		{
			if (!FChar::IsAlnum(Character) && Character != TEXT('_') && Character != TEXT('-')) return false;
		}
		OutSlotName = TEXT("KnightProgress_Test_") + TestNamespace + TEXT("_") + SlotId;
	}
#endif
	return true;
}

bool UknightSaveSubsystem::DoesSlotExist(const FString& SlotId) const
{
	FString Name;
	return MakeSlotName(SlotId, Name) && UGameplayStatics::DoesSaveGameExist(Name, UserIndex);
}

bool UknightSaveSubsystem::SelectSlot(const FString& SlotId)
{
	FString NewSlot;
	if (bSaveInFlight || IsSlotDeletionPending() || !MakeSlotName(SlotId, NewSlot)) return false;
	if (bSaveRecoveryPending && NewSlot != ActiveSlotName)
	{
		UE_LOG(Logknight, Error, TEXT("Cannot leave slot %s while its latest state is unsaved; retry RequestSave."), *ActiveSlotName);
		return false;
	}
	// A quest result must be credited to the same profile that accepted the launch.
	if (NewSlot != ActiveSlotName)
	{
		const auto* Flow = GetGameInstance()->GetSubsystem<UKnightGameFlowSubsystem>();
		if (Flow && (Flow->IsTravelPending() || Flow->IsInTutorial())) return false;
		const UknightRaidSubsystem* const Raid = GetGameInstance()
			? GetGameInstance()->GetSubsystem<UknightRaidSubsystem>() : nullptr;
		if (Raid && Raid->GetCurrentRunId().IsValid()) return false;
	}
	if (NewSlot == ActiveSlotName)
	{
		const bool bWasSelected = bSlotSelected;
		if (!bSlotSelected || bLoadFailed) LoadSlot(NewSlot);
		bSlotSelected = !bLoadFailed && SaveGame != nullptr;
		if (bSlotSelected != bWasSelected) OnActiveSlotChanged.Broadcast(ActiveSlotId);
		return bSlotSelected;
	}
	AccumulatePlayTime();
	bWasCountingPlayTime = false;
	bSlotSelected = false;
	ActiveSlotId = SlotId;
	ActiveSlotName = NewSlot;
	bSavePending = false;
	bSlotSelected = LoadSlot(NewSlot);
	SecondsSincePeriodicSave = 0.0;
	OnActiveSlotChanged.Broadcast(ActiveSlotId);
	return bSlotSelected;
}

void UknightSaveSubsystem::RequestSave()
{
	if (bShuttingDown || IsSlotDeletionPending() || ActiveSlotName.IsEmpty()) return;
	AccumulatePlayTime();
	if (!SaveGame || bLoadFailed)
	{
		OnSaveFinished.Broadcast(false);
		return;
	}
	if (bSaveInFlight)
	{
		bSavePending = true;
		return;
	}
	StartAsyncSave();
}

bool UknightSaveSubsystem::SaveTutorialOutcome(EKnightTutorialProgress Outcome, FName QuestId, int64 MoneyReward)
{
	if (!CanStartAtomicTransaction() || PendingTutorialOutcome != EKnightTutorialProgress::Incomplete
		|| !SaveGame->bHasTutorialProgressData || SaveGame->TutorialProgress != EKnightTutorialProgress::Incomplete
		|| (Outcome != EKnightTutorialProgress::Completed && Outcome != EKnightTutorialProgress::Skipped)
		|| MoneyReward < 0 || (Outcome == EKnightTutorialProgress::Skipped && MoneyReward != 0)
		|| QuestId != KnightProgressionIds::TutorialQuest) return false;
	AccumulatePlayTime();
	SaveSnapshot = DuplicateObject<UknightSaveGame>(SaveGame, this);
	if (!SaveSnapshot) return false;
	SaveSnapshot->TutorialProgress = Outcome;
	SaveSnapshot->Money += FMath::Min(MoneyReward, MAX_int64 - SaveSnapshot->Money);
	SaveSnapshot->CompletedQuestIds.Add(QuestId); // Passed quest; the enum retains completed versus skipped.
	PendingTutorialOutcome = Outcome;
	PendingTutorialQuestId = QuestId;
	bSaveInFlight = true;
	bSavePending = false;
	SaveRetryCount = 0;
	InFlightSlotName = ActiveSlotName;
	LaunchSaveAttempt();
	return true;
}

void UknightSaveSubsystem::StartAsyncSave()
{
	bSaveInFlight = true;
	bSavePending = false;
	SaveRetryCount = 0;
	InFlightSlotName = ActiveSlotName;
	SaveSnapshot = DuplicateObject<UknightSaveGame>(SaveGame, this);
	if (!SaveSnapshot)
	{
		bSaveInFlight = false;
		InFlightSlotName.Reset();
		OnSaveFinished.Broadcast(false);
		return;
	}
	LaunchSaveAttempt();
}

void UknightSaveSubsystem::LaunchSaveAttempt()
{
	#if WITH_EDITOR
	if (DebugFailuresRemaining > 0)
	{
		--DebugFailuresRemaining;
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().SetTimer(DebugFailureTimer, this, &ThisClass::HandleDebugSaveFailure, 0.25f, false);
			return;
		}
		HandleAsyncSaveFinished(InFlightSlotName, UserIndex, false);
		return;
	}
	#endif
	// AsyncSaveGameToSlot과 같은 순서(게임 스레드 직렬화 → 백그라운드 쓰기 → 게임 스레드 완료)지만,
	// 쓰기 직전에 정상 본 파일을 백업으로 옮기고, 종료 때 기다릴 수 있게 작업 핸들을 쥔다 (#764).
	TArray<uint8> Bytes;
	if (!UGameplayStatics::SaveGameToMemory(SaveSnapshot, Bytes))
	{
		HandleAsyncSaveFinished(InFlightSlotName, UserIndex, false);
		return;
	}
	// 재시도는 첫 시도가 본 파일을 반쯤 썼을 수 있어 옮기지 않는다.
	const bool bRotate = bActiveFileVerified && InFlightSlotName == ActiveSlotName && SaveRetryCount == 0;
	const FString Slot = InFlightSlotName;
	TWeakObjectPtr<ThisClass> WeakThis(this);
	SaveWriteTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [WeakThis, Slot, bRotate, Bytes = MoveTemp(Bytes)]()
	{
		const bool bSuccess = WriteSlotBytes(Slot, Bytes, bRotate);
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Slot, bSuccess]()
		{
			if (ThisClass* const Self = WeakThis.Get()) Self->HandleAsyncSaveFinished(Slot, UserIndex, bSuccess);
		});
	});
}

bool UknightSaveSubsystem::WriteSlotBytes(const FString& Slot, const TArray<uint8>& Bytes, bool bRotate)
{
	if (bRotate)
	{
		TArray<uint8> Previous;
		if (UGameplayStatics::LoadDataFromSlot(Previous, Slot, UserIndex) && !Previous.IsEmpty()
			&& !UGameplayStatics::SaveDataToSlot(Previous, MakeBackupSlotName(Slot), UserIndex))
		{
			UE_LOG(Logknight, Warning, TEXT("Could not refresh save backup %s; saving %s anyway."), *MakeBackupSlotName(Slot), *Slot);
		}
	}
	return UGameplayStatics::SaveDataToSlot(Bytes, Slot, UserIndex);
}

void UknightSaveSubsystem::FlushSavesForShutdown()
{
	bShuttingDown = true;
	// 종료(QuitGame 포함) 때 백그라운드 쓰기가 끝나기 전에 프로세스가 내려가지 않게 잠시 기다린다.
	if (SaveWriteTask.IsValid() && !SaveWriteTask.Wait(FTimespan::FromSeconds(3.0)))
	{
		UE_LOG(Logknight, Error, TEXT("Save write to %s did not finish before shutdown."), *InFlightSlotName);
		return;
	}
	// 튜토리얼 결과는 스냅샷에만 있으니 라이브 상태로 덮지 않는다.
	if (!SaveGame || bLoadFailed || ActiveSlotName.IsEmpty() || IsSlotDeletionPending()
		|| PendingTutorialOutcome != EKnightTutorialProgress::Incomplete) return;
	// 완료 알림은 게임 스레드로 가는 중이라 여기서는 받지 못한다. 쓰는 중이었거나, 뒤에 걸린 저장·실패 복구가 있으면
	// 최신 라이브 상태(스냅샷보다 같거나 새 것)를 한 번 더 동기로 쓴다.
	if (!bSaveInFlight && !bSavePending && !bSaveRecoveryPending) return;
	TArray<uint8> Bytes;
	const bool bRotate = bActiveFileVerified && !bSaveInFlight;
	const bool bSuccess = UGameplayStatics::SaveGameToMemory(SaveGame, Bytes) && WriteSlotBytes(ActiveSlotName, Bytes, bRotate);
	UE_LOG(Logknight, Log, TEXT("Shutdown save flush slot=%s success=%d"), *ActiveSlotName, bSuccess);
}

bool UknightSaveSubsystem::RetryFailedSave(float DeltaTime)
{
	SaveRetryTickerHandle.Reset();
	if (!bShuttingDown && bSaveInFlight && SaveSnapshot && !InFlightSlotName.IsEmpty()) LaunchSaveAttempt();
	return false;
}

#if WITH_EDITOR
void UknightSaveSubsystem::HandleDebugSaveFailure()
{
	HandleAsyncSaveFinished(InFlightSlotName, UserIndex, false);
}
#endif

void UknightSaveSubsystem::HandleAsyncSaveFinished(const FString& Slot, int32 User, bool bSuccess)
{
	if (bShuttingDown) return;
	const FString CompletedSlot = Slot;
	if (!bSaveInFlight || CompletedSlot != InFlightSlotName || User != UserIndex)
	{
		UE_LOG(Logknight, Error, TEXT("Ignoring stale save completion for slot %s."), *CompletedSlot);
		return;
	}
	if (CompletedSlot == ActiveSlotName) bActiveFileVerified = bSuccess;
	if (IsSlotDeletionPending() && CompletedSlot == PendingDeleteSlotName)
	{
		if (bSuccess && SaveSnapshot) PersistedCompletedQuestIds = SaveSnapshot->CompletedQuestIds;
		bSaveInFlight = false;
		SaveSnapshot = nullptr;
		InFlightSlotName.Reset();
		bSaveRecoveryPending = !bSuccess;
		FinishSlotDeletion();
		// If deletion failed, keep the live profile and its queued save/recovery policy.
		if (bSavePending && SaveGame) StartAsyncSave();
		return;
	}
	if (bSuccess && SaveSnapshot) PersistedCompletedQuestIds = SaveSnapshot->CompletedQuestIds;
	if (PendingTutorialOutcome != EKnightTutorialProgress::Incomplete && (bSuccess || !SaveSnapshot || SaveRetryCount >= 2))
	{
		// Publish only fields from this successful transaction, preserving unrelated live state/play time.
		int64 MoneyEarned = 0;
		if (bSuccess)
		{
			MoneyEarned = SaveSnapshot->Money - SaveGame->Money;
			SaveGame->Money = SaveSnapshot->Money;
			SaveGame->TutorialProgress = PendingTutorialOutcome;
			SaveGame->CompletedQuestIds.Add(PendingTutorialQuestId);
		}
		else UE_LOG(Logknight, Warning, TEXT("Tutorial save failed after retries; uncommitted outcome discarded for %s."), *CompletedSlot);
		PendingTutorialOutcome = EKnightTutorialProgress::Incomplete;
		PendingTutorialQuestId = NAME_None;
		bSaveInFlight = false;
		bSaveRecoveryPending = false;
		SaveSnapshot = nullptr;
		InFlightSlotName.Reset();
		if (bSavePending) StartAsyncSave();
		OnTutorialOutcomeSaved.Broadcast(ActiveSlotId, bSuccess, MoneyEarned);
		if (!bSaveInFlight) OnSaveFinished.Broadcast(bSuccess);
		return;
	}
	if (!bSuccess)
	{
		if (SaveSnapshot && SaveRetryCount < 2)
		{
			++SaveRetryCount;
			UE_LOG(Logknight, Warning, TEXT("Saving slot %s failed; retry %d uses the same snapshot."),
				*CompletedSlot, SaveRetryCount);
			SaveRetryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateUObject(this, &ThisClass::RetryFailedSave), 0.5f);
			return;
		}
		UE_LOG(Logknight, Error, TEXT("Saving slot %s failed after retries; the in-memory state remains available for RequestSave."),
			*CompletedSlot);
		bSaveRecoveryPending = true;
	}
	else bSaveRecoveryPending = false;
	bSaveInFlight = false;
	SaveSnapshot = nullptr;
	InFlightSlotName.Reset();
	UE_LOG(Logknight, Log, TEXT("Save completion slot=%s success=%d followUp=%d"), *CompletedSlot, bSuccess, bSavePending);
	if (bSavePending)
	{
		StartAsyncSave();
		return;
	}
	OnSaveFinished.Broadcast(bSuccess);
}

void UknightSaveSubsystem::ResetSave()
{
	if (IsSlotDeletionPending() || ActiveSlotName.IsEmpty() || bSaveInFlight || bSaveRecoveryPending || !DeleteBackupSlot(ActiveSlotName)
		|| (UGameplayStatics::DoesSaveGameExist(ActiveSlotName, UserIndex) && !UGameplayStatics::DeleteGameInSlot(ActiveSlotName, UserIndex)))
	{
		OnSaveFinished.Broadcast(false);
		return;
	}
	bLoadFailed = false;
	bActiveFileVerified = false;
	SaveGame = Cast<UknightSaveGame>(UGameplayStatics::CreateSaveGameObject(UknightSaveGame::StaticClass()));
	PersistedCompletedQuestIds.Reset();
	if (SaveGame) SaveGame->bHasTutorialProgressData = true;
	OnActiveSlotChanged.Broadcast(ActiveSlotId);
	RequestSave();
}
