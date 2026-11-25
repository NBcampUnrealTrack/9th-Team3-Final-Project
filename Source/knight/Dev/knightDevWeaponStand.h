#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interfaces/InteractableInterface.h"
#include "knightDevWeaponStand.generated.h"

class USceneComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class USphereComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UknightPartItemDefinition;

/**
 * 개발용 파츠 받침대. 테스트 맵에 무기·방어구 파츠마다 하나씩 두고, 가까이 가서 상호작용(F)하면 그 파츠로 바꿔 낀다.
 * 파츠 메시를 띄워 천천히 돌리고, 위에 이름을 띄운다. 지금 낀 파츠면 상호작용이 안 되고 이름 양옆에 '>' '<'가 붙는다.
 * 무기는 칼날(가장 긴 축)을 위로 세운다. 방어구는 나이트가 입은 모습(기본 자세) 그대로 보여 준다: 스켈레탈 메시는 메시 그대로,
 * 스태틱 메시는 BodyMesh의 소켓에 파츠 Attachment(위치·회전·크기)로 붙인 모습. DisplayRotation으로 더 돌릴 수 있다.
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
	/** 이 받침대가 끼워 주는 파츠(무기 또는 방어구). */
	UPROPERTY(EditAnywhere, Category="Dev Part")
	TObjectPtr<const UknightPartItemDefinition> Part;

	/** 끼울 때 강화 단계(스킬 어빌리티 레벨 = 1 + 이 값). */
	UPROPERTY(EditAnywhere, Category="Dev Part", meta=(ClampMin=0, ClampMax=15))
	int32 UpgradeLevel = 0;

	/** 받침대 위 이름. 비우면 파츠 에셋 이름에서 만든다(글꼴이 한글을 못 그려서 영문). */
	UPROPERTY(EditAnywhere, Category="Dev Part")
	FString LabelOverride;

	/** 파츠 메시 가운데 높이(cm)와 도는 속도. */
	UPROPERTY(EditAnywhere, Category="Dev Part", meta=(Units="cm"))
	float DisplayHeight = 220.f;

	/** 보여 줄 메시에 더할 회전(무기는 칼날을 세운 뒤에 더한다). 방어구가 누워 보이면 돌린다. */
	UPROPERTY(EditAnywhere, Category="Dev Part")
	FRotator DisplayRotation = FRotator::ZeroRotator;

	/** 스태틱 메시 방어구를 입은 모습대로 보여 줄 때 기준이 되는 몸 메시(기본 자세의 소켓 자리). 비우면 Attachment 회전·크기만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Dev Part")
	TSoftObjectPtr<USkeletalMesh> BodyMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Knight/Character/Knights/Knight_v2.Knight_v2")));

	UPROPERTY(EditAnywhere, Category="Dev Part", meta=(Units="deg/s"))
	float SpinSpeed = 30.f;

	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<USceneComponent> Root;

	/** 상호작용 찾기(GA_Knight_Interact의 오버랩)에 걸리는 범위. */
	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<USphereComponent> InteractSphere;

	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<USceneComponent> DisplayPivot;

	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<UStaticMeshComponent> DisplayStaticMesh;

	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<USkeletalMeshComponent> DisplaySkeletalMesh;

	UPROPERTY(VisibleAnywhere, Category="Dev Part")
	TObjectPtr<UTextRenderComponent> Label;

private:
	void RefreshDisplay();
	void RefreshLabel();
	FString GetLabelText() const;
	bool IsEquippedOn(const AActor* Actor) const;
	float LabelRefreshTimer = 0.f;
};
