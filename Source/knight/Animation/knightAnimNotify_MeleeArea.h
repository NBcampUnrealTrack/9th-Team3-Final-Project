#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "knightAnimNotify_MeleeArea.generated.h"

class UNiagaraSystem;

/**
 * 몽타주의 이 프레임에 몬스터 앞쪽 구체 안의 대상을 한 번 친다. 양발 내려찍기처럼 착지 순간 넓게 덮는 타격에 쓴다.
 *
 * Knight Melee Trace와 같은 UknightMeleeTraceComponent를 거쳐 Event.Melee.Hit로 보내므로, 공격 어빌리티
 * (UknightGameplayAbility_MonsterMeleeAttack)가 같은 HitParams로 피해·가드·패링을 처리한다. 한 몽타주 안에서
 * 칼날 판정(Melee Trace)과 섞어 쓸 수 있고, 타이밍이 몽타주 프레임에 붙어 재생 속도가 바뀌어도 어긋나지 않는다.
 * 범위는 UknightGameplayAbility_MonsterAreaAttack과 같은 방식(몬스터 로컬 Offset, 반지름 Radius)이다.
 *
 * 디버그: knight.Combat.DrawMeleeTraces 1
 */
UCLASS(meta=(DisplayName="Knight Melee Area"))
class KNIGHT_API UknightAnimNotify_MeleeArea : public UAnimNotify
{
	GENERATED_BODY()

public:
	const FVector& GetAreaOffset() const { return Offset; }
	float GetAreaRadius() const { return Radius; }
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 몬스터 로컬 공간 기준 구체 중심(X가 정면). */
	UPROPERTY(EditAnywhere, Category="Area")
	FVector Offset = FVector(350.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, Category="Area", meta=(ClampMin=1, Units="cm"))
	float Radius = 300.f;

	/**
	 * 켜면 이 범위 판정은 패링할 수 없다(가드는 된다). 내려오는 팔은 Knight Melee Trace로 패링하게 두고,
	 * 그때 막지 못한 대상을 덮는 착지 충격파에 쓴다. 판정 구간이 열려 있는 동안 팔에 이미 맞거나 막은 대상은 다시 맞지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Area")
	bool bUnparryable = false;

	/**
	 * 켜면 맞은 대상을 몬스터 중심 대신 이 구의 중심에서 바깥으로 밀어낸다(땅을 내려찍은 충격파).
	 * 몬스터 옆에 선 대상이 몸통을 따라 옆으로 밀리지 않고 내려찍은 자리에서 튕겨 나간다.
	 */
	UPROPERTY(EditAnywhere, Category="Area|Knockback")
	bool bKnockbackFromCenter = false;

	/** 맞은 대상의 피격 반응 넉백 거리에 곱한다. */
	UPROPERTY(EditAnywhere, Category="Area|Knockback", meta=(ClampMin=0, EditCondition="bKnockbackFromCenter"))
	float KnockbackScale = 1.f;

	/** 선택 사항. 판정 순간 범위 중심 바닥에 터뜨리는 위험 경계 고리(예: NS_Monster_Shockwave). 전 품질(0~3)에서 실제 타격 반경을 보여 준다. */
	UPROPERTY(EditAnywhere, Category="Area|Presentation")
	TObjectPtr<UNiagaraSystem> ImpactRingEffect;

	/** ImpactRingEffect 에셋의 기본 반지름(cm). 스폰 스케일을 Radius / ImpactRingReferenceRadius로 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Area|Presentation", meta=(ClampMin=1, Units="cm", EditCondition="ImpactRingEffect != nullptr"))
	float ImpactRingReferenceRadius = 500.f;
};
