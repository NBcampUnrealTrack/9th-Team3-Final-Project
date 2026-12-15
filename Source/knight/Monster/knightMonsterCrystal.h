#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayTagContainer.h"
#include "GenericTeamAgentInterface.h"
#include "Combat/knightCombatTypes.h"
#include "GameFramework/Actor.h"
#include "Interfaces/CombatInterface.h"
#include "KnightCombatHaptics.h"
#include "Monster/knightMonsterGuardPushComponent.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightMonsterCrystal.generated.h"

class AknightMonsterCharacterBase;
class ACharacter;
class UAbilitySystemComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;
class UAudioComponent;
class UCameraShakeBase;
class UDecalComponent;
class UNiagaraComponent;
class USoundBase;
class UStaticMeshComponent;
class USphereComponent;
class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;
class UPointLightComponent;
class UknightRockApproachCameraModifier;
struct FGameplayEffectSpec;

UENUM(BlueprintType)
enum class EknightCrystalState : uint8
{
	/** 엄폐물. 몬스터 범위 공격(엄폐를 켠 공격)을 막는다. 맞으면 튕겨 낸다. */
	Normal,
	/** 공격을 막아 오염됨(보랏빛 맥동). 플레이어 강공격 한 번에 폭발 예고로 넘어간다. 시간이 지나면 Normal. */
	Contaminated,
	/** 폭발 예고(PrimeTime). 이 동안은 더 맞지 않는다. */
	Priming,
	/** 파괴되어 엄폐와 충돌이 사라진 상태. */
	Broken
};

