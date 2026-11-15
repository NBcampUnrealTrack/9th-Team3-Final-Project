#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_CoverFog.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 구간 동안 몬스터 발밑을 중심으로 반지름 Radius의 바닥 안개를 데칼로 깐다(흑관 궁극기를 모으는 동안). 연출 전용이다.
 *
 * 안개는 엄폐물(오염 결정 바위) 뒤에는 깔리지 않아 안전지대가 보인다. 매 틱 서 있는 엄폐물의 위치와 엄폐 반지름을
 * 머티리얼 벡터 파라미터 Cover0~Cover{MaxCovers-1}(x, y = 월드 위치, z = 엄폐 반지름, w = 1이면 사용)로 넘긴다.
 * 머티리얼은 실제 엄폐 판정(UknightMonsterCrystalSubsystem::FindCoveringCrystals)과 같은 계산으로 비운다:
 * 중심 → 그 지점 선분에서 엄폐물까지 거리가 엄폐 반지름 이하이고, 엄폐물이 선분 사이에 있으면 안전하다.
 * 그 밖의 파라미터: Center(중심 월드 위치), Radius, Expand(0~1, 시작 뒤 ExpandTime에 걸쳐 바깥으로 퍼짐).
 *
 * 안개 볼륨(선택): VolumeMesh(원점이 가운데인 원통)를 반지름 Radius, 높이 VolumeHeight로 바닥 위에 세우고 VolumeMaterial을 입힌다.
 * 볼륨 머티리얼은 같은 파라미터에 더해 Height, StartTime·EndTime(월드 시간, 켜고 끄는 페이드), CoverCount를 받는다.
 *
 * 몽타주가 끝나거나 끊기면 NotifyEnd에서 함께 꺼진다. 위치는 시작할 때 정하고 몬스터를 따라가지 않는다.
 */
UCLASS(meta=(DisplayName="Knight Cover Fog"))
class KNIGHT_API UknightAnimNotifyState_CoverFog : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 안개 반지름(월드 cm). 실제 피해 범위와 같게 둔다. */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, Units="cm"))
	float Radius = 5500.f;

	/** 데칼 머티리얼. 위 파라미터를 받고, DecalLifetimeOpacity로 켜고 끄는 페이드를 받아야 한다. */
	UPROPERTY(EditAnywhere, Category="Cover Fog")
	TObjectPtr<UMaterialInterface> DecalMaterial;

	/** 중심 높이에서 위아래로 데칼이 닿는 거리(cm). */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, Units="cm"))
	float DecalDepth = 1000.f;

	/** 안개가 중심에서 반지름 끝까지 퍼지는 시간. */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0.01, Units="s"))
	float ExpandTime = 1.2f;

	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, Units="s"))
	float FadeIn = 0.3f;

	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, Units="s"))
	float FadeOut = 0.4f;

	/** 바닥 위에 세우는 안개 볼륨 메시(원점이 가운데인 원통, 지름·높이 100). 없으면 데칼만 깐다. */
	UPROPERTY(EditAnywhere, Category="Cover Fog")
	TObjectPtr<UStaticMesh> VolumeMesh;

	UPROPERTY(EditAnywhere, Category="Cover Fog")
	TObjectPtr<UMaterialInterface> VolumeMaterial;

	/** 안개 볼륨 높이(cm). */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=10, Units="cm"))
	float VolumeHeight = 250.f;

	/** 머티리얼이 받는 엄폐물 수(Cover0~). 가까운 것부터 넘긴다. */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, ClampMax=16))
	int32 MaxCovers = 8;

	/** 몬스터 높이에서 이 거리 안에 바닥이 없으면 깔지 않는다. */
	UPROPERTY(EditAnywhere, Category="Cover Fog", meta=(ClampMin=0, Units="cm"))
	float MaxGroundDistance = 4000.f;

private:
	struct FActiveFog
	{
		TWeakObjectPtr<UDecalComponent> Decal;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		TWeakObjectPtr<UStaticMeshComponent> Volume;
		TWeakObjectPtr<UMaterialInstanceDynamic> VolumeMaterial;
		FVector Center = FVector::ZeroVector;
		float Age = 0.f;
	};

	/** 노티파이 객체는 같은 몽타주를 재생하는 모든 메시가 함께 쓰므로 메시마다 따로 둔다. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FActiveFog> ActiveFogs;

	void UpdateCovers(UWorld& World, FActiveFog& Fog) const;
	void SpawnVolume(AActor& Owner, UWorld& World, FActiveFog& Fog) const;
	void StopFog(FActiveFog& Fog) const;
};
