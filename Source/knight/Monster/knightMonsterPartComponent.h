#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Interfaces/TargetableInterface.h"
#include "knightMonsterPartComponent.generated.h"

class UAbilitySystemComponent;
class UknightMonsterPartData;
class UPrimitiveComponent;
class USoundBase;
class USkinnedMeshComponent;
struct FGameplayEffectSpec;
struct FknightMonsterPartDefinition;

/** 락온 UI가 부위 표시를 고르는 상태. 내구 비율과 데이터의 CriticalRatio로 정한다. */
UENUM(BlueprintType)
enum class EknightPartCondition : uint8
{
	/** 파괴할 수 없는 부위(몸통 등). 내구 게이지가 없다. */
	Unbreakable,
	Normal,
	/** 남은 내구 비율이 CriticalRatio 이하. 곧 부서진다. */
	Critical,
	Broken
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightMonsterPartBroken, FGameplayTag, PartTag, AActor*, BreakInstigator);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FknightMonsterPartBrokenNative, FGameplayTag /*PartTag*/,
	AActor* /*BreakInstigator*/, AActor* /*BrokenMonster*/);
/** PoiseDamage: 그 타격의 기본 그로기 값(SetByCaller.PoiseDamage, 강한 공격일수록 크다). 타격이 아닌 피해면 0. */
DECLARE_MULTICAST_DELEGATE_FourParams(FknightMonsterPartHitNative, FGameplayTag /*PartTag*/, float /*Damage*/, AActor* /*DamageInstigator*/, float /*PoiseDamage*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightMonsterPartDamaged, FGameplayTag, PartTag, float, RemainingRatio);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FknightMonsterPartConditionChanged, FGameplayTag, PartTag, EknightPartCondition, NewCondition);

/** 부위 하나의 런타임 상태. */
USTRUCT(BlueprintType)
struct FknightMonsterPartState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Part")
	FGameplayTag PartTag;

	/** 지금까지 받은 피해량. 파괴 가능한 부위는 이 값을 BreakDamage와 비교한다. */
	UPROPERTY(BlueprintReadOnly, Category="Part")
	float DamageTaken = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Part")
	bool bBroken = false;
};

