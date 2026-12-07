#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_BreathSpray.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/**
 * 브레스를 입에 붙이지 않고 짧은 불덩이 묶음으로 떼어 뿜는다. SpawnInterval마다 그 순간의 소켓 위치·방향으로 일회성 이펙트를 월드에
 * 놓으므로, 뿜은 불은 그 방향으로 계속 날아가고 고개를 돌리면 쓸고 지나간 자국이 남는다. 노티파이가 끝나면 더 뿜지 않아 불길이
 * 입에서부터 끊긴다. Template은 짧게 생성하고 스스로 끝나는 이펙트여야 한다. 몬스터가 분노(State.Monster.Enraged) 중이면 EnragedTemplate.
 * 이펙트는 메시의 월드 스케일로 놓는다(붙여 쓰던 것과 같은 크기).
 */
UCLASS(meta=(DisplayName="Knight Breath Spray"))
class KNIGHT_API UknightAnimNotifyState_BreathSpray : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	UPROPERTY(EditAnywhere, Category="Breath Spray")
	TObjectPtr<UNiagaraSystem> Template;

	UPROPERTY(EditAnywhere, Category="Breath Spray")
	TObjectPtr<UNiagaraSystem> EnragedTemplate;

	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(AnimNotifyBoneName="true"))
	FName SocketName;

	/** 소켓 기준 위치(소켓 공간, 메시 스케일을 받는다). */
	UPROPERTY(EditAnywhere, Category="Breath Spray")
	FVector LocationOffset = FVector::ZeroVector;

	/**
	 * 켜면 피해·조준 원점을 불 시작점(LocationOffset) 대신 DamageOriginOffset에 둔다. 불은 입 안에서 시작하되 사거리는 바꾸지 않을 때 쓴다.
	 * 불 끝과 막힘 거리도 두 원점의 차이만큼 앞으로 늘려, 불과 피해가 같은 곳에서 끝나게 한다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray")
	bool bUseDamageOriginOffset = false;

	/** 피해·조준 원점(소켓 공간, 메시 스케일을 받는다). */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bUseDamageOriginOffset"))
	FVector DamageOriginOffset = FVector::ZeroVector;

	/** 소켓 기준 회전. 이펙트의 로컬 +X가 뿜는 방향이 되게 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Breath Spray")
	FRotator RotationOffset = FRotator::ZeroRotator;

	/** 묶음을 놓는 간격(초, 실제 시간). 이펙트의 생성 시간과 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(ClampMin=0.02, Units="s"))
	float SpawnInterval = 0.08f;

	/**
	 * 켜면 묶음을 따로 놓지 않고, 계속 뿜는 이펙트 하나를 소켓에 붙여 켜 둔다(화염방사기형 이펙트용). 불은 머리 방향을 그대로 따르고,
	 * 피해·조준은 꺼져 있을 때와 같이 SpawnInterval마다 따로 돈다. 노티파이가 끝나면 이펙트를 끄고, 날아가던 불은 스스로 사라진다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray")
	bool bSustain = false;

	/**
	 * bSustain일 때 불길이 닿는 거리. 이 안에 엄폐 결정이 있으면 불이 결정 앞에서 멈추고 퍼진다(이펙트의 막힘 기능, 피해가 결정에 막히는
	 * 것과 같은 기준). 0이면 멈추지 않는다. 이펙트에 막힘 파라미터(isBlock, BlockDistance, BlockNormal)가 있어야 한다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain", ClampMin=0, Units="cm"))
	float BlockRange = 3800.f;

	/**
	 * 켜면 엄폐 결정에 닿은 불이 멈추지 않고 결정 양옆으로 갈라져 흐른다. 이펙트에 흐름 파라미터(FlowOn, FlowBase, FlowRadius, FlowHeight,
	 * FlowDir, FlowSpread, FlowThin, FlowSkim)가 있어야 하고, 없으면 위의 막힘 방식으로 돈다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain"))
	bool bFlowAroundCover = true;

	/** 불이 돌아가는 원의 반경에 더하는 여유(결정의 엄폐 반경 기준). 클수록 결정 뒤의 빈 통로가 넓다. */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain && bFlowAroundCover", ClampMin=0, Units="cm"))
	float FlowMargin = 150.f;

	/** 결정을 지난 불이 바깥으로 벌어지는 정도. 0이면 결정 뒤에서 두 줄기가 다시 붙는다. */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain && bFlowAroundCover", ClampMin=0, ClampMax=2))
	float FlowSpread = 0.8f;

	/** 결정을 지나 갈라진 불줄기의 굵기 배율. 1이면 결정 앞과 같은 굵기. */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain && bFlowAroundCover", ClampMin=0.1, ClampMax=1))
	float FlowThin = 0.5f;

	/**
	 * 켜면 결정을 돌아 나온 불이 땅속으로 파고들지 않고 땅을 타고 흐른다. 위에서 내리꽂는 브레스는 결정 바로 뒤에서 땅에 닿아
	 * 갈라진 불줄기가 보이지 않기 때문이다. 결정에 막히지 않은 불에는 적용하지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain && bFlowAroundCover"))
	bool bFlowAlongGround = true;

	/**
	 * bSustain일 때 카메라에서 이 거리 안의 불은 보이지 않는다. 불에 휩싸였을 때 화면 전체가 불로 덮여 앞이 안 보이는 것을 막는다.
	 * 0이면 걷어내지 않는다. 이펙트에 걷어내기 파라미터(ViewPos, NearStart, NearLength)가 있어야 한다.
	 */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain", ClampMin=0, Units="cm"))
	float NearFadeStart = 300.f;

	/** NearFadeStart에서 이 거리만큼 더 멀어지면 불이 원래 농도로 보인다. 그 사이는 서서히 짙어진다. */
	UPROPERTY(EditAnywhere, Category="Breath Spray", meta=(EditCondition="bSustain && NearFadeStart > 0", ClampMin=1, Units="cm"))
	float NearFadeLength = 900.f;

private:
	void SpawnBurst(USkeletalMeshComponent* MeshComp);
	FTransform GetSprayTransform(const USkeletalMeshComponent* MeshComp) const;
	FTransform GetDamageTransform(const USkeletalMeshComponent* MeshComp) const;
	/** 피해 원점이 불 시작점보다 불 방향으로 앞선 거리(cm). 따로 두지 않으면 0. */
	float GetReachExtension(const USkeletalMeshComponent* MeshComp) const;
	void UpdateBlock(USkeletalMeshComponent* MeshComp) const;
	void UpdateNearFade(USkeletalMeshComponent* MeshComp) const;

	/** 메시마다 다음 묶음까지 남은 시간(노티파이 객체는 여러 몬스터가 함께 쓴다). */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, float> Countdown;
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, bool> EnragedAtStart;
	/** bSustain일 때 메시마다 켜 둔 이펙트. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UNiagaraComponent>> Sustained;
};
