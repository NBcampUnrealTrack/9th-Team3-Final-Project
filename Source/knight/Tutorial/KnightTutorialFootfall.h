#pragma once

#include "CoreMinimal.h"
#include "KnightTutorialFootfall.generated.h"

class AknightMonsterCharacterBase;
class APlayerCameraManager;
class APlayerController;
class UAudioComponent;
class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundAttenuation;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

/** Effects owned by one playing tutorial entrance. Contacts are supplied by the sampled walk. */
USTRUCT()
struct FKnightTutorialFootfall
{
	GENERATED_BODY()

	void LoadAssets();
	void PlayWarning(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot);
	void PlayPlant(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot);
	void PlayVoice(AknightMonsterCharacterBase& Trainer, USoundBase* Sound, const FVector& At, float Volume, float Pitch);
	void Tick(float DeltaSeconds);
	/** 남은 발소리·목소리를 서서히 줄인다. 이펙트와 흔들림은 Stop에서 정리한다. */
	void FadeOut(float Seconds);
	void Stop();

private:
	void SpawnStep(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot, bool bHeroStep);
	void ScatterGrit(AknightMonsterCharacterBase& Trainer, const FVector& Edge, const FVector& Normal, const FVector& TowardLens);

	UPROPERTY() TObjectPtr<USoundBase> WarningSound;
	UPROPERTY() TObjectPtr<USoundBase> PlantSound;
	UPROPERTY() TObjectPtr<USoundAttenuation> TunnelAttenuation;
	UPROPERTY() TObjectPtr<UNiagaraSystem> FootDust;
	UPROPERTY() TObjectPtr<UStaticMesh> RockFragment;
	UPROPERTY() TObjectPtr<UMaterialInterface> Concrete;
	UPROPERTY() TSubclassOf<UCameraShakeBase> ImpactShake;

	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
	TArray<TWeakObjectPtr<UNiagaraComponent>> Particles;
	TWeakObjectPtr<APlayerCameraManager> CameraManager;
	TWeakObjectPtr<UCameraShakeBase> ActiveShake;
	struct FChip
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector Start, Travel, CenterOffset;
		FRotator RestRotation;
		float Duration, Delay;
	};
	TArray<FChip> Chips;
	float GritAge = 0.f;
	bool bWarned = false;
	bool bPlanted = false;
};
