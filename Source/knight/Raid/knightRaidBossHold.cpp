#include "Raid/knightRaidBossHold.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/AudioComponent.h"
#include "AI/knightBossAIController.h"
#include "Components/StateTreeAIComponent.h"

void FknightRaidBossHold::Begin(AknightMonsterCharacterBase& InBoss, bool bHidePresentation)
{
	Boss = &InBoss;
	MovementMode = InBoss.GetCharacterMovement()->MovementMode;
	CustomMode = InBoss.GetCharacterMovement()->CustomMovementMode;
	TArray<AActor*> Attached;
	InBoss.GetAttachedActors(Attached, true, true);
	Attached.Add(&InBoss);
	TSet<UActorComponent*> Captured;
	for (AActor* Actor : Attached)
	{
		Actors.Add({Actor, Actor->IsHidden(), Actor->GetActorEnableCollision(), Actor->IsActorTickEnabled()});
		if (bHidePresentation) Actor->SetActorHiddenInGame(true);
		Actor->SetActorEnableCollision(false);
		Actor->SetActorTickEnabled(false);
		TInlineComponentArray<UActorComponent*> Components(Actor);
		// SpawnSystemAttached components can have another owner; follow the attachment tree too.
		if (USceneComponent* Root = Actor->GetRootComponent())
		{
			TArray<USceneComponent*> Children;
			Root->GetChildrenComponents(true, Children);
			for (USceneComponent* Child : Children) Components.AddUnique(Child);
		}
		for (UActorComponent* Component : Components)
		{
			if (Captured.Contains(Component)) continue;
			Captured.Add(Component);
			Ticks.Add({Component, Component->IsComponentTickEnabled()});
			Component->SetComponentTickEnabled(false);
			if (USceneComponent* Scene = Cast<USceneComponent>(Component))
			{
				Scenes.Add({Scene, !!Scene->bHiddenInGame});
				if (bHidePresentation) Scene->SetHiddenInGame(true);
			}
			if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
			{
				Shadows.Add({Primitive, !!Primitive->bCastHiddenShadow});
				if (bHidePresentation) Primitive->SetCastHiddenShadow(false);
			}
			if (UAudioComponent* Sound = Cast<UAudioComponent>(Component))
			{
				Audio.Add({Sound, Sound->VolumeMultiplier});
				Sound->SetVolumeMultiplier(0.f);
			}
		}
	}
	InBoss.GetCharacterMovement()->StopMovementImmediately();
	InBoss.GetCharacterMovement()->DisableMovement();
	if (AknightBossAIController* AI = Cast<AknightBossAIController>(InBoss.GetController()))
	{
		AI->StopMovement(); AI->ClearFocus(EAIFocusPriority::Gameplay);
		AI->GetStateTreeComponent()->StopLogic(TEXT("Waiting for boss entrance"));
	}
}

void FknightRaidBossHold::ShowWaitingBoss()
{
	for (const auto& State : Actors) if (State.Actor.IsValid()) State.Actor->SetActorHiddenInGame(State.Hidden);
	for (const auto& State : Scenes) if (State.Component.IsValid()) State.Component->SetHiddenInGame(State.Hidden);
	if (Boss.IsValid()) Boss->GetMesh()->SetComponentTickEnabled(true);
}

void FknightRaidBossHold::RestoreSimulation()
{
	if (bSimulationRestored) return;
	bSimulationRestored = true;
	for (const auto& State : Actors) if (State.Actor.IsValid()) State.Actor->SetActorTickEnabled(State.Tick);
	for (const auto& State : Ticks) if (State.Component.IsValid()) State.Component->SetComponentTickEnabled(State.Tick);
	if (Boss.IsValid()) Boss->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(MovementMode), CustomMode);
}

void FknightRaidBossHold::Reveal()
{
	for (const auto& State : Actors) if (State.Actor.IsValid()) State.Actor->SetActorHiddenInGame(State.Hidden);
	for (const auto& State : Scenes) if (State.Component.IsValid()) State.Component->SetHiddenInGame(State.Hidden);
	for (const auto& State : Shadows) if (State.Component.IsValid()) State.Component->SetCastHiddenShadow(State.HiddenShadow);
	for (const auto& State : Audio) if (State.Component.IsValid()) State.Component->SetVolumeMultiplier(State.Volume);
}

void FknightRaidBossHold::Restore()
{
	RestoreSimulation(); Reveal();
	for (const auto& State : Actors) if (State.Actor.IsValid()) State.Actor->SetActorEnableCollision(State.Collision);
	Actors.Reset(); Ticks.Reset(); Scenes.Reset(); Shadows.Reset(); Audio.Reset(); Boss.Reset();
}
