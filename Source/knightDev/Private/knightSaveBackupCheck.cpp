// 세이브 백업 회전·복구·종료 저장 확인 (#764). 격리 프로필(KnightSaveTestNamespace=SaveBackup*)에서만 돈다.
//
// 사용법 (-game, 맵은 L_Title 또는 L_MainMenu):
//   1회차: -ExecCmds="knight.SaveBackupCheck Write"
//      저장 2번 → 백업 생김 → 본 파일을 일부러 깨뜨림 → 슬롯을 다시 골라 백업에서 살아나는지 →
//      값을 바꾸고 저장 두 번을 연달아 건 채로 바로 종료(종료 저장 확인용)
//   2회차: -ExecCmds="knight.SaveBackupCheck Read"
//      1회차 마지막 값이 디스크에 남았는지
//   따로: -ExecCmds="knight.SaveBackupCheck Migrate" (다른 빈 UserDir)
//      v1~v11 세이브를 직접 써서 불러 보고 버전별 이전 결과를 확인, 미래 버전(v12)은 백업이 있어도 거절·쓰기 차단
// 결과는 로그의 "SaveBackupCheck PASS/FAIL" 줄.
#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "Quest/KnightProgressionIds.h"

namespace
{
	constexpr int64 RecoveredMoney = 4242;
	constexpr int64 ShutdownMoney = 777;

	struct FKnightSaveBackupCheck : TSharedFromThis<FKnightSaveBackupCheck>
	{
		TWeakObjectPtr<UGameInstance> Game;
		bool bReadPhase = false;
		bool bMigratePhase = false;
		int32 Step = 0;
		double StepStart = 0.0;
		int32 Failures = 0;

		UknightSaveSubsystem* Saves() const { return Game.IsValid() ? Game->GetSubsystem<UknightSaveSubsystem>() : nullptr; }
		FString MainName() const { return Saves() ? Saves()->GetFixedSlotFileName(1) : FString(); }

