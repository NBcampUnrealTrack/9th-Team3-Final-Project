#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightMonsterGroundFire.generated.h"

class UAbilitySystemComponent;
class UGameplayEffect;
class UDecalComponent;
class UMaterialInterface;

/** 조준을 고정한 시점에 정하는 수평 피해 제외 범위. 반경 0이면 비활성이다. */
struct FknightGroundFireInnerBoundary
{
	FVector Center = FVector::ZeroVector;
	double Radius = 0.0;

	bool Contains(const FVector& Point) const
	{
		return Radius > 0.0 && FVector::DistSquared2D(Center, Point) < FMath::Square(Radius);
	}
};

/** 브레스가 지나간 바닥에 남는 잔불 피해 지대 설정(Knight Spawn Ground FX 노티파이가 이펙트와 같은 자리에 놓는다). */
USTRUCT(BlueprintType)
struct FknightGroundFireZone
{
	GENERATED_BODY()

	/** 켜면 이펙트 자리에 피해 지대를 놓는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire")
	bool bEnabled = false;

	/** 지대 반 크기(cm, 앞 X x 옆 Y x 높이 Z). 이펙트의 잔불 띠에 맞춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled"))
	FVector Extent = FVector(750.f, 250.f, 200.f);

	/** 지대가 남는 시간(초). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled", ClampMin=0.1, Units="s"))
	float Duration = 4.f;

	/** 몬스터가 분노(State.Monster.Enraged) 중일 때 남는 시간(초). 0이면 Duration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled", ClampMin=0, Units="s"))
	float EnragedDuration = 0.f;

	/** Optional scorch. The material uses DecalColor for the active fissures; black means the zone has expired. */
	UPROPERTY(EditAnywhere, Category="Ground Fire", meta=(EditCondition="bEnabled"))
	TObjectPtr<UMaterialInterface> ScorchMaterial;

	UPROPERTY(EditAnywhere, Category="Ground Fire", meta=(EditCondition="ScorchMaterial != nullptr"))
	FLinearColor FissureColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, Category="Ground Fire", meta=(EditCondition="ScorchMaterial != nullptr"))
	FLinearColor EnragedFissureColor = FLinearColor::White;

	/** 바닥 자국의 시작과 소켓 아래를 잇는 비발광 데칼. 피해 판정에는 사용하지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground Fire|Scorch")
	TObjectPtr<UMaterialInterface> ScorchTrailMaterial;

	UPROPERTY(EditAnywhere, Category="Ground Fire|Scorch", meta=(EditCondition="ScorchTrailMaterial != nullptr"))
	FName ScorchTrailSocket;

	/** 기존 자국에서 연결할 위치(cm). 지대 중심 기준 앞·오른쪽. */
	UPROPERTY(EditAnywhere, Category="Ground Fire|Scorch", meta=(EditCondition="ScorchTrailMaterial != nullptr"))
	FVector2D ScorchTrailJoinOffset = FVector2D::ZeroVector;

	/** 지대 안에 있는 동안 Interval마다 다시 거는 효과(화상처럼 기간이 있고 다시 걸면 갱신되는 효과). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled"))
	TSubclassOf<UGameplayEffect> Effect;

	/** 선택 사항. 지대 진입 시 함께 거는 보조 효과(흑관 브레스 잔불의 방어력 감소 등). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled"))
	TSubclassOf<UGameplayEffect> AdditionalEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled", ClampMin=0.1, Units="s"))
	float Interval = 0.5f;
};

/**
 * 바닥 잔불 피해 지대. 몬스터가 아닌 캐릭터가 상자 안에 있으면 Interval마다 Effect를 건다(소스는 몬스터).
 * 구르기 무적(State.Invulnerable) 중에는 걸지 않아 굴러서 건널 수 있다. 지대가 사라질 때 균열의 발광도 끈다.
 */
UCLASS(NotBlueprintable)
class KNIGHT_API AknightMonsterGroundFire : public AActor
{
	GENERATED_BODY()

public:
	AknightMonsterGroundFire();

	/** Location(바닥)·Rotation(앞 방향)에 지대를 놓는다. Source는 효과를 거는 몬스터. */
	static AknightMonsterGroundFire* SpawnZone(UWorld* World, AActor* Source, const FVector& Location, const FRotator& Rotation,
		const FknightGroundFireZone& Zone, bool bEnraged, const FknightGroundFireInnerBoundary& InnerBoundary = {});

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ApplyEffect();
	void ApplyZoneEffectToTarget(UAbilitySystemComponent* SourceASC, AActor* Target, UAbilitySystemComponent* TargetASC,
		TSubclassOf<UGameplayEffect> EffectClass, bool bAlreadyEntered) const;

	TWeakObjectPtr<AActor> SourceActor;
	TWeakObjectPtr<UDecalComponent> Scorch;
	TWeakObjectPtr<UDecalComponent> ScorchTrail;
	TSet<TWeakObjectPtr<AActor>> EnteredTargets;
	UPROPERTY()
	FknightGroundFireZone Settings;
	FknightGroundFireInnerBoundary DamageInnerBoundary;
	FTimerHandle TickTimer;
};
