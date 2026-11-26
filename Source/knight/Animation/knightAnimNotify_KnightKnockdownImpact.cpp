#include "Animation/knightAnimNotify_KnightKnockdownImpact.h"

#include "Combat/KnightHapticsBridge.h"
#include "KnightCombatHaptics.h"

void UknightAnimNotify_KnightKnockdownImpact::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	UKnightHapticsBridge::PlayKnightGroundContact(MeshComp, Animation, EventReference, EKnightHapticEvent::KnightKnockdown);
}
