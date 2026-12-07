#pragma once

#include "CoreMinimal.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterGuardPushComponent.h"
#include "GameFramework/Actor.h"
#include "knightMonsterSpikeProjectile.generated.h"

class UAudioComponent;
class UCameraShakeBase;
class ACharacter;
class UCapsuleComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;
struct FOverlapResult;

/**
 * 한 번의 가시 비에서 대상마다 마지막으로 맞은 시각. 같은 발사에서 나온 가시들이 나눠 쓴다.
 * RehitInterval이 0보다 작으면 대상마다 한 번만 맞고, 0 이상이면 마지막으로 맞은 뒤 그 시간이 지나야 다시 맞는다.
 */
struct FknightSpikeVolleyHits
{
	TMap<TWeakObjectPtr<AActor>, double> LastHitTime;
	float RehitInterval = -1.f;
};

/** 가시 외형. 원뿔 메시 두 개를 밑면끼리 붙여 가운데가 두껍고 양끝이 뾰족한 가시를 만든다. */
struct FknightSpikeLook
{
	/** 끝이 +Z를 향하는 원뿔(엔진 기본 원뿔). */
	TObjectPtr<UStaticMesh> Mesh;
	TObjectPtr<UMaterialInterface> Material;
	/** 원뿔 하나의 스케일. 가시 전체 길이는 원뿔 높이 x Z x 2다. */
	FVector Scale = FVector::OneVector;
	/** 떨어지는 가시에 붙여 꽂혀 있는 동안까지 재생하는 효과(뜨거운 가시의 불길). 위가 +Z인 채로 붙는다. */
	TObjectPtr<UNiagaraSystem> Effect;
	/**
	 * 떨어지는 동안 가시 뒤로 늘어나는 빛 꼬리. Mesh(원뿔)를 끝이 뒤로 가게 눕혀 가시 밑면에서 뒤로 늘인다.
	 * 길이 = 가시 뒤쪽 절반 + 속도 x TrailTime. 머티리얼이 없으면 꼬리를 그리지 않는다.
	 */
	TObjectPtr<UMaterialInterface> TrailMaterial;
	float TrailTime = 0.1f;
	/** 꼬리 밑면 굵기(가시 굵기 배율). */
	float TrailWidth = 1.3f;
	/**
	 * 꽂힌 가시 표면에 달라붙어 타오르는 불길(계속 생성, 위가 +Z). 땅 위로 솟은 절반의 가운데에 붙이고,
	 * 가시 길이 / StuckEffectRefLength 배로 키운다. 가시가 식으면(Heat가 StuckEffectOffHeat 아래) 꺼진다.
	 */
	TObjectPtr<UNiagaraSystem> StuckEffect;
	float StuckEffectRefLength = 275.f;
	float StuckEffectOffHeat = 0.35f;
	bool bEnableCoolingHeat = true;
};

/** 떨어지는 가시의 착탄 설정. */
struct FknightSpikeImpact
{
	FVector Landing = FVector::ZeroVector;
	bool bPlayBackSpikeHaptic = false;
	bool bBlockPawnsWhenLanded = false;
	bool bHasLandingSurface = false;
	void ResolveLanding(const UWorld* World, const AActor* Ignore, const FVector& Location, float FallbackZ);
	float HitRadius = 150.f;
	/** 착탄점에서 위로 이 높이까지(낙하 경로)에 있는 대상이 맞는다. */
	float PathHeight = 400.f;
	TArray<TObjectPtr<UNiagaraSystem>> Effects;
	/** 떨어지기 시작할 때 가시에 붙여 재생하는 소리(바람 가르는 소리). 비우면 소리 없음. */
	TObjectPtr<USoundBase> FallSound;
	/** Effects를 스폰할 때의 크기 배율(가시가 클수록 키운다). */
	float EffectScale = 1.f;
	/** 낙하음 음높이: 떨어지기 시작할 때 X, 꽂힐 때 Y(진행에 따라 올라가 바람 가르는 소리가 다가오게 들린다). */
	FVector2D FallPitch = FVector2D(1.f, 1.f);
	/** 착탄점에서 재생하는 소리. 비우면 소리 없음. */
	TObjectPtr<USoundBase> ImpactSound;
	float ImpactPitch = 1.f;
	float ImpactVolume = 1.f;
	/** 착탄음에 겹치는 둔탁한 땅울림(무게감). 비우면 없음. */
	TObjectPtr<USoundBase> ImpactLayerSound;
	float ImpactLayerPitch = 1.f;
	float ImpactLayerVolume = 1.f;
	/** 착탄 뒤 땅에 꽂혀 있는 시간. */
	float StuckTime = 1.5f;
	/** 꽂혀 있는 마지막 이 시간 동안 가시가 땅속으로 가라앉으며 사라진다. 0이면 그대로 사라진다. */
	float SinkTime = 0.f;
	/** 마지막 이 시간 동안 자리를 유지하며 페이드한다. */
	float FadeTime = 0.f;
	/** 바닥 경고 원의 반지름. 0이면 HitRadius. 충격파가 있으면 충격파 반경까지 보여 준다. */
	float WarningRadius = 0.f;
	/** 착탄 지점에서 PlayWorldCameraShake로 흔드는 카메라. Inner 안은 최대, Outer 밖은 흔들리지 않는다. */
	TSubclassOf<UCameraShakeBase> Shake;
	float ShakeInnerRadius = 500.f;
	float ShakeOuterRadius = 4000.f;
	/** 0보다 크면 착탄 순간 착탄점 중심 이 반경의 충격파로 한 번 더 판정한다(직격으로 맞은 대상은 건너뛴다). */
	float ShockwaveRadius = 0.f;
	FknightMeleeHitParams ShockwaveHitParams;
};

