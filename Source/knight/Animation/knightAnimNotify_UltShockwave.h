#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "knightAnimNotify_UltShockwave.generated.h"

class UNiagaraSystem;

/**
 * 흑관 궁극기 방출 순간 바닥을 쓸고 나가는 흙먼지 충격파. 연출 전용이다(피해 판정은 어빌리티가 따로 한다).
 *
 * 몬스터 발밑 바닥을 중심으로 둘레를 SectorCount 방향으로 나눠, 방향마다 SectorTemplate(부채꼴 한 토막, 로컬 +X = 바깥쪽)을 놓는다.
 * 토막의 입자는 User.Reach(cm) 안에서 멈춘다. 그 방향에 엄폐 결정(바위)이 있으면 Reach를 바위 앞까지로 줄여, 바위 뒤 안전지대에는
 * 먼지가 들어가지 않는다(엄폐 판정 UknightMonsterCrystalSubsystem::FindCoveringCrystals와 같은 기준: 위에서 본 선분과 엄폐 반경).
 * 먼지를 막은 바위마다 충격파가 닿는 순간(거리 / WaveSpeed) 바위 앞면에 BlockedTemplate을 한 번 터뜨린다.
 */
UCLASS(meta=(DisplayName="Knight Ult Shockwave"))
class KNIGHT_API UknightAnimNotify_UltShockwave : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 부채꼴 한 토막(BuildDarkUltShockSectorSystem). 부채꼴 각도는 360 / SectorCount와 같게 굽는다. */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave")
	TObjectPtr<UNiagaraSystem> SectorTemplate;

	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=4, ClampMax=128))
	int32 SectorCount = 48;

	/** 충격파 반지름(월드 cm). 실제 피해 범위와 같게 둔다. */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0, Units="cm"))
	float Radius = 5500.f;

	/** 바위 앞에서 멈추는 여유: 엄폐 반경의 이 비율만큼 바위 중심보다 앞에서 멈춘다. */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0, ClampMax=2))
	float CoverStopScale = 0.8f;

	/** 이보다 짧게 막히면 그 방향은 토막을 놓지 않는다(cm). */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0, Units="cm"))
	float MinReach = 400.f;

	/** 먼지를 막은 바위 앞면에 터뜨리는 흙먼지(로컬 +X가 튀는 쪽, 충격파 중심을 향하게 놓는다). */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave")
	TObjectPtr<UNiagaraSystem> BlockedTemplate;

	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0))
	float BlockedScale = 1.f;

	/** 충격파가 반지름 끝까지 닿는 시간(UltBlast와 같게). 바위에 닿는 순간을 정한다. */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0.01, Units="s"))
	float WaveTime = 0.45f;

	/** 몬스터 높이에서 이 거리 안에 바닥이 없으면 만들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Ult Shockwave", meta=(ClampMin=0, Units="cm"))
	float MaxGroundDistance = 4000.f;
};
