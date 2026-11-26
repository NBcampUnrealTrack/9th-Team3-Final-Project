#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "knightAnimNotifyState_GroundShot.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class UknightAnimNotify_SpawnGroundFX;

/**
 * 입(LaunchSocket)에서 나간 불덩이가 이 구간이 끝나는 순간 착탄점에 닿게 날린다(흑관 단발 브레스). 보이는 연출만 하고 판정은 없다.
 * 착탄점은 이 구간이 끝나는 시각 또는 그 뒤에 있는 첫 Knight Spawn Ground FX 노티파이가 놓일 자리다. 그 노티파이가 피해 지대와 착탄 폭발을 낸다.
 * 진행도는 몽타주 위치로 재서 재생 속도 구간이 있어도 착탄 노티파이와 어긋나지 않는다. 몽타주가 끊기면 불덩이도 꺼진다.
 */
UCLASS(meta=(DisplayName="Knight Ground Shot"))
class KNIGHT_API UknightAnimNotifyState_GroundShot : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	/** 나는 동안 계속 재생하는 불덩이(로컬 +X가 나는 방향). */
	UPROPERTY(EditAnywhere, Category="Ground Shot")
	TObjectPtr<UNiagaraSystem> Template;

	/** 있으면 몬스터가 분노 중일 때 Template 대신 쓴다. */
	UPROPERTY(EditAnywhere, Category="Ground Shot")
	TObjectPtr<UNiagaraSystem> EnragedTemplate;

	UPROPERTY(EditAnywhere, Category="Ground Shot", meta=(AnimNotifyBoneName="true"))
	FName LaunchSocket = TEXT("mouth");

	/** 입과 착탄점을 잇는 직선 위로 가장 높이 뜨는 높이(cm). 0이면 직선. */
	UPROPERTY(EditAnywhere, Category="Ground Shot", meta=(Units="cm"))
	float ArcHeight = 300.f;

	UPROPERTY(EditAnywhere, Category="Ground Shot", meta=(ClampMin=0.01))
	float Scale = 1.f;

private:
	const UknightAnimNotify_SpawnGroundFX* FindLandingNotify(const UAnimSequenceBase* Animation, float EndTime) const;
	float GetProgress(const USkeletalMeshComponent* MeshComp, const UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) const;
	void Stop(USkeletalMeshComponent* MeshComp);
	void Place(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference);

	struct FFlight
	{
		TWeakObjectPtr<UNiagaraComponent> Component;
		FVector Start = FVector::ZeroVector;
		FVector Target = FVector::ZeroVector;
	};
	/** 노티파이 객체는 같은 몽타주를 쓰는 모든 몬스터가 함께 쓴다. 메시별로 나는 불덩이를 기억한다. */
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, FFlight> Flights;
};
