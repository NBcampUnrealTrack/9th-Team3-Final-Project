#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FProcMeshTangent;

/** 절차 메시로 카메라를 보는 사각형 묶음을 그리는 도우미. 바위 회오리 먼지와 궁극기 차지 먼지·불씨가 같이 쓴다. */
namespace knightFxQuads
{
	/** 사각형 하나(Along = 긴 쪽 반 길이 벡터, Across = 짧은 쪽 반 길이 벡터). */
	KNIGHT_API void WriteQuad(TArray<FVector>& Vertices, TArray<FVector>& Normals, TArray<FProcMeshTangent>& Tangents, TArray<FLinearColor>& Colors, int32 Quad,
		const FVector& Center, const FVector& Along, const FVector& Across, const FVector& Normal, const FLinearColor& Color);

	/** 사각형 묶음 섹션을 만든다(UV는 고정, 위치·색은 매 프레임). UVRects는 사각형마다 (u0, v0, u1, v1). 처음에는 모두 At에 접혀 투명하다. */
	KNIGHT_API void CreateQuadSection(UProceduralMeshComponent& Mesh, int32 Section, const FVector& At, const TArray<FVector4f>& UVRects, UMaterialInterface* Material);

	/** 섹션의 꼭짓점 배열을 모두 Center에 접힌 투명 상태로 준비한다. 섹션이 없으면 false. */
	KNIGHT_API bool ResetSectionArrays(const UProceduralMeshComponent* Mesh, int32 Section, const FVector& Center, TArray<FVector>& Vertices, TArray<FVector>& Normals,
		TArray<FProcMeshTangent>& Tangents, TArray<FLinearColor>& Colors);
}
