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

private:
	void SpawnBurst(USkeletalMeshComponent* MeshComp);
	FTransform GetSprayTransform(const USkeletalMeshComponent* MeshComp) const;

	/** 메시마다 다음 묶음까지 남은 시간(노티파이 객체는 여러 몬스터가 함께 쓴다). */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, float> Countdown;
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, bool> EnragedAtStart;
	/** bSustain일 때 메시마다 켜 둔 이펙트. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UNiagaraComponent>> Sustained;
};
