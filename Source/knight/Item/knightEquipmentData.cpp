#include "Item/knightEquipmentData.h"

#if WITH_EDITOR
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Misc/DataValidation.h"
#include "System/knightGameplayTags.h"

EDataValidationResult UknightCraftRecipeDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const auto Base = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);
	auto Error = [&](const FString& Field, const FString& Value)
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("%s: %s = %s"), *GetPathName(), *Field, *Value)));
		return EDataValidationResult::Invalid;
	};
	if (!Result) return Error(TEXT("Result"), TEXT("None"));

	const auto& Reference = Result->GetCraftPreviewMesh();
	const FString Field = Result->GetPathName() + (Result->CraftPreviewMesh.IsNull() ? TEXT(".StaticMesh (CraftPreviewMesh=None)") : TEXT(".CraftPreviewMesh"));
	const UStaticMesh* Mesh = Reference.LoadSynchronous();
	const FMeshDescription* Geometry = Mesh && Mesh->GetNumSourceModels() > 0 ? Mesh->GetMeshDescription(0) : nullptr;
	if (!Geometry || Geometry->Triangles().Num() == 0)
		return Error(Field, Reference.IsNull() ? TEXT("None") : Reference.ToString() + TEXT(" (no LOD0 triangles)"));

	if (Result->SlotTag == knightGameplayTags::Equipment_Slot_Arms || Result->SlotTag == knightGameplayTags::Equipment_Slot_Legs)
	{
		// Paired snapshots use a lateral X axis. Test the centre of the geometry, independent of its pivot.
		const float CenterX = Mesh->GetBoundingBox().GetCenter().X;
		int32 Left = 0, Right = 0, Crossing = 0;
		for (const FTriangleID Triangle : Geometry->Triangles().GetElementIDs())
		{
			const auto V = Geometry->GetTriangleVertices(Triangle);
			const float X0 = Geometry->GetVertexPosition(V[0]).X;
			const float X1 = Geometry->GetVertexPosition(V[1]).X;
			const float X2 = Geometry->GetVertexPosition(V[2]).X;
			if (FMath::Max3(X0, X1, X2) <= CenterX) ++Left;
			else if (FMath::Min3(X0, X1, X2) >= CenterX) ++Right;
			else ++Crossing;
		}
		if (!Left || !Right || Crossing)
			return Error(Field, FString::Printf(TEXT("%s (LOD0 triangles: left=%d, right=%d, crossing=%d; expected separate L/R parts)"), *Mesh->GetPathName(), Left, Right, Crossing));
	}
	return Base;
}
#endif

const UknightMaintenanceCatalog* UknightEquipmentSettings::LoadCatalog()
{
	return GetDefault<UknightEquipmentSettings>()->Catalog.LoadSynchronous();
}