/**
 * 몬스터 부위. 타격을 부위로 판정하고, 히트존 배율을 제공하며, 부위 피해를 누적하고 부위 파괴를 처리한다.
 *
 * 타격은 맞은 본(스켈레탈 몬스터) 또는 맞은 컴포넌트의 컴포넌트 태그(테스트 맵의 큐브 대역 같은
 * 별도 프리미티브)로 부위를 판정한다.
 *
 * 부위 피해는 남은 체력에 잘리지 않은 타격 피해량(UknightCoreAttributeSet::GetLastHitDamage) 기준으로
 * 피해 이펙트 컨텍스트의 타격 결과로 찾은 부위에 누적된다. 파괴 시 HideBoneOnBreak(또는 부위 컴포넌트)를 숨기고,
 * 몬스터가 아직 살아 있는 상태라면 BreakEffect 적용, 부위 위치 GameplayCue.PartBreak 실행(부위 태그는 큐의 AggregatedSourceTags에 담김),
 * ASC로의 Event.PartBroken 전송을 함께 처리한다. OnPartBroken 계열 델리게이트는 처치 순간에도 브로드캐스트한다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightMonsterPartComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightMonsterPartComponent();

	/** 런타임 상태를 만들고 소유자의 Core AttributeSet에 바인딩한다. 몬스터가 ASC 준비를 마친 뒤 호출한다. */
	void InitializeParts(const UknightMonsterPartData* InPartData, UAbilitySystemComponent* InASC);

	FGameplayTag ResolvePart(const FHitResult& Hit) const;

	/**
	 * 이동 캡슐에만 맞은 타격의 맞은 지점을 가장 가까운 몸 바디 표면으로 옮긴다. 연출(히트 이펙트·소리) 위치 전용이다.
	 * 캡슐 표면 그대로면 이펙트가 몸에서 1m 넘게 떨어진 허공에서 터진다. 부위·피해 판정은 원래 히트로 한다(옮긴 히트를 넘기지 않는다). 옮겼으면 true.
	 */
	bool SnapCapsuleHitToBody(FHitResult& Hit) const;

	/**
	 * 맞은 부위의 겉면 재질(EknightHitSurface)에 맞는 이펙트를 Hit 지점에서 한 번 낸다. 부위는 PartHit(판정에 쓴 원래 히트)로 찾고,
	 * 드러나지 않은 약점은 덮은 부위의 재질을 쓴다. 크기는 캡슐 반지름(몸집)에 맞춰 키운다.
	 */
	void PlayHitSurfaceEffect(const FHitResult& PartHit, const FHitResult& Hit, bool bWeakpoint) const;
	float GetDamageMultiplier(const FGameplayTag& PartTag) const;
	/** 맞은 부위의 그로기 배율(부위 정의 PoiseMultiplier). 부위를 못 찾으면 1. */
	float GetPoiseMultiplier(const FGameplayTag& PartTag) const;

	UFUNCTION(BlueprintPure, Category="Knight|Monster")
	bool IsPartBroken(FGameplayTag PartTag) const;

	/** 부위 데이터의 DisplayName(예: 꼬리). 없는 부위면 빈 글. HUD 부위 파괴 알림이 쓴다 (#1075). */
	UFUNCTION(BlueprintPure, Category="Knight|Monster")
	FText GetPartDisplayName(FGameplayTag PartTag) const;

	/** 남은 내구 비율(1 = 멀쩡, 0 = 파괴). 파괴할 수 없는 부위와 모르는 태그는 1. */
	UFUNCTION(BlueprintPure, Category="Knight|Monster")
	float GetPartHealthRatio(FGameplayTag PartTag) const;

	/** 모르는 태그는 Unbreakable. */
	UFUNCTION(BlueprintPure, Category="Knight|Monster")
	EknightPartCondition GetPartCondition(FGameplayTag PartTag) const;

	UFUNCTION(BlueprintPure, Category="Knight|Monster")
	const TArray<FknightMonsterPartState>& GetPartStates() const { return PartStates; }

	/** LockOnSocket이 있고 부위 파괴로 숨겨지지 않은 부위들의 락온 지점. */
	void GetTargetPoints(TArray<FknightTargetPoint>& OutPoints) const;

	/** 부위의 월드 위치. 태그가 붙은 첫 컴포넌트를, 없으면 첫 본을 쓴다. 둘 다 없으면 false. */
	bool GetPartLocation(const FGameplayTag& PartTag, FVector& OutLocation) const;

	/** 부위에 피해를 직접 더한다(스크립트 이벤트, 디버그용). 일반 타격은 Core AttributeSet을 거친다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster")
	void ApplyPartDamage(FGameplayTag PartTag, float Damage, AActor* DamageInstigator, float PoiseDamage = 0.f);

	UPROPERTY(BlueprintAssignable, Category="Knight|Monster")
	FknightMonsterPartBroken OnPartBroken;

	/** Native companion with the owning monster; preserves the existing Blueprint event signature. */
	FknightMonsterPartBrokenNative OnPartBrokenNative;

	/** 모든 부위(파괴할 수 없거나 이미 파괴된 부위 포함)가 피해를 받을 때마다. 드러난 약점에 쌓인 피해를 세는 어빌리티가 쓴다(흑관 결정 거두기). */
	FknightMonsterPartHitNative OnPartHitNative;

	/** 파괴 가능한 부위가 피해를 받을 때마다. 파괴하는 타격도 포함한다(RemainingRatio 0). 파괴된 뒤와 파괴할 수 없는 부위는 보내지 않는다. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Monster")
	FknightMonsterPartDamaged OnPartDamaged;

	/** Normal → Critical, Normal/Critical → Broken. 한 타격에 빈사를 건너뛰고 파괴되면 Broken만 보낸다. OnPartBroken보다 먼저 온다. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Monster")
	FknightMonsterPartConditionChanged OnPartConditionChanged;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * 이동 캡슐에만 맞은 타격은, 플레이어가 락온한 부위가 드러나 있고(부서지지 않음) 맞은 지점이 그 부위 락온 지점(LockOnSocket)에서
	 * 이 거리(cm) 안이면 그 부위로 맞는다. 가까운 몸 바디로 보정하는 것(knight.Combat.CapsuleHitPartDistance)보다 먼저 본다.
	 * 잔향 공명기관(가슴)은 일어나는 동안에도 이동 캡슐(반지름 2.7m) 축 가까이 묻혀 있어서, 칼이 늘 캡슐 겉면에 먼저 닿고
	 * 다리·날개로 보정돼 한 번도 맞지 않았다. 0이면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Part|Hit", meta=(ClampMin=0, Units="cm"))
	float CapsuleHitLockedPartDistance = 350.f;

private:
	void HandleDamaged(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* EffectSpec,
		float Magnitude, float OldValue, float NewValue);
	void BreakPart(int32 PartIndex, AActor* BreakInstigator);
	/** 부위 정의에 BreakPieceMesh가 있으면 HideBoneOnBreak 뼈의 지금 자세 그대로 조각을 만들어 떨어뜨린다. */
	void SpawnBreakPiece(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const;
	void AttachStumpCap(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const;
	void ShowWound(const FknightMonsterPartDefinition& Definition, USkinnedMeshComponent* Mesh) const;
	int32 FindPartIndex(const FGameplayTag& PartTag) const;
	/** 이동 캡슐에만 맞은 타격의 부위: 맞은 지점에서 가까운 몸 바디(knight.Combat.CapsuleHitPartDistance 안)의 부위. 없으면 nullptr. */
	const int32* FindCapsuleHitPart(const FHitResult& Hit) const;
	/** 이동 캡슐에만 맞은 타격의 부위: 플레이어가 락온한 드러난 부위(CapsuleHitLockedPartDistance 안). 없으면 INDEX_NONE. */
	int32 FindLockedCapsuleHitPart(const FHitResult& Hit) const;
	float GetHealthRatio(int32 PartIndex) const;
	/** 이 판에서 부위가 부서지는 피해량. 부위 데이터의 BreakDamage에 보스 난이도 배율(어려움 1.5)을 곱한다. */
	float GetBreakDamage(const FknightMonsterPartDefinition& Definition) const;
	EknightPartCondition GetCondition(int32 PartIndex) const;
	const FknightMonsterPartDefinition* GetDefinition(int32 PartIndex) const;
	/** 부위의 ComponentTags 중 하나를 가진 소유자 컴포넌트들. */
	void GetPartComponents(int32 PartIndex, TArray<UPrimitiveComponent*>& OutComponents) const;

	UPROPERTY()
	TObjectPtr<const UknightMonsterPartData> PartData;

	UPROPERTY()
	TArray<FknightMonsterPartState> PartStates;

	TMap<FName, int32> BoneToPart;
	TMap<FName, int32> ComponentTagToPart;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	void UnbindASC();
	void HandleExposureChanged(FGameplayTag Tag, int32 Count, TSoftObjectPtr<USoundBase> Voice);
};