/**
 * 던질 바위가 생기는 연출(흑관 바위 던지기). 바위 조각(FractureChunks)이 동굴 벽 쪽에서 뜯겨 날아와 제자리에 맞물리며 바위가 된다.
 * 던지는 어빌리티가 정해 넘긴다.
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightThrownRockForm
{
	GENERATED_BODY()

	/** 조각이 날아와 바위가 다 맞물리기까지. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0.2, Units="s"))
	float FormTime = 1.4f;

	/** 조각이 출발할 벽을 찾는 거리. 벽이 없으면 FallbackDistance에서 출발한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0, Units="cm"))
	float WallSearchDistance = 6000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0, Units="cm"))
	float FallbackDistance = 3500.f;

	/** 뭉치는 동안 바위 가운데에 붙여 트는 이펙트(빨려 드는 돌풍, 검보라 불꽃). 계속 생성하는 시스템이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TObjectPtr<UNiagaraSystem> FormEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0.01))
	float FormEffectScale = 1.f;

	/** 뭉치는 곳 가운데의 공간 왜곡. 바위가 날아갈 때까지 남는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TObjectPtr<UNiagaraSystem> CoreDistortion;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0.01))
	float CoreDistortionScale = 1.f;

	/** 다 맞물리는 순간 가운데에서 한 번 터뜨리는 이펙트(충격파). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TArray<TObjectPtr<UNiagaraSystem>> FormBurstEffects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0.01))
	float FormBurstScale = 1.f;

	/** 조각이 벽에서 뜯겨 나갈 때 그 자리에 내는 흙먼지. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TObjectPtr<UNiagaraSystem> WallDustEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0.01))
	float WallDustScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TObjectPtr<USoundBase> FormSound;

	/** 다 맞물리는 순간 카메라 흔들림(거리로 줄어든다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form")
	TSubclassOf<UCameraShakeBase> FormCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Form", meta=(ClampMin=0, Units="cm"))
	float FormCameraShakeRadius = 4000.f;

	/** 다 뭉친 뒤 조준하는 동안 공중에서 흔들리는 폭. 발사가 가까울수록 커진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0, Units="cm"))
	float AimShakeMin = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0, Units="cm"))
	float AimShakeMax = 28.f;

	/** 흔들림이 AimShakeMin에서 AimShakeMax까지 커지는 시간(조준 시간과 맞춘다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0.01, Units="s"))
	float AimShakeRampTime = 1.5f;

	/** 조준하는 동안 바닥면을 타깃 쪽으로 돌리는 빠르기(클수록 빨리 돈다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0))
	float AimTurnSpeed = 3.f;

	/** 조준하는 동안 바닥면 방향을 축으로 천천히 도는 속도(살짝 회전). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(Units="deg"))
	float AimSpinRate = 25.f;

	/** 조준하는 동안 바위에서 떨어지는 흙가루·부스러기(계속 생성). 발사할 때 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim")
	TObjectPtr<UNiagaraSystem> AimDebrisEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0.01))
	float AimDebrisScale = 1.f;

	/** 가운데 왜곡이 흔들림 박자에 맞춰 커졌다 작아지는 정도(비율). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0))
	float DistortionPulse = 0.3f;

	/** 다 뭉쳤을 때와 섬광이 시작될 때 트는 낮은 진동(럼블) 카메라 흔들림. 거리로 줄어든다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim")
	TSubclassOf<UCameraShakeBase> AimCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aim", meta=(ClampMin=0, Units="cm"))
	float AimCameraShakeRadius = 3500.f;

	/**
	 * 회오리: 흙먼지 몸통(큰 먼지 덩이 SwirlDustPuffs + 바람에 쓸린 먼지 줄기 SwirlDustStreaks)이 깔때기 모양으로 감아 돌며 조여 들고,
	 * 그 속으로 돌멩이(조각 메시를 줄인 것)가 빨려 들어 바위에 합쳐진다. 반지름이 줄수록 빨리 돈다.
	 * 돌멩이 대부분(SwirlWallShare)은 동굴 벽에서 뜯겨 멀리서 날아오고, 일부(SwirlFloorShare)는 바위 아래 바닥에서 뜯겨 오른다.
	 * 큰 돌(SwirlBigShare)은 덜 돌고 무겁게 흔들리며, 보통 돌 일부(SwirlFlingShare)는 끝까지 못 들어가고 튕겨 나가 떨어진다.
	 * 궤적 선은 그리지 않는다: 돌은 모션 블러로, 큰 돌 뒤에만 짧은 굴절 띠(SwirlWarpMaterial).
	 * 뭉치기 시작부터 SwirlTime 동안 생기되 앞쪽 FormTime에 몰리고, 섬광이 시작되면 더 생기지 않는다(남은 것이 마저 빨려 든다).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0))
	int32 SwirlPebbles = 70;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.1, Units="s"))
	float SwirlTime = 2.9f;

	/** 공중에서 출발하는 돌멩이의 반지름(cm), 바닥에서 뜯기는 것은 바위 아래 이 반지름 띠에서. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlRadius = FVector2D(1000.0, 2400.0);

	/** 가운데에 닿기까지 감아 도는 바퀴 수. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlTurns = FVector2D(1.2, 2.2);

	/** 출발해서 가운데에 닿기까지(회오리 시간, 초). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlTravelTime = FVector2D(0.7, 1.05);

	/** 회오리 축이 수직에서 기운 각도(던질 때마다 기우는 방향은 무작위). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(Units="deg"))
	float SwirlTilt = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, ClampMax=1))
	float SwirlWallShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, ClampMax=1))
	float SwirlFloorShare = 0.15f;

	/** 벽에서 뜯겨 오는 돌멩이의 감아 도는 바퀴 수와 걸리는 시간(먼 길이라 덜 돌고 더 오래). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlWallTurns = FVector2D(0.6, 1.2);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlWallTravelTime = FVector2D(1.1, 1.6);

	/** 보통 돌멩이 크기(조각 메시 대비 배율). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlPebbleScale = FVector2D(0.12, 0.3);

	/** 큰 돌 비율과 크기. 큰 돌은 덜 돌고 더 오래, 더 크게 흔들리며 들어온다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, ClampMax=1))
	float SwirlBigShare = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	FVector2D SwirlBigScale = FVector2D(0.5, 0.85);

	/** 보통 돌멩이 가운데 끝까지 못 들어가고 궤도에서 튕겨 나가 떨어지는 비율. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, ClampMax=1))
	float SwirlFlingShare = 0.15f;

	/** 난류: 궤도가 출발 반지름의 이 비율만큼 흔들린다(가운데로 갈수록 잦아든다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0))
	float SwirlTurbulence = 0.08f;

	/** 박자(회오리 시간이 흐르는 배율): 뭉치기 시작 → 뭉치기 끝으로 가속, 조준하는 동안. 섬광에서는 다시 끝 배율로 빨려 든다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.05))
	float SwirlTempoStart = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.05))
	float SwirlTempoPeak = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.05))
	float SwirlTempoAim = 0.8f;

	/** 먼지 몸통: 큰 흙먼지 덩이 수와 재질(꼭짓점 색 = 먼지색·불투명도, UV 0~1 한 장). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust", meta=(ClampMin=0))
	int32 SwirlDustPuffs = 90;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust")
	TObjectPtr<UMaterialInterface> SwirlDustMaterial;

	/** 바람결: 바람에 쓸린 가는 먼지 줄기 수와 재질(2x2 묶음 텍스처, 위쪽 두 칸을 쓴다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust", meta=(ClampMin=0))
	int32 SwirlDustStreaks = 60;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust")
	TObjectPtr<UMaterialInterface> SwirlStreakMaterial;

	/** 먼지가 출발하는 반지름(cm)과 덩이 크기(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust")
	FVector2D SwirlDustRadius = FVector2D(400.0, 1800.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust")
	FVector2D SwirlDustSize = FVector2D(180.0, 420.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust")
	FLinearColor SwirlDustColor = FLinearColor(0.32f, 0.26f, 0.2f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust", meta=(ClampMin=0, ClampMax=1))
	float SwirlDustOpacity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust", meta=(ClampMin=0, ClampMax=1))
	float SwirlStreakOpacity = 0.3f;

	/** 큰 돌 뒤의 굴절 띠 재질(꼭짓점 색 알파 = 세기, 선 단면이 볼록하게 휜 법선으로 뒤를 일그러뜨린다)과 폭·길이(지나온 시간). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	TObjectPtr<UMaterialInterface> SwirlWarpMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, Units="cm"))
	float SwirlWarpWidth = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.01, Units="s"))
	float SwirlTrailTime = 0.16f;

	/** 먼지 덩이 가운데 바닥에서 출발하는 비율(바닥 흙먼지가 쓸려 와 회오리로 빨려 올라간다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Dust", meta=(ClampMin=0, ClampMax=1))
	float SwirlFloorDustShare = 0.35f;

	/** 동굴 진동: 뭉치는 동안 벽 위쪽 여러 곳에서 흙과 잔돌이 흘러내린다(일회성 이펙트, 로컬 +X = 벽면 법선). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment")
	TObjectPtr<UNiagaraSystem> WallTrickleEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment", meta=(ClampMin=0))
	int32 WallTrickleCount = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment", meta=(ClampMin=0.01))
	float WallTrickleScale = 1.6f;

	/** 가운데 빛: 그림자를 드리우는 점광. 도는 돌의 그림자가 벽·바닥을 훑는다. 박자에 맞춰 세지고(뭉치기 끝·섬광) 발사하면 꺼진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment", meta=(ClampMin=0, Units="lm"))
	float CoreLightIntensity = 20000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment")
	FLinearColor CoreLightColor = FLinearColor(0.4f, 0.12f, 1.f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl|Environment", meta=(ClampMin=0, Units="cm"))
	float CoreLightRadius = 4500.f;

	/** 벽·바닥에서 돌멩이가 뜯겨 나갈 때 그 자리에 내는 흙먼지(로컬 +X = 뜯긴 면의 법선). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl")
	TObjectPtr<UNiagaraSystem> SwirlLiftEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0.01))
	float SwirlLiftScale = 0.35f;

	/** 벽에서 날아오는 조각도 후반에 회오리에 잡혀 이 반지름에서 이 바퀴만큼 감아 돌며 맞물린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0, Units="cm"))
	float ChunkSwirlRadius = 800.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Swirl", meta=(ClampMin=0))
	float ChunkSwirlTurns = 0.6f;
};

/** 던진 바위가 날아가 부딪힐 때의 판정과 연출. 던지는 어빌리티가 정해 넘긴다(어빌리티가 끝난 뒤에 박혀도 그대로 쓴다). */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightThrownRockImpact
{
	GENERATED_BODY()

	/** 날아가는 속도. 조준점(섬광이 시작될 때 타깃 몸통)을 지나 땅에 박힐 때까지 곧게 날아간다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=1, Units="CentimetersPerSecond"))
	float Speed = 6000.f;

	/** 날아가는 동안 바위 가운데에서 이 반경 안에 들어온 플레이어를 들이받는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm"))
	float BodyRadius = 260.f;

	/** 박히는 자리에서 이 반경 안의 플레이어를 때린다(날아오며 이미 맞은 대상은 빼고). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm"))
	float Radius = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	FknightMeleeHitParams HitParams;

	/** 실제로 맞은(회피·패링 제외) 플레이어를 날리는 수평 속도. 날아오다 맞으면 바위가 가던 방향으로, 박힐 때 맞으면 바깥으로. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float KnockbackSpeed = 1800.f;

	/** 가드로 막은 플레이어의 가드 반응(밀림 애니메이션 크기). 바위는 막아도 무겁다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Guard")
	EknightMonsterGuardReaction GuardReaction = EknightMonsterGuardReaction::Heavy;

	/**
	 * 가드로 막은 플레이어를 바위가 박힐 자리(조준선이 땅에 닿는 곳, 보통 막은 사람 바로 뒤)에서 먼 쪽으로 미는 거리.
	 * 이 거리로 그 자리(엄폐 반경 + 캡슐) 밖에 못 나가면 그 밖까지 민다. 막은 플레이어가 박히는 바위 속에 끼이지 않게 한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Guard", meta=(ClampMin=0, Units="cm"))
	float GuardPushDistance = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Guard", meta=(ClampMin=0.05, Units="s"))
	float GuardPushTime = 0.35f;

	/** 바닥보다 이만큼 아래에 박힌다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm"))
	float EmbedDepth = 80.f;

	/** 날아가다 맞은 면이 이보다 덜 위를 보면(법선 Z) 바닥이 아니라 벽으로 본다. 0.5 = 60도보다 가파르면 벽. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Wall", meta=(ClampMin=0, ClampMax=1))
	float MinEmbedFloorNormalZ = 0.5f;

	/**
	 * 벽(투명 외곽벽, 게이트, 가파른 암벽, 돌출부 아랫면)에 막히면 벽에서 엄폐 반경 + 이만큼 떨어진 자리까지만 날아간 뒤
	 * 그 아래 보이는 바닥으로 떨어져 박힌다. 아래에 바닥이 없으면 부서진다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Wall", meta=(ClampMin=0, Units="cm"))
	float WallDropClearance = 40.f;

	/** 벽 앞에서 바닥을 찾는 최대 깊이. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Wall", meta=(ClampMin=100, Units="cm"))
	float MaxWallDropHeight = 4000.f;

	/** 벽 앞에서 바닥까지 떨어지는 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Wall", meta=(ClampMin=100, Units="cm/s"))
	float WallDropSpeed = 3500.f;

	/** 착지 지점이 이미 서 있는 바위와 겹치면 박히지 않고 부서진다(판정은 그대로). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	bool bShatterOnRock = true;

	/**
	 * 날아가다 서 있는 바위에 부딪히면 그 자리에서 막혀 부서진다. 부딪힌 바위도 부서지고(피해 없음), 오염된 바위였으면 바로 터진다.
	 * 맵에 놓인 바위는 터진 바위처럼 잠시 뒤 다시 솟아오른다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	bool bCollideWithRocks = true;

	/** 날아가는 바위가 서 있는 바위에 닿았다고 보는 반경(바위 가운데 기준). 0이면 가운데에서 앞쪽 끝(바닥면)까지 거리를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm", EditCondition="bCollideWithRocks"))
	float RockHitRadius = 0.f;

	/** 발사부터 바위에 붙여 트는 소리(바람 가르는 소리). 박힐 때 짧게 줄여 끊는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TObjectPtr<USoundBase> FlySound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TObjectPtr<USoundBase> EmbedSound;

	/** 날아가는 동안 TrailSpacing마다 진행 방향(로컬 X)으로 돌려 남기는 궤적 한 토막. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Trail")
	TObjectPtr<UNiagaraSystem> TrailEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Trail", meta=(ClampMin=50, Units="cm"))
	float TrailSpacing = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Trail", meta=(ClampMin=0.01))
	float TrailScale = 1.f;

	/** 발사 순간 바위 뒤에서 터뜨리는 이펙트(진행 방향과 수직인 고리 충격파). 로컬 +Z가 진행 방향이 되게 돌려 스폰한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Launch")
	TArray<TObjectPtr<UNiagaraSystem>> LaunchBurstEffects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Launch", meta=(ClampMin=0.01))
	float LaunchBurstScale = 1.f;

	/** 날아가는 동안 바위에 붙여 두는 이펙트(공기 왜곡 리본). 박힐 때 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Trail")
	TObjectPtr<UNiagaraSystem> FlightAttachedEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Trail", meta=(ClampMin=0.01))
	float FlightAttachedScale = 1.f;

	/**
	 * 날아오는 동안의 흙먼지(지면 후류·흙 꼬리) 재질. 회오리 먼지와 같은 방식(꼭짓점 색 = 먼지색·불투명도)으로 바위가 직접 그린다.
	 * 지면 후류: 바위 아래 WakeHeight 안에 바닥이 있으면 WakeSpacing마다 흙먼지가 양옆·뒤로 밀려 일어난다(낮게 날수록 진함).
	 * 흙 꼬리: TailSpacing마다 바위 뒤로 굵게 끌린다. 부스러기: ShedSpacing마다 바위 조각 메시를 줄인 잔돌이 털려 떨어진다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight")
	TObjectPtr<UMaterialInterface> FlightDustMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight")
	FLinearColor FlightDustColor = FLinearColor(0.34f, 0.27f, 0.2f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="cm"))
	float WakeHeight = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="cm"))
	float WakeSpacing = 140.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight")
	FVector2D WakeSize = FVector2D(220.0, 480.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, ClampMax=1))
	float WakeOpacity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="cm"))
	float TailSpacing = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight")
	FVector2D TailSize = FVector2D(200.0, 380.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, ClampMax=1))
	float TailOpacity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="cm"))
	float ShedSpacing = 220.f;

	/** 털리는 잔돌 크기(조각 메시 대비 배율). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight")
	FVector2D ShedScale = FVector2D(0.05, 0.14);

	/** 출발 가속: 발사 순간 Speed의 (1 + LaunchBoost)배로 튀어 나갔다가 LaunchBoostTime(초)에 걸쳐 제 속도로 가라앉는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0))
	float LaunchBoost = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0.01, Units="s"))
	float LaunchBoostTime = 0.12f;

	/** 접근 압박: 바위가 이 거리 안으로 들어오면 내 카메라 시야각이 넓어지고(도) 낮게 떨린다(도). 가까울수록 세다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="cm"))
	float ApproachRadius = 4500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="deg"))
	float ApproachFOV = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0, Units="deg"))
	float ApproachShake = 0.4f;

	/** 비행 소리 도플러: 다가올 때 음이 (1 + 이 값)배까지 오르고 멀어질 때 내려간다. 가까울수록 FlyVolumeNear배까지 커진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0))
	float DopplerStrength = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Flight", meta=(ClampMin=0))
	float FlyVolumeNear = 1.6f;

	/** 바닥면부터 꽂힌 바위가 일어서는 시간과 다 선 뒤 날아온 쪽으로 기운 각도. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0.01, Units="s"))
	float SettleTime = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, ClampMax=45, Units="deg"))
	float SettleTilt = 12.f;

	/** 박히는 순간 바닥에서 터뜨리는 이펙트(흙먼지, 충격파). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TArray<TObjectPtr<UNiagaraSystem>> ImpactEffects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0.01))
	float ImpactEffectScale = 1.f;

	/** 플레이어를 들이받는 순간 그 자리에서 터뜨리는 이펙트. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TObjectPtr<UNiagaraSystem> BodyHitEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0.01))
	float BodyHitEffectScale = 1.f;

	/**
	 * 박힌 자리 바닥 균열 데칼(바닥 기울기에 맞춰 투영). CrackTime 동안 머티리얼의 DecalLifetimeOpacity가 1 → 0으로 줄어드는 것을
	 * 진행 시계로 쓴다. 잔광·유지·페이드 구간은 머티리얼 파라미터로 나눈다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crack")
	TObjectPtr<UMaterialInterface> CrackDecal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crack", meta=(ClampMin=0, Units="cm"))
	float CrackRadius = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crack", meta=(ClampMin=0, Units="s"))
	float CrackTime = 3.f;

	/** 균열·파인 자국 데칼을 바닥면 앞뒤로 투영하는 깊이. 깊으면 옆 바위·벽에도 묻는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crack", meta=(ClampMin=10, Units="cm"))
	float DecalProjectionDepth = 250.f;

	/**
	 * 박힌 자리에 까는 파인 자국 데칼(바위가 남아 있는 동안 유지, 바닥 기울기에 맞춰 투영). CraterMesh가 있으면 메시가 바닥에 맞지 않을 때만
	 * (굴곡, 벽, 경사) 메시 대신 깐다. 바위가 부서지거나 사라질 때 CraterFadeTime 동안 사라진다
	 * (머티리얼은 DecalLifetimeOpacity를 불투명도에 곱한다). 날아온 방향으로 CraterStretch배 길쭉하다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater")
	TObjectPtr<UMaterialInterface> CraterDecal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0, Units="cm"))
	float CraterRadius = 380.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=1))
	float CraterStretch = 1.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0.01, Units="s"))
	float CraterFadeTime = 1.f;

	/**
	 * 박힌 자리의 깨진 돌바닥 메시(가운데는 파이고, 테두리 판석은 들려 솟고, 돌 조각이 흩어진 크레이터). 날아간 방향을 메시 X+로 놓고
	 * CraterMeshScale배로 깐다. 박히는 순간 CraterRiseTime 동안 땅에서 솟구치고, 바위가 사라질 때 머티리얼 Fade(1 → 0)로 함께 사라진다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater")
	TObjectPtr<UStaticMesh> CraterMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0.01))
	float CraterMeshScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0, Units="s"))
	float CraterRiseTime = 0.12f;

	/** 크레이터 높이 배율(테두리가 솟는 정도). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0.05))
	float CraterHeightScale = 0.6f;

	/** 바닥 평면에서 이만큼 묻는다(바닥이 울퉁불퉁해도 가장자리가 뜨지 않게). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0, Units="cm"))
	float CraterSink = 6.f;

	/**
	 * 크레이터 메시 자리의 바닥이 평면에서 이보다 더 벗어나면(턱, 패인 곳) 메시는 뜨거나 파묻히므로 CraterDecal을 대신 깐다.
	 * 둘레 두 겹 고리 16점으로 잰다. 벽·가파른 면에 닿거나 바닥을 못 찾아도 데칼로 바꾼다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Crater", meta=(ClampMin=0, Units="cm"))
	float CraterMeshMaxGap = 25.f;

	/** 박힌 뒤 바위를 붙들던 기운이 빠져나가는 이펙트(마법 풀림). 바위 가운데에서 한 번 터뜨린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Release")
	TObjectPtr<UNiagaraSystem> ReleaseEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Release", meta=(ClampMin=0.01))
	float ReleaseEffectScale = 1.f;

	/** 박힌 뒤 균열 빛(머티리얼 Prime)이 꺼지기까지. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Release", meta=(ClampMin=0.01, Units="s"))
	float GlowFadeTime = 0.6f;

	/** 박히는 순간 카메라 흔들림(거리로 줄어든다). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TSubclassOf<UCameraShakeBase> ImpactCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm"))
	float ImpactCameraShakeRadius = 4500.f;

	/** 박히는 순간 카메라 흔들림 세기 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0))
	float ImpactCameraShakeScale = 1.f;

	/** 플레이어를 들이받을 때 카메라 흔들림(그 자리에서 최대 세기). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	TSubclassOf<UCameraShakeBase> BodyHitCameraShake;
};

/**
 * 흑관 환경 기믹의 결정. 평소엔 몬스터 범위 공격의 엄폐물이고, 공격을 실제로 막은 결정은 오염된다. 오염된 결정을 플레이어가
 * 강공격으로 치면 PrimeTime 뒤 터지고, 범위 안의 플레이어는 피해를 입고(구르기로 피함), 범위 안의 몬스터는 분노가 풀리며
 * 탈진하고 가장 가까운 부위에 피해를 받는다.
 *
 * - 플레이어 근접 판정에 맞도록 ASC + CombatInterface + 몬스터 팀을 갖는다(플레이어 코드는 그대로). 몬스터 팀이라
 *   몬스터 공격에는 맞지 않는다.
 * - 플레이어 캡슐·투사체와 몬스터 캡슐을 막는다(bBlockMonsters). 땅에 서는 순간 몸이 겹친 몬스터만 벗어날 때까지 통과시킨다. 내비게이션에는 영향이 없다.
 */
UCLASS(Blueprintable)
class KNIGHT_API AknightMonsterCrystal : public AActor, public IAbilitySystemInterface, public ICombatInterface, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AknightMonsterCrystal();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual FGenericTeamId GetGenericTeamId() const override;
	virtual bool CanReceiveHit(const AActor* Attacker) const override;

	/** 몬스터 범위 공격을 막을 수 있는가(터지지 않은 결정). */
	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	bool IsCover() const { return State != EknightCrystalState::Broken; }
	float GetCoverRadius() const { return CoverRadius; }
	/** 이 몬스터의 캡슐을 지금 막는지(땅에 서 있고, bBlockMonsters이고, 겹쳐서 잠시 통과시키는 중이 아님). 몬스터 이동이 바위를 돌아갈 때 쓴다. */
	bool BlocksMonster(const AActor& Monster) const;
	/** 몬스터가 바위를 돌아갈 때 피해야 하는 반경(위에서 본 반지름). 엄폐 반경과 몬스터 전용 벽(MonsterWallA/B) 중 더 먼 쪽. */
	float GetMonsterBlockRadius() const;
	float GetExplosionRadius() const { return ExplosionRadius; }
	/** 몬스터가 폭발에 휘말리는 반경(MonsterExplosionRadius, 0이면 ExplosionRadius). */
	float GetMonsterExplosionRadius() const { return MonsterExplosionRadius > 0.f ? MonsterExplosionRadius : ExplosionRadius; }

	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	EknightCrystalState GetState() const { return State; }

	/** 공격을 막았을 때 부른다. Normal이면 오염되고, 이미 오염돼 있으면 오염 시간을 다시 센다. Source는 막은 공격의 몬스터(분노가 끝나는 때를 보고 복구한다). */
	void Contaminate(AknightMonsterCharacterBase* Source);

	/** 폭발 예고를 시작한다(디버그·테스트용으로도 쓴다). Contaminated일 때만. */
	void StartPrime();

	/**
	 * 던질 바위로 쓴다(흑관 바위 던지기). 공중 Center(바위 바닥 기준점)에서 조각이 동굴 벽 쪽에서 날아와 맞물리며 바위가 되고,
	 * 그 뒤 AimTarget 쪽으로 돌며 공중에서 흔들린다. StartFlash로 균열이 번쩍이고 Launch로 날아간다. 떠 있는 동안과 날아가는 동안은
	 * 엄폐물이 아니고 맞지도 않는다(Broken 상태로 둔다). 던진 바위는 Lifetime 뒤 부서져 사라지고, 터지거나 거둬져도 복구하지 않는다.
	 */
	void BeginForm(const FVector& Center, AActor* AimTarget, float Lifetime, const FknightThrownRockForm& Form);

	/** 발사 직전 균열이 Duration 동안 차오르며 번쩍인다(머티리얼 Prime). 다 뭉친 뒤에만. */
	void StartFlash(float Duration);

	/** 일제 투척 예고 동안 이동하는 타깃 대신 확정된 조준점을 바라본다. */
	void LockThrowAim(const FVector& Aim);

	/** 현재 발사 경로에서 바닥에 닿을 위치를 미리 검사한다. */
	bool PredictThrowLanding(const FVector& Aim, const FknightThrownRockImpact& InImpact, FVector& OutStart, FVector& OutLanding) const;

	/** 조준점 Aim(월드)을 지나 땅에 박힐 때까지 곧게 날아간다. 날아오며 플레이어를 들이받고, 박힐 때 Impact.Radius 안을 때린다. */
	void Launch(AActor* Thrower, const FVector& Aim, const FknightThrownRockImpact& Impact,
		EKnightHapticEvent InLandingHaptic = EKnightHapticEvent::Count);

	/** 다 뭉쳐 조준 중인가(던질 수 있는가). */
	bool IsReadyToLaunch() const { return ThrowPhase == EThrowPhase::Aiming; }

	/**
	 * 피해 없이 부서진다(던지기 전에 공격이 끊길 때, 던진 바위 수가 상한을 넘을 때, 수명이 다할 때, 던진 바위에 맞았을 때).
	 * 던진 바위는 사라지고, 맵에 놓인 바위는 터진 바위처럼 잠시 뒤 다시 솟아오른다.
	 */
	void Crumble();

	/** 연결 중에는 오염 만료와 투척 수명만 유예한다. 이미 시작된 폭발 예고는 계속된다. */
	void SetAbsorptionHeld(bool bHeld);

	/** 방출 성공 후 남은 바위를 정리한다. 자동 복구가 켜진 배치 바위만 다시 솟는다. */
	void ResetAfterCrystalAbsorb(AknightMonsterCharacterBase& Monster, float EnragedRestoreDelay);

	/** 날아온 바위에 맞았다. 오염된(폭발 예고 중 포함) 바위는 바로 터지고, 일반 바위는 피해 없이 부서진다. */
	void ShatterByThrownRock();

	/** 던진 바위인가(떠 있거나 날아가는 중 포함). */
	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	bool IsThrown() const { return bThrown; }

	/** 떠 있거나 날아가는 중인가. */
	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	bool IsAirborne() const { return ThrowPhase != EThrowPhase::None; }

	/**
	 * 몬스터가 거둬 간다(흑관 결정 거두기). 터지지 않은 결정(Normal, Contaminated)만 폭발 없이 사라지고, 터진 결정처럼 오염시킨 몬스터가
	 * 일반 상태로 돌아오면 자동 복구 설정을 따른다. 씨앗은 사라진다. 거뒀으면 true.
	 */
	bool Absorb();

	/** Hold placed rocks underground throughout the final pattern, including primed and regrowing rocks. */
	void SetCollapseAbsorbed(bool bAbsorbed);
	bool LaunchCollapsePillar(const FVector& Aim, const FknightThrownRockImpact& Settings);
	void AdvanceCollapsePillar(float FlightAlpha);
	void ShowCollapseSweepImpact();
	void BlockCollapseSweep();
	void LightCollapsePillar();
	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	int32 GetCollapseBlocksLeft() const { return CollapseBlocksLeft; }

	/** Normal로 되돌린다. 터져 있던 바위는 예고 뒤 땅속에서 솟아오르고, 서 있던 바위(디버그)는 상태만 바뀐다. 씨앗은 사라진다. */
	void Restore();

	/**
	 * 기운이 빠져나가는 정도(0~1, 흑관 결정 거두기). 머티리얼 DrainParameter로 넘겨 오염 균열만 밝게 숨 쉬게 한다(결정 전체가 아니라).
	 * 거둬지거나 터지면 0으로 돌아간다.
	 */
	void SetDrain(float InDrain);
	float GetDrain() const { return Drain; }

	/** 오염 균열이 번지기 시작한 자리 근처의 표면 한 점(월드). 오염된 적이 없으면 정면 ContaminationOriginHeight 높이. Spread는 그 둘레로 흩는 반경(cm). */
	FVector GetCrackPoint(float Spread) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** 상태가 바뀔 때. Blueprint에서 이펙트·소리를 덧붙인다. */
	UFUNCTION(BlueprintImplementableEvent, Category="Knight|Crystal")
	void OnCrystalStateChanged(EknightCrystalState NewState);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem;

	/**
	 * 몬스터 캡슐만 막는 바위 둘레 구 2개(MonsterWall 채널). 플레이어·카메라·투사체·근접 판정은 통과해 바위 바로 옆까지 붙을 수 있고,
	 * 몸이 큰 몬스터는 울퉁불퉁한 메시 대신 매끈한 구면에 미끄러져 바위에 파묻히거나 모서리에서 떨지 않는다.
	 * 반지름이 1cm 이하면 끈다(기본). 던진 바위는 쓰지 않는다. 길쭉한 바위는 긴 축 양끝에 하나씩 둔다.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<USphereComponent> MonsterWallA;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<USphereComponent> MonsterWallB;

	/** 엄폐 반경(위에서 본 반지름). 메시 굵기에 맞춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=1, Units="cm"))
	float CoverRadius = 200.f;

	/**
	 * 몬스터 캡슐도 바위에 막혀 미끄러진다. 끄면 몬스터가 바위를 통과한다(이전 동작).
	 * 바위가 땅에 서는 순간(복구로 솟아오르기, 던진 바위 착지) 이미 몸이 겹친 몬스터는 벗어날 때까지만 통과시킨다(끼이거나 튕기지 않게).
	 * 내비메시에는 그대로 영향이 없어서, 바위 쪽으로 가던 몬스터는 바위 둘레를 미끄러져 돌아간다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal")
	bool bBlockMonsters = true;

	/** 마지막 오염부터 정상 복귀 또는 방치 자폭 예고까지 걸리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0.1, Units="s"))
	float ContaminatedTime = 50.f;

	/** 오염이 만료되면 정상 복귀 대신 플레이어만 때리는 자폭을 예고한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal")
	bool bExplodeOnContaminationExpire = false;

	/** 강공격을 맞고 터지기까지(예고). 친 플레이어가 폭발 범위를 벗어나거나 구르기를 준비할 시간이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0, Units="s"))
	float PrimeTime = 2.f;

	/** 배치 바위의 자동 복구 지연. 0이면 분노 해제와 결정 거두기 방출 후에도 파괴 상태를 유지한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0, Units="s"))
	float RestoreDelay = 0.f;

	/** 이 태그를 가진 플레이어 어빌리티로 맞아야 터진다(강공격 콤보). 차지 강공격(knightGameplayAbility_HeavyAttack)도 터뜨린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(Categories="Ability"))
	FGameplayTagContainer DetonateAbilityTags;

	/** 오염된 결정을 강공격이 아닌 공격으로 쳤을 때 한 번 띄우는 [AI] 안내. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(MultiLine=true))
	FText DeflectHint;

	UPROPERTY(EditDefaultsOnly, Category="Crystal")
	TSoftObjectPtr<USoundBase> DeflectHintVoice;

	/** 플레이어가 피해를 입는 폭발 반경. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=1, Units="cm"))
	float ExplosionRadius = 1800.f;

	/**
	 * 몬스터가 폭발에 휘말리는 반경(몬스터 몸 표면까지 거리). 0이면 ExplosionRadius를 쓴다.
	 * 플레이어 피해 반경보다 넓게 두면, 결정을 친 플레이어가 피할 거리는 그대로 두고 보스를 폭발에 끌어들이기 쉬워진다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="cm"))
	float MonsterExplosionRadius = 0.f;

	/** 범위 안 플레이어에게 주는 피해. DamageEffect가 필요하다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	FknightMeleeHitParams ExplosionHitParams;

	/** 범위 안 몬스터의 가장 가까운 파괴 가능 부위에 더하는 피해. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	float MonsterPartDamage = 400.f;

	/** 시전 중인 결정 거두기에 적중하면 즉시 분노를 끊고, 평소에는 강인도 피해를 준다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	bool bInstantBreakEnrageOnlyWhenAbsorbing = false;

	/** 일반 폭발이 깎는 최대 강인도 비율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, ClampMax=1, EditCondition="bInstantBreakEnrageOnlyWhenAbsorbing"))
	float MonsterPoiseDamageRatio = 0.45f;

	/**
	 * 터질 때 바위 대신 꺼내 튕겨 내는 조각 메시. 조각의 피벗은 바위 메시 원점과 같아서, 바위 자리에 그대로 두면 원래 바위 모양이 된다.
	 * 조각은 터지는 순간의 바위 재질(빛나는 균열)을 이어받아 ChunkGlowTime 동안 빛이 꺼지고, 바닥에 떨어진 뒤 ChunkLifetime 동안 머문 후 ChunkShrinkTime에 걸쳐 스르르 가라앉으며 사라진다.
	 * 플레이어·카메라와는 부딪히지 않는다. 비어 있으면 조각 없이 사라진다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	TArray<TObjectPtr<UStaticMesh>> FractureChunks;

	/** 조각이 튀어 나가는 속도 범위(cm/s). 방향은 바위 가운데(바닥에서 ChunkCenterHeight 위)에서 조각 쪽 + 위로 ChunkUpward. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float ChunkSpeedMin = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float ChunkSpeedMax = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	float ChunkUpward = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(Units="cm"))
	float ChunkCenterHeight = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="s"))
	float ChunkGlowTime = 0.8f;

	/**
	 * 가장 큰 조각이 받는 속도·위로 솟는 비율 배율. 가장 작은 조각은 1, 그 사이는 크기(바운드 반지름)에 따라 섞는다.
	 * 모든 조각이 같은 속도로 날면 큰 덩어리도 종잇장처럼 멀리 날아가 가벼워 보인다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, ClampMax=1))
	float ChunkLargeSpeedScale = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, ClampMax=1))
	float ChunkLargeUpwardScale = 0.35f;

	/** 가장 작은 조각의 회전 속도 범위(deg/s). 바깥으로 넘어가는 축 위주로 돌고, 가장 큰 조각은 ChunkLargeSpinScale배로 느리게 구른다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	FVector2D ChunkSpin = FVector2D(180.f, 420.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, ClampMax=1))
	float ChunkLargeSpinScale = 0.3f;

	/** 날아가는 동안 조각에 거는 중력 배율. 1보다 크면 떠 있는 시간이 줄어 묵직하게 떨어진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=1))
	float ChunkGravityScale = 1.8f;

	/** 조각이 처음 땅에 부딪힐 때 그 아래에서 내는 먼지. 크기는 조각 크기에 따라 ChunkLandEffectScale 범위로 키운다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	TObjectPtr<UNiagaraSystem> ChunkLandEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	FVector2D ChunkLandEffectScale = FVector2D(0.35f, 0.9f);

	/** 큰 조각이 땅에 부딪히는 소리. 한 번 터질 때 ChunkLandSoundMax번까지, 크기가 ChunkLandSoundMinSize 이상인 조각만 낸다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	TObjectPtr<USoundBase> ChunkLandSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, ClampMax=1))
	float ChunkLandSoundMinSize = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	int32 ChunkLandSoundMax = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	float ChunkLandSoundVolume = 0.6f;

	/** 이만큼(cm/s) 이상 떨어지던 조각이 갑자기 멈추면 땅에 부딪힌 것으로 본다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float ChunkLandMinFallSpeed = 350.f;

	/** 파편이 땅에 떨어진 뒤 머무르는 시간(s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="s"))
	float ChunkLifetime = 3.0f;

	/** 바닥에 머문 뒤 파편이 가라앉으며 스르르 사라지는 데 걸리는 시간(s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0.01, Units="s"))
	float ChunkShrinkTime = 0.8f;

	/**
	 * 복구 예고: 바위가 솟기 전에 자리에서 RegrowEffect가 일고, 바위 꼭대기가 RegrowPeek만큼 땅을 뚫고 나와 떨린다.
	 * 플레이어가 비킬 틈이다. 이 동안은 아직 터진 상태라 엄폐물이 아니고 충돌도 없다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="s"))
	float RegrowWarnTime = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="cm"))
	float RegrowPeek = 50.f;

	/** 복구될 때 땅속에서 밀고 올라오는 시간(크기는 그대로). 예고와 둘 다 0이면 바로 나타난다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="s"))
	float RegrowTime = 0.8f;

	/** 솟을 때 제자리보다 이만큼 더 올라갔다가 내려앉는다(무게감). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="cm"))
	float RegrowOvershoot = 15.f;

	/** 솟는 동안 좌우로 떨리는 폭. 다 솟을수록 줄어든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="cm"))
	float RegrowShake = 6.f;

	/** 다 솟은 뒤 땅속 열기(머티리얼 Form)가 식어 평상 모습이 되기까지. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="s"))
	float RegrowCoolTime = 1.5f;

	/** 솟는 자리에 서 있던 플레이어를 바깥으로 밀어내는 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float RegrowPushSpeed = 900.f;

	/** 복구 예고 때 바닥에 내는 이펙트(흙먼지 등). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<UNiagaraSystem> RegrowEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0.01))
	float RegrowEffectScale = 1.f;

	/** 다 솟아 내려앉을 때 밑동에서 내는 이펙트. 비어 있으면 RegrowEffect를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<UNiagaraSystem> RegrowLandEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0.01))
	float RegrowLandEffectScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<UNiagaraSystem> ExplosionEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0.01))
	float ExplosionEffectScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<USoundBase> ExplosionSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<USoundBase> PrimeSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<USoundBase> ContaminateSound;

	/** 일반 공격을 튕겨 낼 때 맞은 자리에서 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<USoundBase> DeflectSound;

	/** 결정이 서 있는 동안(터지거나 거둬지지 않은 동안) 계속 트는 반복음. Looping 사운드여야 한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	TObjectPtr<USoundBase> HumLoopSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0))
	float HumLoopVolume = 0.5f;

	/** 머티리얼 스칼라 파라미터: 오염 정도(0~1, 보랏빛 맥동)와 폭발 예고(0~1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName ContaminationParameter = TEXT("Contamination");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName PrimeParameter = TEXT("Prime");

	/** 머티리얼 스칼라 파라미터: 기운이 빠져나가는 정도(SetDrain). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName DrainParameter = TEXT("Drain");

	/**
	 * 머티리얼 벡터 파라미터: 오염이 번지기 시작하는 점(액터 로컬, cm). 오염될 때 오염시킨 몬스터를 향한 면에 둔다.
	 * 머티리얼이 이 점에서 Contamination에 맞춰 균열을 넓혀 간다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName ContaminationOriginParameter = TEXT("ContaminationOrigin");

	/** 번짐 시작점의 높이(바닥에서, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(Units="cm"))
	float ContaminationOriginHeight = 180.f;

	/**
	 * 머티리얼 스칼라 파라미터: 땅속에서 막 솟은 정도(0 = 막 솟음, 1 = 평상)와 지금 땅이 닿은 높이(메시 로컬 z, cm).
	 * 솟는 동안 땅에서 막 빠져나온 띠가 보랏빛으로 달아올라 있고, 다 솟으면 Form이 1로 식는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName FormParameter = TEXT("Form");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation")
	FName FormLineParameter = TEXT("FormLine");

	/** 오염 색이 차오르고 빠지는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Presentation", meta=(ClampMin=0.01, Units="s"))
	float ContaminationFadeTime = 0.6f;

private:
	void SetState(EknightCrystalState NewState);
	/** 서 있으면 반복음을 틀고, 터졌거나 거둬졌으면 끈다. */
	void UpdateHumLoop();

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> HumAudio;
	void HandleEffectApplied(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	bool IsDetonatingHit(const FGameplayEffectSpec& Spec) const;
	enum class EExplosionCause : uint8 { PlayerTriggered, ThrownRock, ContaminationExpired };
	void StartPrime(EExplosionCause Cause);
	void OnContaminationExpired();
	void OnThrownLifeExpired();
	void Explode();
	void HitMonsters();
	EExplosionCause ExplosionCause = EExplosionCause::PlayerTriggered;
	void SetContaminationSource(AknightMonsterCharacterBase* InSource);
	void PauseAbsorptionTimers();
	bool IsSourceEnraged() const;
	void HandleSourceEnragedChanged(const FGameplayTag Tag, int32 NewCount);
	void TryScheduleRestore();
	/** 새로 생긴 몬스터: bBlockMonsters면 겹칠 때만 잠시 통과시키고, 아니면 계속 통과시킨다. */
	void HandleMonsterSpawned(AActor* Actor);
	/** 바위가 땅에 설 때(충돌을 켤 때) 부른다. 몸이 겹친 몬스터는 벗어날 때까지 통과시키고, 나머지는 막는다. */
	void RefreshMonsterBlocking();
	/** 몬스터 캡슐이 바위 반경 안에 겹쳐 있는지(위에서 본 거리 + 높이). */
	bool IsOverlappingMonster(const AknightMonsterCharacterBase& Monster) const;
	/** 몬스터 전용 벽을 바위 메시 충돌과 상태에 맞춰 켜고 끈다. 메시 충돌을 바꾼 직후마다 부른다. */
	void SyncMonsterWalls();
	/** 반지름을 준 몬스터 전용 벽인가(켜져 있는지와 상관없이). 던진 바위는 쓰지 않는다. */
	bool UsesMonsterWall(const USphereComponent* Wall) const;
	void SetMonsterPassThrough(AknightMonsterCharacterBase& Monster, bool bPassThrough);
	/** 잠시 통과시킨 몬스터가 바위에서 벗어났는지 확인해 다시 막는다. */
	void CheckPassThroughMonsters();
	void UpdateMaterial();

	/** 던진 바위: 뭉치기(조각이 날아와 맞물림) → 조준(타깃 쪽으로 돌며 흔들림) → 날아가기 → 박히기. */
	/** Dropping: 벽에 막혀 멈춘 자리에서 아래 바닥으로 떨어지는 중. */
	enum class EThrowPhase : uint8 { None, Forming, Aiming, Flying, Dropping, Settling };
	/** 날아간 끝에서 할 일. 바닥이면 박히고, 벽 앞이면 아래 바닥으로 떨어지거나(바닥이 없으면) 부서진다. */
	enum class EThrowEnd : uint8 { Land, Drop, Crumble };
	/** 던지기 단계를 진행한다. 진행 중이면 true. */
	bool UpdateThrow(float DeltaSeconds);
	void UpdateForming(float DeltaSeconds);
	void FinishForming();
	void MoveAlongFlight(float Alpha);
	void UpdateDrop(float DeltaSeconds);
	/** 크레이터 메시를 깔 바닥이 고른지 잰다. 고르면 그 평면의 위쪽과 놓을 자리를 준다. */
	bool FitCraterMesh(const FVector& Forward, FVector& OutUp, FVector& OutLocation) const;
	/** 날아가는 길에 처음 맞는 면을 보고 날아갈 끝(ThrowTarget)과 끝에서 할 일을 정한다. */
	void ResolveThrowEnd(const FVector& Center, const FVector& Direction, const FVector& Aim);
	/** 가는 길에 서 있는 바위에 막혔으면 부딪혀 부수고 true. */
	bool StrikeRockInPath(const FVector& PreviousCenter, const FVector& Center, float CenterHeight);
	void Land();
	void StopThrowAudio();
	void StopFormEffects();
	/** 날아오는 바위에 몸이 닿은 플레이어를 때린다. */
	void HitBodies(const FVector& Center);
	/** PreviousCenter → Center 사이에서 처음 닿는 서 있는 바위. 닿을 때 이 바위 가운데 자리를 OutCenter로 준다. */
	FVector GetThrowDirection(const FVector& Center, const FVector& Aim) const;
	bool TraceThrowGround(const FVector& Center, const FVector& Direction, FHitResult& Hit) const;
	float GetThrowRockHitRadius(const FknightThrownRockImpact& InImpact) const;
	AknightMonsterCrystal* FindRockInPath(const FVector& PreviousCenter, const FVector& Center, float Radius, FVector& OutCenter) const;
	/** 날아가다 서 있는 바위에 막혔다: 맞은 바위를 부수거나 터뜨리고 자기도 부서진다. */
	void StrikeRock(AknightMonsterCrystal& Rock, const FVector& Center);
	FVector GetCenter() const;
	bool bThrown = false;
	EThrowPhase ThrowPhase = EThrowPhase::None;
	float ThrowAge = 0.f;
	float ThrowDuration = 0.f;
	FVector ThrowStart = FVector::ZeroVector;
	FVector ThrowTarget = FVector::ZeroVector;
	FVector ThrowDirection = FVector::ForwardVector;
	EThrowEnd ThrowEnd = EThrowEnd::Land;
	/** 박힐 바닥의 법선. 균열 데칼을 바닥 기울기에 맞춰 투영한다. */
	FVector LandNormal = FVector::UpVector;
	/** 벽 앞에서 떨어질 때 닿을 바닥 지점. */
	FVector DropFloor = FVector::ZeroVector;
	FVector DropStart = FVector::ZeroVector;
	FQuat DropStartRotation = FQuat::Identity;
	float TrailDistance = 0.f;
	/** 0보다 크면 발사 직전 섬광 중(Prime이 차오름). */
	float FlashTime = 0.f;
	float FlashAge = 0.f;
	/** 박힌 뒤 균열 빛이 꺼지는 중이면 0 이상. */
	float GlowFadeAge = -1.f;
	/** 머티리얼 인스턴스의 원래 PrimeBeats(폭발 예고 맥박). 던지는 동안 바꿨다가 박힌 뒤 되돌린다. */
	float BasePrimeBeats = 5.f;
	void SetPrimeBeats(float Beats);
	FknightThrownRockForm FormSettings;
	FknightThrownRockImpact Impact;
	EKnightHapticEvent LandingHaptic = EKnightHapticEvent::Count;
	TWeakObjectPtr<AActor> Thrower;
	TWeakObjectPtr<AActor> AimTarget;
	TSet<TWeakObjectPtr<AActor>> ThrowHitActors;
	/** 가드로 막은 플레이어 밀림(바위가 직접 민다. 던진 몬스터는 멀리 있어 그쪽 기준으로 밀면 방향이 틀린다). */
	TArray<FknightMonsterKnockback> GuardPushes;
	FTimerHandle ThrownLifeTimer;

	/** 뭉치는 조각 하나: 벽 쪽 출발점에서 휘어 날아와 제자리(바위 변환)에 맞물린다. */
	struct FFormPiece
	{
		UStaticMeshComponent* Component = nullptr;
		FVector Start = FVector::ZeroVector;
		FVector Control = FVector::ZeroVector;
		FQuat StartRotation = FQuat::Identity;
		float Delay = 0.f;
		float Travel = 1.f;
		/** 회오리에 잡힌 뒤 감아 도는 출발 각도·높이(회오리 축 기준). */
		float SwirlAngle = 0.f;
		float SwirlHeight = 0.f;
		bool bDeparted = false;
	};
	TArray<FFormPiece> FormPieces;
	/** 조준 자세(바닥면이 타깃을 향함). 날아가는 동안 그대로 유지한다. */
	FQuat AimRotation = FQuat::Identity;
	FQuat SettleFrom = FQuat::Identity;
	FQuat SettleTo = FQuat::Identity;
	FVector SettleFromLocation = FVector::ZeroVector;
	FVector CoreDistortionScale = FVector::OneVector;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> AimDebrisComponent;

	enum class ESwirlKind : uint8
	{
		Pebble,
		Puff,
		Streak
	};
	/** 회오리 돌멩이·먼지 덩이·바람결 하나. Radius/Angle/Height는 회오리 축 기준(SwirlFrame) 출발 위치, Plane은 출발 궤도면의 흔들림. */
	struct FSwirlMote
	{
		ESwirlKind Kind = ESwirlKind::Pebble;
		float Start = 0.f;
		float Duration = 1.f;
		float Radius = 0.f;
		float Angle = 0.f;
		float Height = 0.f;
		float Turns = 1.f;
		/** 돌멩이 = 메시 배율, 먼지 = 크기(cm). */
		float Scale = 0.f;
		float SpinRate = 0.f;
		/** 난류 세기(출발 반지름 대비)와 위상. */
		float Wobble = 0.f;
		float Phase = 0.f;
		/** 0보다 크면 궤도의 이 진행값에서 튕겨 나가 떨어진다. */
		float FlingAt = -1.f;
		FQuat Plane = FQuat::Identity;
		FVector SpinAxis = FVector::UpVector;
		/** 벽·바닥에서 뜯겨 나간 면의 법선(뜯길 때 흙먼지 방향). */
		FVector SurfaceNormal = FVector::UpVector;
		FLinearColor Tint = FLinearColor::White;
		int32 MeshIndex = INDEX_NONE;
		/** 돌멩이 = 인스턴스 번호, 먼지 = 섹션 안 사각형 번호. */
		int32 Instance = INDEX_NONE;
		bool bBig = false;
		bool bFloor = false;
		bool bLifted = false;
		bool bShown = false;
	};
	TArray<FSwirlMote> SwirlMotes;
	FVector SwirlCenter = FVector::ZeroVector;
	FQuat SwirlFrame = FQuat::Identity;
	float SwirlDirection = 1.f;
	/** 회오리 시간(박자 배율이 곱해진다)과 실제 지난 시간. */
	float SwirlAge = 0.f;
	float SwirlRealAge = 0.f;
	/** 이 나이 뒤에 출발할 것은 출발하지 않는다(섬광 시작). */
	float SwirlStopAge = TNumericLimits<float>::Max();
	int32 SwirlWarpSection = INDEX_NONE;
	int32 SwirlPuffSection = INDEX_NONE;
	int32 SwirlStreakSection = INDEX_NONE;
	/** 날아오는 동안의 먼지 덩이·부스러기 하나. */
	struct FFlightMote
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.f;
		float Size = 0.f;
		float Grow = 0.f;
		float Opacity = 0.f;
		float Spin = 0.f;
		FVector SpinAxis = FVector::UpVector;
		FLinearColor Tint = FLinearColor::White;
		bool bShown = false;
	};
	static constexpr int32 FlightPuffCapacity = 200;
	static constexpr int32 FlightChipCapacity = 48;
	TArray<FFlightMote> FlightPuffs;
	TArray<FFlightMote> FlightChipMotes;
	TArray<FTransform> FlightChipPrev;
	int32 NextFlightPuff = 0;
	int32 NextFlightChip = 0;
	float FlightDistance = 0.f;
	float WakeDistance = 0.f;
	float TailDistance = 0.f;
	float ShedDistance = 0.f;
	/** 박힌 뒤 접근 압박이 풀리는 동안(0 이상). */
	float ApproachLinger = -1.f;
	bool bFlightDustDirty = false;
	bool bFlightChipsDirty = false;
	TWeakObjectPtr<UknightRockApproachCameraModifier> ApproachModifier;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> FlightDust;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> FlightChips;

	void BeginFlightFx();
	/** 지나온 길(이전 → 지금 가운데)에 지면 후류·흙 꼬리·부스러기를 뿌린다. */
	void EmitFlightFx(const FVector& PreviousCenter, const FVector& Center);
	void SpawnFlightPuff(const FVector& Location, const FVector& Velocity, float Size, float Grow, float Life, float Opacity);
	void SpawnFlightChip(const FVector& Location, const FVector& Velocity);
	/** 날아오는 동안·박힌 뒤 남은 먼지·부스러기·접근 압박을 움직인다. 아직 보이는 것이 있으면 true. */
	bool UpdateFlightFx(float DeltaSeconds);

	/** 아직 흘러내리지 않은 벽 위쪽 자리(실제 시간, 위치·방향). */
	TArray<TPair<float, FTransform>> PendingTrickles;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> CoreLight;

	/** 돌멩이 인스턴스의 이전 프레임 변환(모션 블러). */
	TArray<TArray<FTransform>> SwirlPrevTransforms;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> SwirlPebbleMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> SwirlTrails;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SwirlMaterial;

	void BeginSwirl(const FVector& Core);
	void UpdateSwirl(float DeltaSeconds);
	void StopSwirl();
	/** 회오리 축 기준 출발 위치에서 S(0 → 1)만큼 감아 든 월드 위치(난류 포함). 반지름이 줄수록 빨리 돌고 S = 1에서 가운데. */
	FVector GetSwirlPoint(const FSwirlMote& Mote, float S) const;
	/** GetSwirlPoint + 튕겨 나간 뒤의 낙하. */
	FVector GetMotePoint(const FSwirlMote& Mote, float S) const;
	/** 지금 회오리 시간이 흐르는 배율(박자). */
	float GetSwirlTempo() const;

	/** 박힌 자리의 파인 자국. 바위가 사라질 때 함께 사라진다. */
	TWeakObjectPtr<UDecalComponent> Crater;
	TWeakObjectPtr<AActor> CraterActor;
	void FadeCrater();
	/** 거리에 따라 줄어드는 카메라 흔들림을 Scale 배로 튼다. */
	void PlayScaledCameraShake(TSubclassOf<UCameraShakeBase> Shake, const FVector& Epicenter, float InnerRadius, float OuterRadius, float Scale) const;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> FlightAttachedComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> FormPieceComponents;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FormMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> FormEffectComponent;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> CoreDistortionComponent;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FlyAudio;

	EknightCrystalState State = EknightCrystalState::Normal;
	int32 CollapseBlocksLeft = INDEX_NONE;
	bool bCollapseAbsorbed = false;
	TWeakObjectPtr<AknightMonsterCharacterBase> Source;
	FDelegateHandle SourceEnragedHandle;
	FDelegateHandle EffectAppliedHandle;
	FDelegateHandle ActorSpawnedHandle;
	FTimerHandle StateTimer;
	int32 AbsorptionHoldCount = 0;
	float RestoreAfterAbsorbDelay = 0.f;
	/** 바위가 설 때 몸이 겹쳐 있어 잠시 통과시키는 몬스터. */
	TArray<TWeakObjectPtr<AknightMonsterCharacterBase>> PassThroughMonsters;
	FTimerHandle PassThroughTimer;

	/** 복구 연출: 예고 → 땅속에서 솟기(떨림, 더 올라갔다 내려앉기) → 열기 식히기. 진행 중이면 true. */
	bool UpdateRegrow(float DeltaSeconds);
	/** 예고가 끝나면 충돌을 켜고 엄폐물(Normal)로 되돌린 뒤 밀어 올리기 시작한다. */
	void StartRise();
	/** 진행 중인 복구 연출을 끝내고 바위를 제자리에 둔다(솟는 도중 터지거나 거둬질 때). */
	void FinishRegrow();
	void PushPlayersAway();
	/**
	 * 바위 메시(실제 콜리전)와 겹친 플레이어를 바위 가운데에서 먼 쪽 수평으로 겹치지 않는 자리까지 옮긴다. 그쪽이 벽이면 다른 쪽을 찾는다.
	 * 박혀 서는 순간과 기울며 자리 잡는(Settling) 동안 부른다. 엄폐 반경으로 어림하는 PushPlayersAway는 속도만 줘 끼임을 못 푼다.
	 */
	void PushPlayersOutOfMesh();
	/** 가드로 막은 플레이어를 From(바위가 박힐 자리)에서 먼 쪽(겹치면 Fallback)으로 밀어 그 자리 밖까지 보낸다. */
	void StartGuardPush(ACharacter& Character, const FVector& From, const FVector& Fallback);

	/** 0 이상이면 복구 연출 중(예고부터 잰 시간). */
	float RegrowAge = -1.f;
	float RegrowDepth = 0.f;
	float CoolAge = 0.f;
	bool bRisen = false;
	bool bLanded = false;
	FVector RestLocation = FVector::ZeroVector;
	float Form = 1.f;
	float FormLine = 0.f;

	void SpawnChunks(const FVector& Center);
	/** 조각의 빛을 식히고, 바닥 착지 3초 뒤 크기를 줄이지 않은 채 스르르 가라앉힌 후 정리한다. 조각이 남아 있으면 true. */
	bool UpdateChunks(float DeltaSeconds);
	void ClearChunks();

	/** 비산되는 파편 하나별 착지 및 소멸 상태. */
	struct FChunkPiece
	{
		TObjectPtr<UStaticMeshComponent> Component;
		FVector RestLocation = FVector::ZeroVector;
		float LandedAge = 0.f;
		float SinkDepth = 0.f;
		/** 조각 크기 비율. 가장 작은 조각 0, 가장 큰 조각 1. */
		float SizeAlpha = 0.f;
		float PrevVelocityZ = 0.f;
		bool bLanded = false;
		bool bFading = false;
		bool bImpacted = false;
	};

	/** 조각이 처음 땅에 부딪힌 순간의 먼지·소리. */
	void PlayChunkLand(const FChunkPiece& Piece, UStaticMeshComponent* Chunk);
	int32 ChunkLandSoundsPlayed = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Chunks;

	TArray<FChunkPiece> ChunkPieces;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ChunkMaterial;

	float ChunkAge = 0.f;
	float ChunkInitialContamination = 0.f;
	float ChunkInitialPrime = 0.f;

	/** 메시의 모든 머티리얼 슬롯(바위·결정 조각)의 동적 인스턴스. 같은 파라미터를 함께 받는다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	float Contamination = 0.f;
	float Prime = 0.f;
	float Drain = 0.f;
	/** 오염이 번지기 시작한 점(액터 로컬). */
	FVector CrackOriginLocal = FVector::ZeroVector;
	bool bHasCrackOrigin = false;
};
