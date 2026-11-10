#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Combat/knightCombatTypes.h"
#include "Monster/knightMonsterSonicProjectile.h"
#include "Monster/knightMonsterTornado.h"
#include "knightAnimNotify_SkillEffects.generated.h"

class UGameplayEffect;
class UNiagaraSystem;
class USoundBase;

/**
 * 무기 스킬용 노티파이. 몬스터 공격(투사체·회오리·범위 분출)을 나이트가 쓰게 한다.
 * 몬스터와 같은 액터·이펙트를 쓰고, 공격자만 나이트로 바꾼다. 맞는 쪽은 적대 대상(몬스터)이다.
 * 피해는 각 노티파이의 HitParams로 근접 타격과 같은 규칙(UknightCombatLibrary::ApplyMeleeHit)을 따른다.
 * 애니메이션 에디터 미리보기에서는 아무것도 만들지 않는다.
 *
 * 방향: 스킬이 시작할 때 잡은 공격 대상(모션 워핑 대상 AttackTarget)이 있으면 그쪽, 없으면 나이트 정면(수평).
 */

/** 직선 투사체를 쏜다(흑관 브레스, 잔향 초음파). AknightMonsterSonicProjectile을 쓴다. */
UCLASS(meta=(DisplayName="Knight Skill Projectile"))
class KNIGHT_API UknightAnimNotify_SkillProjectile : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 투사체가 나가는 뼈·소켓. 비우면 액터 위치. */
	UPROPERTY(EditAnywhere, Category="Projectile")
	FName Socket = TEXT("hand_r");

	/** 소켓 위치에 더하는 오프셋(나이트 기준, X가 정면). */
	UPROPERTY(EditAnywhere, Category="Projectile")
	FVector Offset = FVector(100.f, 0.f, 0.f);

	/** 한 번에 부채꼴로 쏘는 수. */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=1))
	int32 Count = 1;

	/** Count가 2 이상일 때 양 끝 사이 각도. 가운데가 대상을 겨눈다. */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float SpreadAngle = 30.f;

	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=1, Units="cm/s"))
	float Speed = 3500.f;

	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=1, Units="cm"))
	float Radius = 150.f;

	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=1, Units="cm"))
	float MaxDistance = 4000.f;

	/** 날아가는 모습. 비우면 기본 구체. */
	UPROPERTY(EditAnywhere, Category="Projectile")
	TObjectPtr<UNiagaraSystem> Effect;

	/** 끝날 때 남기는 이펙트. NearMissDistance는 나이트 자신의 화면 연출이라 쓰지 않는다(항상 0). */
	UPROPERTY(EditAnywhere, Category="Projectile")
	FknightSonicImpactEffects ImpactEffects;

	/** 쏠 때 나가는 자리에서 재생한다. */
	UPROPERTY(EditAnywhere, Category="Projectile")
	TObjectPtr<USoundBase> FireSound;

	/** 쏠 때 나가는 자리에서 한 번 터뜨린다. */
	UPROPERTY(EditAnywhere, Category="Projectile")
	TObjectPtr<UNiagaraSystem> MuzzleEffect;

	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=0))
	float MuzzleEffectScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Projectile")
	FknightMeleeHitParams HitParams;
};

/** 바닥에 회오리를 만들어 앞으로 보낸다(잔향 회오리). AknightMonsterTornado를 쓴다. */
UCLASS(meta=(DisplayName="Knight Skill Tornado"))
class KNIGHT_API UknightAnimNotify_SkillTornado : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 회오리가 생기는 자리(나이트 기준, X가 정면). 바닥에 붙인다. */
	UPROPERTY(EditAnywhere, Category="Tornado")
	FVector Offset = FVector(300.f, 0.f, 0.f);

	/** 한 번에 만드는 수. 2 이상이면 SpreadAngle 부채꼴로 나간다. */
	UPROPERTY(EditAnywhere, Category="Tornado", meta=(ClampMin=1))
	int32 Count = 1;

	UPROPERTY(EditAnywhere, Category="Tornado", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float SpreadAngle = 30.f;

	/** 크기·움직임·이펙트·소리. 잔향 회오리(GA_Janhyang_Tornado)의 값을 기준으로 줄여 쓴다. 대상을 쫓지 않고 곧게 나간다. */
	UPROPERTY(EditAnywhere, Category="Tornado")
	FknightMonsterTornadoParams Tornado;

	UPROPERTY(EditAnywhere, Category="Tornado")
	FknightMeleeHitParams HitParams;
};

