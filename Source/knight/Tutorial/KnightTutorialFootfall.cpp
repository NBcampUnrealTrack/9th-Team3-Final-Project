#include "Tutorial/KnightTutorialFootfall.h"

#include "Camera/CameraModifier_CameraShake.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

void FKnightTutorialFootfall::LoadAssets()
{
	static ConstructorHelpers::FObjectFinder<USoundBase> Step(TEXT("/Game/Knight/Creatures/Minotaur/Sounds/S_Minotaur_Footstep_01"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Slam(TEXT("/Game/Knight/Creatures/Minotaur/Sounds/S_Minotaur_Rise_Slam_01"));
	static ConstructorHelpers::FObjectFinder<USoundAttenuation> Attenuation(TEXT("/Game/Knight/Creatures/Shared/Audio/ATT_Monster_Voice"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Rock(TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/Chunks/SM_Heukgwan_CoverRock_B_Chunk03"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FloorFinish(TEXT("/Game/UndergroundTunnel/Materials/MI_Prop_Cinderblock01a"));
	static ConstructorHelpers::FClassFinder<UCameraShakeBase> Shake(TEXT("/Game/Knight/Creatures/Shared/Effects/CS_Monster_GroundImpact"));
	WarningSound = Step.Object;
	PlantSound = Slam.Object;
	TunnelAttenuation = Attenuation.Object;
	RockFragment = Rock.Object;
	Concrete = FloorFinish.Object;
	ImpactShake = Shake.Class;
}

void FKnightTutorialFootfall::PlayWarning(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot)
{
	if (bWarned) return;
	bWarned = true;
	SpawnStep(Trainer, Player, Foot, false);
}

void FKnightTutorialFootfall::PlayPlant(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot)
{
	if (bPlanted) return;
	bPlanted = true;
	SpawnStep(Trainer, Player, Foot, true);
	if (ImpactShake && Player.PlayerCameraManager)
	{
		CameraManager = Player.PlayerCameraManager;
		FAddCameraShakeParams Params(.52f);
		Params.DurationOverride = .22f;
		ActiveShake = CameraManager->StartCameraShake(ImpactShake, Params);
	}
}

void FKnightTutorialFootfall::SpawnStep(AknightMonsterCharacterBase& Trainer, APlayerController& Player, const FVector& Foot, bool bHeroStep)
{
	UWorld* World = Trainer.GetWorld();
	if (!World) return;

	// 먼지 나이아가라는 생성자(ConstructorHelpers)에서 읽지 않고 첫 발소리 때 읽는다.
	// stateless 이미터를 쓰는 이 에셋은 패키지 게임 시작 단계(클래스 기본 객체 생성 중)에 로드되면
	// UNiagaraStatelessEmitter::Serialize에서 튕긴다. DA_Intro_Janyeol이 참조하고 있어 쿠킹에는 들어간다.
	// The cinematic dust stays readable beside the floor; the combat breath-smoke material fades over 4 m.
	if (!FootDust)
	{
		FootDust = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Knight/Cinematics/Intros/NS_Intro_Janyeol_FootSand.NS_Intro_Janyeol_FootSand"));
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(TutorialHoofContact), false, &Trainer);
	Query.AddIgnoredActor(Player.GetPawn());
	FHitResult Hit;
	const bool bOnFloor = World->LineTraceSingleByObjectType(Hit, Foot + FVector::UpVector * 45.f,
		Foot - FVector::UpVector * 150.f, FCollisionObjectQueryParams(ECC_WorldStatic), Query) && Hit.ImpactNormal.Z > .45f;
	const FVector Ground = bOnFloor ? Hit.ImpactPoint : Foot;
	const FVector Normal = bOnFloor ? Hit.ImpactNormal : FVector::UpVector;

	// Carry the first footstep down the tunnel while keeping its source outside the doorway.
	if (UAudioComponent* Sound = UGameplayStatics::SpawnSoundAtLocation(&Trainer, bHeroStep ? PlantSound.Get() : WarningSound.Get(),
		Ground, FRotator::ZeroRotator, bHeroStep ? 1.f : .85f, bHeroStep ? .93f : .84f, 0.f, TunnelAttenuation))
	{
		Sounds.Add(Sound);
	}

	const FVector Eye = Player.PlayerCameraManager ? Player.PlayerCameraManager->GetCameraLocation() : Player.GetFocalLocation();
	const FVector TowardLens = FVector::VectorPlaneProject(Eye - Ground, Normal).GetSafeNormal();
	const FVector Edge = Ground + (bHeroStep ? 26.f : 0.f) * TowardLens;
	// Puff moves out along the floor; keep its base on the visible rim of the planting hoof.
	const FVector Scale = bHeroStep ? FVector(1.05f, 1.05f, .75f) : FVector(.50f, .50f, .38f);
	if (UNiagaraComponent* Dust = UNiagaraFunctionLibrary::SpawnSystemAtLocation(&Trainer, FootDust, Edge + Normal * 3.f,
		FRotationMatrix::MakeFromZ(Normal).Rotator(), Scale, true, true, ENCPoolMethod::None, false))
	{
		Particles.Add(Dust);
		// The emission window is only 40–60 ms. Prime the first spray before the first rendered impact frame.
		Dust->AdvanceSimulation(3, .012f);
	}
	if (bHeroStep) ScatterGrit(Trainer, Edge, Normal, TowardLens);
}

void FKnightTutorialFootfall::ScatterGrit(AknightMonsterCharacterBase& Trainer, const FVector& Edge,
	const FVector& Normal, const FVector& TowardLens)
{
	if (!RockFragment || !Concrete) return;
	const FBoxSphereBounds Bounds = RockFragment->GetBounds();
	GritAge = 0.f;
	constexpr float Angles[] = {-62.f, 24.f, 69.f, -13.f};
	constexpr float Sizes[] = {8.5f, 5.5f, 7.f, 4.5f};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Angles); ++Index)
	{
		const FVector Heading = TowardLens.RotateAngleAxis(Angles[Index], Normal);
		const float Scale = Sizes[Index] / FMath::Max(1., 2. * Bounds.BoxExtent.GetMax());
		auto* Piece = NewObject<UStaticMeshComponent>(&Trainer, NAME_None, RF_Transient);
		Piece->ComponentTags.Add(TEXT("Tutorial.EntranceGrit"));
		Piece->SetMobility(EComponentMobility::Movable);
		Piece->SetStaticMesh(RockFragment);
		Piece->SetMaterial(0, Concrete);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetWorldScale3D(FVector(Scale));
		FChip& Chip = Chips.AddDefaulted_GetRef();
		Chip.Mesh = Piece;
		Chip.Duration = .36f + .035f * Index;
		Chip.Delay = .045f + .014f * Index;
		Chip.RestRotation = FRotationMatrix::MakeFromZX(Normal, Heading).Rotator();
		Chip.Start = Edge + Heading * (9.f + 3.f * Index) + Normal * (Bounds.BoxExtent.Z * Scale);
		Chip.Travel = Heading * (54.f + 11.f * Index);
		Chip.CenterOffset = Bounds.Origin * Scale;
		Piece->SetWorldLocationAndRotation(Chip.Start - Chip.RestRotation.RotateVector(Chip.CenterOffset), Chip.RestRotation);
		Piece->SetVisibility(false);
		Piece->RegisterComponent();
	}
}

void FKnightTutorialFootfall::Tick(float DeltaSeconds)
{
	if (Chips.IsEmpty() || GritAge >= .65f) return;
	GritAge += DeltaSeconds;
	for (const FChip& Chip : Chips)
	{
		if (!Chip.Mesh.IsValid() || GritAge < Chip.Delay) continue;
		const float T = FMath::Clamp((GritAge - Chip.Delay) / Chip.Duration, 0.f, 1.f);
		const float Height = .5f * 980.f * FMath::Square(Chip.Duration) * T * (1.f - T);
		const FVector Center = Chip.Start + T * Chip.Travel + Height * FVector::UpVector;
		FRotator Rotation = Chip.RestRotation;
		Rotation.Roll += 130.f * (1.f - T);
		Chip.Mesh->SetWorldLocationAndRotation(Center - Rotation.RotateVector(Chip.CenterOffset), Rotation);
		Chip.Mesh->SetVisibility(true);
	}
}

void FKnightTutorialFootfall::PlayVoice(AknightMonsterCharacterBase& Trainer, USoundBase* Sound, const FVector& At, float Volume, float Pitch)
{
	if (UAudioComponent* Voice = UGameplayStatics::SpawnSoundAtLocation(&Trainer, Sound, At, FRotator::ZeroRotator, Volume, Pitch))
	{
		Sounds.Add(Voice);
	}
}

void FKnightTutorialFootfall::FadeOut(float Seconds)
{
	for (const TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
	{
		if (Sound.IsValid() && Sound->IsPlaying()) Sound->FadeOut(Seconds, 0.f);
	}
}

void FKnightTutorialFootfall::Stop()
{
	for (const TWeakObjectPtr<UAudioComponent>& Sound : Sounds)
	{
		if (Sound.IsValid()) Sound->Stop();
	}
	Sounds.Reset();
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : Particles)
	{
		if (Effect.IsValid()) Effect->DestroyComponent();
	}
	Particles.Reset();
	for (const FChip& Chip : Chips)
	{
		if (Chip.Mesh.IsValid()) Chip.Mesh->DestroyComponent();
	}
	Chips.Reset();
	GritAge = 0.f;
	if (CameraManager.IsValid() && ActiveShake.IsValid())
	{
		CameraManager->StopCameraShake(ActiveShake.Get(), true);
	}
	ActiveShake.Reset();
	CameraManager.Reset();
	bWarned = bPlanted = false;
}
