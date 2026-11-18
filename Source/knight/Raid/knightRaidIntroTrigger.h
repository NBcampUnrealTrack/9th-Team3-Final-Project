#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightRaidIntroTrigger.generated.h"

class USphereComponent;
class UPrimitiveComponent;
class AknightCharacter;

/** Independent level actor: hiding/disabling the boss never disables this query volume. */
UCLASS()
class KNIGHT_API AknightRaidIntroTrigger : public AActor
{
	GENERATED_BODY()
public:
	AknightRaidIntroTrigger();
	virtual void OnConstruction(const FTransform& Transform) override;
	void Arm();
	void Disarm();
	bool ContainsPlayer(const AknightCharacter* Player) const;
	float GetDetectionRadius() const;
	UPROPERTY(EditAnywhere, Category="Knight|Boss Entrance", meta=(ClampMin="100", Units="cm"))
	float DetectionRadius = 2400.f;
	/** Local-space combat capsule center. The placed raid boss defines the opening perch. */
	UPROPERTY(EditInstanceOnly, Category="Knight|Boss Entrance", meta=(MakeEditWidget="true"))
	FVector FlightLandingPoint = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Knight|Boss Entrance")
	TObjectPtr<USphereComponent> Detection;
private:
	bool bArmed = false;
	UFUNCTION()
	void OnApproach(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		int32 BodyIndex, bool bFromSweep, const FHitResult& Hit);
	void TryPlayer(AActor* Actor, UPrimitiveComponent* Component);
};
