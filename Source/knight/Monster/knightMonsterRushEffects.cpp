#include "Monster/knightMonsterRushEffects.h"

#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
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
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (WindEffect && EffectsQuality >= WindMinQuality)
	{
		Wind = UNiagaraFunctionLibrary::SpawnSystemAttached(WindEffect, Character.GetRootComponent(), NAME_None, WindOffset, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, true, true, ENCPoolMethod::AutoRelease);
	}
	const bool bEnraged = UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(&Character);
	// 처음에 이미 땅에 있는 발은 디딤으로 치지 않게 '디디고 있음'으로 시작한다.
	FootDown.Init(true, FootBones.Num());
	ActiveFootStep = EnragedFootStepEffect && bEnraged ? EnragedFootStepEffect.Get() : FootStepEffect.Get();
	UMaterialInterface* const Material = EnragedTrailMaterial && bEnraged ? EnragedTrailMaterial.Get() : TrailMaterial.Get();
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
	if (!bActive)
	{
		return;
	}
	const float HalfHeight = Character.GetCapsuleComponent() ? Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	if (bGrounded)
	{
		TickFootSteps(Character, Character.GetActorLocation().Z - HalfHeight);
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (!TrailDust || EffectsQuality < TrailDustMinQuality)
	{
		return;
	}
	DustTimer -= DeltaTime;
	if (!bGrounded || DustTimer > 0.f)
	{
		return;
	}
	DustTimer = TrailDustInterval;
	const float DustScale = EffectsQuality == 1 ? MediumTrailDustScale : 1.f;
	const FVector Location = Character.GetActorLocation() + Character.GetActorQuat().RotateVector(TrailDustOffset) - FVector(0.f, 0.f, HalfHeight);
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(&Character, TrailDust, Location, Character.GetActorRotation(), FVector(DustScale), true, true,
		ENCPoolMethod::AutoRelease);
}

void FknightMonsterRushEffects::TickFootSteps(ACharacter& Character, float GroundZ)
{
	const USkeletalMeshComponent* const Mesh = Character.GetMesh();
	if (!ActiveFootStep || !Mesh || FootDown.Num() != FootBones.Num())
	{
		return;
	}
	const FRotator KickRotation(0.f, Character.GetActorRotation().Yaw + 180.f, 0.f);
	for (int32 Index = 0; Index < FootBones.Num(); ++Index)
	{
		const FVector Foot = Mesh->GetSocketLocation(FootBones[Index]);
		const float Height = Foot.Z - GroundZ;
		if (FootDown[Index])
		{
			FootDown[Index] = Height < FootContactHeight + FootLiftMargin;
			continue;
		}
		if (Height < FootContactHeight)
		{
			FootDown[Index] = true;
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(&Character, ActiveFootStep, FVector(Foot.X, Foot.Y, GroundZ), KickRotation, FVector::OneVector,
				true, true, ENCPoolMethod::AutoRelease);
		}
	}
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
	ActiveFootStep = nullptr;
	if (UAudioComponent* const Audio = LoopAudio.Get())
	{
		Audio->FadeOut(LoopSoundFadeOut, 0.f);
	}
	LoopAudio.Reset();
}
