#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightRaidArenaGate.generated.h"

class UBoxComponent;
class UPrimitiveComponent;
class AknightCharacter;

/**
 * Invisible wall across an arena entrance.
 * Monsters are always blocked. The player passes through until they reach the arena-side close zone,
 * after which the wall blocks them too. Cameras and visibility traces are never blocked.
 * A retry reloads the level, so the gate starts open again.
 */
UCLASS()
class KNIGHT_API AknightRaidArenaGate : public AActor
{
	GENERATED_BODY()
public:
	AknightRaidArenaGate();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** Full size of the wall box (local X = thickness, Y = width, Z = height). */
	UPROPERTY(EditAnywhere, Category="Knight|Arena Gate", meta=(Units="cm"))
	FVector WallSize = FVector(120.f, 1600.f, 6000.f);

	/** Full size of the close zone. It sits on the arena side (local -X) of the wall. */
	UPROPERTY(EditAnywhere, Category="Knight|Arena Gate", meta=(Units="cm"))
	FVector CloseZoneSize = FVector(400.f, 1600.f, 800.f);

	/** Gap between the wall and the close zone, so the player is clear of the wall when it closes. */
	UPROPERTY(EditAnywhere, Category="Knight|Arena Gate", meta=(Units="cm", ClampMin="100"))
	float CloseZoneGap = 300.f;

	UFUNCTION(BlueprintPure, Category="Knight|Arena Gate")
	bool IsClosed() const { return bClosed; }

	UPROPERTY(VisibleAnywhere, Category="Knight|Arena Gate")
	TObjectPtr<UBoxComponent> Wall;
	/** Slightly larger than the wall: lets the player through before their capsule reaches it. */
	UPROPERTY(VisibleAnywhere, Category="Knight|Arena Gate")
	TObjectPtr<UBoxComponent> PassSensor;
	UPROPERTY(VisibleAnywhere, Category="Knight|Arena Gate")
	TObjectPtr<UBoxComponent> CloseZone;

private:
	bool bClosed = false;
	UFUNCTION()
	void OnPassSensor(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		int32 BodyIndex, bool bFromSweep, const FHitResult& Hit);
	UFUNCTION()
	void OnCloseZone(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		int32 BodyIndex, bool bFromSweep, const FHitResult& Hit);
	AknightCharacter* AsLocalPlayer(AActor* Actor, UPrimitiveComponent* Component) const;
};
