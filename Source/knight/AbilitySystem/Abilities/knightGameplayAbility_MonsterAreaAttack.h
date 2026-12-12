#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterGroundFire.h"
#include "Monster/knightMonsterKnockback.h"
#include "Monster/knightMonsterRingWave.h"
#include "knightGameplayAbility_MonsterAreaAttack.generated.h"

class AknightMonsterCharacterBase;
class UknightAnimNotify_SpawnGroundFX;
class UAnimMontage;
class UGameplayEffect;
class UAudioComponent;
class UNiagaraComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;

/** 내려찍기처럼 몸의 한 부분이 땅에 닿는 순간마다 따로 때리는 판정. 그 순간 소켓 위치에 구체를 놓는다. */
USTRUCT(BlueprintType)
struct FknightMonsterAreaImpact
{
	GENERATED_BODY()

	/** 발동부터 판정까지의 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="s"))
	float Time = 0.8f;

	/** 판정 구체의 중심이 되는 소켓(본). 판정 순간의 위치를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact")
	FName Socket;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=1, Units="cm"))
	float Radius = 300.f;

	/**
	 * 0보다 크면 판정 순간 소켓이 땅(이동 캡슐 바닥)에서 이 높이보다 높을 때는 때리지 않는다.
	 * 몽타주가 끊기거나 늦어져 발이 아직 공중에 있는데 맞는 일을 막는다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact", meta=(ClampMin=0, Units="cm"))
	float MaxHeight = 0.f;
};

/**
 * 몽타주 대신 어빌리티가 타이밍을 잡는 몬스터 공격. 예고 → 몬스터 앞쪽 구체 오버랩(내려찍기, 발구르기는 한 번,
 * 브레스처럼 이어지는 공격은 ActiveTime 동안 계속) → 후딜 순서로 진행한다. 대상마다 한 번만 맞는다.
 *
 * 구체 안의 적대적인 ICombatInterface 액터마다 UknightCombatLibrary::ApplyMeleeHit을 한 번씩 거치므로
 * 가드, 패링, 회피, 피해가 무기 타격과 같은 규칙을 따른다. 스켈레톤 없이도 동작하므로 테스트 맵의 큐브
 * 대역에 쓸 수 있고, 실제 몬스터도 범위 공격에 쓸 수 있다. 이때 Montage는 연출용으로만 재생하고 타이밍은 여기서 잡는다.
 *
 * ConeHalfAngle을 주면 구체 안에서도 원뿔(ConeOrigin에서 정면으로 좌우 ConeHalfAngle) 안의 대상만 맞는다.
 *
 * LungeMaxDistance를 주면 LungeStartTime ~ LungeEndTime 동안 타깃 쪽으로 몸을 던진다(애니메이션에 이동이 없는 몸통 박치기).
 * 방향과 거리는 돌진을 시작할 때 정하고 그 뒤로는 따라가지 않으므로, 몸을 끌어올리는 예고를 보고 옆으로 피할 수 있다.
 *
 * Impacts를 주면 몬스터 앞쪽 구체 하나 대신 판정마다 정한 시각에 소켓(앞발 등) 위치를 때린다. 두 앞발이 떨어져 닿는
 * 내려찍기를 구체 하나로 덮으면 발이 닿지 않는 앞쪽까지 맞는다.
 *
 * KnockbackSpeed를 주면 맞은 대상을 몬스터 진행 경로 옆으로 날려 보낸다(몸통 박치기에 맞고 몸 앞에 붙어 끌려가지 않게).
 * bKnockbackAway면 몬스터 중심에서 바깥으로 곧장 날린다(돌풍·충격파).
 *
 * 시각(WindupTime, Impacts, LungeStartTime 등)은 몬스터 시간(CustomTimeDilation을 곱한 시간)으로 잰다. 히트스톱으로 몽타주가
 * 멈추는 동안 판정 시계도 같이 멈추므로, 예비 동작 중에 맞아도 판정이 애니메이션보다 먼저 나오지 않는다.
 *
 * 디버그: knight.Monster.DrawAttacks 1 이면 예고(주황)와 타격 지점(빨강)을 그린다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterAreaAttack : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	virtual bool PredictGuardContact(const ACharacter& Defender) const override;
	/** 다음 Impacts 판정(없으면 WindupTime)까지 남은 시간과 그 소켓. Impacts가 없으면 Warning.Socket, 그다음 AreaSocket을 쓴다. */
	virtual bool GetParryTell(FknightParryTellTarget& Out) const override;
	UknightGameplayAbility_MonsterAreaAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	bool SkipsGroundFireNotifies() const { return bCounterSweepApplied || BreathImpactGroundFX.IsValid(); }
	bool GetSprayHeadAim(const USkeletalMeshComponent& Mesh, FName& Socket, EAxis::Type& Axis, float& WorldYaw, TOptional<float>& WorldPitch) const;
	void OnBreathBurst(USkeletalMeshComponent* Mesh, FTransform& Burst);

