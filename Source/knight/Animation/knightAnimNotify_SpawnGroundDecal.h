#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "knightAnimNotify_SpawnGroundDecal.generated.h"

class UMaterialInterface;

/**
 * 공격이 땅을 친 자리에 바닥 자국(데칼)을 남기는 노티파이. 연출 전용이다.
 *
 * 사용법: 몽타주에서 칼이 땅에 닿는 순간에 놓고, DecalMaterial에 데칼 재질(머티리얼 도메인 Deferred Decal)을 넣는다.
 *   액터 기준 Offset(앞 X, 오른쪽 Y) 위치에서 아래로 바닥을 찾아 위에서 아래로 투영한다. 몸에 붙이지 않아서 그 자리에 남는다.
 *   LifeTime초 동안 그대로 있다가 FadeTime초에 걸쳐 사라진다. 물 위(물속 땅)면 남기지 않는다(수면 물결이 대신한다).
 * 예) 양손 4타 점프 내려찍기: 칼이 떨어진 앞 2.4m에 균열 자국(M_Knight_SlamCrackDecal).
 */
UCLASS(meta=(DisplayName="Knight Spawn Ground Decal"))
class KNIGHT_API UknightAnimNotify_SpawnGroundDecal : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 바닥에 찍을 데칼 재질(Deferred Decal). */
	UPROPERTY(EditAnywhere, Category="Ground Decal")
	TObjectPtr<UMaterialInterface> DecalMaterial;

	/** 액터 기준 위치(cm, 앞 X, 오른쪽 Y). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Ground Decal")
	FVector2D Offset = FVector2D(240.0, 0.0);

	/** 자국 반지름(cm). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Ground Decal", meta=(ClampMin=1, Units="cm"))
	float Radius = 220.f;

	/** 위아래 투영 깊이(cm). 경사·턱을 덮을 만큼. */
	UPROPERTY(EditAnywhere, Category="Ground Decal", meta=(ClampMin=1, Units="cm"))
	float ProjectionDepth = 150.f;

	/** 그대로 남아 있는 시간(초)과 사라지는 시간(초). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Ground Decal", meta=(ClampMin=0, Units="s"))
	float LifeTime = 4.f;

	UPROPERTY(EditAnywhere, Category="Ground Decal", meta=(ClampMin=0, Units="s"))
	float FadeTime = 1.5f;

	/** 켜면 자국 방향을 무작위로 돌려 매번 조금 다르게 보인다. 끄면 액터가 보는 방향. */
	UPROPERTY(EditAnywhere, Category="Ground Decal")
	bool bRandomYaw = true;

	/** 바닥을 찾는 위아래 거리(cm). */
	UPROPERTY(EditAnywhere, Category="Ground Decal", meta=(ClampMin=0, Units="cm"))
	float MaxGroundDistance = 300.f;
};
