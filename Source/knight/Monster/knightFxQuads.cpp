#include "Monster/knightFxQuads.h"

#include "ProceduralMeshComponent.h"

namespace knightFxQuads
{
	void WriteQuad(TArray<FVector>& Vertices, TArray<FVector>& Normals, TArray<FProcMeshTangent>& Tangents, TArray<FLinearColor>& Colors, int32 Quad,
		const FVector& Center, const FVector& Along, const FVector& Across, const FVector& Normal, const FLinearColor& Color)
	{
		const int32 V = Quad * 4;
		Vertices[V] = Center - Along - Across;
		Vertices[V + 1] = Center + Along - Across;
		Vertices[V + 2] = Center + Along + Across;
		Vertices[V + 3] = Center - Along + Across;
		const FProcMeshTangent Tangent(Along.GetSafeNormal(), false);
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			Normals[V + Corner] = Normal;
			Tangents[V + Corner] = Tangent;
			Colors[V + Corner] = Color;
		}
	}

	void CreateQuadSection(UProceduralMeshComponent& Mesh, int32 Section, const FVector& At, const TArray<FVector4f>& UVRects, UMaterialInterface* Material)
	{
		const int32 Count = UVRects.Num();
		TArray<FVector> Vertices;
		Vertices.Init(At, Count * 4);
		TArray<FVector2D> UV0;
		UV0.SetNumUninitialized(Count * 4);
		TArray<int32> Triangles;
		Triangles.Reserve(Count * 6);
		for (int32 Quad = 0; Quad < Count; ++Quad)
		{
			const FVector4f& R = UVRects[Quad];
			const int32 V = Quad * 4;
			UV0[V] = FVector2D(R.X, R.W);
			UV0[V + 1] = FVector2D(R.Z, R.W);
			UV0[V + 2] = FVector2D(R.Z, R.Y);
			UV0[V + 3] = FVector2D(R.X, R.Y);
			Triangles.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
		TArray<FVector> Normals;
		Normals.Init(FVector::UpVector, Count * 4);
		TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), Count * 4);
		TArray<FLinearColor> Colors;
		Colors.Init(FLinearColor::Transparent, Count * 4);
		Mesh.CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UV0, Colors, Tangents, false);
		Mesh.SetMaterial(Section, Material);
	}

	bool ResetSectionArrays(const UProceduralMeshComponent* Mesh, int32 Section, const FVector& Center, TArray<FVector>& Vertices, TArray<FVector>& Normals,
		TArray<FProcMeshTangent>& Tangents, TArray<FLinearColor>& Colors)
	{
		if (Section == INDEX_NONE || !Mesh)
		{
			return false;
		}
		const FProcMeshSection* const Data = const_cast<UProceduralMeshComponent*>(Mesh)->GetProcMeshSection(Section);
		if (!Data)
		{
			return false;
		}
		const int32 Num = Data->ProcVertexBuffer.Num();
		Vertices.Init(Center, Num);
		Normals.Init(FVector::UpVector, Num);
		Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), Num);
		Colors.Init(FLinearColor::Transparent, Num);
		return true;
	}
}