	/** 쓸기 브레스 바닥 화염 정리 대상 레이어가 설정되어 있으면 true. */
	bool HasAimSweepFlameCleanup() const { return bAimSweep && !AimSweepFlameEmitters.IsEmpty(); }

	/** 쓸기 중 스폰된 바닥 이펙트를 등록해 피해 종료 시 불꽃 방출을 함께 끈다. */
	void RegisterAimGroundEffect(UNiagaraComponent* FX);

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	/** 0보다 크면 몽타주의 잔불 설정을 가져와 분사 축이 지형과 만난 곳에 놓는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath", meta=(ClampMin="0", Units="cm"))
	float BreathImpactReach = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath", meta=(EditCondition="BreathImpactReach > 0", ClampMin="1", Units="cm/s"))
	float BreathImpactSpeed = 4000.f;
	/** 연속 착탄에서 겹치면 시야를 가리는 바닥 이펙트 레이어. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath", meta=(EditCondition="BreathImpactReach > 0"))
	TArray<FName> BreathImpactDisabledEmitters;
	/** 오버랩을 실행하고 타격을 적용한다. 타격 순간에 효과를 더하려면 오버라이드한다. */
	virtual void OnImpact();

	/** OnImpact가 판정하는 범위 중심. 기본은 타격 순간의 범위 중심이다. 예고를 미리 깔아 둔 공격은 그 자리로 고정한다. */
	virtual FVector GetImpactCenter() const;

