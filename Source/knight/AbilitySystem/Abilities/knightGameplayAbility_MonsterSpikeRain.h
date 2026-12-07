#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "Engine/TimerHandle.h"
#include "knightGameplayAbility_MonsterSpikeRain.generated.h"

class UAnimMontage;
class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;

/** 가시 비가 떨어지는 모양. */
UENUM()
enum class EknightSpikeRainPattern : uint8
{
	/** 타깃 주변에 흩뿌린다. */
	Scatter,
	/** 타깃 발밑에 차례로 떨어진다. 가시마다 경고가 뜨는 순간 타깃이 있던 자리를 노리므로, 멈춰 있으면 맞고 움직이면 뒤를 쫓아온다. */
	Track
};


/**
 * 가시 비 끝에 떨어지는 거대 가시 하나(마무리). 마지막 가시가 꽂히고 Delay 뒤에 꽂힌다. 따로 맞은 기록을 쓰므로 앞 가시에 맞았어도 맞는다.
 * 착탄점 둘레로 충격파(ShockwaveRadius)가 퍼지며, 바닥 경고 원은 충격파 반경까지 보여 준다.
 */
USTRUCT()
struct FknightSpikeRainFinale
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	bool bEnabled = false;

	/** 앞 가시 중 마지막이 꽂힌 뒤 거대 가시가 꽂힐 때까지. */
	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="s"))
	float Delay = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	FVector SpikeScale = FVector(1.6f, 1.6f, 4.8f);

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TObjectPtr<UNiagaraSystem> SpikeEffect;

	/** 착탄 효과 크기 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0.01))
	float ImpactEffectScale = 2.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	FknightMeleeHitParams HitParams;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	EknightMonsterGuardReaction GuardReaction = EknightMonsterGuardReaction::Heavy;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=1, Units="cm"))
	float HitRadius = 300.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=1, Units="cm"))
	float PathHeight = 800.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="s"))
	float WarningTime = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="s"))
	float HoldTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0.01, Units="s"))
	float FallTime = 0.45f;

	/** 0보다 크면 착탄점 둘레 이 반경을 한 번 더 판정한다(구르기 무적으로 넘기고, 가드로 막을 수 있다). */
	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="cm"))
	float ShockwaveRadius = 700.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(EditCondition="ShockwaveRadius > 0"))
	FknightMeleeHitParams ShockwaveHitParams;

	/** 비우면 앞 가시의 ImpactEffects를 쓴다. 충격파 고리는 여기에 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TArray<TObjectPtr<UNiagaraSystem>> ImpactEffects;

	/** 매우 높음(3) 품질에서 거대 가시 착탄에 추가하는 장식 효과(넓은 먼지 등). */
	UPROPERTY(EditDefaultsOnly, Category="Finale|Scalability")
	TArray<TObjectPtr<UNiagaraSystem>> EpicImpactEffects;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TObjectPtr<USoundBase> FallSound;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TObjectPtr<USoundBase> ImpactSound;

	/** 낙하음 음높이(떨어지기 시작 X → 꽂힐 때 Y). */
	UPROPERTY(EditDefaultsOnly, Category="Finale")
	FVector2D FallPitch = FVector2D(0.6f, 1.1f);

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0.1))
	float ImpactPitch = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0))
	float ImpactVolume = 1.2f;

	/** 착탄음에 겹치는 땅울림. 비우면 앞 가시의 ImpactLayerSound를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TObjectPtr<USoundBase> ImpactLayerSound;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0.1))
	float ImpactLayerPitch = 0.85f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0))
	float ImpactLayerVolume = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale")
	TSubclassOf<UCameraShakeBase> ImpactShake;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="cm"))
	float ShakeOuterRadius = 6000.f;

	UPROPERTY(EditDefaultsOnly, Category="Finale", meta=(ClampMin=0, Units="s"))
	float StuckTime = 3.0f;
};

/**
 * 등의 가시를 하늘로 쏘아 올려 타깃 주변에 떨어뜨리는 몬스터 공격(가시 비). 몽타주의 FireTime에 등에서 불꽃(LaunchEffect)과 함께
 * 가시 SpikeCount개를 위로 곧게 쏘아 올리고(화면 밖으로 사라지면 삭제), 착탄 FallTime 전에 착탄점 위 FallHeight에서 새 가시를
 * 만들어 수직으로 꽂는다(AknightMonsterSpikeProjectile). 첫 가시는 타깃이 있던 자리, 나머지는 그 주변 ScatterRadius 안에
 * 타깃 쪽으로 모이게(CenterBias) 흩어지고, LandInterval씩 늦게(0이면 거의 동시에, LandJitter만큼 흔들어) 떨어진다. 착탄 WarningTime 전부터 바닥에 원을 그려 피할 수 있게 하고, 한 번의 가시 비에서
 * 대상마다 한 번만 맞는다. 몽타주와 마지막 착탄 후 회피 유예가 모두 끝나면 어빌리티가 종료된다.
 *
 * Pattern이 Track이면 흩뿌리지 않고 SpikeCount개를 LandInterval마다 하나씩 떨어뜨린다. 각 가시는 경고가 뜨는 순간(착탄 WarningTime 전)
 * 타깃 발밑(TrackJitter 안에서 조금 흔듦)을 노리므로, WarningTime이 곧 피할 수 있는 여유다.
 *
 * 떨어지는 가시는 착탄점에서 몬스터 쪽으로 FallAngle만큼 기운 하늘(거리 FallHeight)에 생겨 ApexHoldTime 동안 끝을 돌리고,
 * FallTime 동안 가속(FallEaseExponent)하며 꽂힌다. Finale.bEnabled면 마지막에 거대 가시 하나가 충격파와 함께 꽂힌다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterSpikeRain : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterSpikeRain(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;

	/** 가시를 쏘는 시각(어빌리티 활성화 기준 월드 초). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(ClampMin=0, Units="s"))
	float FireTime = 1.3f;

	/** 마지막 착탄 이후 다음 공격을 허용하기까지의 여유(월드 초). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Recovery", meta=(ClampMin=0, Units="s"))
	float PostLandGraceTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike")
	EknightSpikeRainPattern Pattern = EknightSpikeRainPattern::Scatter;

	/** 떨어뜨릴 가시 수. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(ClampMin=1))
	int32 SpikeCount = 36;

	/** 첫 가시를 뺀 나머지가 떨어지는 범위(타깃 위치 기준 반지름). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(ClampMin=0, Units="cm"))
	float ScatterRadius = 1800.f;

	/**
	 * 클수록 타깃 쪽으로 모인다. 거리 = ScatterRadius x 난수^CenterBias. 0.5면 넓이에 고르게, 1.5면 약 63%가 반경 절반 안에 떨어진다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(ClampMin=0.1))
	float CenterBias = 1.5f;

	/** Track: 노린 자리를 이 반지름 안에서 흔든다. 가시 줄이 너무 반듯해 보이지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(ClampMin=0, Units="cm", EditCondition="Pattern == EknightSpikeRainPattern::Track"))
	float TrackJitter = 25.f;

	/**
	 * 한 번의 가시 비에서 같은 대상이 다시 맞기까지의 시간. 0보다 작으면 대상마다 한 번만 맞는다.
	 * 피격 경직보다 길면 경직이 풀린 뒤 피할 틈이 생기고, 짧으면 멈춰 있는 동안 경직이 이어진다(잔열은 짧게 두어 제자리에 서 있는 것을 벌한다).
	 * 막기·패링·무적 회피로 넘겨도 맞은 것으로 기록되어 이 시간 동안은 다음 가시를 건너뛴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Spike", meta=(Units="s"))
	float RehitInterval = -1.f;

	/** 가시를 쏘는 본. 그 위치에서 LaunchHeight만큼 위, 수평으로 LaunchSpread 안에서 출발한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch")
	FName LaunchSocket = TEXT("spine_02");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch", meta=(Units="cm"))
	float LaunchHeight = 250.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch", meta=(ClampMin=0, Units="cm"))
	float LaunchSpread = 250.f;

	/** 올라가는 가시의 속도와 사라질 때까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch", meta=(ClampMin=0, Units="cm/s"))
	float AscendSpeed = 9000.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch", meta=(ClampMin=0.01, Units="s"))
	float AscendTime = 0.3f;

	/** 발사할 때 LaunchSocket에 터뜨리는 효과(등의 불꽃). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch")
	TObjectPtr<UNiagaraSystem> LaunchEffect;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Launch", meta=(ClampMin=0.01))
	float LaunchEffectScale = 1.f;

	/** 발사부터 첫 가시가 꽂힐 때까지. 다음 가시는 LandInterval씩 늦다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0.1, Units="s"))
	float FirstLandTime = 1.6f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float LandInterval = 0.f;

	/** 가시마다 착탄을 0 ~ 이 시간만큼 무작위로 늦춘다. 동시에 꽂히는 것처럼 보이면서 생성이 몇 프레임에 나뉜다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float LandJitter = 0.05f;

	/** 떨어지는 가시가 생기는 높이(착탄점 위)와 꽂힐 때까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="cm"))
	float FallHeight = 3000.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0.01, Units="s"))
	float FallTime = 0.2f;

	/** 떨어지기 시작하는 곳을 수직에서 몬스터 쪽으로 기울이는 각도. 0이면 바로 위. 기울일수록 가시가 화면을 가로질러 날아온다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, ClampMax=80, Units="deg"))
	float FallAngle = 0.f;

	/**
	 * 출발점 방향을 몬스터 쪽에서 좌우로 이 각도만큼 무작위로 비튼다. 0이면 몬스터 쪽 그대로.
	 * 몬스터를 바라보는 플레이어 카메라에서는 정면으로 날아오는 가시가 끝만 보이므로, 비틀어야 가시가 화면을 가로지르며 길게 보인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, ClampMax=90, Units="deg"))
	float FallYawOffset = 0.f;

	/** 1이면 등속, 클수록 처음엔 느리고 끝에 빨라진다(진행 = 시간비^지수). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0.1))
	float FallEaseExponent = 1.f;

	/**
	 * 0보다 크면 착탄점 바로 위 이 높이를 조절점으로 곡선을 그리며 날아와 끝에는 수직으로 꽂힌다. 0이면 직선.
	 * FallAngle을 크게(옆에서 출발) 두어도 가시가 땅에 눕지 않고 곧게 박힌다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="cm"))
	float FallArcHeight = 0.f;

	/** 떨어지기 전 출발점에 걸려 끝을 착탄점 쪽으로 돌리는 시간. 착탄 시각은 그대로이고, 걸림은 낙하 앞에 붙는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float ApexHoldTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=1, Units="cm"))
	float HitRadius = 200.f;

	/** 착탄점에서 위로 이 높이까지(낙하 경로)에 있는 대상이 맞는다. 가시는 대상을 통과해 땅에 박힌다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=1, Units="cm"))
	float PathHeight = 400.f;

	/**
	 * 착탄 이 시간 전부터 바닥에 원을 그린다. 원 반지름은 HitRadius다. 데칼은 이 시간 동안 페이드인하므로
	 * 머티리얼이 DecalLifetimeOpacity를 쓰면 착탄이 가까울수록 진해지게(그림자처럼) 만들 수 있다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float WarningTime = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall")
	TObjectPtr<UMaterialInterface> WarningDecal;

	/** 착탄 지점에 터뜨리는 효과(충격파, 먼지). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall")
	TArray<TObjectPtr<UNiagaraSystem>> ImpactEffects;

	/** 높음(2) 이상 품질에서 착탄 지점에 추가하는 보조 효과(돌 조각, 먼지 등). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability")
	TArray<TObjectPtr<UNiagaraSystem>> HighImpactEffects;

	/** 낙하 궤적(TrailMaterial)을 켜기 시작하는 최소 이펙트 품질(0=낮음에서는 끔). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 TrailMinQuality = 1;

	/** 중간(1) 품질에서의 궤적 수명 배율(짧은 꼬리로 진행 방향만 보강). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability", meta=(ClampMin=0.05, ClampMax=2.0))
	float MediumTrailTimeMultiplier = 0.55f;

	/** 떨어지는 가시에 붙는 불길(SpikeEffect)을 켜기 시작하는 최소 이펙트 품질. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 SpikeEffectMinQuality = 2;

	/** 꽂힌 가시 표면 불길(StuckEffect)을 켜기 시작하는 최소 이펙트 품질. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 StuckEffectMinQuality = 2;

	/** 꽂힌 가시 표면의 식어 가는 열기 무늬(Heat 1 → 0)를 켜기 시작하는 최소 이펙트 품질. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Scalability", meta=(ClampMin=0, ClampMax=3))
	int32 CoolingHeatMinQuality = 3;

	/** 착탄 효과 크기 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0.01))
	float ImpactEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float StuckTime = 1.5f;

	/** 꽂혀 있는 마지막 이 시간 동안 땅속으로 가라앉는다. 0이면 그대로 사라진다. 머티리얼에 Heat(1 → 0)가 있으면 꽂힌 동안 식는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="s"))
	float SinkTime = 0.f;

	/** 착탄마다 흔드는 카메라(거리로 줄어듦). 비우면 흔들지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall")
	TSubclassOf<UCameraShakeBase> ImpactShake;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="cm"))
	float ShakeInnerRadius = 500.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Fall", meta=(ClampMin=0, Units="cm"))
	float ShakeOuterRadius = 4000.f;

	/** 가시 비 끝의 거대 가시. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Finale")
	FknightSpikeRainFinale Finale;

	/** 떨어지는 가시에 붙여 재생하는 소리. SoundEvery개마다 하나만 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound")
	TObjectPtr<USoundBase> FallSound;

	/** 착탄 지점에서 재생하는 소리. SoundEvery개마다 하나만 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound")
	TObjectPtr<USoundBase> ImpactSound;

	/** 낙하음 음높이: 떨어지기 시작할 때 X, 꽂힐 때 Y. 올라가면 바람 가르는 소리가 다가오게 들린다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound")
	FVector2D FallPitch = FVector2D(1.f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=0.1))
	float ImpactPitch = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=0))
	float ImpactVolume = 1.f;

	/** 착탄음에 겹치는 둔탁한 땅울림(가시가 클수록 무게감). 비우면 없음. ImpactSound와 같이 SoundEvery를 따른다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound")
	TObjectPtr<USoundBase> ImpactLayerSound;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=0.1))
	float ImpactLayerPitch = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=0))
	float ImpactLayerVolume = 1.f;

	/** 가시가 거의 한꺼번에 꽂히므로 모든 가시가 소리를 내면 뭉개진다. 이 개수마다 하나(첫 가시 포함)만 낸다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=1))
	int32 SoundEvery = 6;

	/** 가시 외형. 끝이 +Z이고 밑동이 Z=0인 가시 메시 두 개를 밑동끼리 붙인다(SM_Janyeol_BackSpike). SpikeScale은 가시 하나의 스케일. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	TObjectPtr<UStaticMesh> SpikeMesh;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	TObjectPtr<UMaterialInterface> SpikeMaterial;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	FVector SpikeScale = FVector(0.24f, 0.24f, 0.6f);

	/** 떨어지는 가시에 붙는 효과(뜨거운 가시의 불길). 꽂혀 있는 StuckTime 동안 함께 남는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	TObjectPtr<UNiagaraSystem> SpikeEffect;

	/** 떨어지는 동안 가시 뒤로 늘어나는 빛 꼬리(가시 메시를 늘여 쓴다). 비우면 꼬리 없음. 길이 = 가시 절반 + 속도 x TrailTime. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Look", meta=(ClampMin=0, Units="s"))
	float TrailTime = 0.1f;

	/** 꼬리 밑면 굵기(가시 굵기 배율). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look", meta=(ClampMin=0.1))
	float TrailWidth = 1.3f;

	/** 꽂힌 가시 표면에 달라붙어 타오르는 불길(계속 생성). 땅 위로 솟은 절반의 가운데에 붙고, 가시가 식으면 꺼진다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look")
	TObjectPtr<UNiagaraSystem> StuckEffect;

	/** StuckEffect를 만든 기준 가시 길이(절반, cm). 가시가 이보다 길면 그만큼 키운다(거대 가시). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look", meta=(ClampMin=1, Units="cm"))
	float StuckEffectRefLength = 275.f;

	/** 가시가 이 Heat(1 → 0) 아래로 식으면 표면 불길을 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Look", meta=(ClampMin=0, ClampMax=1))
	float StuckEffectOffHeat = 0.35f;

private:
	UFUNCTION()
	void HandleFire();

	UFUNCTION()
	void HandleMontageFinished();

	UFUNCTION()
	void HandleMontageAborted();

	void HandleRecoveryFinished();
	void FinishIfReady();

	FTimerHandle RecoveryTimer;
	bool bMontageFinished = false;
	bool bRecoveryFinished = false;
};
