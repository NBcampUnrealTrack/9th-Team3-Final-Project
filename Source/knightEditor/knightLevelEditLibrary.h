#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "knightLevelEditLibrary.generated.h"

class ALandscape;
class UMaterialInterface;

/**
 * 레벨 편집 도구(에디터 전용). Python에서 부른다(unreal.knightLevelEditLibrary). 레벨 저장은 호출한 쪽.
 *
 * 높이맵 파일로 랜드스케이프를 만든다. 에디터의 랜드스케이프 모드 "가져오기"와 같은 경로(ALandscapeProxy::Import)를 쓴다.
 */
UCLASS()
class KNIGHTEDITOR_API UknightLevelEditLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 16비트 RAW 높이맵(.r16, 리틀 엔디언, 행 = +Y, 열 = +X)으로 랜드스케이프를 만든다.
	 * 정점 수는 ComponentCount * SectionsPerComponent * QuadsPerSection + 1 이어야 한다(예: 4 x 2 x 63 + 1 = 505).
	 * Center는 높이맵 가운데 정점의 월드 위치이고, 높이값 32768이 Center.Z가 된다. Scale은 정점 간격(cm)과 높이 배율(Z 100 = 1값당 1/128 cm x 100).
	 * 실패하면 nullptr.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Level")
	static ALandscape* CreateLandscapeFromRaw16(UObject* WorldContextObject, const FString& RawFilePath, int32 ComponentCount, int32 SectionsPerComponent,
		int32 QuadsPerSection, FVector Center, FVector Scale, UMaterialInterface* Material, const FString& Label);
};