	/** 발동부터 타격까지의 시간. 플레이어가 공격을 읽고 피할 수 있는 구간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0, Units="s"))
	float WindupTime = 0.8f;

	/** 착지 등 자세에 맞춰야 하는 공격은 판정이 끝날 때까지 아래 시간값을 몽타주 위치로 해석한다. 재생이 끊기면 남은 판정을 취소한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing")
	bool bUseMontageImpactTiming = false;

	/** 타격 순간부터 판정이 유지되는 시간. 0이면 타격 순간 한 번만 판정한다. 유지되는 동안 구체에 들어온 대상도 맞는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0, Units="s"))
	float ActiveTime = 0.f;

	/** 판정이 끝난 뒤 어빌리티가 끝나기까지의 시간. 플레이어가 반격할 수 있는 구간이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(ClampMin=0, Units="s"))
	float RecoveryTime = 1.f;

	/** 분노 시 마지막 판정 이후에만 적용하는 몽타주와 후딜 시계의 공통 재생 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Timing", meta=(EditCondition="bUseMontageImpactTiming", ClampMin="0.01", ClampMax="1.0"))
	float EnragedRecoveryPlayRate = 1.f;

	/** 몬스터 로컬 공간 기준 구체 중심(X가 정면). AreaSocket이 있으면 그 소켓 위치에서 몬스터 방향 기준으로 더하는 오프셋이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	FVector AreaOffset = FVector(350.f, 0.f, 0.f);

	/**
	 * 있으면 구체가 이 소켓(본)을 따라간다. 머리를 휘두르는 몸통 박치기처럼 치는 부위가 판정 동안 크게 움직이는 공격에 쓴다.
	 * ActiveTime 동안 판정할 때마다 그 순간의 소켓 위치를 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	FName AreaSocket;

	/** 0이면 범위 판정을 하지 않는다. bTraceBeforeImpacts로 몽타주의 판정 구간만 쓰는 공격(발톱 차기)에 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(ClampMin=0, Units="cm"))
	float AreaRadius = 300.f;

	/**
	 * 비어 있지 않으면 WindupTime의 AreaOffset 구체 대신 이 판정들을 쓴다(시간 순서대로 둔다). 마지막 판정 뒤 바로 후딜로 넘어가며
	 * ActiveTime은 쓰지 않는다. 예고 큐와 디버그 예고 표시는 그대로 AreaOffset 위치에 나온다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	TArray<FknightMonsterAreaImpact> Impacts;

	/**
	 * 켜면 내려찍기를 두 단계로 판정한다. 몽타주의 Knight Melee Trace 구간(내려오는 팔)이 먼저 닿으면 그 자리에서 판정하고
	 * 패링할 수 있다. 여기서 맞거나 막은 대상은 범위 판정에 다시 맞지 않는다. 범위 판정(Impacts, 없으면 AreaRadius 구체)은
	 * 패링할 수 없는 착지 충격파가 된다(가드는 된다). 패링 예고도 범위 판정 대신 몽타주의 판정 구간을 따른다.
	 * 패링당하면 공격이 끊겨 충격파는 나가지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	bool bTraceBeforeImpacts = false;

	/**
	 * 0보다 크면 구체 안이라도 ConeOrigin에서 정면 기준 좌우 이 각도 안에 있는 대상만 맞는다(브레스처럼 입에서 뻗는 공격).
	 * 0이면 구체 전체를 판정한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(ClampMin=0, ClampMax=90, Units="deg"))
	float ConeHalfAngle = 0.f;

	/** 몬스터 로컬 공간 기준 원뿔 꼭짓점(입 위치). ConeHalfAngle이 0보다 클 때만 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(EditCondition="ConeHalfAngle > 0"))
	FVector ConeOrigin = FVector::ZeroVector;

	/** 입에서 판정 선단이 전진하는 월드 속도(cm/s). 0이면 원뿔 전체가 즉시 활성화된다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(EditCondition="ConeHalfAngle > 0", ClampMin="0", Units="cm/s"))
	float ConeTravelSpeed = 0.f;

	/**
	 * 켜면 판정 방향을 몸 정면 대신 AreaSocket의 AimSocketAxis 방향(위에서 본 좌우 방향)으로 잡고, 원뿔 꼭짓점(ConeOrigin)과 구체
	 * 위치(AreaOffset)도 그 소켓 기준으로 둔다. 애니에서 고개를 크게 돌리거나 몸이 루트 모션으로 도는 브레스에서 보이는 불길과 판정이
	 * 같은 쪽을 보게 한다. 판정할 때마다 그 순간의 소켓을 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	bool bAimFromAreaSocket = false;

	/** bAimFromAreaSocket일 때 소켓의 어느 축을 정면으로 볼지. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(EditCondition="bAimFromAreaSocket"))
	TEnumAsByte<EAxis::Type> AimSocketAxis = EAxis::X;

	/**
	 * 켜면 맵의 결정(AknightMonsterCrystal)이 엄폐물이 된다. 위에서 볼 때 판정 중심과 대상 사이를 결정이 가로막으면 맞지 않고,
	 * 실제로 대상을 막아 준 결정은 오염된다(흑관 궁극기).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area")
	bool bCrystalCover = false;

	/**
	 * bCrystalCover일 때 켜면 판정마다 범위 안(위에서 본 반지름)의 서 있는 결정을 모두 오염시킨다. 꺼져 있으면 대상을 실제로 막아 준 결정만
	 * 오염된다. 흑관 궁극기처럼 파동이 범위 전체를 휩쓰는 공격에 쓴다(맞은 바위는 모두 오염).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Area", meta=(EditCondition="bCrystalCover"))
	bool bContaminateCrystalsInRadius = false;

	/**
	 * 켜면 판정이 유지되는 동안(WindupTime부터 ActiveTime 동안) 몸은 그대로 두고 고개만 타깃 쪽으로 천천히 돌려 쓴다(브레스).
	 * 몸 정면에서 시작해 초당 AimSweepRate도로 따라가고 좌우 AimSweepMaxYaw를 넘지 않는다. 범위·원뿔·바닥 이펙트가 이 방향을
	 * 따르고, 머리는 Look At 노드가 같은 각도로 돌린다(입에 붙은 이펙트가 함께 돈다). Impacts를 쓰는 공격에는 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep")
	bool bAimSweep = false;

	/** 고개가 타깃을 따라가는 속도. 플레이어가 옆으로 달리면 벗어나고, 가만히 있으면 맞을 만큼. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="deg", EditCondition="bAimSweep"))
	float AimSweepRate = 20.f;

	/** 몸 정면 기준 최대 각도. Look At 노드의 MaxYaw(잔열 45도)보다 크면 머리는 거기서 멈춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, ClampMax=90, Units="deg", EditCondition="bAimSweep"))
	float AimSweepMaxYaw = 45.f;

	/**
	 * 예열(WindupTime)이 끝나기 이만큼 전부터 고개를 타깃 쪽으로 돌리기 시작한다. 공격 중에는 Look At 노드가 풀려 있어서,
	 * 0이면 불을 뿜는 순간 고개가 정면에서 출발하고 BlendTime 동안 세기가 다시 오른다. 판정과 바닥 이펙트는 그대로 WindupTime부터다.
	 * 정해진 호(bAimSweepArc)는 호의 시작 방향으로 미리 돌린다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="s", EditCondition="bAimSweep"))
	float AimSweepLeadTime = 0.f;

	/** 반격 후 첫 분노 스윕에만 적용하는 실제 시간 기준 조준 확정 예고. 0이면 기존 동작. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="s"))
	float CounterFollowupSweepLeadTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=1, ClampMax=90, Units="deg"))
	float CounterFollowupConeHalfAngle = 10.f;

	/**
	 * 켜면 타깃을 따라가는 대신 정해진 호를 쓴다(전방위 브레스). 쓸기를 시작할 때 타깃 쪽(없으면 몸 정면)을 0으로 두고, ActiveTime 동안
	 * 월드 방향을 AimSweepArcFrom에서 AimSweepArcTo도까지 고르게 옮긴다(+가 오른쪽). bAimFromAreaSocket이면 소켓이 실제로 보는 방향을
	 * 재어 애니의 몸 회전(루트 모션)이나 고개 움직임이 있어도 소켓이 그 방향을 보도록 고개 각도를 맞춘다. AimSweepMaxYaw를 넘지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(EditCondition="bAimSweep"))
	bool bAimSweepArc = false;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(Units="deg", EditCondition="bAimSweep && bAimSweepArc"))
	float AimSweepArcFrom = -60.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(Units="deg", EditCondition="bAimSweep && bAimSweepArc"))
	float AimSweepArcTo = 60.f;

	/** 선택 사항. 고개가 AimSweepGroundFXStep도 돌 때마다 그 방향 바닥에 남기는 이펙트(브레스 그을림). 처음 방향은 몽타주 노티파이가 남긴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(EditCondition="bAimSweep"))
	TObjectPtr<UNiagaraSystem> AimSweepGroundFX;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=1, Units="deg", EditCondition="bAimSweep"))
	float AimSweepGroundFXStep = 15.f;

	/** 몸 위치에서 고개 방향으로 이만큼 앞 바닥에 남긴다(월드 cm). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="cm", EditCondition="bAimSweep"))
	float AimSweepGroundFXDistance = 1500.f;

	/**
	 * 켜면 고개 방향 대신 바닥의 한 점(불길이 떨어지는 자리)을 겨눈다(공중 브레스). 예열이 끝날 때까지는 타깃 발밑(GroundTrackLeadIn이면 그 앞)에 붙어 있다가,
	 * 불을 뿜기 시작하면 GroundTrackSpeed로만 타깃 발밑을 따라간다. 판정은 그 점을 가운데로 한 AreaRadius 구이고 원뿔은 보지 않는다.
	 * 고개는 입이 그 점을 보도록 돌리고(AimSweepRate, AimSweepMaxYaw), AimSweepGroundFX는 그 점에 남긴다.
	 * 입과 대상 사이를 결정이 막으면 맞지 않는다. 불길이 결정 위로 넘어가는 자리(용 가까이 있는 결정)는 막지 못한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(EditCondition="bAimSweep"))
	bool bTrackGroundPoint = false;

	/**
	 * bTrackGroundPoint일 때 불길 자리가 고개로 돌릴 수 있는 각도(AimSweepMaxYaw)를 넘으면 몸을 이 속도로 그쪽으로 돌린다.
	 * 타깃이 날고 있는 몸 밑이나 옆에 있으면 고개만으로는 닿지 않아 불이 옆으로 빗나갔다. 0이면 몸을 돌리지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="deg", EditCondition="bAimSweep && bTrackGroundPoint"))
	float GroundTrackBodyTurnRate = 90.f;

	/** 불길 자리가 타깃 발밑을 따라가는 속도. 걷기로는 못 벗어나고 달리기·구르기로는 벗어날 만큼. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="cm/s", EditCondition="bAimSweep && bTrackGroundPoint"))
	float GroundTrackSpeed = 350.f;

	/**
	 * 0보다 크면 첫 불길이 타깃 발밑보다 이만큼 몬스터 쪽에 떨어지고, 그 뒤 GroundTrackSpeed로 타깃에게 다가간다.
	 * 뿜는 순간 바로 맞지 않고, 다가오는 불을 보고 옆으로 피할 수 있다. 예열 동안에도 고개는 그 자리를 겨눈다.
	 * 이 값을 쓰면 첫 분출 각도를 고정하지 않고 불이 떨어지는 자리를 따라 고개를 숙인다(불과 판정이 같이 다가온다).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="cm", EditCondition="bAimSweep && bTrackGroundPoint"))
	float GroundTrackLeadIn = 0.f;

	/** GroundTrackLeadIn을 쓸 때 첫 불길 자리가 몬스터에서 이 거리보다 가까워지지 않는다(타깃이 이보다 가까우면 타깃 발밑). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=0, Units="cm", EditCondition="bAimSweep && bTrackGroundPoint && GroundTrackLeadIn > 0"))
	float GroundTrackMinStartDistance = 800.f;

	/** 불길 자리가 이만큼 움직일 때마다 AimSweepGroundFX를 남긴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Aim Sweep", meta=(ClampMin=10, Units="cm", EditCondition="bAimSweep && bTrackGroundPoint"))
	float GroundTrackFXStep = 300.f;

	/** 추적이 끝나면 방출을 멈출 큰 불꽃·연기 레이어. 잔불과 그을음은 계속 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(EditCondition="bTrackGroundPoint"))
	TArray<FName> GroundTrackFlameEmitters;

	/** 쓸기 브레스 종료(StopAimSweep) 시 방출을 멈출 바닥 불꽃·연기·불씨 레이어(그을음은 유지). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(EditCondition="bAimSweep"))
	TArray<FName> AimSweepFlameEmitters;

	/**
	 * 켜면 한 번 맞히는 대신 ActiveTime 동안 TickDamageInterval마다 범위 안 대상에게 틱 피해를 준다. 피격 반응·경직·넉백 없이 체력만 깎는다
	 * (TickDamageEffect는 지속 효과). ActiveTime 내내 맞으면 HitParams.BaseDamage만큼(같은 피해 계산) 들어간다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tick Damage")
	bool bTickDamage = false;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Tick Damage", meta=(ClampMin=0.05, Units="s", EditCondition="bTickDamage"))
	float TickDamageInterval = 0.25f;

	/** 기본은 UknightGameplayEffect_DamageTick. 즉시 효과를 넣으면 틱마다 움찔한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tick Damage", meta=(EditCondition="bTickDamage"))
	TSubclassOf<UGameplayEffect> TickDamageEffect;

	/**
	 * 0보다 크면 돌진한다. 구체 중심(AreaOffset.X 앞)이 타깃에 오도록 타깃까지 거리 - AreaOffset.X만큼 가되 이 거리를 넘지 않는다.
	 * 가까우면 제자리에서 친다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="cm"))
	float LungeMaxDistance = 0.f;

	/** 돌진 구간(발동부터 초). 끝나는 시각은 WindupTime 근처로 두어 몸이 닿는 순간 판정이 난다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="LungeMaxDistance > 0"))
	float LungeStartTime = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Lunge", meta=(ClampMin=0, Units="s", EditCondition="LungeMaxDistance > 0"))
	float LungeEndTime = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;
	virtual FknightMeleeHitParams* GetEditableHitParams() override { return &HitParams; }
	virtual const UAnimMontage* GetRootMotionMontage() const override { return Montage; }
	virtual float GetRootMotionFitTime() const override;

	/** 맞은 대상을 날려 보내는 수평 속도(몬스터 정면에서 대상 쪽 옆으로 약 63도). 0이면 날리지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Knockback", meta=(ClampMin=0, Units="cm/s"))
	float KnockbackSpeed = 0.f;

	/** 날려 보내는 시간. 이동 거리는 KnockbackSpeed x KnockbackTime이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Knockback", meta=(ClampMin=0, Units="s", EditCondition="KnockbackSpeed > 0"))
	float KnockbackTime = 0.4f;

	/** 가드로 막았을 때 날려 보내는 세기 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Knockback", meta=(ClampMin=0, ClampMax=1, EditCondition="KnockbackSpeed > 0"))
	float GuardKnockbackScale = 0.5f;

	/** 켜면 몬스터 중심에서 대상 쪽 바깥으로 곧장 날린다(돌풍·충격파). 끄면 진행 경로 옆으로 날린다(몸통 박치기). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Knockback", meta=(EditCondition="KnockbackSpeed > 0"))
	bool bKnockbackAway = false;

	/** 0보다 크면 실제로 맞은 플레이어가 이 시간 동안 멍해진다(초음파 피격과 같은 소리 줄임·화면 울림). */
	UPROPERTY(EditDefaultsOnly, Category="Attack", meta=(ClampMin=0, Units="s"))
	float HitDeafenTime = 0.f;

