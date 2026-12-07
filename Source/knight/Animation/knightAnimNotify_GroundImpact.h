#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "KnightCombatHaptics.h"
#include "knightAnimNotify_GroundImpact.generated.h"

class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraSystem;

/**
 * 큰 몬스터가 땅을 내려찍는 순간(발이나 몸이 바닥에 닿는 프레임)에 두는 땅울림. 연출 전용이고 피해와는 관계없다.
 *
 * Bone 아래 바닥을 찾아 그 자리에 Dust를 터뜨리고, 가까운 플레이어의 화면을 흔든다. 흔들림은 InnerRadius 안에서
 * ShakeScale 그대로, OuterRadius에서 0이 되며 플레이어의 화면 흔들림 설정(CameraShakeScale)을 따른다.
 * 얕은 물 아래 바닥이면 수면에 WaterSplash를 터뜨리고 물결(UknightWaterRippleSubsystem)을 낸다.
 */
UCLASS(meta=(DisplayName="Knight Ground Impact"))
class KNIGHT_API UknightAnimNotify_GroundImpact : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 이 착지 순간에 재생할 패드 진동. 지정한 노티파이에서만 재생한다. */
	UPROPERTY(EditAnywhere, Category="Haptics")
	EKnightHapticEvent HapticEvent = EKnightHapticEvent::Count;

	/** 바닥에 닿는 뼈(앞발, 가슴). None이면 메시 위치를 쓴다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact")
	FName Bone;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Shake")
	TSubclassOf<UCameraShakeBase> Shake;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Shake", meta=(ClampMin=0))
	float ShakeScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Shake", meta=(ClampMin=0, Units="cm"))
	float InnerRadius = 1500.f;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Shake", meta=(ClampMin=0, Units="cm"))
	float OuterRadius = 7000.f;

	/** 찍은 자리에서 화면에 퍼지는 충격파 세기(1 = 기본, 0 = 없음). 큰 내려찍기에만 켠다. 거리와 화면 흔들림 설정을 따른다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Shake", meta=(ClampMin=0, ClampMax=3))
	float ScreenShockwave = 0.f;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Dust")
	TObjectPtr<UNiagaraSystem> Dust;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Dust", meta=(ClampMin=0))
	float DustScale = 1.f;

	/** 바닥에서 함께 터뜨리는 파편(튀는 돌 조각). 물 위에서는 쓰지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Dust")
	TObjectPtr<UNiagaraSystem> Debris;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Dust", meta=(ClampMin=0))
	float DebrisScale = 1.f;

	/** 바닥에 남기는 자국(갈라짐, 발톱에 파인 자국). 물 위에서는 쓰지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Decal")
	TObjectPtr<UMaterialInterface> Decal;

	/** 데칼 크기(X = 투영 깊이, Y·Z = 바닥에서의 반 길이·반 폭). */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Decal")
	FVector DecalSize = FVector(150.f, 400.f, 400.f);

	/** 몬스터 정면 기준으로 돌리는 각도. 0이면 데칼의 Y가 몬스터 정면을 따른다(발톱이 옆으로 긁으면 90). */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Decal", meta=(Units="deg"))
	float DecalYaw = 0.f;

	/** 데칼이 남아 있는 시간과 마지막에 흐려지는 시간. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Decal", meta=(ClampMin=0, Units="s"))
	float DecalLifeTime = 8.f;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Decal", meta=(ClampMin=0, Units="s"))
	float DecalFadeTime = 2.f;

	/** 뼈에서 이 거리 안에 바닥이 없으면(공중, 낭떠러지) 먼지를 만들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Dust", meta=(ClampMin=0, Units="cm"))
	float MaxGroundDistance = 1500.f;

	/** 물 위를 내려찍으면 Dust 대신 수면에 터뜨린다. 비어 있으면 Knight Water Ripple 설정의 SplashHeavySystem을 몸 크기에 맞춰 쓴다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Water")
	TObjectPtr<UNiagaraSystem> WaterSplash;

	/** WaterSplash 배율. 비어 있을 때는 SplashHeavySystem 배율에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Water", meta=(ClampMin=0))
	float WaterSplashScale = 1.f;

	/** 물 위를 내려찍을 때 수면을 누르는 반지름. 물결이 켜진 레벨에서만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Water", meta=(ClampMin=0, Units="cm"))
	float RippleRadius = 600.f;

	UPROPERTY(EditAnywhere, Category="Ground Impact|Water", meta=(ClampMin=0, Units="cm"))
	float RippleDepth = 40.f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 Dust(및 수면 기본 물보라 대체 Dust)를 터뜨린다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 DustMinQuality = 0;

	/** 중간(1) 품질일 때 DustScale에 곱하는 배율(짧고 좁은 착지 먼지 표현용). */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0))
	float MediumDustScaleMultiplier = 1.f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 Debris(튀는 파편)를 터뜨린다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 DebrisMinQuality = 0;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 바닥 균열 Decal을 남긴다. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 DecalMinQuality = 0;

	/** 중간(1) 품질일 때 DecalLifeTime·DecalFadeTime에 곱하는 배율(짧게 사라지는 균열 표현용). */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0.05))
	float MediumDecalLifeMultiplier = 1.f;

	/** 이펙트 품질(0~3)이 이 값 이상일 때만 수면 물보라 파티클을 스폰한다(파동은 항상 유지). */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 WaterSplashMinQuality = 0;

	/** 중간(1) 품질일 때 수면 물보라 스케일에 곱하는 배율. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0.05))
	float MediumWaterSplashScaleMultiplier = 1.f;

	/** 높음(2) 품질일 때 수면 물보라 스케일에 곱하는 배율. */
	UPROPERTY(EditAnywhere, Category="Ground Impact|Scalability", meta=(ClampMin=0.05))
	float HighWaterSplashScaleMultiplier = 1.f;
};
