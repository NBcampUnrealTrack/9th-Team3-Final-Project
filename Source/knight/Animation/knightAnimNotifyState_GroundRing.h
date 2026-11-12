#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_GroundRing.generated.h"

class UDecalComponent;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;

/**
 * 구간 동안 몬스터 발밑을 중심으로 반지름 Radius의 범위 경계를 바닥에 그린다(흑관 궁극기 피해 범위). 연출 전용이다.
 *
 * - 경계선: 데칼(DecalMaterial)이라 경사·굴곡을 따라 바닥에 붙는다. 머티리얼은 DecalLifetimeOpacity로 켜고 끄는 페이드를 받아야 한다.
 * - 경계 불길: 둘레의 EdgePointCount곳에서 각자 바닥을 찾아 EdgeTemplate을 놓는다. 원 중심 높이 하나에 깔면 언덕에서는 묻히고
 *   골짜기에서는 떠 보인다. EdgeTemplate은 멈출 때까지 계속 생성하는 루프여야 한다(구간이 끝나면 생성을 멈추고 남은 입자만 진다).
 * - 몽타주가 끝나거나 끊기면(그로기 등) NotifyEnd에서 함께 꺼진다. 스스로 끝나는 일회성 이펙트로 두면 끊긴 뒤에도 남는다.
 * 위치는 시작할 때 한 번 정하고 몬스터를 따라가지 않는다(날아올라도 범위는 그 자리).
 */
UCLASS(meta=(DisplayName="Knight Ground Ring"))
class KNIGHT_API UknightAnimNotifyState_GroundRing : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 범위 반지름(월드 cm). 실제 피해 범위와 같게 둔다. */
	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, Units="cm"))
	float Radius = 4500.f;

	/** 경계선 데칼 머티리얼. 데칼 상자는 반지름의 RingBoxScale배라 UV 중심에서 링까지 거리는 1 / RingBoxScale이다. */
	UPROPERTY(EditAnywhere, Category="Ground Ring")
	TObjectPtr<UMaterialInterface> DecalMaterial;

	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=1))
	float RingBoxScale = 1.06f;

	/** 중심 높이에서 위아래로 데칼이 닿는 거리(cm). 경기장 높낮이를 덮을 만큼 두되, 너무 크면 절벽 면에도 길게 늘어져 찍힌다. */
	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, Units="cm"))
	float DecalDepth = 1000.f;

	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, Units="s"))
	float FadeIn = 0.6f;

	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, Units="s"))
	float FadeOut = 0.5f;

	/** 둘레에 놓는 불길(한 곳 분량). */
	UPROPERTY(EditAnywhere, Category="Ground Ring")
	TObjectPtr<UNiagaraSystem> EdgeTemplate;

	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, ClampMax=128))
	int32 EdgePointCount = 36;

	/** 몬스터 높이에서 이 거리 안에 바닥이 없으면 중심(또는 그 둘레 지점)을 만들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ground Ring", meta=(ClampMin=0, Units="cm"))
	float MaxGroundDistance = 4000.f;

private:
	struct FActiveRing
	{
		TWeakObjectPtr<UDecalComponent> Decal;
		TArray<TWeakObjectPtr<UNiagaraComponent>> Edges;
	};
	/** 노티파이 객체는 같은 몽타주를 재생하는 모든 메시가 함께 쓰므로 메시마다 따로 둔다. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FActiveRing> ActiveRings;

	void StopRing(FActiveRing& Ring) const;
};
