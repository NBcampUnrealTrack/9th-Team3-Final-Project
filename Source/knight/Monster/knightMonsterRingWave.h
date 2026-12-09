#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightMonsterRingWave.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/**
 * 범위 공격이 터질 때 바닥에서 퍼져 나가는 소리의 벽(잔향 공명 궁극기의 음파 벽과 같은 재질). 판정 반경까지 퍼진 뒤 사라진다.
 * 재질을 비워 두면 쓰지 않는다.
 */
USTRUCT(BlueprintType)
struct FknightRingWaveSettings
{
	GENERATED_BODY()

	/** 벽 재질. 정점 색(RGB 색, A 세기)과 UV.y(아래 0 → 위 1)로 그린다(M_ResonanceRingWall). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave")
	TSoftObjectPtr<UMaterialInterface> Material;

	/** 앞선 벽 색. 뒤따르는 잔물결은 이 색을 조금 어둡게 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave")
	FLinearColor Color = FLinearColor(.55f, .28f, 1.f);

	/** 0이면 공격의 판정 반경까지 퍼진다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave", meta=(ClampMin=0, Units="cm"))
	float Radius = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave", meta=(ClampMin=10, Units="cm"))
	float Height = 200.f;

	/** 판정 반경까지 퍼지는 시간. 판정은 순간이므로 짧게 둬서 범위를 바로 읽히게 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave", meta=(ClampMin=0.05, Units="s"))
	float ExpandTime = .3f;

	/** 다 퍼진 뒤 그 자리에서 사라지는 시간. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ring Wave", meta=(ClampMin=0.05, Units="s"))
	float FadeTime = .35f;

	bool IsSet() const { return !Material.IsNull(); }
};

UCLASS(NotBlueprintable)
class KNIGHT_API AknightMonsterRingWave : public AActor
{
	GENERATED_BODY()

public:
	AknightMonsterRingWave();

	/** Ground에 링을 놓고 Radius까지 퍼뜨린다. 끝나면 스스로 사라진다. */
	static AknightMonsterRingWave* Spawn(UWorld& World, const FVector& Ground, const FknightRingWaveSettings& Settings, float Radius);

	virtual void Tick(float DeltaSeconds) override;

private:
	void UpdateMesh(bool bCreate);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	FknightRingWaveSettings Settings;
	float TargetRadius = 0.f;
	float Age = 0.f;
};
