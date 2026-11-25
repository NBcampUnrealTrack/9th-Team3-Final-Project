#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "knightGameplayAbility_MonsterBlinkBack.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;

/**
 * 순간이동으로 거리를 벌린 뒤 그 자리에서 브레스를 한 번 쏘는 몬스터 공격(흑관). 근접전에서 거리를 벌리는 패턴.
 *
 * 발동하면 바로 타깃과 BlinkDistanceFromTarget 떨어진 곳으로 옮겨 가고(사전 동작 없음), 나머지는 범위 공격과 같다:
 * Montage(공중에 뜬 채 모았다가 쏘고 내려앉는 동작)를 재생하고 WindupTime 뒤 판정을 낸다. 몽타주는 공중 자세에서 시작하므로
 * 도착 자리에 떠 있는 채로 나타난다.
 *
 * 도착점: 타깃에서 BlinkDistanceFromTarget 떨어진 원 위의 후보 중, 바닥이 있고 몸이 들어가며 타깃이 보이고
 * 벽에서 MinWallClearance 이상 떨어진 곳을 고른다. 그중 경기장 가운데(처음 자리를 품은 내비 메시 범위의 가운데, 없으면 처음 자리)에
 * 가깝고 주변이 트인 곳을 앞에 둔다. 없으면 벽 거리를 줄이고 가운데 조건을 빼서 다른 방향·가까운 거리까지 찾는다.
 * 그래도 없으면 AI 후보에서 빠지고(GetSelectionWeight 0), 직접 발동돼도 공격하지 않고 끝낸다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterBlinkBack : public UknightGameplayAbility_MonsterAreaAttack
{
	GENERATED_BODY()

public:
	static bool BlinkToGround(AknightMonsterCharacterBase& Monster, const FVector& Ground, const FRotator& Facing);
	/** 갈 곳이 없으면 0을 돌려 AI가 다른 공격을 고르게 한다. */
	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 전투 시작(처음 타깃을 두고 이 공격을 고려한 때) 뒤 이 시간(초)이 지나야 고를 수 있다. 근접전에 익숙해진 뒤에 거리를 벌린다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink", meta=(ClampMin=0, Units="s"))
	float FirstUseDelay = 30.f;

	/** 도착했을 때 타깃까지의 거리(cm). 브레스 범위 안으로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink", meta=(ClampMin=0, Units="cm"))
	float BlinkDistanceFromTarget = 2400.f;

	/** 이보다 짧게 움직이게 되면(막혀서) 이동하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink", meta=(ClampMin=0, Units="cm"))
	float MinBlinkTravel = 600.f;

	/** 도착점 둘레(수평 8방향)의 벽·바위까지 최소 거리(cm). 몸이 큰 몬스터가 벽에 붙어 끼지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink", meta=(ClampMin=0, Units="cm"))
	float MinWallClearance = 1200.f;

	/** 사라졌다 나타나기까지 몸을 숨기는 시간(초). 몽타주가 섞여 드는 동안도 가린다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(ClampMin=0, Units="s"))
	float HiddenTime = 0.15f;

	/** 출발한 자리에 남기는 이펙트(바닥에 스폰). */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects")
	TObjectPtr<UNiagaraSystem> DepartureEffect;

	/** 도착한 자리에 내는 이펙트(바닥에 스폰, ArrivalEffectHeight만큼 위). 공중에 나타나므로 몸 높이에 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects")
	TObjectPtr<UNiagaraSystem> ArrivalEffect;

	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(Units="cm"))
	float ArrivalEffectHeight = 0.f;

	/** 출발점에서 도착점까지 이동 궤적에 깔리는 이펙트 한 토막(로컬 X = 진행 방향, 길이 TrailSpacing). */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects")
	TObjectPtr<UNiagaraSystem> TrailEffect;

	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(ClampMin=50, Units="cm"))
	float TrailSpacing = 500.f;

	/** 궤적 높이(바닥에서, cm). 출발점은 몸통 높이, 도착점은 TrailEndHeight로 이어 공중에 나타나는 자리까지 잇는다. */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(Units="cm"))
	float TrailHeight = 450.f;

	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(Units="cm"))
	float TrailEndHeight = 450.f;

	/** 나타날 때 흔드는 카메라(월드 셰이크, 도착점 기준 반지름 ArrivalShakeRadius). */
	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects")
	TSubclassOf<UCameraShakeBase> ArrivalShake;

	UPROPERTY(EditDefaultsOnly, Category="Blink|Effects", meta=(ClampMin=0, Units="cm"))
	float ArrivalShakeRadius = 6000.f;

	/** 갈 수 있는 자리를 좋은 순서로 MaxCount개까지 찾는다. 하나라도 있으면 true. */
	bool FindDestinations(const AActor& Target, TArray<FVector>& OutLocations, int32 MaxCount = 6) const;
	/**
	 * 도착 후보를 더 거를 때 쓴다(기본은 모두 받음). Direction은 타깃에서 후보 쪽, Away는 타깃에서 지금 자리 쪽 수평 방향,
	 * FromCenter·ToCenter는 지금 자리와 후보의 캡슐 가운데.
	 */
	virtual bool AcceptDestination(const FVector& Direction, const FVector& Away, const FVector& FromCenter, const FVector& ToCenter) const { return true; }
	/** 갈 자리가 있어야 고를 수 있는가(기본 true). 제자리에서 쓰는 자식 공격은 false. */
	virtual bool NeedsDestination() const { return true; }
	void SpawnTrail(const FVector& FromFeet, const FVector& ToFeet) const;

private:
	void SetMeshHidden(bool bInHidden);

	FTimerHandle ShowTimer;
	bool bHidden = false;

	/** 후보를 고를 때마다 자리를 찾지 않도록 잠깐 기억한다. */
	mutable double LastDestinationCheckTime = -1000.0;
	mutable bool bLastDestinationFound = false;

	/** 처음 타깃을 두고 이 공격을 고려한 시각. 음수면 아직 전투 전. */
	mutable double EngageTime = -1.0;
};