	/** 선택 사항. 실제로 맞은 대상(가드·패링·회피 제외)에게 추가로 거는 효과(브레스 화상 등). */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TSubclassOf<UGameplayEffect> HitTargetEffect;

	/** 선택 사항. 연출용으로만 재생하며 어빌리티가 끝나면 멈춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TObjectPtr<UAnimMontage> Montage;

	/** 선택 사항. WindupEffectStartTime부터 첫 타격까지 WindupEffectSocket에 붙여 재생한다(기 모으기). 공격이 끊겨도 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TObjectPtr<UNiagaraSystem> WindupEffect;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	FName WindupEffectSocket;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(ClampMin=0, Units="s"))
	float WindupEffectStartTime = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(ClampMin=0.01))
	float WindupEffectScale = 1.f;

	/** 근거리 횡쓸기 전조. 입술 빛이 화면 밖에 있어도 주변 표면에 반사광이 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath")
	TObjectPtr<UMaterialInterface> SprayLipOverlay;

	/** 횡쓸기 조준 거리에서 이만큼 안쪽부터 직격과 바닥 화상을 제외한다. 0이면 제외하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath", meta=(ClampMin=0, Units="cm"))
	float SprayInnerSafeInset = 0.f;

	/**
	 * 횡쓸기 불이 떨어지는 원이 입보다 이만큼은 앞에 있게 한다. 타깃이 머리 옆이나 몸 밑에 붙으면 원이 입 뒤에 생겨
	 * 불이 하늘이나 입 바로 밑 바닥으로 나갔다. 이 경우 불은 입 앞 바닥을 쓸고, 몸 밑에 붙은 타깃은 불을 피한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Breath", meta=(ClampMin=0, Units="cm"))
	float SprayMinGroundReach = 600.f;

	/** 선택 사항. WindupEffect와 같은 때 같은 자리에서 재생하고 첫 타격에 짧게 줄여 끊는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TObjectPtr<USoundBase> WindupSound;

	/** 선택 사항. 첫 타격 순간 범위 중심 아래 바닥에서 몬스터가 보는 방향으로 재생한다(충격파 고리, 돌풍). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TArray<TObjectPtr<UNiagaraSystem>> HitAreaEffects;

	/** HitAreaEffects 크기 배율. 범위만큼 퍼지게 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(ClampMin=0.01))
	float HitAreaEffectScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TObjectPtr<USoundBase> HitAreaSound;

	/** 선택 사항. 터질 때 판정 반경까지 퍼지는 소리의 벽. 바닥에 섞여 잘 안 보이는 파동의 범위를 읽히게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	FknightRingWaveSettings HitRingWave;

	/** 선택 사항. 예고가 시작될 때 범위 중심에서 실행하는 큐(바닥 데칼, 포효 등). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(Categories="GameplayCue"))
	FGameplayTag TelegraphCue;

	/** 발동부터 지난 몬스터 시간(판정 시계). 자식 공격이 같은 시계로 연출을 맞출 때 쓴다. */
	float GetElapsed() const { return Elapsed; }

