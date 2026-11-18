#pragma once
#include "CoreMinimal.h"

class AActor;
class AknightMonsterCharacterBase;
class UActorComponent;
class UPrimitiveComponent;
class UAudioComponent;
class USceneComponent;

/** Per-attempt reversible snapshot. Never edits the boss asset or saves any progression. */
struct FknightRaidBossHold
{
	void Begin(AknightMonsterCharacterBase& InBoss, bool bHidePresentation);
	void ShowWaitingBoss();
	void RestoreSimulation();
	void Reveal();
	void Restore();
private:
	struct FActorState { TWeakObjectPtr<AActor> Actor; bool Hidden; bool Collision; bool Tick; };
	struct FTickState { TWeakObjectPtr<UActorComponent> Component; bool Tick; };
	struct FSceneState { TWeakObjectPtr<USceneComponent> Component; bool Hidden; };
	struct FShadowState { TWeakObjectPtr<UPrimitiveComponent> Component; bool HiddenShadow; };
	struct FAudioState { TWeakObjectPtr<UAudioComponent> Component; float Volume; };
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TArray<FActorState> Actors;
	TArray<FTickState> Ticks;
	TArray<FSceneState> Scenes;
	TArray<FShadowState> Shadows;
	TArray<FAudioState> Audio;
	uint8 MovementMode = 0, CustomMode = 0;
	bool bSimulationRestored = false;
};
