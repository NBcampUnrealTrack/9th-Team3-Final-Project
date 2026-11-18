#include "Tutorial/knightAnimNotify_TutorialPausePoint.h"

#include "Components/SkeletalMeshComponent.h"
#include "Tutorial/knightTutorialMonsterComponent.h"

void UknightAnimNotify_TutorialPausePoint::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	AActor* const Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (UknightTutorialMonsterComponent* const Tutorial = Owner ? Owner->FindComponentByClass<UknightTutorialMonsterComponent>() : nullptr)
	{
		Tutorial->NotifyPausePoint(Point);
	}
}

FString UknightAnimNotify_TutorialPausePoint::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Tutorial Pause: %s"), *Point.ToString());
}
