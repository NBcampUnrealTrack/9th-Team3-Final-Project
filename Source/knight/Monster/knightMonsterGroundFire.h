#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightMonsterGroundFire.generated.h"

class UGameplayEffect;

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

	/** 지대 안에 있는 동안 Interval마다 다시 거는 효과(화상처럼 기간이 있고 다시 걸면 갱신되는 효과). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled"))
	TSubclassOf<UGameplayEffect> Effect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground Fire", meta=(EditCondition="bEnabled", ClampMin=0.1, Units="s"))
	float Interval = 0.5f;
};

/**
 * 바닥 잔불 피해 지대. 몬스터가 아닌 캐릭터가 상자 안에 있으면 Interval마다 Effect를 건다(소스는 몬스터).
 * 구르기 무적(State.Invulnerable) 중에는 걸지 않아 굴러서 건널 수 있다. Duration이 지나면 스스로 사라진다. 판정만 하고 보이는 것은 없다.
 */
UCLASS(NotBlueprintable)
class KNIGHT_API AknightMonsterGroundFire : public AActor
{
	GENERATED_BODY()

public:
	AknightMonsterGroundFire();

	/** Location(바닥)·Rotation(앞 방향)에 지대를 놓는다. Source는 효과를 거는 몬스터. */
	static AknightMonsterGroundFire* SpawnZone(UWorld* World, AActor* Source, const FVector& Location, const FRotator& Rotation,
		const FknightGroundFireZone& Zone, bool bEnraged);

protected:
	virtual void BeginPlay() override;

private:
	void ApplyEffect();

	TWeakObjectPtr<AActor> SourceActor;
	FknightGroundFireZone Settings;
	FTimerHandle TickTimer;
};
