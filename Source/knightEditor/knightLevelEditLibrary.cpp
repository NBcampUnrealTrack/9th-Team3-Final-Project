#include "knightLevelEditLibrary.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FoliageType.h"
#include "InstancedFoliageActor.h"
#include "Landscape.h"
#include "LandscapeInfo.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"

ALandscape* UknightLevelEditLibrary::CreateLandscapeFromRaw16(UObject* WorldContextObject, const FString& RawFilePath, int32 ComponentCount,
	int32 SectionsPerComponent, int32 QuadsPerSection, FVector Center, FVector Scale, UMaterialInterface* Material, const FString& Label)
{
	UWorld* const World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || ComponentCount <= 0 || (SectionsPerComponent != 1 && SectionsPerComponent != 2) || QuadsPerSection <= 0)
	{
		UE_LOG(LogTemp, Error, TEXT("CreateLandscapeFromRaw16: bad arguments."));
		return nullptr;
	}
	const int32 Size = ComponentCount * SectionsPerComponent * QuadsPerSection + 1;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *RawFilePath) || Bytes.Num() != Size * Size * 2)
	{
		UE_LOG(LogTemp, Error, TEXT("CreateLandscapeFromRaw16: %s must be %d x %d 16-bit (%d bytes, got %d)."), *RawFilePath, Size, Size, Size * Size * 2, Bytes.Num());
		return nullptr;
	}
	TArray<uint16> Heights;
	Heights.SetNumUninitialized(Size * Size);
	FMemory::Memcpy(Heights.GetData(), Bytes.GetData(), Bytes.Num());

	// 가운데 정점이 Center에 오도록 액터를 왼쪽 아래 모서리에 둔다.
	const double HalfQuads = (Size - 1) * 0.5;
	const FVector Origin = Center - FVector(HalfQuads * Scale.X, HalfQuads * Scale.Y, 0.0);
	ALandscape* const Landscape = World->SpawnActor<ALandscape>(Origin, FRotator::ZeroRotator);
	if (!Landscape)
	{
		return nullptr;
	}
	Landscape->LandscapeMaterial = Material;
	Landscape->SetActorRelativeScale3D(Scale);
	Landscape->StaticLightingLOD = FMath::DivideAndRoundUp(FMath::CeilLogTwo((Size * Size) / (2048 * 2048) + 1), static_cast<uint32>(2));

	TMap<FGuid, TArray<uint16>> HeightDataPerLayers;
	HeightDataPerLayers.Add(FGuid(), MoveTemp(Heights));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerDataPerLayers;
	MaterialLayerDataPerLayers.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());
	Landscape->Import(FGuid::NewGuid(), 0, 0, Size - 1, Size - 1, SectionsPerComponent, QuadsPerSection, HeightDataPerLayers, *RawFilePath,
		MaterialLayerDataPerLayers, ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());

	if (ULandscapeInfo* const Info = Landscape->GetLandscapeInfo())
	{
		Info->UpdateLayerInfoMap(Landscape);
	}
	if (!Label.IsEmpty())
	{
		Landscape->SetActorLabel(Label);
	}
	Landscape->PostEditChange();
	return Landscape;
}

namespace knightLevelEdit
{
	AInstancedFoliageActor* GetFoliageActor(UObject* WorldContextObject, bool bCreate)
	{
		UWorld* const World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
		return World && World->PersistentLevel ? AInstancedFoliageActor::GetInstancedFoliageActorForLevel(World->PersistentLevel, bCreate) : nullptr;
	}
}

int32 UknightLevelEditLibrary::AddFoliageInstances(UObject* WorldContextObject, UFoliageType* FoliageType, const TArray<FTransform>& Transforms)
{
	AInstancedFoliageActor* const Foliage = FoliageType && Transforms.Num() > 0 ? knightLevelEdit::GetFoliageActor(WorldContextObject, true) : nullptr;
	if (!Foliage)
	{
		return 0;
	}
	Foliage->Modify();
	FFoliageInfo* Info = nullptr;
	UFoliageType* const Settings = Foliage->AddFoliageType(FoliageType, &Info);
	if (!Settings || !Info)
	{
		return 0;
	}
	TArray<FFoliageInstance> Instances;
	Instances.Reserve(Transforms.Num());
	for (const FTransform& Transform : Transforms)
	{
		FFoliageInstance& Instance = Instances.AddDefaulted_GetRef();
		Instance.Location = Transform.GetLocation();
		Instance.Rotation = Transform.Rotator();
		Instance.DrawScale3D = FVector3f(Transform.GetScale3D());
	}
	TArray<const FFoliageInstance*> Pointers;
	Pointers.Reserve(Instances.Num());
	for (const FFoliageInstance& Instance : Instances)
	{
		Pointers.Add(&Instance);
	}
	Info->AddInstances(Settings, Pointers);
	Info->Refresh(true, true);
	return Instances.Num();
}

int32 UknightLevelEditLibrary::GetFoliageInstanceCount(UObject* WorldContextObject, UFoliageType* FoliageType)
{
	AInstancedFoliageActor* const Foliage = FoliageType ? knightLevelEdit::GetFoliageActor(WorldContextObject, false) : nullptr;
	const FFoliageInfo* const Info = Foliage ? Foliage->FindInfo(FoliageType) : nullptr;
	return Info ? Info->Instances.Num() : 0;
}

int32 UknightLevelEditLibrary::RemoveFoliageType(UObject* WorldContextObject, UFoliageType* FoliageType)
{
	AInstancedFoliageActor* const Foliage = FoliageType ? knightLevelEdit::GetFoliageActor(WorldContextObject, false) : nullptr;
	const FFoliageInfo* const Info = Foliage ? Foliage->FindInfo(FoliageType) : nullptr;
	if (!Info)
	{
		return 0;
	}
	const int32 Count = Info->Instances.Num();
	Foliage->Modify();
	UFoliageType* Types[] = {FoliageType};
	Foliage->RemoveFoliageType(Types, 1);
	return Count;
}
