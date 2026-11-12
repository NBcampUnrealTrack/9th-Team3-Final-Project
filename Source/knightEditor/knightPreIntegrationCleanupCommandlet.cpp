#include "knightPreIntegrationCleanupCommandlet.h"
#include "Quest/KnightQuestData.h"
#include "GameFlow/KnightFlowSettings.h"
#include "GameFlow/KnightStageCatalog.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "WidgetBlueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "UObject/SavePackage.h"

int32 UknightPreIntegrationCleanupCommandlet::Main(const FString& Params)
{
	int32 Errors = 0;
	auto Check = [&](bool OK, const FString& Label) { Errors += !OK; UE_LOG(LogTemp, Display, TEXT("PreIntegrationAssets %s %s"), OK ? TEXT("PASS") : TEXT("FAIL"), *Label); };
	auto SaveAsset = [&](UObject* Asset)
	{
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
		Asset->MarkPackageDirty();
		return UPackage::SavePackage(Asset->GetOutermost(), Asset,
			*FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	};
	auto* Catalog = const_cast<UKnightQuestCatalog*>(UKnightQuestSettings::LoadCatalog());
	auto* Stages = GetDefault<UKnightFlowSettings>()->StageCatalog.LoadSynchronous();
	auto* Normal = Catalog ? Catalog->FindQuest(TEXT("Quest_0003")) : nullptr;
	auto* Hard = Catalog ? Catalog->FindQuest(TEXT("Quest_Heukgwan_Hard")) : nullptr;
	const auto* Stage = Stages ? Stages->Stages.FindByPredicate([](const auto& S) { return S.StageId == TEXT("Stage_0003"); }) : nullptr;
	Check(Normal && Hard && Stage, TEXT("retained normal/hard and shared Stage_0003 exist"));
	if (Errors) return 1;
	Check(!Normal->bMapExplorationOnly && Normal->BossDefinition && Normal->BossId == TEXT("Heukgwan") && Normal->StageId == Stage->StageId
		&& Normal->bContentEnabled && Normal->PrerequisiteQuestIds.Contains(TEXT("Quest_0002")), TEXT("former exploration Quest_0003 already converted to authoritative normal boss quest"));
	Check(Stage->GameplayMap.ToSoftObjectPath().GetLongPackageName() == TEXT("/Game/Knight/Maps/L_Raid03") && !Stage->bAllowMapExploration, TEXT("shared stage targets actual Raid03; exploration disabled"));
	if (Errors) return 1;
	const FName RetiredId(TEXT("Quest_Heukgwan_Normal"));
	const FName RetiredPackage(TEXT("/Game/Knight/Data/Quests/DA_Quest_Heukgwan_Normal"));
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FName> Referencers;
	Registry.GetReferencers(RetiredPackage, Referencers);
	for (FName Ref : Referencers) UE_LOG(LogTemp, Display, TEXT("PreIntegrationAssets retired referencer: %s"), *Ref.ToString());
	if (FParse::Param(*Params, TEXT("Apply")))
	{
		auto* Retired = LoadObject<UKnightQuestDefinition>(nullptr, TEXT("/Game/Knight/Data/Quests/DA_Quest_Heukgwan_Normal.DA_Quest_Heukgwan_Normal"));
		if (Retired)
		{
			Check(!Retired->bContentEnabled && Retired->StageId.IsNone() && !Retired->BossDefinition,
				TEXT("only unmapped disabled duplicate is removed, no released normal ID renamed"));
			for (FName Ref : Referencers) Check(Ref == Catalog->GetOutermost()->GetFName(), TEXT("duplicate quest has no shared asset referencers"));
			if (Errors) return 1;
		}
		// Move the retained normal to the original normal marker and remove its former test marker.
		FVector2D NormalOffset(-18.f, 6.f);
		for (const auto& P : Catalog->MapPlacements) if (P.QuestId == RetiredId) NormalOffset = P.MarkerOffset;
		Catalog->Quests.RemoveAll([&](const auto& Q) { return Q && Q->QuestId == RetiredId; });
		Catalog->MapPlacements.RemoveAll([&](const auto& P) { return P.QuestId == RetiredId; });
		for (auto& P : Catalog->MapPlacements) if (P.QuestId == Normal->QuestId) P.MarkerOffset = NormalOffset;
		// Complete the hard quest's map reference only; its unavailable combat routing stays disabled.
		Hard->StageId = Normal->StageId;
		Hard->BossDefinition = Normal->BossDefinition;
		Check(SaveAsset(Catalog) && SaveAsset(Hard), TEXT("catalog and hard map reference saved"));
		Registry.ScanModifiedAssetFiles({FPackageName::LongPackageNameToFilename(Catalog->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension())});
		if (!Errors && Retired)
		{
			TArray<FAssetData> ToDelete; ToDelete.Add(FAssetData(Retired));
			Check(ObjectTools::DeleteAssets(ToDelete, false) == 1, TEXT("unreferenced duplicate asset deleted through editor asset tools"));
		}
	}
	Check(!Catalog->FindQuest(RetiredId), TEXT("retired duplicate lookup rejected"));
	int32 BossCount = 0, MarkerCount = 0, Explorations = 0;
	for (const UKnightQuestDefinition* Q : Catalog->Quests) if (Q && Q->BossId == TEXT("Heukgwan")) { ++BossCount; Explorations += Q->bMapExplorationOnly; }
	for (const auto& P : Catalog->MapPlacements) if (P.RegionId == TEXT("Region_Heukgwan")) ++MarkerCount;
	Check(BossCount == 2 && MarkerCount == 2 && Explorations == 0, TEXT("exactly two Heukgwan quests/markers, no exploration"));
	Check(Hard->StageId == Normal->StageId && Hard->BossDefinition == Normal->BossDefinition && !Hard->bContentEnabled, TEXT("normal/hard share preserved map, hard availability unchanged"));
	for (const TCHAR* Path : { TEXT("/Game/Knight/UI/Menu/WBP_KnightTitleMenu"), TEXT("/Game/Knight/UI/Menu/WBP_KnightSaveSlotCard"), TEXT("/Game/Knight/UI/Common/WBP_KnightConfirmModal") })
	{
		auto* BP = LoadObject<UWidgetBlueprint>(nullptr, Path);
		Check(BP != nullptr, FString::Printf(TEXT("widget loads %s"), Path));
		if (BP) { FKismetEditorUtilities::CompileBlueprint(BP); Check(BP->Status != BS_Error, FString::Printf(TEXT("widget compiles %s"), Path)); }
	}
	return Errors ? 1 : 0;
}