/** 떨어지는 가시의 움직임. */
struct FknightSpikeFall
{
	/** 출발점에서 착탄점까지 걸리는 시간. */
	float FallTime = 0.2f;
	/** 출발점에 멈춰 끝을 착탄점 쪽으로 돌리는 시간(하늘에 걸림). 이 시간 동안 끝이 위에서 착탄 방향으로 돈다. */
	float HoldTime = 0.f;
	/** 진행 = (경과 / FallTime)^EaseExponent. 1이면 등속, 클수록 처음엔 느리고 끝에 빨라진다. */
	float EaseExponent = 1.f;
	/**
	 * 0보다 크면 착탄점 바로 위 이 높이를 조절점으로 한 곡선(2차 베지어)으로 날아온다. 옆에서 가로질러 오다가 끝에는 수직으로 내리꽂혀
	 * 비스듬히 출발해도 땅에 곧게 박힌다. 0이면 직선.
	 */
	float ArcHeight = 0.f;
};

/**
 * 몬스터가 쏘는 가시 하나. 비행 중에는 캐릭터를 통과한다.
 * - LaunchUp: 위로 곧게 솟아 Duration 뒤에 사라진다(연출만).
 * - LaunchDown: 하늘의 출발점에 잠깐 걸려 끝을 착탄점으로 돌린 뒤(HoldTime), 가속하며 착탄점에 꽂힌다. 대상에 걸리지 않고 통과해
 *   항상 땅에 박히며, 착탄 순간 낙하 경로(반지름 HitRadius, 높이 PathHeight 기둥) 안의 적대 대상을 근접 타격과 같은 규칙으로 때린다.
 *   ShockwaveRadius가 있으면 착탄점 둘레를 한 번 더 판정한다. 꽂힌 뒤에는 머티리얼 Heat(1 → 0)로 식고, 마지막 SinkTime 동안 가라앉는다.
 * 디버그: knight.Monster.DrawAttacks 1 이면 착탄 판정 캡슐을 그린다.
 */
UCLASS()
class KNIGHT_API AknightMonsterSpikeProjectile : public AActor
{
	GENERATED_BODY()

public:
	AknightMonsterSpikeProjectile();