		void Check(bool bOk, const TCHAR* What)
		{
			UE_LOG(LogTemp, Display, TEXT("SaveBackupCheck %s %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), What);
			if (!bOk) ++Failures;
		}

		void Next() { ++Step; StepStart = FPlatformTime::Seconds(); }
		bool TimedOut() const { return FPlatformTime::Seconds() - StepStart > 10.0; }

		bool Tick()
		{
			UknightSaveSubsystem* const S = Saves();
			if (!S) return false;
			if (TimedOut())
			{
				Check(false, *FString::Printf(TEXT("step %d timed out"), Step));
				return false;
			}
			if (S->IsSaveInFlight()) return true;
			if (bMigratePhase) return TickMigrate(*S);
			return bReadPhase ? TickRead(*S) : TickWrite(*S);
		}

		/** 지정 버전의 대표 세이브를 본 파일로 직접 쓴다. */
		bool WriteVersion(int32 Version, const FString& Slot) const
		{
			UknightSaveGame* const Save = Cast<UknightSaveGame>(UGameplayStatics::CreateSaveGameObject(UknightSaveGame::StaticClass()));
			if (!Save) return false;
			Save->SaveVersion = Version;
			Save->Money = 10;
			Save->Materials.Add(TEXT("DA_Mat_A"), 3);
			Save->UpgradeLevels.Add(TEXT("Item:DA_Weapon_B"), 2);
			Save->WeaponUpgradeBonusPoints.Add(FPrimaryAssetId(TEXT("Item"), TEXT("DA_Weapon_B")), 5);
			Save->TutorialProgress = EKnightTutorialProgress::Completed;
			Save->bHasTutorialProgressData = true;
			Save->bCheatsUsed = true;
			Save->CompletedQuestIds.Add(TEXT("Quest_Janyeol_Normal"));
			Save->UnlockedStages.Add(TEXT("Stage_01"));
			return UGameplayStatics::SaveGameToSlot(Save, Slot, 0);
		}

		/** 다른 슬롯을 골랐다가 돌아와 본 파일을 다시 읽게 한다. */
		static bool Reload(UknightSaveSubsystem& S)
		{
			S.SelectSlot(TEXT("Slot2"));
			return S.SelectSlot(TEXT("Default"));
		}

		bool TickMigrate(UknightSaveSubsystem& S)
		{
			const FString Main = MainName();
			const FPrimaryAssetId Mat(TEXT("Item"), TEXT("DA_Mat_A"));
			const FPrimaryAssetId Weapon(TEXT("Item"), TEXT("DA_Weapon_B"));
			for (int32 Version = 1; Version <= UknightSaveGame::CurrentVersion; ++Version)
			{
				const FString V = FString::Printf(TEXT("v%d"), Version);
				Check(WriteVersion(Version, Main), *(V + TEXT(": fixture written")));
				const bool bLoaded = Reload(S);
				const UknightSaveGame* const G = S.GetSaveGame();
				Check(bLoaded && G && G->SaveVersion == UknightSaveGame::CurrentVersion, *(V + TEXT(": loads and is upgraded to the current version")));
				if (!G) continue;
				if (Version < 2)
				{
					Check(G->ItemCounts.FindRef(Mat) == 3 && G->ItemUpgradeLevels.FindRef(Weapon) == 2 && G->Materials.IsEmpty() && G->UpgradeLevels.IsEmpty(),
						*(V + TEXT(": bare item names moved to Item: asset IDs")));
				}
				Check((Version < 9) == G->WeaponUpgradeBonusPoints.IsEmpty(), *(V + TEXT(": weapon bonus points dropped only before v9")));
				Check(Version < 10 ? (G->TutorialProgress == EKnightTutorialProgress::Incomplete && !G->bHasTutorialProgressData)
					: G->TutorialProgress == EKnightTutorialProgress::Completed, *(V + TEXT(": tutorial progress kept only from v10")));
				Check(G->bCheatsUsed == (Version >= 11), *(V + TEXT(": cheat flag kept only from v11")));
				Check(G->CompletedQuestIds.Contains(KnightProgressionIds::Quest(TEXT("Quest_Janyeol_Normal")))
					&& G->UnlockedStages.Contains(KnightProgressionIds::Stage(TEXT("Stage_01"))), *(V + TEXT(": old quest/stage IDs normalized")));
			}
			// 미래 버전: 정상 백업이 있어도 백업으로 돌아가지 않고 쓰기를 막아 새 세이브를 지킨다.
			Check(WriteVersion(UknightSaveGame::CurrentVersion, Main + TEXT("_Backup")), TEXT("future: good backup present"));
			Check(WriteVersion(UknightSaveGame::CurrentVersion + 1, Main), TEXT("future: newer-version main written"));
			TArray<uint8> Before, After;
			UGameplayStatics::LoadDataFromSlot(Before, Main, 0);
			Check(!Reload(S) && S.DidLoadFail(), TEXT("future: newer-version save is rejected, not replaced by the backup"));
			S.RequestSave();
			UGameplayStatics::LoadDataFromSlot(After, Main, 0);
			Check(!S.IsSaveInFlight() && Before == After, TEXT("future: writes stay blocked so the newer save is untouched"));
			UE_LOG(LogTemp, Display, TEXT("SaveBackupCheck DONE failures=%d"), Failures);
			return false;
		}

		bool TickRead(UknightSaveSubsystem& S)
		{
			Check(S.SelectSlot(TEXT("Default")) && S.GetSaveGame(), TEXT("read: slot loads"));
			Check(S.GetSaveGame() && S.GetSaveGame()->Money == ShutdownMoney, *FString::Printf(TEXT("read: value saved at shutdown is on disk (Money=%lld)"),
				S.GetSaveGame() ? S.GetSaveGame()->Money : -1));
			UE_LOG(LogTemp, Display, TEXT("SaveBackupCheck DONE failures=%d"), Failures);
			return false;
		}

		bool TickWrite(UknightSaveSubsystem& S)
		{
			const FString Main = MainName();
			const FString Backup = Main + TEXT("_Backup");
			switch (Step)
			{
			case 0:
				Check(S.SelectSlot(TEXT("Default")) && S.GetSaveGame(), TEXT("write: slot selected"));
				if (!S.GetSaveGame()) return false;
				S.GetSaveGame()->Money = RecoveredMoney;
				S.RequestSave();
				Next();
				return true;
			case 1:
				Check(UGameplayStatics::DoesSaveGameExist(Main, 0), TEXT("write: first save wrote the main file"));
				S.GetSaveGame()->Money = RecoveredMoney + 1;
				S.RequestSave();
				Next();
				return true;
			case 2:
			{
				Check(UGameplayStatics::DoesSaveGameExist(Backup, 0), TEXT("write: second save rotated the previous file into the backup"));
				// 본 파일을 읽을 수 없는 바이트로 덮는다.
				TArray<uint8> Garbage;
				Garbage.Init('X', 128);
				Check(UGameplayStatics::SaveDataToSlot(Garbage, Main, 0), TEXT("write: main file corrupted on purpose"));
				// 다른 슬롯을 골랐다가 돌아와 다시 불러오게 한다.
				Check(S.SelectSlot(TEXT("Slot2")), TEXT("write: switched away"));
				const bool bSelected = S.SelectSlot(TEXT("Default"));
				Check(bSelected && !S.DidLoadFail() && S.GetSaveGame() && S.GetSaveGame()->Money == RecoveredMoney,
					*FString::Printf(TEXT("write: corrupted main loaded from backup (Money=%lld)"), S.GetSaveGame() ? S.GetSaveGame()->Money : -1));
				bool bExists = false, bReadable = false;
				float PlayTime = 0.f;
				S.GetFixedSlotInfo(1, bExists, bReadable, PlayTime);
				Check(bExists && bReadable, TEXT("write: slot list shows the corrupted slot as readable"));
				if (!S.GetSaveGame()) return false;
				// 복구 뒤 첫 저장은 깨진 본 파일을 백업으로 옮기면 안 된다.
				S.GetSaveGame()->Money = RecoveredMoney + 2;
				S.RequestSave();
				Next();
				return true;
			}
			case 3:
			{
				TArray<uint8> BackupBytes;
				const bool bBackupGood = UGameplayStatics::LoadDataFromSlot(BackupBytes, Backup, 0) && BackupBytes.Num() > 4 && BackupBytes[0] == 'G';
				Check(bBackupGood, TEXT("write: backup kept the good file (not the corrupted one)"));
				// 종료 저장: 하나는 쓰는 중, 하나는 대기 중인 채로 바로 끈다.
				S.GetSaveGame()->Money = ShutdownMoney - 1;
				S.RequestSave();
				S.GetSaveGame()->Money = ShutdownMoney;
				S.RequestSave();
				UE_LOG(LogTemp, Display, TEXT("SaveBackupCheck write phase failures=%d; quitting with a pending save"), Failures);
				if (UWorld* const World = Game->GetWorld()) GEngine->Exec(World, TEXT("quit"));
				return false;
			}
			default:
				return false;
			}
		}
	};
}

static FAutoConsoleCommandWithWorldAndArgs GKnightSaveBackupCheck(
	TEXT("knight.SaveBackupCheck"), TEXT("Save backup rotation, recovery, shutdown flush and version migration check. Write, Read or Migrate, in a SaveBackup* test namespace."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Namespace;
		if (!World || Args.Num() != 1 || !FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace)
			|| !Namespace.StartsWith(TEXT("SaveBackup"))) return;
		auto Run = MakeShared<FKnightSaveBackupCheck>();
		Run->Game = World->GetGameInstance();
		Run->bReadPhase = Args[0] == TEXT("Read");
		Run->bMigratePhase = Args[0] == TEXT("Migrate");
		Run->StepStart = FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float) { return Run->Tick(); }), 0.2f);
	}));
#endif