UENUM()
enum class EknightSkillAreaShape : uint8
{
	/** 중심(Offset) 둘레 원. */
	Sphere,
	/** 나이트 앞 부채꼴(ConeHalfAngle). 반지름은 나이트에서부터. */
	Cone
};

/**
 * 범위 분출. 한 순간에 범위 안 적을 한 번씩 때리고, 중심과 범위 안 여러 바닥 자리에 이펙트를 터뜨린다
 * (잔향 초음파 충격, 잔열 불기둥·화염 브레스). 여러 번 놓으면 여러 번 맞는다(브레스처럼 지속 피해).
 */
UCLASS(meta=(DisplayName="Knight Skill Area"))
class KNIGHT_API UknightAnimNotify_SkillArea : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	UPROPERTY(EditAnywhere, Category="Area")
	EknightSkillAreaShape Shape = EknightSkillAreaShape::Sphere;

	/** Sphere: 원의 중심(나이트 기준, X가 정면). Cone: 부채꼴이 시작하는 자리. */
	UPROPERTY(EditAnywhere, Category="Area")
	FVector Offset = FVector(0.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category="Area", meta=(ClampMin=1, Units="cm"))
	float Radius = 500.f;

	UPROPERTY(EditAnywhere, Category="Area", meta=(ClampMin=1, ClampMax=180, Units="deg", EditCondition="Shape==EknightSkillAreaShape::Cone"))
	float ConeHalfAngle = 35.f;

	/** 끄면 피해 없이 이펙트만 낸다. */
	UPROPERTY(EditAnywhere, Category="Area")
	bool bDealDamage = true;

	UPROPERTY(EditAnywhere, Category="Area", meta=(EditCondition="bDealDamage"))
	FknightMeleeHitParams HitParams;

	/** 맞은(가드·패링·회피가 아닌) 대상에게 거는 이펙트(예: knightGameplayEffect_Burn 화상). */
	UPROPERTY(EditAnywhere, Category="Area", meta=(EditCondition="bDealDamage"))
	TSubclassOf<UGameplayEffect> TargetEffect;

	/** 중심 바닥에서 터뜨린다(충격파·먼지). Cone이면 부채꼴 가운데. */
	UPROPERTY(EditAnywhere, Category="Area|Effects")
	TArray<TObjectPtr<UNiagaraSystem>> CenterEffects;

	UPROPERTY(EditAnywhere, Category="Area|Effects", meta=(ClampMin=0))
	float CenterEffectScale = 1.f;

	/** 범위 안 바닥 여러 곳에서 터뜨린다(솟는 불길). */
	UPROPERTY(EditAnywhere, Category="Area|Effects")
	TObjectPtr<UNiagaraSystem> ScatterEffect;

	UPROPERTY(EditAnywhere, Category="Area|Effects", meta=(ClampMin=0))
	int32 ScatterCount = 0;

	/** 이 거리 안(중심 기준)에는 흩뿌리지 않는다. 나이트 발밑을 비울 때. */
	UPROPERTY(EditAnywhere, Category="Area|Effects", meta=(ClampMin=0, Units="cm"))
	float ScatterMinDistance = 150.f;

	UPROPERTY(EditAnywhere, Category="Area|Effects", meta=(ClampMin=0))
	float ScatterEffectScale = 1.f;

	/** 중심에서 재생한다. */
	UPROPERTY(EditAnywhere, Category="Area|Effects")
	TObjectPtr<USoundBase> Sound;
};
