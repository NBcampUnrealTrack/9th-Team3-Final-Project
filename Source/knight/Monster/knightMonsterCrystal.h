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

	/** 바로 Normal로 되돌린다(디버그용). 씨앗은 사라진다. */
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

	/** 강공격을 맞고 터지기까지(예고). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Crystal", meta=(ClampMin=0, Units="s"))
	float PrimeTime = 0.7f;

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

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material;

	float Contamination = 0.f;
	float Prime = 0.f;
};
