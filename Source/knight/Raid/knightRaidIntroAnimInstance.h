#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "knightRaidIntroAnimInstance.generated.h"

class UAnimSequence;
/** Pose-only sampling with short local-space crossfades. No combat animation notifies or root motion. */
UCLASS(Transient)
class KNIGHT_API UknightRaidIntroAnimInstance : public UAnimSingleNodeInstance
{
	GENERATED_BODY()
public:
	void Sample(UAnimSequence* Sequence, float Time, float DeltaSeconds);
	void UseCombatLegPlacement(TSubclassOf<UAnimInstance> CombatClass);
	void GroundSample(bool bSnapGround);
	static void PrimeCombatGround(USkeletalMeshComponent& Mesh);
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
