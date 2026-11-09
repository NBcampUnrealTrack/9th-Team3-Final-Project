#include "knightMaintenanceCorrectionsCheckCommandlet.h"
#include "Menu/UI/KnightMaintenancePresentation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Item/knightItemDefinitions.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Progression/knightProgressionSubsystem.h"
#include "Progression/knightSaveGame.h"
#include "Progression/knightSaveSubsystem.h"
#include "System/knightGameplayTags.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

int32 UknightMaintenanceCorrectionsCheckCommandlet::Main(const FString& Params)
{
	int32 Errors = 0;
	auto Check = [&](bool Pass, const TCHAR* What)
	{
		if (!Pass) ++Errors;
		UE_LOG(LogTemp, Display, TEXT("MaintenanceCorrections %s %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), What);
	};
	if (FParse::Param(*Params, TEXT("PatchAssets")))
	{
		auto* BP = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/Knight/UI/Menu/Maintenance/WBP_KnightMaintenance"));
		auto* Dim = BP && BP->WidgetTree ? Cast<UImage>(BP->WidgetTree->FindWidget(TEXT("Img_ConfirmDim"))) : nullptr;
		if (!Dim) return 1;
		Dim->SetColorAndOpacity(KnightMaintenancePresentation::ModalBackdrop);
		FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
		FCompilerResultsLog Log;
		FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None, &Log);
		Check(Log.NumErrors == 0, TEXT("existing maintenance blueprint compiles"));
		if (Errors) return 1;
		FSavePackageArgs A; A.TopLevelFlags = RF_Public | RF_Standalone; A.SaveFlags = SAVE_NoError;
		Check(UPackage::SavePackage(BP->GetOutermost(), BP,
			*FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), A),
			TEXT("only existing full-screen dim color patched and saved"));
		return Errors ? 1 : 0;
	}
	FString Namespace, UserDir, Out;
	if (!FParse::Value(FCommandLine::Get(), TEXT("KnightSaveTestNamespace="), Namespace) || Namespace.IsEmpty()
		|| !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || !UserDir.Contains(TEXT("MaintenanceBonusTest"))
		|| !FPaths::ProjectSavedDir().Contains(TEXT("MaintenanceBonusTest"))
		|| !FParse::Value(*Params, TEXT("Out="), Out)) return 1;
	IFileManager::Get().MakeDirectory(*Out, true);
	UGameInstance* GI = NewObject<UGameInstance>(GEngine); GI->AddToRoot(); GI->InitializeStandalone();
	auto Shutdown = [GI]()
	{
		UWorld* World = GI->GetWorld();
		GI->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); GI->RemoveFromRoot();
	};
	auto* Saves = GI->GetSubsystem<UknightSaveSubsystem>();
	auto* Progress = GI->GetSubsystem<UknightProgressionSubsystem>();
	const auto* Weapon = LoadObject<UknightWeaponItemDefinition>(nullptr, TEXT("/Game/Knight/Data/Equipment/Janyeol/DA_Equipment_Janyeol_Weapon"));
	const auto* Other = LoadObject<UknightWeaponItemDefinition>(nullptr, TEXT("/Game/Knight/Data/Equipment/Janhyang/DA_Equipment_Janhyang_Weapon"));
	if (!Saves || !Progress || !Weapon || !Other || !Saves->SelectSlot(TEXT("Bonus"))) return 1;
	auto Drain = [&]()
	{
		const double Limit = FPlatformTime::Seconds() + 15;
		while (!Saves->CanStartAtomicTransaction() && FPlatformTime::Seconds() < Limit)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(.01f); FPlatformProcess::Sleep(.01f);
		}
		Check(Saves->CanStartAtomicTransaction(), TEXT("normal async save finishes"));
	};
	UknightSaveGame* Data = Saves->GetSaveGame();
	const auto Id = Weapon->GetPrimaryAssetId(), OtherId = Other->GetPrimaryAssetId();
	if (FParse::Param(*Params, TEXT("Read")))
	{
		FString Expected; FFileHelper::LoadFileToString(Expected, *(Out / TEXT("ExpectedBonus.txt")));
		const int32 Points = FCString::Atoi(*Expected);
		FKnightWeaponUpgradeQuote Quote; Progress->GetWeaponUpgradeQuote(Weapon, Quote);
		Check(Points >= 4 && Data->WeaponUpgradeBonusPoints.FindRef(Id) == Points && Progress->GetWeaponUpgradeFailures(Weapon) >= 2,
			TEXT("second process reloads actual consecutive failure bonus"));
		Check(FMath::IsNearlyEqual(Quote.EffectiveSuccessChance, FMath::Min(1., double(Quote.BaseSuccessChance) + Points / 100.)),
			TEXT("reloaded quote uses saved bonus and same next-roll calculation"));
		Check(Data->WeaponUpgradeBonusPoints.FindRef(OtherId) == 7, TEXT("second weapon retains independent saved bonus"));
		Shutdown();
		UE_LOG(LogTemp, Display, TEXT("MaintenanceCorrections READ errors=%d"), Errors);
		return Errors ? 1 : 0;
	}
	// Fixtures are restricted to this isolated directory. Production definitions are never modified.
	Data->Money = 1000000; Data->ItemCounts.Add(Id, 1); Data->ItemCounts.Add(OtherId, 1);
	Data->ItemUpgradeLevels.Add(Id, 9); Data->WeaponUpgradeFailures.Reset(); Data->WeaponUpgradeBonusPoints.Reset();
	const auto& Step = Weapon->UpgradeSteps[9];
	if (Step.Costs.Num() != 1 || !Step.Costs[0].Item) return 1;
	const auto GateId = Step.Costs[0].Item->GetPrimaryAssetId(); Data->ItemCounts.Add(GateId, 1000);
	Data->WeaponUpgradeBonusPoints.Add(OtherId, 7);
	FKnightWeaponUpgradeQuote Quote; Progress->GetWeaponUpgradeQuote(Weapon, Quote);
	Check(FMath::IsNearlyEqual(Quote.EffectiveSuccessChance, double(Step.BaseSuccessChance)), TEXT("missing bonus defaults to zero"));
	// Reject paths must not mutate money, materials, failure count or compensation.
	for (int32 Mode = 0; Mode < 3; ++Mode)
	{
		Data->Money = Mode == 0 ? 0 : 1000000; Data->ItemCounts.Add(GateId, Mode == 1 ? 0 : 1000);
		Data->ItemUpgradeLevels.Add(Id, Mode == 2 ? 15 : 9);
		const int64 Money = Data->Money; const int32 Material = Data->ItemCounts.FindRef(GateId);
		FKnightWeaponUpgradeReceipt Receipt;
		Check(Progress->TryUpgradeWeapon(Weapon, Receipt) == EKnightWeaponUpgradeOutcome::Rejected
			&& Data->Money == Money && Data->ItemCounts.FindRef(GateId) == Material
			&& Data->WeaponUpgradeBonusPoints.FindRef(Id) == 0 && Progress->GetWeaponUpgradeFailures(Weapon) == 0,
			TEXT("money/material/max-level rejection does not charge or add compensation"));
	}
	Data->Money = 1000000; Data->ItemCounts.Add(GateId, 1000); Data->ItemUpgradeLevels.Add(Id, 9);
	TSet<int32> Observed; int32 FailuresObserved = 0, SuccessesObserved = 0;
	for (int32 Attempt = 0; Attempt < 160 && (Observed.Num() < 7 || SuccessesObserved < 2); ++Attempt)
	{
		Data->ItemUpgradeLevels.Add(Id, 9);
		const int32 Before = Data->WeaponUpgradeBonusPoints.FindRef(Id), Count = Data->WeaponUpgradeFailures.FindRef(Id);
		const int64 Money = Data->Money; const int32 Materials = Data->ItemCounts.FindRef(GateId);
		Progress->GetWeaponUpgradeQuote(Weapon, Quote);
		FKnightWeaponUpgradeReceipt Receipt; const auto Result = Progress->TryUpgradeWeapon(Weapon, Receipt);
		Check(Result != EKnightWeaponUpgradeOutcome::Rejected && Data->Money == Money - Step.MoneyCost,
			TEXT("accepted real roll charges currency exactly once"));
		const auto Snapshot = Data->WeaponUpgradeBonusPoints;
		FKnightWeaponUpgradeReceipt Repeat;
		Check(Progress->TryUpgradeWeapon(Weapon, Repeat) == EKnightWeaponUpgradeOutcome::Rejected
			&& Data->Money == Money - Step.MoneyCost && Snapshot.OrderIndependentCompareEqual(Data->WeaponUpgradeBonusPoints),
			TEXT("rapid second request during save cannot duplicate transaction"));
		if (Result == EKnightWeaponUpgradeOutcome::ChanceFailed)
		{
			++FailuresObserved;
			const int32 Delta = Data->WeaponUpgradeBonusPoints.FindRef(Id) - Before; Observed.Add(Delta);
			Check(Delta >= 2 && Delta <= 8 && Data->WeaponUpgradeFailures.FindRef(Id) == Count + 1
				&& Data->ItemCounts.FindRef(GateId) == Materials && Progress->GetUpgradeLevel(Weapon) == 9,
				TEXT("one failed real roll adds one integer 2..8 and preserves level and gate material"));
			FKnightWeaponUpgradeQuote Next; Progress->GetWeaponUpgradeQuote(Weapon, Next);
			Check(FMath::IsNearlyEqual(Next.EffectiveSuccessChance, FMath::Min(1., Quote.EffectiveSuccessChance + Delta / 100.)),
				TEXT("new compensation only affects the next quote"));
		}
		else
		{
			++SuccessesObserved;
			Check(Data->WeaponUpgradeBonusPoints.FindRef(Id) == 0 && Progress->GetWeaponUpgradeFailures(Weapon) == 0
				&& Progress->GetUpgradeLevel(Weapon) == 10 && Data->ItemCounts.FindRef(GateId) == Materials - 1,
				TEXT("success resets compensation and consumes gate material once"));
			FKnightWeaponUpgradeQuote Next; Progress->GetWeaponUpgradeQuote(Weapon, Next);
			Check(FMath::IsNearlyEqual(Next.EffectiveSuccessChance, double(Weapon->UpgradeSteps[10].BaseSuccessChance)),
				TEXT("next level returns to its base chance"));
		}
		Check(Data->WeaponUpgradeBonusPoints.FindRef(OtherId) == 7, TEXT("other weapon unaffected"));
		Drain();
	}
	Check(Observed.Num() == 7 && FailuresObserved >= 7 && SuccessesObserved > 0, TEXT("all seven uniform RandRange outcomes observed using real rolls"));
	for (int32 Level = 0; Level < 15; ++Level)
	{
		Data->ItemUpgradeLevels.Add(Id, Level);
		Data->WeaponUpgradeBonusPoints.Add(Id, FMath::CeilToInt((1. - double(Weapon->UpgradeSteps[Level].BaseSuccessChance)) * 100. - 1.e-4));
		Progress->GetWeaponUpgradeQuote(Weapon, Quote);
		Check(Quote.EffectiveSuccessChance == 1., TEXT("exact percentage cap handles authored float precision at every level"));
	}
	for (int32 I = 0; I < 32; ++I)
	{
		Data->ItemUpgradeLevels.Add(Id, 10); Data->WeaponUpgradeBonusPoints.Add(Id, 100);
		Progress->GetWeaponUpgradeQuote(Weapon, Quote);
		FKnightWeaponUpgradeReceipt Receipt;
		Check(Quote.EffectiveSuccessChance == 1. && Progress->TryUpgradeWeapon(Weapon, Receipt) == EKnightWeaponUpgradeOutcome::Success,
			TEXT("capped 100 percent always succeeds without forced outcomes")); Drain();
	}
	// Leave a genuine consecutive-failure state for a completely separate process to read.
	bool Consecutive = false;
	for (int32 I = 0; I < 100 && !Consecutive; ++I)
	{
		Data->ItemUpgradeLevels.Add(Id, 9); FKnightWeaponUpgradeReceipt Receipt; Progress->TryUpgradeWeapon(Weapon, Receipt); Drain();
		Consecutive = Data->WeaponUpgradeFailures.FindRef(Id) >= 2;
	}
	Check(Consecutive, TEXT("actual consecutive failures accumulated"));
	const int32 Points = Data->WeaponUpgradeBonusPoints.FindRef(Id);
	FFileHelper::SaveStringToFile(FString::FromInt(Points), *(Out / TEXT("ExpectedBonus.txt")));
	Check(Progress->SetEquippedPart(Weapon), TEXT("equip through existing API")); Drain();
	Progress->ClearEquippedSlot(knightGameplayTags::Equipment_Slot_Weapon); Drain();
	Check(!Progress->GetEquippedPart(knightGameplayTags::Equipment_Slot_Weapon), TEXT("unequip through existing API"));
	Check(Data->WeaponUpgradeBonusPoints.FindRef(Id) == Points, TEXT("equip and unequip retain compensation"));
	Check(Saves->SelectSlot(TEXT("OtherProfile")) && Saves->GetSaveGame()->WeaponUpgradeBonusPoints.IsEmpty(), TEXT("profile isolation"));
	Check(Saves->SelectSlot(TEXT("Bonus")) && Saves->GetSaveGame()->WeaponUpgradeBonusPoints.FindRef(Id) == Points, TEXT("switching back restores compensation"));
	// Serialize an old-version fixture through UE, then load via the real migration path.
	auto* Legacy = NewObject<UknightSaveGame>(); Legacy->SaveVersion = 8; Legacy->Money = 1234;
	Legacy->ItemCounts.Add(Id, 1); Legacy->ItemUpgradeLevels.Add(Id, 9); Legacy->WeaponUpgradeFailures.Add(Id, 4);
	const FString LegacySlot = TEXT("KnightProgress_Test_") + Namespace + TEXT("_Legacy");
	Check(UGameplayStatics::SaveGameToSlot(Legacy, LegacySlot, 0) && Saves->SelectSlot(TEXT("Legacy")), TEXT("version 8 save accepted"));
	Progress->GetWeaponUpgradeQuote(Weapon, Quote);
	Check(Saves->GetSaveGame()->Money == 1234 && Progress->GetUpgradeLevel(Weapon) == 9
		&& Saves->GetSaveGame()->WeaponUpgradeBonusPoints.IsEmpty()
		&& FMath::IsNearlyEqual(Quote.EffectiveSuccessChance, double(Step.BaseSuccessChance)), TEXT("legacy save preserves progress and defaults new bonus to zero"));
	Saves->SelectSlot(TEXT("Bonus"));
	Shutdown();
	UE_LOG(LogTemp, Display, TEXT("MaintenanceCorrections WRITE errors=%d actualFailures=%d successes=%d bonus=%d"), Errors, FailuresObserved, SuccessesObserved, Points);
	return Errors ? 1 : 0;
}
