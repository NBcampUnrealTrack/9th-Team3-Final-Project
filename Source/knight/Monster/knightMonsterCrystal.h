#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayTagContainer.h"
#include "GenericTeamAgentInterface.h"
#include "Combat/knightCombatTypes.h"
#include "GameFramework/Actor.h"
#include "Interfaces/CombatInterface.h"
#include "knightMonsterCrystal.generated.h"

class AknightMonsterCharacterBase;
class UAbilitySystemComponent;
class UMaterialInstanceDynamic;
class UNiagaraSystem;
class UAudioComponent;
class USoundBase;
class UStaticMeshComponent;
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
	/** 터져서 사라짐. 오염시킨 몬스터가 분노에서 풀려 일반 상태가 되면 RestoreDelay 뒤 Normal로 돌아온다. */
	Broken
};

/**
 * 흑관 환경 기믹의 결정. 평소엔 몬스터 범위 공격의 엄폐물이고, 공격을 실제로 막은 결정은 오염된다. 오염된 결정을 플레이어가
 * 강공격으로 치면 PrimeTime 뒤 터지고, 범위 안의 플레이어는 피해를 입고(구르기로 피함), 범위 안의 몬스터는 분노가 풀리며
 * 탈진하고 가장 가까운 부위에 피해를 받는다.
 *
 * - 플레이어 근접 판정에 맞도록 ASC + CombatInterface + 몬스터 팀을 갖는다(플레이어 코드는 그대로). 몬스터 팀이라
 *   몬스터 공격에는 맞지 않는다.
 * - 플레이어 캡슐과 투사체는 막고, 몬스터 캡슐은 통과시킨다(IgnoreActorWhenMoving). 내비게이션에는 영향이 없다.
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
	bool IsCover() const { return State != EknightCrystalState::Broken; }
	float GetCoverRadius() const { return CoverRadius; }

	UFUNCTION(BlueprintPure, Category="Knight|Crystal")
	EknightCrystalState GetState() const { return State; }

	/** 공격을 막았을 때 부른다. Normal이면 오염되고, 이미 오염돼 있으면 오염 시간을 다시 센다. Source는 막은 공격의 몬스터(분노가 끝나는 때를 보고 복구한다). */
	void Contaminate(AknightMonsterCharacterBase* Source);

	/** 폭발 예고를 시작한다(디버그·테스트용으로도 쓴다). Contaminated일 때만. */
	void StartPrime();

	/** 결정 씨앗으로 심었을 때 부른다. GrowTime 동안 자라나고 Lifetime 뒤 사라진다. 터지면 복구하지 않고 사라진다. */
	void InitSeed(float GrowTime, float Lifetime);

	bool IsSeed() const { return bSeed; }

	/**
	 * 몬스터가 거둬 간다(흑관 결정 거두기). 터지지 않은 결정(Normal, Contaminated)만 폭발 없이 사라지고, 터진 결정처럼 오염시킨 몬스터가
	 * 일반 상태로 돌아오면 복구된다. 씨앗은 사라진다. 거뒀으면 true.
	 */
	bool Absorb();

	/** Normal로 되돌린다. 터져 있던 바위는 예고 뒤 땅속에서 솟아오르고, 서 있던 바위(디버그)는 상태만 바뀐다. 씨앗은 사라진다. */
	void Restore();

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

	/** 엄폐 반경(위에서 본 반지름). 메시 굵기에 맞춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=1, Units="cm"))
	float CoverRadius = 200.f;

	/** 오염이 유지되는 시간. 이 안에 터뜨리지 않으면 평상으로 돌아간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0.1, Units="s"))
	float ContaminatedTime = 25.f;

	/** 강공격을 맞고 터지기까지(예고). 친 플레이어가 폭발 범위를 벗어나거나 구르기를 준비할 시간이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0, Units="s"))
	float PrimeTime = 2.f;

	/** 오염시킨 몬스터가 일반 상태로 돌아온 뒤 터진 결정이 다시 솟기까지. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0, Units="s"))
	float RestoreDelay = 3.f;

	/** 이 태그를 가진 플레이어 어빌리티로 맞아야 터진다(강공격 콤보). 차지 강공격(knightGameplayAbility_HeavyAttack)도 터뜨린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(Categories="Ability"))
	FGameplayTagContainer DetonateAbilityTags;

	/** 오염된 결정을 강공격이 아닌 공격으로 쳤을 때 한 번 띄우는 [AI] 안내. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(MultiLine=true))
	FText DeflectHint;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=1, Units="cm"))
	float ExplosionRadius = 1800.f;

	/** 범위 안 플레이어에게 주는 피해. DamageEffect가 필요하다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion")
	FknightMeleeHitParams ExplosionHitParams;

	/** 범위 안 몬스터의 가장 가까운 파괴 가능 부위에 더하는 피해. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0))
	float MonsterPartDamage = 400.f;

	/**
	 * 터질 때 바위 대신 꺼내 튕겨 내는 조각 메시. 조각의 피벗은 바위 메시 원점과 같아서, 바위 자리에 그대로 두면 원래 바위 모양이 된다.
	 * 조각은 터지는 순간의 바위 재질(빛나는 균열)을 이어받아 ChunkGlowTime 동안 빛이 꺼지고, ChunkLifetime 뒤 작아지며 사라진다.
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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0, Units="s"))
	float ChunkLifetime = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal|Explosion", meta=(ClampMin=0.01, Units="s"))
	float ChunkShrinkTime = 0.6f;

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
	void Explode();
	void HitMonsters();
	void HandleSourceEnragedChanged(const FGameplayTag Tag, int32 NewCount);
	void TryScheduleRestore();
	void IgnoreMonsterCapsule(AActor* Actor);
	void UpdateMaterial();

	void ExpireSeed();
	bool bSeed = false;
	float SeedGrowTime = 0.f;
	float SeedGrowth = 1.f;
	FVector FullScale = FVector::OneVector;
	FTimerHandle SeedLifeTimer;

	EknightCrystalState State = EknightCrystalState::Normal;
	TWeakObjectPtr<AknightMonsterCharacterBase> Source;
	FDelegateHandle SourceEnragedHandle;
	FDelegateHandle EffectAppliedHandle;
	FDelegateHandle ActorSpawnedHandle;
	FTimerHandle StateTimer;

	/** 복구 연출: 예고 → 땅속에서 솟기(떨림, 더 올라갔다 내려앉기) → 열기 식히기. 진행 중이면 true. */
	bool UpdateRegrow(float DeltaSeconds);
	/** 예고가 끝나면 충돌을 켜고 엄폐물(Normal)로 되돌린 뒤 밀어 올리기 시작한다. */
	void StartRise();
	/** 진행 중인 복구 연출을 끝내고 바위를 제자리에 둔다(솟는 도중 터지거나 거둬질 때). */
	void FinishRegrow();
	void PushPlayersAway();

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
	/** 조각의 빛을 끄고, 수명이 다하면 작아지게 한 뒤 지운다. 조각이 남아 있으면 true. */
	bool UpdateChunks(float DeltaSeconds);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Chunks;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ChunkMaterial;

	FVector ChunkScale = FVector::OneVector;
	float ChunkAge = 0.f;

	/** 메시의 모든 머티리얼 슬롯(바위·결정 조각)의 동적 인스턴스. 같은 파라미터를 함께 받는다. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	float Contamination = 0.f;
	float Prime = 0.f;
};
