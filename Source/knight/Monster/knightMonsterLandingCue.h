#pragma once

#include "CoreMinimal.h"
#include "knightMonsterLandingCue.generated.h"

class ACharacter;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMesh;

/** 공중 공격이 정한 목표를 지면 또는 수면에 표시한다. 배치와 정리는 어빌리티 단계가 결정한다. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterLandingCue
{
	GENERATED_BODY()

	/** 지면에 투영하는 공중 공격 그림자. 두 그림자 머티리얼은 Opacity 스칼라를 사용한다. */
	UPROPERTY(EditAnywhere, Category="Effects|Landing Cue")
	TObjectPtr<UMaterialInterface> LandingShadowDecal;

	/** 데칼이 보이지 않는 수면에는 수면 바로 위에 이 머티리얼을 그린다. */
	UPROPERTY(EditAnywhere, Category="Effects|Landing Cue")
	TObjectPtr<UMaterialInterface> LandingShadowWater;

	/** 수면 그림자용 로컬 XY 평면(100 x 100cm). */
	UPROPERTY(EditAnywhere, Category="Effects|Landing Cue")
	TObjectPtr<UStaticMesh> LandingShadowPlane;

	bool IsConfigured() const { return LandingShadowDecal || (LandingShadowWater && LandingShadowPlane); }
	void Preview(ACharacter& Character, const FVector& Point, const FVector& Direction, float HitRadius, float Progress, float DeltaSeconds);
	void Lock(ACharacter& Character, const FVector& Point, const FVector& Direction, float HitRadius);
	void UpdateLocked(float HitRadius, float Progress);
	void Stop();

private:
	TWeakObjectPtr<USceneComponent> LandingCue;
	TWeakObjectPtr<UMaterialInstanceDynamic> LandingCueMaterial;
	bool bLandingCueOnWater = false;
	float LandingRippleTimer = 0.f;

	void PlaceLandingCue(ACharacter& Character, const FVector& Point, const FVector& Direction);
	void SetLandingCueAppearance(float Radius, float Opacity);
	void AddLandingRipple(ACharacter& Character, float Radius, float Depth) const;
};
