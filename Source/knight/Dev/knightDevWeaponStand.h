#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interfaces/InteractableInterface.h"
#include "knightDevWeaponStand.generated.h"

class USceneComponent;
class USkeletalMeshComponent;
class USphereComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UknightWeaponItemDefinition;

/**
 * 개발용 무기 받침대. 테스트 맵에 무기마다 하나씩 두고, 가까이 가서 상호작용(F)하면 그 무기로 바꿔 낀다.
 * 무기 메시를 세워서 천천히 돌리고, 위에 이름을 띄운다. 지금 낀 무기면 상호작용이 안 되고 이름 앞에 '>'가 붙는다.
 * 장착은 UknightPartsComponent::EquipPart(적재 한도 검사 포함)라서 실제 정비소에서 바꿔 끼는 것과 같다.
 */
UCLASS(Blueprintable)
class KNIGHT_API AknightDevWeaponStand : public AActor, public IInteractableInterface
{
	GENERATED_BODY()

public:
	AknightDevWeaponStand();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;

	virtual bool CanInteract_Implementation(AActor* Interactor) const override;
	virtual FText GetInteractionPrompt_Implementation() const override;
	virtual void Interact_Implementation(AActor* Interactor) override;

protected:
	/** 이 받침대가 끼워 주는 무기. */
	UPROPERTY(EditAnywhere, Category="Dev Weapon")
	TObjectPtr<const UknightWeaponItemDefinition> Weapon;

	/** 끼울 때 강화 단계(스킬 어빌리티 레벨 = 1 + 이 값). */
	UPROPERTY(EditAnywhere, Category="Dev Weapon", meta=(ClampMin=0, ClampMax=15))
	int32 UpgradeLevel = 0;

	/** 받침대 위 이름. 비우면 무기 에셋 이름에서 만든다(글꼴이 한글을 못 그려서 영문). */
	UPROPERTY(EditAnywhere, Category="Dev Weapon")
	FString LabelOverride;

	/** 무기 메시 가운데 높이(cm)와 도는 속도. */
	UPROPERTY(EditAnywhere, Category="Dev Weapon", meta=(Units="cm"))
	float DisplayHeight = 220.f;

	UPROPERTY(EditAnywhere, Category="Dev Weapon", meta=(Units="deg/s"))
	float SpinSpeed = 30.f;

	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<USceneComponent> Root;

	/** 상호작용 찾기(GA_Knight_Interact의 오버랩)에 걸리는 범위. */
	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<USphereComponent> InteractSphere;

	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<USceneComponent> DisplayPivot;

	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<UStaticMeshComponent> DisplayStaticMesh;

	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<USkeletalMeshComponent> DisplaySkeletalMesh;

	UPROPERTY(VisibleAnywhere, Category="Dev Weapon")
	TObjectPtr<UTextRenderComponent> Label;

private:
	void RefreshDisplay();
	void RefreshLabel();
	FString GetLabelText() const;
	bool IsEquippedOn(const AActor* Actor) const;
	float LabelRefreshTimer = 0.f;
};
