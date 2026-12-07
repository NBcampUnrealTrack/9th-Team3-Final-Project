#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_AttackTrail.generated.h"

class UknightAttackTrailComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UStaticMesh;

/**
 * 구간 동안 뼈 두 개(BaseSocket → TipSocket)가 지나간 자리에 공격 궤적을 남긴다.
 * 판정(Knight Melee Trace)과 같은 뼈·구간을 쓰면 궤적이 판정 범위와 겹친다.
 * 구간이 끝나도 남은 궤적은 Lifetime초 동안 사라지며 남는다.
 */
UCLASS(meta=(DisplayName="Knight Attack Trail"))
class KNIGHT_API UknightAnimNotifyState_AttackTrail : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UknightAnimNotifyState_AttackTrail();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	UPROPERTY(EditAnywhere, Category="Trail")
	FName BaseSocket;

	UPROPERTY(EditAnywhere, Category="Trail")
	FName TipSocket;

	/** 머티리얼은 UV.x(나이), UV.y(Base 0 → Tip 1), 정점 색 A(세기)를 받는다. */
	UPROPERTY(EditAnywhere, Category="Trail")
	TObjectPtr<UMaterialInterface> Material;

	/** Base에서 Tip 쪽으로 이만큼 올라간 곳부터 그린다(0 = Base부터). */
	UPROPERTY(EditAnywhere, Category="Trail", meta=(ClampMin=0, ClampMax=1))
	float BaseRatio = 0.f;

	/** Tip 바깥으로 더 늘이는 길이. 메시 스케일과 관계없이 월드 cm다. */
	UPROPERTY(EditAnywhere, Category="Trail", meta=(Units="cm"))
	float TipExtension = 0.f;

	/** 지나간 자리가 사라지기까지 걸리는 시간. */
	UPROPERTY(EditAnywhere, Category="Trail", meta=(ClampMin=0.01, Units="s"))
	float Lifetime = 0.25f;

	UPROPERTY(EditAnywhere, Category="Trail", meta=(ClampMin=0, Units="s"))
	float FadeIn = 0.04f;

	/** Tip이 MinSpeed보다 느린 곳은 그리지 않고 FullSpeed부터 다 그린다(월드 cm/s). 둘 다 0이면 속도와 관계없이 그린다. */
	UPROPERTY(EditAnywhere, Category="Trail", meta=(ClampMin=0, Units="cm/s"))
	float MinSpeed = 0.f;

	UPROPERTY(EditAnywhere, Category="Trail", meta=(ClampMin=0, Units="cm/s"))
	float FullSpeed = 0.f;

	/**
	 * (2026-11-18) 땅 긁기. Tip이 바닥에서 이 높이 안이면 땅에 닿은 것으로 보고 고랑·자갈·불꽃을 낸다. 0이면 쓰지 않는다.
	 * Tip이 바닥 아래로 파고들어도 닿은 것으로 본다.
	 */
	UPROPERTY(EditAnywhere, Category="Ground", meta=(ClampMin=0, Units="cm"))
	float GroundContactHeight = 0.f;

	/** 고랑 메시 머티리얼. 정점 색 R=그늘, G=새 흙, B=그을림과 스칼라 Fade를 읽는다(M_Heukgwan_RockCraterMesh). 비우면 고랑을 만들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground|Gouge")
	TObjectPtr<UMaterialInterface> GougeMaterial;

	/** 고랑 폭. 판정 반지름의 두 배로 두면 맞는 범위가 그대로 바닥에 보인다. */
	UPROPERTY(EditAnywhere, Category="Ground|Gouge", meta=(ClampMin=0, Units="cm"))
	float GougeWidth = 340.f;

	UPROPERTY(EditAnywhere, Category="Ground|Gouge", meta=(ClampMin=0, Units="cm"))
	float GougeRimHeight = 18.f;

	/** 긁기가 끝난 뒤 고랑이 남아 있는 시간(그 뒤 GougeFadeTime 동안 사라진다). */
	UPROPERTY(EditAnywhere, Category="Ground|Gouge", meta=(ClampMin=0, Units="s"))
	float GougeLifetime = 6.f;

	UPROPERTY(EditAnywhere, Category="Ground|Gouge", meta=(ClampMin=0.01, Units="s"))
	float GougeFadeTime = 1.5f;

	/** 긁는 방향으로 튀는 자갈 메시. 비우면 자갈을 튀기지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground|Pebbles")
	TObjectPtr<UStaticMesh> PebbleMesh;

	/** 고랑 1m마다 튀기는 자갈 수. */
	UPROPERTY(EditAnywhere, Category="Ground|Pebbles", meta=(ClampMin=0))
	float PebblesPerMeter = 2.f;

	UPROPERTY(EditAnywhere, Category="Ground|Pebbles")
	FVector2D PebbleScale = FVector2D(0.05f, 0.12f);

	/** 긁는 방향으로 튀는 속도 범위(cm/s). 위로는 PebbleUp배. */
	UPROPERTY(EditAnywhere, Category="Ground|Pebbles", meta=(Units="cm/s"))
	FVector2D PebbleSpeed = FVector2D(500.f, 1100.f);

	UPROPERTY(EditAnywhere, Category="Ground|Pebbles", meta=(ClampMin=0))
	float PebbleUp = 0.6f;

	UPROPERTY(EditAnywhere, Category="Ground|Pebbles", meta=(ClampMin=0.05, Units="s"))
	float PebbleLife = 1.1f;

	/** Tip(궤적 바깥 테두리)을 따라 땅에 닿은 동안 SparkInterval마다 터뜨리는 불꽃. */
	UPROPERTY(EditAnywhere, Category="Ground|Sparks")
	TObjectPtr<UNiagaraSystem> SparkEffect;

	UPROPERTY(EditAnywhere, Category="Ground|Sparks", meta=(ClampMin=1, Units="cm"))
	float SparkInterval = 90.f;

	UPROPERTY(EditAnywhere, Category="Ground|Sparks", meta=(ClampMin=0.01))
	float SparkScale = 1.f;

	/** 알파가 0보다 크면 불꽃 이펙트의 User.Color에 넣는다. */
	UPROPERTY(EditAnywhere, Category="Ground|Sparks")
	FLinearColor SparkColor = FLinearColor::Transparent;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 궤적 컴포넌트를 생성한다. */
	UPROPERTY(EditAnywhere, Category="Trail|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 MinEffectsQuality = 0;

	/** 낮음(0) 품질에서 Lifetime에 곱하는 배율. */
	UPROPERTY(EditAnywhere, Category="Trail|Scalability", meta=(ClampMin=0.1, ClampMax=2.0))
	float LowLifetimeScale = 1.f;

	/** 중간(1) 품질에서 Lifetime에 곱하는 배율(보조 궤적을 짧게 끊어 후속 동작 가림 방지). */
	UPROPERTY(EditAnywhere, Category="Trail|Scalability", meta=(ClampMin=0.1, ClampMax=2.0))
	float MediumLifetimeScale = 1.f;

	/** 높음(2) 품질에서 Lifetime에 곱하는 배율. */
	UPROPERTY(EditAnywhere, Category="Trail|Scalability", meta=(ClampMin=0.1, ClampMax=1.0))
	float HighLifetimeScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Ground|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 GougeMinQuality = 0;

	UPROPERTY(EditAnywhere, Category="Ground|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 PebbleMinQuality = 0;

	UPROPERTY(EditAnywhere, Category="Ground|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 SparkMinQuality = 0;

private:
	/** 노티파이 객체는 같은 몽타주를 재생하는 모든 메시가 함께 쓰므로 메시마다 궤적을 따로 둔다. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UknightAttackTrailComponent>> ActiveTrails;
};