	/** 판정 시계가 PreviousElapsed에서 GetElapsed()로 나아간 뒤, 판정보다 먼저 부른다. 예고 연출을 히트스톱·감속과 맞출 때 쓴다. */
	virtual void OnClockAdvanced(float PreviousElapsed) {}

private:
	TWeakObjectPtr<UknightAnimNotify_SpawnGroundFX> BreathImpactGroundFX;
	FknightGroundFireInnerBoundary SprayInnerBoundary;
	float SprayStartPosition = 0.f;
	float SprayEndPosition = 0.f;
	const FTransform* DirectBurstAim = nullptr;
	float SprayStartClock = -1.f;
	float SprayDuration = 0.f;
	float GetSpraySweepYaw() const;
	bool AimSprayAtGround(const USkeletalMeshComponent* Mesh, const FVector& Start, FRotator& Facing) const;
	TArray<FVector> BreathImpactPoints;
	/** 몬스터 시간을 한 칸 진행하고, 그 사이에 지난 돌진·판정·후딜 시각을 처리한다. */
	UFUNCTION()
	void HandleClockTick(int32 ActionNumber);

	void StartLunge();

	UFUNCTION()
	void HandleKnockbackTick(int32 ActionNumber);

	void ApplyImpact(const FknightMonsterAreaImpact& Impact);
	void HitArea(const FVector& Center, float Radius, bool bUnparryable = false);

