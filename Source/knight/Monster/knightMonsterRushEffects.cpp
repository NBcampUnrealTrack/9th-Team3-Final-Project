#include "Monster/knightMonsterRushEffects.h"

#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightAttackTrailComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

void FknightMonsterRushEffects::Start(ACharacter& Character)
{
	if (bActive)
	{
		return;
	}
	bActive = true;
	DustTimer = 0.f;
	if (WindEffect)
	{
		Wind = UNiagaraFunctionLibrary::SpawnSystemAttached(WindEffect, Character.GetRootComponent(), NAME_None, WindOffset, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::AutoRelease);
	}
	UMaterialInterface* const Material = EnragedTrailMaterial && UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(&Character)
		? EnragedTrailMaterial.Get() : TrailMaterial.Get();
	if (Material && Character.GetMesh())
	{
		for (const FknightMonsterRushTrail& Trail : Trails)
		{
			UknightAttackTrailComponent::FSettings Settings;
			Settings.BaseSocket = Trail.BaseSocket;
			Settings.TipSocket = Trail.TipSocket;
			Settings.BaseRatio = Trail.BaseRatio;
			Settings.Lifetime = Trail.Lifetime;
			Settings.FadeTime = 0.15f;
			Settings.MinSpeed = TrailMinSpeed;
			Settings.FullSpeed = FMath::Max(TrailFullSpeed, TrailMinSpeed + 1.f);
			TrailComponents.Add(UknightAttackTrailComponent::SpawnOn(Character.GetMesh(), Material, Settings));
		}
	}
	if (LoopSound)
	{
		LoopAudio = UGameplayStatics::SpawnSoundAttached(LoopSound, Character.GetRootComponent());
	}
}

void FknightMonsterRushEffects::Tick(ACharacter& Character, float DeltaTime, bool bGrounded)
{
	if (!bActive || !TrailDust)
	{
		return;
	}
	DustTimer -= DeltaTime;
	if (!bGrounded || DustTimer > 0.f)
	{
		return;
	}
	DustTimer = TrailDustInterval;
	const float HalfHeight = Character.GetCapsuleComponent() ? Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	const FVector Location = Character.GetActorLocation() + Character.GetActorQuat().RotateVector(TrailDustOffset) - FVector(0.f, 0.f, HalfHeight);
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(&Character, TrailDust, Location, Character.GetActorRotation(), FVector::OneVector, true, true,
		ENCPoolMethod::AutoRelease);
}

void FknightMonsterRushEffects::Stop()
{
	if (!bActive)
	{
		return;
	}
	bActive = false;
	if (UNiagaraComponent* const Component = Wind.Get())
	{
		Component->Deactivate();
	}
	Wind.Reset();
	for (const TWeakObjectPtr<UknightAttackTrailComponent>& Trail : TrailComponents)
	{
		if (UknightAttackTrailComponent* const Component = Trail.Get())
		{
			Component->Stop();
		}
	}
	TrailComponents.Reset();
	if (UAudioComponent* const Audio = LoopAudio.Get())
	{
		Audio->FadeOut(LoopSoundFadeOut, 0.f);
	}
	LoopAudio.Reset();
}
