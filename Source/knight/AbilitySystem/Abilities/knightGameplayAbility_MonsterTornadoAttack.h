#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterTornado.h"
#include "knightGameplayAbility_MonsterTornadoAttack.generated.h"

class UAbilityTask_Repeat;
class UAnimMontage;
class USoundBase;

/**
 * 공중 턴의 날짐승이 날갯짓으로 바닥에 회오리(AknightMonsterTornado)를 만들어 타깃을 쫓게 한 뒤 지쳐 내려앉는 공격(잔향 회오리).
 *
 *   날갯짓: SummonMontage를 재생하며 타깃 쪽으로 돈다. SpawnTime에 몸 아래 바닥에 회오리를 만들고,
 *           분노 중이면 EnragedTornadoCount개를 SpawnInterval 간격으로 만든다. 여러 개면 좌우로 SpawnSpread씩 벌려 놓고
 *           첫 진행 방향도 SpreadAngle씩 벌려 양옆에서 조여 오게 한다. 0이면 각자 자리에서 타깃 쪽으로 나가 타깃 근처에서 엇갈린다.
 *           bEnragedVolley면 분노 중에는 벌리지 않고 한 자리에서 연달아 쏘고, 마지막 하나는 EnragedLastScale배 크기로 만든다.
 *   지침: ExhaustTime부터 TiredTime 동안 날갯짓(메시 애니메이션 전체)이 TiredAnimRate까지 점점 느려지고, 높이도 TiredAirAlpha까지
 *         내려온다. 떨어질 것을 미리 보여 플레이어가 다가갈 틈을 준다. 착지 때는 남은 높이를 LandDescendTime 동안 내려온다.
 *         bFallOnLastLaunch면 따로 지치는 구간 없이, 회오리를 하나 만들 때마다 한 단계씩 지치다가(높이가 다음 단계까지 이어서 내려오고
 *         날갯짓이 느려짐) 마지막 회오리가 출발한 뒤 몸 밑에서 멀어질 때까지 공중에서 멈칫했다가 떨어진다.
 *         "회오리에 힘을 다 써서 떨어진다"가 보이게 하고, 떨어지는 몸이 회오리 기둥에 가리지 않게 한다.
 *   탈진 착지: 지침이 끝나면 공중 턴을 끝내고 LandMontage를 LandHoldTime 동안, 이어서 GetUpMontage를 재생한다(공격 없는 딜 타임).
 *             bFallOnLastLaunch면 LandMontage는 바닥에 닿는 순간(LandDescendTime 뒤) 틀고, 떨어지는 동안은 멈칫한 자세를 이어 간다.
 *             공중이 아니면 착지 없이 끝난다. 일어난 뒤부터 지상 턴이 처음부터 시작된다.
 *             착지부터 끝날 때까지 State.Monster.Collapsed를 붙인다(엎드린 몸·날개로 플레이어를 밀어내지 않음).
 *             일어나는 동안(GetUpMontage)은 State.Monster.GettingUp도 붙인다(잔향 가슴 약점 노출).
 *
 * 공중 턴을 스스로 끝내므로 Selection.RequiredOwnerTags에 State.Monster.LastAirAttack을 넣어 공중 턴의 마지막 공격으로만 쓴다.
 *
 * 회오리는 어빌리티와 따로 움직이므로 착지하는 동안에도 타깃을 쫓는다. 회피만 되게 하려면 HitParams.DamageEffect에
 * 가드 범위 0인 피해 실행을 쓰고 bCanBeParried를 끈다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterTornadoAttack : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterTornadoAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> SummonMontage;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado")
	FknightMonsterTornadoParams Tornado;

	/** 발동부터 첫 회오리가 생기기까지(SummonMontage 초). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0, Units="s"))
	float SpawnTime = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=1))
	int32 TornadoCount = 1;

	/** State.Monster.Enraged일 때 만드는 수(잔향 공명해방 2개). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=1))
	int32 EnragedTornadoCount = 2;

	/** 분노 중에는 좌우로 벌리지 않고 몸 아래 한 자리에서 SpawnInterval 간격으로 연달아 타깃을 향해 쏜다(잔향 공명 3연사). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado")
	bool bEnragedVolley = false;

	/** 분노 중 마지막 회오리의 크기 배율. 판정(Radius·Height)과 이펙트, 물결이 함께 커진다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0.1))
	float EnragedLastScale = 1.f;

	/**
	 * 연사 회오리는 다 만들어져 출발하는 순간 타깃의 지금 위치로 다시 겨눈다(Tornado.bReaimOnLaunch).
	 * 끄면 생길 때 겨눈 방향으로 나가서, 계속 움직이면 세 개가 모두 처음 위치 쪽으로 지나간다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(EditCondition="bEnragedVolley"))
	bool bVolleyReaimOnLaunch = true;

	/**
	 * 끄면 연사 회오리가 쫓지 않고 출발할 때 겨눈 방향으로 일직선으로 지나간다. bVolleyReaimOnLaunch를 켜 두면
	 * 회오리마다 출발 순간의 타깃 위치로 날아가므로, 세 개를 연달아 옆으로 피할 수 있다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(EditCondition="bEnragedVolley"))
	bool bVolleyHoming = true;

	/** 연사 회오리가 쫓으며 꺾는 속도(Tornado.TurnRate 대신). 0이면 Tornado.TurnRate를 쓴다. bVolleyHoming이 꺼져 있으면 보지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(EditCondition="bEnragedVolley", ClampMin=0, Units="deg"))
	float VolleyTurnRate = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0, Units="s"))
	float SpawnInterval = 0.6f;

	/** 여러 개일 때 이웃한 회오리 사이의 거리(몸 오른쪽 방향). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0, Units="cm"))
	float SpawnSpread = 800.f;

	/** 여러 개일 때 이웃한 회오리의 첫 진행 방향 차이. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float SpreadAngle = 70.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Tornado", meta=(ClampMin=0, Units="deg"))
	float TurnRate = 180.f;

	/**
	 * 발동할 때 타깃이 이 거리(수평, cm) 안에 붙어 있으면, 회오리를 만들기 전에 타깃 반대쪽으로 물러난다(바로 옆에서 쏘지 않게).
	 * 0이면 물러나지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Retreat", meta=(ClampMin=0, Units="cm"))
	float RetreatTriggerDistance = 0.f;

	/** 물러난 뒤 타깃과의 수평 거리(cm). 벽에 막히면 그 앞까지만 간다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Retreat", meta=(ClampMin=0, Units="cm"))
	float RetreatDistance = 1500.f;

	/** 물러나는 데 걸리는 시간(초). 이만큼 첫 회오리와 예고가 늦어진다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Retreat", meta=(ClampMin=0.05, Units="s"))
	float RetreatTime = 1.f;

	/** 발동부터 지치기 시작하기까지. 마지막 회오리가 생긴 뒤여야 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, Units="s"))
	float ExhaustTime = 2.5f;

	/** 공중에서 날갯짓이 느려지는 시간. 끝나면 탈진 착지한다. 0이면 바로 떨어진다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, Units="s"))
	float TiredTime = 3.f;

	/** 지침이 끝날 때의 애니메이션 속도 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0.05, ClampMax=1))
	float TiredAnimRate = 0.35f;

	/** 지치는 동안 내려오는 높이(0 = 지상 높이, 1 = 공중 높이). 처음엔 천천히, 끝으로 갈수록 빨리 내려온다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, ClampMax=1))
	float TiredAirAlpha = 0.35f;

	/**
	 * 켜면 마지막 회오리가 다 만들어져 출발하는 순간(마지막 생성 + Tornado.GrowTime) 떨어진다. ExhaustTime·TiredTime은 쓰지 않는다.
	 * 회오리를 하나 만들 때마다 TiredAnimRate·TiredAirAlpha 쪽으로 한 단계씩(만든 수 / 전체 수) 지치고, 떨어질 때는 점점 빨라지며 내려온다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land")
	bool bFallOnLastLaunch = false;

	/**
	 * 회오리를 만드는 순간 그 단계의 높이보다 더 꺼지는 폭(0 = 지상 높이, 1 = 공중 높이 기준). SpawnDipTime 동안 꺼지고 SpawnRecoverTime 동안 돌아온다.
	 * 0이면 꺼지지 않고, 다음 회오리(마지막이면 출발)까지 그 단계의 높이로 이어서 내려온다.
	 * 회오리마다 꺼졌다 돌아오면 여러 개를 연달아 만들 때 높이가 계단처럼 뚝뚝 끊겨 내려와서 기본값을 0으로 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, ClampMax=1))
	float SpawnDip = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="s"))
	float SpawnDipTime = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="s"))
	float SpawnRecoverTime = 0.35f;

	/**
	 * 마지막 회오리가 출발한 뒤 떨어지기 전에 멈칫하는 최소 시간. 이동안 애니메이션이 ThrowHoldAnimRate로 거의 멈춘다.
	 * 최소 시간이 지나도 마지막 회오리가 몸에서 수평으로 (회오리 반지름 + ThrowClearMargin)만큼 멀어질 때까지는 기다린다(ThrowHoldMaxTime까지).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="s"))
	float ThrowHoldTime = 0.25f;

	/** 멈칫을 끝내는 마지막 회오리 바깥 가장자리와 몬스터 사이 수평 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="cm"))
	float ThrowClearMargin = 250.f;

	/** 회오리가 멀어지지 않아도(타깃이 몸 밑에 있는 등) 이 시간이 지나면 떨어진다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="s"))
	float ThrowHoldMaxTime = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0.01, ClampMax=1))
	float ThrowHoldAnimRate = 0.05f;

	/** 애니메이션 속도 배율이 1만큼 바뀌는 데 걸리는 시간(단계마다 느려질 때, 떨어지며 원래 속도로 돌아올 때). 0이면 바로 바뀐다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(EditCondition="bFallOnLastLaunch", ClampMin=0, Units="s"))
	float AnimRateBlendTime = 0.3f;

	/** 회오리를 하나 만들어 지칠 때마다 내는 무거운 날갯짓. 차례로 돌려 쓴다(공격 중에는 호버 날갯짓 소리가 꺼져 있다). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound")
	TArray<TObjectPtr<USoundBase>> StrainSounds;

	/** 마지막 회오리까지 지쳤을 때 StrainSounds 음높이를 이만큼 낮춘다(처음 하나는 거의 그대로). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(ClampMin=0, ClampMax=0.5))
	float StrainPitchDrop = 0.15f;

	/** 힘이 끊겨 떨어지기 시작할 때 내는 짧은 바람 소리(bFallOnLastLaunch). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Sound", meta=(EditCondition="bFallOnLastLaunch"))
	TObjectPtr<USoundBase> FallSound;

	/** 지침이 끝난 높이에서 바닥까지 내려오는 시간. bFallOnLastLaunch가 아니면 착지(LandMontage)와 함께 시작한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, Units="s"))
	float LandDescendTime = 0.8f;

	/** 탈진 착지(바닥에 떨어져 엎드림). 비어 있으면 착지 없이 끝난다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land")
	TObjectPtr<UAnimMontage> LandMontage;

	/** 떨어지기 시작한 때부터 일어나기 시작할 때까지. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0, Units="s"))
	float LandHoldTime = 4.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Land")
	TObjectPtr<UAnimMontage> GetUpMontage;

	/**
	 * GetUpMontage 재생 속도. 1보다 낮추면 천천히 일어나 일어나는 동안(State.Monster.GettingUp, 잔향 가슴 약점 노출)이 길어진다.
	 * 0.8이면 1.25배. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Land", meta=(ClampMin=0.1, ClampMax=3))
	float GetUpPlayRate = 1.f;

private:
	UFUNCTION()
	void HandleTick(int32 ActionNumber);

	UFUNCTION()
	void HandleGetUpFinished();

	/** 날갯짓(SummonMontage)과 첫 회오리 예고를 시작한다(Summon 단계). 물러났으면 물러난 뒤에 부른다. */
	void StartSummon();
	void SpawnTornado(int32 Index, int32 Count);
	void StartLand();
	void PlayLandMontage();
	/** bFallOnLastLaunch: 마지막 회오리가 몸 밑에서 충분히 멀어졌는지. 회오리가 없어졌으면 true. */
	bool IsLastTornadoClear() const;
	/** 메시 애니메이션 속도 배율(지침). */
	void SetAnimRate(float Rate);
	void SetGettingUp(bool bOn);
	/** bFallOnLastLaunch: 회오리를 하나 만든 직후 한 단계 지친다(높이가 꺼지고 날갯짓이 느려짐). */
	void StartSpawnStrain();
	void UpdateAnimRate(float DeltaTime);

	enum class EPhase : uint8 { Retreat, Summon, Tired, Throw, Land, GetUp };

	TWeakObjectPtr<UAbilityTask_Repeat> TickTask;
	EPhase Phase = EPhase::Summon;
	float PhaseTime = 0.f;
	/** 이번 발동에서 물러나는 시간(물러나지 않으면 0). 회오리·예고·지침 시각이 이만큼 늦어진다. */
	float RetreatDelay = 0.f;
	FVector RetreatStart = FVector::ZeroVector;
	FVector RetreatEnd = FVector::ZeroVector;
	int32 SpawnCount = 0;
	int32 Spawned = 0;
	bool bEnraged = false;
	bool bLanded = false;
	bool bLandMontagePlayed = false;
	TWeakObjectPtr<AknightMonsterTornado> LastTornado;
	float LastTornadoRadius = 0.f;
	bool bGettingUpApplied = false;
	/** bFallOnLastLaunch: 지금 애니메이션 속도 배율과 목표, 지금 단계의 높이, 꺼진 높이를 되돌릴 시각(PhaseTime, 음수면 없음). */
	float AnimRate = 1.f;
	float AnimRateTarget = 1.f;
	float StrainAirAlpha = 1.f;
	float StrainRecoverAt = -1.f;
};
