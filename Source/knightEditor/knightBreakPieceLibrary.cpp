#include "knightBreakPieceLibrary.h"

#include "AnimationRuntime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "StaticMeshAttributes.h"

namespace knightBreakPiece
{
	struct FSourceVertex
	{
		FVector3f Position;
		FVector3f Normal;
		FVector3f Tangent;
		float BinormalSign = 1.f;
		FVector2f UV;
		float CutWeight = 0.f;
		int32 DominantBone = INDEX_NONE;
	};

	/** 위치가 같은 정점(UV 이음매로 나뉜 정점)을 하나로 본다. 열린 끝 고리를 찾을 때 이음매가 구멍으로 잡히지 않게 한다. */
	FIntVector WeldKey(const FVector3f& Position)
	{
		return FIntVector(FMath::RoundToInt(Position.X * 1000.f), FMath::RoundToInt(Position.Y * 1000.f), FMath::RoundToInt(Position.Z * 1000.f));
	}

	float Percentile(TArray<float>& Values, float Ratio)
	{
		if (Values.IsEmpty())
		{
			return 0.f;
		}
		Values.Sort();
		return Values[FMath::Clamp(FMath::FloorToInt32(Ratio * (Values.Num() - 1)), 0, Values.Num() - 1)];
	}
}

UStaticMesh* UknightBreakPieceLibrary::CreateBreakPieceMesh(USkeletalMesh* Mesh, FName CutBone, const FString& PackagePath, UMaterialInterface* Material,
	FString& OutSummary, float MinWeight, float RadiusPercentile)
{
	using namespace knightBreakPiece;
	if (!Mesh || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.IsEmpty() || !FPackageName::IsValidLongPackageName(PackagePath))
	{
		OutSummary = TEXT("메시와 /Game 경로가 필요합니다.");
		return nullptr;
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 CutIndex = RefSkeleton.FindBoneIndex(CutBone);
	if (CutIndex == INDEX_NONE)
	{
		OutSummary = FString::Printf(TEXT("뼈 %s가 없습니다."), *CutBone.ToString());
		return nullptr;
	}
	TArray<bool> Cut;
	Cut.SetNumZeroed(RefSkeleton.GetNum());
	for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
	{
		const int32 Parent = RefSkeleton.GetParentIndex(Index);
		Cut[Index] = Index == CutIndex || (Parent != INDEX_NONE && Cut[Parent]);
	}
	const FVector3f Pivot(FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, CutIndex).GetLocation());

	// 기준 자세 정점과 잘린 쪽 가중치.
	const FSkeletalMeshLODModel& LOD = Mesh->GetImportedModel()->LODModels[0];
	TMap<int32, FSourceVertex> Vertices;
	TArray<FIntVector> Triangles;
	for (const FSkelMeshSection& Section : LOD.Sections)
	{
		for (int32 Local = 0; Local < Section.SoftVertices.Num(); ++Local)
		{
			const FSoftSkinVertex& Soft = Section.SoftVertices[Local];
			FSourceVertex Vertex;
			Vertex.Position = Soft.Position - Pivot;
			Vertex.Normal = FVector3f(Soft.TangentZ.X, Soft.TangentZ.Y, Soft.TangentZ.Z);
			Vertex.Tangent = Soft.TangentX;
			Vertex.BinormalSign = Soft.TangentZ.W < 0.f ? -1.f : 1.f;
			Vertex.UV = Soft.UVs[0];
			float Total = 0.f;
			float Best = 0.f;
			for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				// 원시 가중치(합으로 나눠 0~1로 맞춘다).
				const float Weight = static_cast<float>(Soft.InfluenceWeights[Influence]);
				const int32 Bone = Section.BoneMap.IsValidIndex(Soft.InfluenceBones[Influence]) ? Section.BoneMap[Soft.InfluenceBones[Influence]] : INDEX_NONE;
				Total += Weight;
				if (Bone != INDEX_NONE && Cut[Bone])
				{
					Vertex.CutWeight += Weight;
				}
				if (Weight > Best)
				{
					Best = Weight;
					Vertex.DominantBone = Bone;
				}
			}
			Vertex.CutWeight = Total > 0.f ? Vertex.CutWeight / Total : 0.f;
			Vertices.Add(Section.BaseVertexIndex + Local, Vertex);
		}
		for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
		{
			const int32 Base = Section.BaseIndex + Triangle * 3;
			const FIntVector Corners(LOD.IndexBuffer[Base], LOD.IndexBuffer[Base + 1], LOD.IndexBuffer[Base + 2]);
			Triangles.Add(Corners);
		}
	}

	TArray<FIntVector> Kept;
	for (const FIntVector& Triangle : Triangles)
	{
		const FSourceVertex* const A = Vertices.Find(Triangle.X);
		const FSourceVertex* const B = Vertices.Find(Triangle.Y);
		const FSourceVertex* const C = Vertices.Find(Triangle.Z);
		if (A && B && C && FMath::Max3(A->CutWeight, B->CutWeight, C->CutWeight) >= MinWeight)
		{
			Kept.Add(Triangle);
		}
	}
	if (Kept.IsEmpty())
	{
		OutSummary = TEXT("잘린 쪽 삼각형이 없습니다.");
		return nullptr;
	}

	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
	UVs.SetNumChannels(1);
	const FName SlotName(TEXT("Piece"));
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	SlotNames[Group] = SlotName;

	TMap<FIntVector, FVertexID> Welded;
	auto GetVertex = [&](const FVector3f& Position)
	{
		const FIntVector Key = WeldKey(Position);
		if (const FVertexID* const Found = Welded.Find(Key))
		{
			return *Found;
		}
		const FVertexID Id = Description.CreateVertex();
		Positions[Id] = Position;
		Welded.Add(Key, Id);
		return Id;
	};
	auto AddInstance = [&](const FVector3f& Position, const FVector3f& Normal, const FVector3f& Tangent, float Sign, const FVector2f& UV, float CapMask)
	{
		const FVertexInstanceID Instance = Description.CreateVertexInstance(GetVertex(Position));
		Normals[Instance] = Normal;
		Tangents[Instance] = Tangent;
		BinormalSigns[Instance] = Sign;
		UVs.Set(Instance, 0, UV);
		Colors[Instance] = FVector4f(CapMask, 0.f, 0.f, 1.f);
		return Instance;
	};

	// 원래 삼각형과, 열린 끝을 찾을 방향 있는 변(용접한 위치 기준).
	TMap<TPair<FIntVector, FIntVector>, int32> DirectedEdges;
	TMap<FIntVector, FVector3f> KeyPositions;
	for (const FIntVector& Triangle : Kept)
	{
		TArray<FVertexInstanceID, TFixedAllocator<3>> Corners;
		FIntVector Keys[3];
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const FSourceVertex& Vertex = Vertices[Triangle[Corner]];
			Corners.Add(AddInstance(Vertex.Position, Vertex.Normal, Vertex.Tangent, Vertex.BinormalSign, Vertex.UV, 0.f));
			Keys[Corner] = WeldKey(Vertex.Position);
			KeyPositions.Add(Keys[Corner], Vertex.Position);
		}
		Description.CreateTriangle(Group, Corners);
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			DirectedEdges.FindOrAdd(TPair<FIntVector, FIntVector>(Keys[Corner], Keys[(Corner + 1) % 3]))++;
		}
	}

	// 짝(반대 방향 변)이 없는 변이 열린 끝이다. 고리로 이어서 가운데 점으로 부채꼴을 채운다.
	// 한 정점에서 열린 변이 둘 이상 나갈 수 있으므로(고리가 한 점에서 맞닿음) 정점이 아니라 변을 따라 걷는다.
	TMap<FIntVector, TArray<FIntVector>> Next;
	int32 OpenEdges = 0;
	for (const TPair<TPair<FIntVector, FIntVector>, int32>& Edge : DirectedEdges)
	{
		if (!DirectedEdges.Contains(TPair<FIntVector, FIntVector>(Edge.Key.Value, Edge.Key.Key)))
		{
			Next.FindOrAdd(Edge.Key.Key).Add(Edge.Key.Value);
			++OpenEdges;
		}
	}
	TArray<TArray<FIntVector>> Loops;
	for (TPair<FIntVector, TArray<FIntVector>>& Start : Next)
	{
		while (!Start.Value.IsEmpty())
		{
			TArray<FIntVector> Loop;
			const FIntVector First = Start.Key;
			FIntVector Current = First;
			for (int32 Guard = 0; Guard <= OpenEdges; ++Guard)
			{
				TArray<FIntVector>* const Outgoing = Next.Find(Current);
				if (!Outgoing || Outgoing->IsEmpty())
				{
					break;
				}
				Loop.Add(Current);
				Current = Outgoing->Pop(EAllowShrinking::No);
				if (Current == First)
				{
					break;
				}
			}
			if (Current == First && Loop.Num() >= 3)
			{
				Loops.Add(MoveTemp(Loop));
			}
		}
	}
	auto Perimeter = [&](const TArray<FIntVector>& Loop)
	{
		float Length = 0.f;
		for (int32 Index = 0; Index < Loop.Num(); ++Index)
		{
			Length += FVector3f::Distance(KeyPositions[Loop[Index]], KeyPositions[Loop[(Index + 1) % Loop.Num()]]);
		}
		return Length;
	};
	float LongestLoop = 0.f;
	for (const TArray<FIntVector>& Loop : Loops)
	{
		LongestLoop = FMath::Max(LongestLoop, Perimeter(Loop));
	}
	int32 CappedLoops = 0;
	for (const TArray<FIntVector>& Loop : Loops)
	{
		// 눈·입 안처럼 작은 구멍은 두고 잘린 끝(가장 긴 고리 수준)만 막는다.
		if (Perimeter(Loop) < LongestLoop * 0.2f)
		{
			continue;
		}
		FVector3f Center = FVector3f::ZeroVector;
		FVector3f Newell = FVector3f::ZeroVector;
		for (int32 Index = 0; Index < Loop.Num(); ++Index)
		{
			const FVector3f& A = KeyPositions[Loop[Index]];
			const FVector3f& B = KeyPositions[Loop[(Index + 1) % Loop.Num()]];
			Center += A;
			Newell += FVector3f((A.Y - B.Y) * (A.Z + B.Z), (A.Z - B.Z) * (A.X + B.X), (A.X - B.X) * (A.Y + B.Y));
		}
		Center /= Loop.Num();
		// 막는 면은 변을 반대로 돌므로 법선도 고리 방향의 반대다.
		const FVector3f CapNormal = (-Newell).GetSafeNormal();
		const FVector3f CapTangent = (FMath::Abs(CapNormal.Z) < 0.9f ? FVector3f::CrossProduct(FVector3f::UpVector, CapNormal) : FVector3f::CrossProduct(FVector3f::ForwardVector, CapNormal)).GetSafeNormal();
		for (int32 Index = 0; Index < Loop.Num(); ++Index)
		{
			const FVector3f& A = KeyPositions[Loop[Index]];
			const FVector3f& B = KeyPositions[Loop[(Index + 1) % Loop.Num()]];
			TArray<FVertexInstanceID, TFixedAllocator<3>> Corners;
			Corners.Add(AddInstance(B, CapNormal, CapTangent, 1.f, FVector2f::ZeroVector, 1.f));
			Corners.Add(AddInstance(A, CapNormal, CapTangent, 1.f, FVector2f::ZeroVector, 1.f));
			Corners.Add(AddInstance(Center, CapNormal, CapTangent, 1.f, FVector2f::ZeroVector, 1.f));
			Description.CreateTriangle(Group, Corners);
		}
		++CappedLoops;
	}

	// 충돌 캡슐: 잘린 쪽 뼈마다 첫 자식 뼈까지.
	struct FCapsule { FVector Center; FRotator Rotation; float Radius; float Length; };
	TArray<FCapsule> Capsules;
	for (int32 Bone = 0; Bone < RefSkeleton.GetNum(); ++Bone)
	{
		if (!Cut[Bone])
		{
			continue;
		}
		int32 Child = INDEX_NONE;
		for (int32 Other = Bone + 1; Other < RefSkeleton.GetNum(); ++Other)
		{
			if (RefSkeleton.GetParentIndex(Other) == Bone)
			{
				Child = Other;
				break;
			}
		}
		if (Child == INDEX_NONE)
		{
			continue;
		}
		const FVector3f A = FVector3f(FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, Bone).GetLocation()) - Pivot;
		const FVector3f B = FVector3f(FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, Child).GetLocation()) - Pivot;
		TArray<float> Distances;
		for (const TPair<int32, FSourceVertex>& Vertex : Vertices)
		{
			if (Vertex.Value.DominantBone == Bone)
			{
				Distances.Add(FMath::PointDistToSegment(FVector(Vertex.Value.Position), FVector(A), FVector(B)));
			}
		}
		const float Radius = Percentile(Distances, RadiusPercentile);
		if (Radius <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const FVector Axis = FVector(B - A);
		Capsules.Add({FVector(A + B) * 0.5, FRotationMatrix::MakeFromZ(Axis.GetSafeNormal()).Rotator(), Radius, static_cast<float>(Axis.Size())});
	}

	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
	UPackage* const Package = CreatePackage(*PackagePath);
	UStaticMesh* StaticMesh = FindObject<UStaticMesh>(Package, *AssetName);
	const bool bCreated = StaticMesh == nullptr;
	if (bCreated)
	{
		StaticMesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone);
	}
	StaticMesh->PreEditChange(nullptr);
	StaticMesh->GetStaticMaterials().Reset();
	StaticMesh->GetStaticMaterials().Add(FStaticMaterial(Material, SlotName, SlotName));
	if (StaticMesh->GetNumSourceModels() == 0)
	{
		StaticMesh->AddSourceModel();
	}
	FStaticMeshSourceModel& Source = StaticMesh->GetSourceModel(0);
	Source.BuildSettings.bRecomputeNormals = false;
	Source.BuildSettings.bRecomputeTangents = false;
	Source.BuildSettings.bGenerateLightmapUVs = false;
	Source.BuildSettings.bRemoveDegenerates = true;
	StaticMesh->CreateMeshDescription(0, MoveTemp(Description));
	StaticMesh->CommitMeshDescription(0);
	StaticMesh->Build(true);

	StaticMesh->CreateBodySetup();
	UBodySetup* const Body = StaticMesh->GetBodySetup();
	Body->Modify();
	Body->AggGeom.EmptyElements();
	for (const FCapsule& Capsule : Capsules)
	{
		FKSphylElem Element(Capsule.Radius, Capsule.Length);
		Element.Center = Capsule.Center;
		Element.Rotation = Capsule.Rotation;
		Body->AggGeom.SphylElems.Add(Element);
	}
	Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	Body->InvalidatePhysicsData();
	Body->CreatePhysicsMeshes();
	StaticMesh->PostEditChange();
	StaticMesh->MarkPackageDirty();
	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(StaticMesh);
	}

	const FBox Bounds = StaticMesh->GetBoundingBox();
	OutSummary = FString::Printf(TEXT("%d/%d triangles, %d open loops (%d capped), %d capsules, bounds min %s max %s"),
		Kept.Num(), Triangles.Num(), Loops.Num(), CappedLoops, Capsules.Num(), *Bounds.Min.ToString(), *Bounds.Max.ToString());
	return StaticMesh;
}
