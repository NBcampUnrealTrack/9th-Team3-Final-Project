// 최후 궁극기 상호작용 지점 액터
//
// 보스 코드를 고치지 않고 F 상호작용(UknightGameplayAbility_Interact)으로 잔열 노심 찌르기와 보스 처형을
// 받기 위한 임시 액터다. UknightFinalUltimateExecutionComponent가 필요할 때만 만들어 보스 위치에 따라붙인다.
// 조절: UknightFinalUltimateExecutionComponent(BP_Knight → FinalUltimateExecution)의 반경·문구·표시 이펙트.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interfaces/InteractableInterface.h"
#include "knightFinalUltimateInteractPoint.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;
class USphereComponent;
class UknightFinalUltimateExecutionComponent;

UCLASS(NotBlueprintable)
class KNIGHT_API AknightFinalUltimateInteractPoint : public AActor, public IInteractableInterface
{
	GENERATED_BODY()

public:
	AknightFinalUltimateInteractPoint();

	/** 이 지점이 누구에게 보고할지, 감지 반경·표시 문구·바닥 이펙트를 설정한다. */
	void Configure(UknightFinalUltimateExecutionComponent* InOwnerComponent, float InSphereRadius, const FText& InPrompt,
		UNiagaraSystem* InMarkerEffect, float InMarkerScale);

	/** 감지 콜리전과 표시 이펙트를 켜거나 끈다. */
	void SetPointActive(bool bInActive);

	bool IsPointActive() const { return bPointActive; }

	virtual bool CanInteract_Implementation(AActor* Interactor) const override;
	virtual FText GetInteractionPrompt_Implementation() const override;
	virtual float GetInteractionDuration_Implementation() const override;
	virtual void Interact_Implementation(AActor* Interactor) override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	/** F 상호작용(GA_Knight_Interact)의 오버랩 질의에만 걸리는 구. 이동·공격·카메라는 막지 않는다. */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> InteractSphere;

	/** 바닥 상호작용 범위 표시용 이펙트(설정이 비어 있으면 꺼 둔다). */
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UNiagaraComponent> MarkerComponent;

	TWeakObjectPtr<UknightFinalUltimateExecutionComponent> OwnerComponent;
	FText PromptText;
	bool bPointActive = false;
};
