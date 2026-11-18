#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightClawGouge.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;

/**
 * 발톱이 땅을 긁고 지나간 자리에 남는 고랑. 긁은 경로를 따라 판정 폭만큼 파이고 양옆 가장자리가 솟는 메시를 만들고,
 * 긁는 방향으로 자갈을 튀긴다. 공격 궤적(UknightAttackTrailComponent)이 발톱 끝이 땅에 닿은 동안 점을 넘겨 준다.
 *
 * 머티리얼은 바위 던지기 크레이터(M_Heukgwan_RockCraterMesh)처럼 월드 좌표로 바닥 텍스처를 입히고 정점 색을 읽는 것을 쓴다:
 * R = 그늘(AO, 파인 안쪽이 어둡다), G = 새로 드러난 흙, B = 그을림. 사라질 때는 스칼라 파라미터 Fade를 1 → 0으로 내린다.
 */
UCLASS(NotBlueprintable)
class KNIGHT_API AknightClawGouge : public AActor
{
	GENERATED_BODY()

public:
	AknightClawGouge();

	struct FSettings
	{
		TObjectPtr<UMaterialInterface> Material;
		/** 고랑 폭(월드 cm). 판정 반지름의 두 배로 두면 "이만큼은 맞는다"는 범위가 된다. */
		float Width = 340.f;
		/** 양옆 가장자리가 솟는 높이. 안쪽은 바닥 바로 위에 두고 그늘(정점 색)로 파인 것처럼 보인다. */
		float RimHeight = 18.f;
		/** 바깥 테두리를 바닥 아래로 묻는 깊이(바닥이 울퉁불퉁해도 떠 보이지 않게). */
		float Sink = 6.f;
		/** 점이 생긴 뒤 다 파일 때까지. */
		float RiseTime = 0.12f;
		/** 긁기가 끝난 뒤 남아 있는 시간과 사라지는 시간. */
		float Lifetime = 6.f;
		float FadeTime = 1.5f;
		/** 시작·끝을 이 길이에 걸쳐 좁고 얕게 해 둥글게 끝낸다. */
		float EndTaper = 180.f;

		TObjectPtr<UStaticMesh> PebbleMesh;
		/** 고랑 1m마다 튀기는 자갈 수. */
		float PebblesPerMeter = 2.f;
		/** 자갈 메시 배율 범위. */
		FVector2D PebbleScale = FVector2D(0.05f, 0.12f);
		/** 긁는 방향으로 튀는 속도 범위(cm/s). 위로는 이 값의 PebbleUp배. */
		FVector2D PebbleSpeed = FVector2D(500.f, 1100.f);
		float PebbleUp = 0.6f;
		float PebbleLife = 1.1f;
	};

	static AknightClawGouge* SpawnGouge(UWorld* World, const FSettings& InSettings);

	/** 긁은 자리(바닥 위 점)를 더한다. Dir은 발톱이 나아가는 방향. 앞 점과 Spacing보다 멀면 사이를 메운다. */
	void AddPoint(const FVector& Ground, const FVector& Normal, const FVector& Dir);
	/** 더 긁지 않는다. Lifetime 뒤 사라진다. */
	void Finish();

	virtual void Tick(float DeltaSeconds) override;

private:
	struct FPoint
	{
		FVector Location;
		FVector Normal;
		FVector Dir;
		float Distance = 0.f;
		float Time = 0.f;
	};
	struct FPebble
	{
		FVector Location;
		FVector Velocity;
		FRotator Rotation;
		FRotator Spin;
		float GroundZ = 0.f;
		float Scale = 0.1f;
		float Born = 0.f;
		float Life = 1.f;
		int32 Instance = INDEX_NONE;
	};

	void AppendPoint(const FVector& Ground, const FVector& Normal, const FVector& Dir);
	void SpawnPebbles(const FPoint& Point, float Length);
	void RebuildMesh();
	void UpdatePebbles(float DeltaSeconds);
	float Now() const;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Pebbles;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> MID;

	FSettings Settings;
	TArray<FPoint> Points;
	TArray<FPebble> Flying;
	bool bFinished = false;
	bool bMeshDirty = false;
	bool bMeshCreated = false;
	float FinishTime = 0.f;
};
