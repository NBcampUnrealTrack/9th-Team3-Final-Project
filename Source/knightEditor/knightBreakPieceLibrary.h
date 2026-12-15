#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "knightBreakPieceLibrary.generated.h"

class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;

/** 부위 파괴로 떨어져 나가는 조각(잘린 꼬리) 메시를 스켈레탈 메시에서 잘라 만든다. */
UCLASS()
class KNIGHTEDITOR_API UknightBreakPieceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * CutBone과 그 자식 뼈에 붙은 삼각형을 기준 자세 그대로 떼어 스태틱 메시로 만든다(같은 경로가 있으면 다시 만든다).
	 * - 피벗은 CutBone 관절, 축은 메시 축 그대로다. 부위 컴포넌트의 SpawnBreakPiece가 이 틀로 조각을 놓는다.
	 * - 정점 하나라도 잘린 쪽 가중치가 MinWeight 이상인 삼각형을 넣는다. 잘린 끝의 열린 고리는 가운데로 모아 막고,
	 *   막은 면의 정점 색 R을 1로 둔다(머티리얼이 단면 색을 칠할 때 쓴다).
	 * - 충돌은 잘린 쪽 뼈마다 다음 뼈까지 캡슐 하나(반지름 = 그 뼈 정점 거리의 RadiusPercentile 백분위수).
	 * 저장은 부른 쪽이 한다. 결과 요약 문자열을 OutSummary로 돌려준다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static UStaticMesh* CreateBreakPieceMesh(USkeletalMesh* Mesh, FName CutBone, const FString& PackagePath, UMaterialInterface* Material,
		FString& OutSummary, float MinWeight = 0.25f, float RadiusPercentile = 0.7f);
};
