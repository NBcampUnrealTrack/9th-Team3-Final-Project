#include "Animation/knightMinotaurAnimInstance.h"

#include "GameFramework/Actor.h"

void UknightMinotaurAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const AActor* const Owner = GetOwningActor();
	if (Owner)
	{
		const FVector LocalVelocity = Owner->GetActorQuat().UnrotateVector(Owner->GetVelocity());
		GroundDirection = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
}