	/** bTraceBeforeImpacts: 몽타주의 판정 구간(내려오는 팔)이 보낸 타격을 처리한다. */
	UFUNCTION()
	void HandleTraceHit(FGameplayEventData Payload);
	void PlayHitAreaEffects(const FVector& Center) const;
	void StartWindupEffect();
	void StopWindupEffect();

	FVector GetAreaCenter() const;
	bool IsInsideCone(const AActor& Avatar, const FVector& Point, float TargetRadius = 0.f) const;

	/** Center → Target 사이를 결정이 막는가. 오염 공격이면 가로막은 결정도 오염시킨다. */
	bool IsCoveredByCrystal(const FVector& Center, const AActor& Target) const;
	bool CanContaminateCrystals() const;
	/** 공격 방향 기준 변환: 액터 변환에 고개 쓸기 각도(AimYaw)를 더한다. 쓸지 않으면 액터 변환 그대로다. */
	FTransform GetAimTransform(const AActor& Avatar) const;

	/** bAimSweepArc: 정해진 호를 따라 고개 각도(AimYaw)를 맞춘다. */
	void UpdateAimSweepArc(AknightMonsterCharacterBase& Monster, const AActor* Target, float DeltaTime);
	/** 고개 쓸기 각도를 몬스터 시간 DeltaTime만큼 타깃 쪽으로 돌리고, 머리와 바닥 이펙트에 반영한다. */
	void UpdateAimSweep(float DeltaTime);
	void StopAimSweep();
	void SpawnAimGroundFX();

