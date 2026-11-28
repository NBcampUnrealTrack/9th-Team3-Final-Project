#pragma once

#include "Components/InstancedStaticMeshComponent.h"
#include "knightCollapseAfterglowComponent.generated.h"

/** Local, short-lived presentation that follows the down montage after the ultimate ability ends. */
UCLASS(Transient)
class UknightCollapseAfterglowComponent : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UknightCollapseAfterglowComponent();
	static void Play(USkeletalMeshComponent& Body, UStaticMesh& Card, const FVector& Feet);

private:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick) override;
	void UpdatePose(const USkeletalMeshComponent& Body);

	FPlane Ground[2];
	// Start with the blast so the effect is already registered when the down montage begins.
	float Elapsed = -.33f;
};