	void SetLook(const FknightSpikeLook& Look);
	void LaunchUp(float Speed, float Duration);
	/** Launch 전에 부른다. 가드로 막혔을 때의 밀림 단계(쏜 공격의 GuardReaction). */
	void SetGuardReaction(EknightMonsterGuardReaction Reaction) { GuardReaction = Reaction; }
	/** 지금 위치에서 Impact.Landing으로 꽂힌다. Fall.HoldTime 동안은 제자리에서 끝을 돌린 뒤 떨어진다. */
	void LaunchDown(AActor* InAttacker, const FknightMeleeHitParams& InHitParams, const FknightSpikeImpact& InImpact, const FknightSpikeFall& InFall,
		const TSharedPtr<FknightSpikeVolleyHits>& InVolleyHits);

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 잔열의 루트 모션 중에도 착탄한 가시 몸통을 피해서 멈추게 한다. */
	bool BlocksCharacter(const ACharacter& Character) const;

private:
	void StartFalling();
	void TickFalling(float DeltaSeconds);
	void TickStuck(float DeltaSeconds);
	void EnablePawnBlocker();
	void SetPawnBlockerSize(float VisibleFraction);
	void FindOverlappingPawns(TArray<FOverlapResult>& Overlaps) const;
	void RefreshPawnPassThrough();
	void ClearPawnPassThrough();
	/** 낙하 진행 U(0~1)에서의 위치와 진행 방향. */
	FVector FallPoint(float U) const;
	FVector FallDirection(float U) const;
	void Land();
	void ApplyShockwave(UWorld& World, AActor& AttackerActor, TSet<TWeakObjectPtr<AActor>>& Hit);

	UPROPERTY(VisibleAnywhere, Category="Spike")
	TObjectPtr<USceneComponent> Root;

	/** 가시 앞쪽 절반(+X로 뾰족). */
	UPROPERTY(VisibleAnywhere, Category="Spike")
	TObjectPtr<UStaticMeshComponent> FrontHalf;

	/** 가시 뒤쪽 절반(-X로 뾰족). */
	UPROPERTY(VisibleAnywhere, Category="Spike")
	TObjectPtr<UStaticMeshComponent> BackHalf;

	/** 떨어지는 동안만 보이는 빛 꼬리(-X로 늘어남). */
	UPROPERTY(VisibleAnywhere, Category="Spike")
	TObjectPtr<UStaticMeshComponent> Trail;

	/** 땅에 박힌 뒤 노출된 절반에만 켜는 이동 차단. */
	UPROPERTY(VisibleAnywhere, Category="Spike")
	TObjectPtr<UCapsuleComponent> PawnBlocker;
	TArray<TWeakObjectPtr<UCapsuleComponent>> PassThroughCapsules;

	TWeakObjectPtr<AActor> Attacker;
	FknightMeleeHitParams HitParams;
	EknightMonsterGuardReaction GuardReaction = EknightMonsterGuardReaction::Light;
	FknightSpikeImpact Impact;
	TObjectPtr<UNiagaraSystem> SpikeEffect;

	/** 꽂힌 뒤 식는 연출(스칼라 Heat)을 위한 두 절반의 동적 머티리얼. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> HeatMaterials;

	/** 꽂힌 가시 표면의 불길. */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> StuckFire;
	TObjectPtr<UNiagaraSystem> StuckEffect;
	float StuckEffectRefLength = 275.f;
	float StuckEffectOffHeat = 0.35f;
	/** 꼬리 원뿔(엔진 기본 원뿔). 가시 메시와 따로 쓴다. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> TrailCone;
	void SetHeat(float Heat);

	/** 떨어지는 동안 음높이를 올리는 낙하음. */
	TWeakObjectPtr<UAudioComponent> FallAudio;

	TSharedPtr<FknightSpikeVolleyHits> VolleyHits;
	FknightSpikeFall Fall;
	float TrailTime = 0.f;
	/** 꼬리 원뿔 메시의 높이(cm, 스케일 1)와 꼬리 밑면 굵기 스케일. */
	float TrailMeshHeight = 100.f;
	float TrailWidthScale = 1.f;
	void UpdateTrail(float Speed);
	FVector Velocity = FVector::ZeroVector;
	FVector FallStart = FVector::ZeroVector;
	/** 곡선 낙하의 조절점(ArcHeight가 0이면 쓰지 않음). */
	FVector FallControl = FVector::ZeroVector;
	FQuat HoldFrom = FQuat::Identity;
	FQuat FallRotation = FQuat::Identity;
	/** 올라가는 가시: 남은 시간. 떨어지는 가시: 단계(걸림/낙하/꽂힘) 시작 뒤 지난 시간. */
	float Remaining = 0.f;
	float Elapsed = 0.f;
	/** 꽂힌 자리(가라앉기 기준). */
	FVector StuckLocation = FVector::ZeroVector;
	float SpikeLength = 0.f;
	float SpikeBlockRadius = 0.f;
	bool bCoolingHeatEnabled = true;
	bool bFalling = false;
	bool bHolding = false;
	bool bLanded = false;
};