	/** 이번 발동에서 이미 맞은 대상. 판정이 유지되는 동안 같은 대상을 다시 때리지 않는다. 앞발 판정이 여러 번이어도 한 번만 맞는다. */
	TSet<TWeakObjectPtr<AActor>> HitActors;
	int32 NextImpact = 0;
	int32 ImpactMontageInstanceId = INDEX_NONE;
	FknightMonsterKnockback Knockback;

	/** 발동부터 지난 몬스터 시간. 몽타주 동기화 시에는 마지막 판정까지 해당 몽타주의 위치를 쓴다. */
	float Elapsed = 0.f;
	/** 판정이 모두 끝나 후딜이 시작된 몬스터 시간. 아직이면 음수. */
	float RecoveryStart = -1.f;
	float AppliedRecoveryPlayRate = 1.f;
	/** ActiveTime 동안 다음 오버랩을 할 몬스터 시간. */
	float NextActiveCheck = 0.f;
	bool bLungeStarted = false;
	bool bWindupDone = false;
	bool bHitAreaEffectsPlayed = false;
	bool bWindupEffectStarted = false;
	/** 고개 쓸기 각도(몸 정면 기준, 오른쪽 +). */
	float AimYaw = 0.f;
	/** 호 쓸기의 0도(월드 yaw). 쓸기를 시작할 때 정한다. 겨눈 자리(AimSweepArcPoint)가 있으면 그쪽을 쓴다. */
	float AimSweepArcCenter = 0.f;
	/** 쓸기를 시작할 때 타깃이 있던 자리. 호의 0도는 매번 지금 입(원뿔 꼭짓점)에서 이 자리를 보는 방향이다. */
	FVector AimSweepArcPoint = FVector::ZeroVector;
	/** 호 쓸기 불이 떨어지는 원의 반경(몸 중심 기준, 수평). 쓸기를 시작할 때 정하고 SprayMinGroundReach로 입보다 앞에 둔다. */
	double AimSweepArcRadius = 0.;
	bool bHasAimSweepArcPoint = false;
	/** bTrackGroundPoint: 지금 불길이 떨어지는 바닥 자리. */
	FVector GroundTrackPoint = FVector::ZeroVector;
	FVector LastGroundTrackFXPoint = FVector::ZeroVector;
	TArray<TWeakObjectPtr<UNiagaraComponent>> GroundTrackEffects;
	bool bGroundTrackStarted = false;
	bool bGroundTrackPitchLocked = false;
	float GroundTrackPitch = 0.f;
	/** bTickDamage: 다음 틱 피해 시각(몬스터 시간). */
	float NextTickDamageTime = 0.f;
	/** Target 발밑을 바닥까지 내려 잰 위치. 바닥을 못 찾으면 캡슐 아래. */
	FVector GetGroundUnder(const AActor& Target) const;
	void UpdateGroundTrack(AknightMonsterCharacterBase& Monster, const AActor& Target, float DeltaTime);
	void ApplyTickDamage(const FVector& Center, float Radius);
	/** 호 쓸기의 0도(월드 yaw). 긴 목 끝의 입이 옆으로 크게 움직여도 호 가운데가 겨눈 자리를 지나가게, 지금 입 위치에서 다시 잰다. */
	float GetAimSweepArcCenter(const AActor& Avatar) const;
	/** 마지막으로 바닥 이펙트를 남긴 고개 각도. */
	float LastGroundFXYaw = 0.f;
	bool bAimSweeping = false;
	bool bCounterSweepApplied = false;
	TWeakObjectPtr<UNiagaraComponent> WindupEffectComponent;
	TWeakObjectPtr<UMaterialInstanceDynamic> ActiveSprayLipOverlay;
	float SprayLipStrength = 0.f;
	TWeakObjectPtr<UAudioComponent> WindupSoundComponent;
};
