#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "knightMonsterPartData.generated.h"

class AknightMonsterBreakPiece;
class UGameplayEffect;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;
class USkeletalMesh;

/**
 * 맞은 부위의 겉면 재질. 칼이 맞은 부위에서 튀는 것(UknightMonsterPartData::HitSurfaceEffects)을 고른다.
 * 피는 쓰지 않는다. 단단한 곳은 불꽃, 몸은 비늘 파편, 결정은 보라 결정 조각.
 */
UENUM(BlueprintType)
enum class EknightHitSurface : uint8
{
	/** 부위 데이터의 BodyHitSurface를 따른다. */
	Default,
	/** 머리·뿔·발톱·꼬리처럼 단단한 곳: 불꽃과 금속성 파편. */
	Hard,
	/** 몸통·날개·다리: 어두운 비늘 파편과 먼지. */
	Hide,
	/** 결정: 보라 결정 조각. */
	Crystal,
};

/** 한 재질에서 튀는 이펙트. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightHitSurfaceEffect
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface")
	EknightHitSurface Surface = EknightHitSurface::Hide;

	/** 맞은 지점에 맞은 면 법선을 로컬 +Z로 세워 한 번 스폰한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface", meta=(ClampMin=0.01))
	float Scale = 1.f;

	/** 약점 타격(공용 약점 큐가 나가는 배율)일 때 Scale에 더 곱한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface", meta=(ClampMin=0.01))
	float WeakpointScale = 1.3f;
};

/** One hittable region of a monster (head, foreleg, tail) and its hitzone and break rules. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterPartDefinition
{
	GENERATED_BODY()

	/** Identity under Monster.Part (for example Monster.Part.Wyvern.Head). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part", meta=(Categories="Monster.Part"))
	FGameplayTag PartTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part")
	FText DisplayName;

	/** Physics asset body bones that belong to this part. A hit's BoneName is matched against these. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part")
	TArray<FName> Bones;

	/**
	 * Component tags that belong to this part. A hit on a component carrying one of these tags resolves to
	 * this part. For separate primitives (cube stand-ins in test maps, detachable armor meshes); bones win
	 * when a hit matches both.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part")
	TArray<FName> ComponentTags;

	/** Hitzone multiplier (1 = neutral). Weak points are simply high values; the hit cue switches at the attack's threshold. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hitzone", meta=(ClampMin=0))
	float DamageMultiplier = 1.f;

	/**
	 * 이 부위를 맞혔을 때 들어가는 그로기 배율(1 = 그대로). 부서진 뒤에도 같다.
	 * 머리는 피해(DamageMultiplier), 다리는 그로기처럼 부위마다 때릴 이유를 나눌 때 쓴다(예: 잔열 앞다리 1.5).
	 * 퍼펙트 가드로 깎이는 그로기(ParriedPoiseDamageRatio)에는 쓰지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hitzone", meta=(ClampMin=0))
	float PoiseMultiplier = 1.f;

	/**
	 * 비어 있지 않으면 몬스터에 이 태그 중 하나가 있을 때만 이 부위로 맞는다(그로기 중에만 드러나는 약점).
	 * 그 밖에는 CoveredByPart로 맞고, 이 부위의 배율과 내구도는 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hitzone", meta=(Categories="State"))
	FGameplayTagContainer ExposedTags;

	UPROPERTY(EditDefaultsOnly, Category="Hitzone", meta=(EditCondition="!ExposedTags.IsEmpty()"))
	TSoftObjectPtr<USoundBase> ExposedHintVoice;

	/** ExposedTags가 없을 때 대신 맞는 부위(약점을 덮고 있는 몸통 등). 비워 두면 부위 없이 맞는다(배율 1). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hitzone", meta=(Categories="Monster.Part", EditCondition="!ExposedTags.IsEmpty()"))
	FGameplayTag CoveredByPart;

	/** Socket or bone used as a lock-on point. None means this part is not a lock-on point. */
	/** 맞으면 튀는 것을 고르는 겉면 재질. Default면 부위 데이터의 BodyHitSurface. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hitzone")
	EknightHitSurface HitSurface = EknightHitSurface::Default;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lock On")
	FName LockOnSocket;

	/** Lock on to the first component with one of ComponentTags (its origin). For parts without a skeleton socket. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lock On")
	bool bLockOnComponent = false;

	/**
	 * 켜면 ExposedTags가 없을 때(약점이 가려져 있을 때)도 이 부위를 락온할 수 있다.
	 * 끄면 드러난 동안에만 락온 대상이다(흑관 결정 거두기의 목 아래). 잔향 공명기관은 켠다.
	 * 맞는 판정은 그대로다: 가려진 동안 맞으면 CoveredByPart로 맞는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Lock On", meta=(EditCondition="!ExposedTags.IsEmpty()"))
	bool bLockOnWhileCovered = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break")
	bool bBreakable = false;

	/** Damage this part must take (after hitzone scaling) before it breaks. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", ClampMin=1))
	float BreakDamage = 500.f;

	/** Remaining durability ratio (BreakDamage left / BreakDamage) at or below which the part counts as critical (near break). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", ClampMin=0, ClampMax=1))
	float CriticalRatio = 0.3f;

	/** Hitzone multiplier after the break (a broken horn often becomes softer). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", ClampMin=0))
	float BrokenDamageMultiplier = 1.f;

	/** Applied to the monster on break (weaken an attack, grant a tag the AI reacts to). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TSubclassOf<UGameplayEffect> BreakEffect;

	/**
	 * Loose tags added to the monster's ability system on break (for example Monster.State.Broken.ForelegL).
	 * Attacks list these in Selection.BlockedOwnerTags to stop being picked, without a GE asset per part.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", Categories="Monster.State.Broken"))
	FGameplayTagContainer GrantedTagsOnBreak;

	/** Bone hidden on break, including its children (tail cut, horn snapped). None hides nothing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	FName HideBoneOnBreak;

	/** Hide the part's tagged components and turn off their collision on break. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	bool bHideComponentsOnBreak = false;

	/**
	 * 파괴되면 HideBoneOnBreak 자리에서 떨어지는 조각(잘린 꼬리). 원본 메시의 기준 자세에서 잘라 낸 메시로, 피벗은 그 뼈의 관절,
	 * 크기는 원본 메시와 같아야 한다. 비우면 떨어뜨리지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TObjectPtr<UStaticMesh> BreakPieceMesh;

	/** 조각을 만드는 액터. 남는 시간, 튕겨 나가는 속도, 절단면이 식는 시간은 이 클래스(또는 Blueprint 자식)에서 조정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TSubclassOf<AknightMonsterBreakPiece> BreakPieceClass;

	/** 부서지는 순간 부위 자리에서 한 번 재생한다(잔향 가슴 약점). 비우면 소리 없음. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TObjectPtr<USoundBase> BreakSound;

	/**
	 * 부서지는 순간 부위 자리에서 한 번 터뜨리는 이펙트(조각·가루). 몬스터가 보는 방향으로 돌려 스폰한다.
	 * 공용 파괴 큐(GameplayCue.PartBreak) 위에 더해지며, 비우면 공용 큐만 나온다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TObjectPtr<UNiagaraSystem> BreakVisual;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", ClampMin=0.01))
	float BreakVisualScale = 1.f;

	/** 부서지는 순간 부위 자리에서 화면에 퍼지는 충격파 세기(1 = 기본, 0 = 없음). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable", ClampMin=0, ClampMax=3))
	float BreakScreenShockwave = 1.f;

	/** 떨어진 조각(BreakPieceMesh)이 처음 땅에 닿을 때 한 번 재생한다. 비우면 소리 없음. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	TObjectPtr<USoundBase> BreakPieceLandSound;

	/**
	 * 부서지면 몸 머티리얼(파츠 데이터의 WoundMaterialIndex 칸)의 이 스칼라 파라미터를 1로 바꿔 상처를 드러낸다(0 = 정상, 1 = 파괴).
	 * 예: 잔열 머리 HeadBroken. 몸 머티리얼이 이 파라미터를 가진 상처 머티리얼(MI_*_PartBreak)이어야 보인다. 비우면 쓰지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(EditCondition="bBreakable"))
	FName WoundMaterialParameter;

	/**
	 * HideBoneOnBreak로 잘린 자리를 덮는 마개(단면). 숨긴 뼈의 부모 뼈에 붙어 따라 움직인다. 뼈를 숨기면 잘린 끝이 오므라지거나
	 * 뚫려 보이므로 그 위에 단면을 씌운다. 원통 메시(축 Z, 반지름 50, 높이 100, 피벗 가운데)를 납작하게 눌러 쓴다. 비우면 마개 없음.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable"))
	TObjectPtr<UStaticMesh> StumpCapMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable"))
	TObjectPtr<UMaterialInterface> StumpCapMaterial;

	/** 마개 반지름(옆, 위). 메시 배율 전 단위로, 기준 자세의 잘린 단면 크기보다 조금 크게 잡는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable"))
	FVector2D StumpCapRadius = FVector2D(10.f, 10.f);

	/** 잘린 관절에서 마개 중심까지(X = 잘려 나간 쪽, Y = 옆, Z = 위). 메시 배율 전 단위. 단면이 관절보다 위에 있으면 Z를 올린다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable"))
	FVector StumpCapOffset = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable", ClampMin=0.01))
	float StumpCapThickness = 1.f;

	/** 마개 중심에 붙여 계속 재생하는 이펙트(잘린 단면에서 새는 불티·어둠). 로컬 +X가 잘려 나간 쪽이다. 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break|Stump", meta=(EditCondition="bBreakable"))
	TObjectPtr<UNiagaraSystem> StumpEffect;
};

/** 여러 부위가 모두 부서졌을 때만 붙는 태그(두 앞발이 다 부서져야 봉인되는 공격 등). */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterPartBreakCombo
{
	GENERATED_BODY()

	/** 이 태그가 몬스터에 모두 있으면(보통 각 부위의 GrantedTagsOnBreak) GrantedTags를 붙인다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(Categories="Monster.State.Broken"))
	FGameplayTagContainer RequiredTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Break", meta=(Categories="Monster.State.Broken"))
	FGameplayTagContainer GrantedTags;
};

/** Every part of one monster species. Shared by all instances of that monster. */
UCLASS(BlueprintType, Const)
class KNIGHT_API UknightMonsterPartData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Parts", meta=(TitleProperty="PartTag"))
	TArray<FknightMonsterPartDefinition> Parts;

	/** 부위가 부서질 때마다 확인한다. 부위 하나의 봉인은 GrantedTagsOnBreak로 충분하다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Parts")
	TArray<FknightMonsterPartBreakCombo> BreakCombos;

	/**
	 * 부위의 WoundMaterialParameter를 넣을 몸 메시 머티리얼 칸. 그 칸이 이미 다이내믹 머티리얼이면(흑관 분노 전환) 그대로 쓰고,
	 * 아니면 처음 부서질 때 만든다. 그래서 분노 색 전환과 상처가 한 머티리얼에서 함께 유지된다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Parts", meta=(ClampMin=0))
	int32 WoundMaterialIndex = 0;

	/** 부위가 없는 곳과 HitSurface가 Default인 부위의 재질. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface")
	EknightHitSurface BodyHitSurface = EknightHitSurface::Hide;

	/** 재질별로 맞은 지점에서 튀는 것. 플레이어 타격 이펙트 위에 얹는다. 없는 재질은 아무것도 내지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Hit Surface", meta=(TitleProperty="Surface"))
	TArray<FknightHitSurfaceEffect> HitSurfaceEffects;

	/**
	 * 부위 와이어프레임 셸 메시. 몬스터 메시를 단순화해 파괴 가능한 부위만 남긴 스켈레탈 메시로, 몬스터 메시를 리더 포즈로 따라간다.
	 * knightPartShellBaker.BakePartShell로 굽는다. 비어 있으면 셸을 그리지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part Shell")
	TSoftObjectPtr<USkeletalMesh> PartShellMesh;

	/** 셸 메시의 부위 순서. 셸 메시 UV1.x가 이 배열의 인덱스다(최대 8개). 굽기가 채운다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Part Shell", meta=(Categories="Monster.Part"))
	TArray<FGameplayTag> PartShellParts;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
