#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "knight.h"

void UknightGameplayAbility_HeukgwanCrystalCollapse::PrepareBreathVolume()
{
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	const FVector Mouth = Mesh->GetSocketLocation(BreathSocket);
	auto Prepare = [&](const TSoftObjectPtr<UNiagaraSystem>& Asset, float Scale)
	{
		return UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Asset.LoadSynchronous(), Mouth,
			FRotator::ZeroRotator, FVector(Scale), false, false, ENCPoolMethod::None, false);
	};
	BreathVolume = Prepare(FirstBreathSystem, 1.f);
	FaceRecoil = Prepare(FaceRecoilSystem, 9.f);
	if (!BreathVolume.IsValid() || !FaceRecoil.IsValid())
	{
		UE_LOG(LogknightAI, Warning, TEXT("Breath volume Niagara unavailable; using existing sweep presentation"));
		StopBreathVolume();
		return;
	}
	BreathVolume->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform, BreathSocket);
	BreathVolume->SetAbsolute(true, true, true);
	// Warm both renderers during the inhale with the volume clipped and the recoil clock before ignition.
	BreathVolume->SetCustomPrimitiveDataFloat(1, 101.f);
	FaceRecoil->SetCustomPrimitiveDataFloat(0, GetWorld()->GetTimeSeconds() + 30.f);
	BreathVolume->Activate(true);
	FaceRecoil->Activate(true);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PrepareFlameSprayer()
{
	StopFlameSprayer(false);
	USkeletalMeshComponent* Mesh = Boss->GetMesh();
	UNiagaraSystem* System = FlameSprayerSystem.LoadSynchronous();
	if (!Mesh || !System)
	{
		UE_LOG(LogknightAI, Warning, TEXT("Flame sprayer Niagara unavailable; using breath volume"));
		PrepareBreathVolume();
		return;
	}
	const FName Socket = Mesh->DoesSocketExist(BreathSocket) ? BreathSocket : NAME_None;
	// 위치는 입에 붙어 머리와 함께 움직이고, 방향만 매 프레임 착지점을 향해 따로 맞춘다.
	// 풀을 쓰지 않는다: 끈 뒤 날아가던 불이 다 사라질 때까지 남았다가 스스로 지워진다.
	UNiagaraComponent* Sprayer = UNiagaraFunctionLibrary::SpawnSystemAttached(System, Mesh, Socket, FlameSprayerOffset, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, true, false, ENCPoolMethod::None);
	if (!Sprayer) return;
	Sprayer->SetUsingAbsoluteRotation(true);
	// Gameplay supplies a moving fire loop and a single rock impact, including on the return pass.
	Sprayer->SetVariableBool(TEXT("AudioON"), false);
	if (SweepNumber > 1)
	{
		Sprayer->SetVariableFloat(TEXT("_SpreadAngleScale"), .6f);
		Sprayer->SetVariableBool(TEXT("NoBlockVFX"), true); // The ability places the splash on the struck face.
	}
	Sprayer->SetVariableFloat(TEXT("_Size"), SweepNumber == 1 ? 16.f : 12.f);
	Sprayer->SetWorldRotation(Boss->GetActorRotation());
	FlameSprayer = Sprayer;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateFlameSprayer(const FVector& Aim, const AknightMonsterCrystal* CoverRock, const FVector& CoverContact)
{
	UNiagaraComponent* Sprayer = FlameSprayer.Get();
	if (!Sprayer) return;
	const FVector From = Sprayer->GetComponentLocation();
	const FVector Flight = (Aim - From).GetSafeNormal();
	if (!Flight.IsNearlyZero()) Sprayer->SetWorldRotation(Flight.Rotation());
	// 기둥에 막히면 닿은 거리에서 불이 퍼지며 멈춘다(이펙트의 막힘 기능).
	static const FName IsBlockName(TEXT("isBlock"));
	static const FName BlockDistanceName(TEXT("BlockDistance"));
	static const FName InstantBlockDistanceName(TEXT("InstantBlockDistance"));
	static const FName BlockNormalName(TEXT("BlockNormal"));
	// The pack's flame travels a fixed 38 m; stretch it to the wall (or the pillar) so it crosses the whole arena.
	static const FName DistanceName(TEXT("Distance"));
	const float Length = FVector::Dist(From, Aim);
	Sprayer->SetVariableFloat(DistanceName, SweepNumber == 1 && !CoverRock
		? FMath::Clamp(float(FVector::Dist(From, CoverContact)) + 300.f, 3800.f, 9000.f)
		: FMath::Clamp(Length, 1.f, 9000.f));
	const bool bBlocked = CoverRock != nullptr;
	Sprayer->SetVariableBool(IsBlockName, bBlocked);
	if (bBlocked)
	{
		const float Distance = FVector::Dist(From, CoverContact);
		Sprayer->SetVariableFloat(BlockDistanceName, Distance);
		Sprayer->SetVariableFloat(InstantBlockDistanceName, Distance);
		Sprayer->SetVariableVec3(BlockNormalName, -Flight);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopFlameSprayer(bool bLetFinish)
{
	if (UNiagaraComponent* Sprayer = FlameSprayer.Get())
	{
		if (bLetFinish && Sprayer->IsActive()) Sprayer->Deactivate();
		else Sprayer->DestroyComponent();
	}
	FlameSprayer.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::StopBreathVolume()
{
	for (auto* Effect : {&BreathVolume, &FaceRecoil})
	{
		if (Effect->IsValid()) Effect->Get()->DestroyComponent();
		Effect->Reset();
	}
	SilhouetteRock.Reset();
	LastVolumeContact.Reset();
	VolumeContactAge = -1.f;
	BreathYawHistory.Reset();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateBreathSilhouette(const AknightMonsterCrystal& Rock, const FVector& Mouth)
{
	UStaticMeshComponent* Surface = Cast<UStaticMeshComponent>(Rock.GetRootComponent());
	FVector Origin, Extent;
	Rock.GetActorBounds(true, Origin, Extent);
	const FVector View = Mouth - Origin;
	// The contour is in centimetres in the pillar's vertical plane. Reuse it while the viewpoint is close.
	if (SilhouetteRock.Get() == &Rock && FVector::DistSquared(View, SilhouetteView) < FMath::Square(40.)) return;
	SilhouetteRock = &Rock;
	SilhouetteView = View;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, -View.GetSafeNormal2D());
	const double Width = FVector::DotProduct(Right.GetAbs(), Extent) + 5.;
	const double Height = Extent.Z + 3.;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(FinalBreathSilhouette), true);
	for (int32 Row = 0; Row < 8; ++Row)
	{
		const FVector Slice = Origin + FVector::UpVector * ((2. * Row / 7. - 1.) * Height);
		auto Contains = [&](double X)
		{
			const FVector Point = Slice + Right * X;
			FHitResult Hit;
			return Surface && Surface->LineTraceComponent(Hit, Mouth, Point + (Point - Mouth).GetSafeNormal() * (2. * (Width + Height)), Query);
		};
		auto Edge = [&](int32 Sign)
		{
			const double Step = Width / 8.;
			for (int32 I = 8; I >= -8; --I)
			{
				double Inside = Sign * I * Step;
				if (!Contains(Inside)) continue;
				double Outside = Inside + Sign * Step;
				for (int32 Refine = 0; Refine < 3; ++Refine)
				{
					const double Mid = .5 * (Inside + Outside);
					if (Contains(Mid)) Inside = Mid;
					else Outside = Mid;
				}
				// The first sweep interpolates between these sparse contour rows. Keep
				// two final search intervals of coverage at the edge of its air volume.
				return SweepNumber == 1 ? Outside + Sign * (Step / 8.) : Inside;
			}
			return 0.;
		};
		SilhouetteEdges[Row] = Edge(-1);
		SilhouetteEdges[Row + 8] = Edge(1);
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::UpdateBreathVolume(const FVector& Mouth, const FVector& Heading, const APawn& Player)
{
	const FVector Body = Player.GetActorLocation();
	const FVector Aim = Mouth + Heading * FMath::Max(400., FVector::Dist2D(Mouth, Body));
	FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(FinalBreathFloor), false, Boss.Get());
	FloorQuery.AddIgnoredActor(&Player);
	for (const auto& Pillar : Pillars)
	{
		if (Pillar.IsValid()) FloorQuery.AddIgnoredActor(Pillar.Get());
	}
	FHitResult Floor;
	FVector Ground(Aim.X, Aim.Y, Body.Z - Player.GetSimpleCollisionHalfHeight());
	if (GetWorld()->LineTraceSingleByChannel(Floor, Aim + FVector::UpVector * 2000., Aim - FVector::UpVector * 4000., ECC_Visibility, FloorQuery))
	{
		Ground = Floor.ImpactPoint;
	}
	const FVector Flight = (Ground - Mouth).GetSafeNormal();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Flight).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Flight, Side);
	const double Length = FVector::Distance(Mouth, Ground) / .60;
	if (Length < 1. || Side.IsNearlyZero()) return;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(FinalBreathRock), true);
	FVector Contact = Ground;
	AknightMonsterCrystal* Struck = nullptr;
	AknightMonsterCrystal* Shelter = nullptr;
	double NearestShelter = UE_BIG_NUMBER;
	for (const auto& Pillar : Pillars)
	{
		AknightMonsterCrystal* Rock = Pillar.Get();
		if (!Rock || !Rock->IsCover()) continue;
		UStaticMeshComponent* Surface = Cast<UStaticMeshComponent>(Rock->GetRootComponent());
		if (!Surface) continue;
		FHitResult Hit;
		if (Surface->LineTraceComponent(Hit, Mouth, Contact, Query))
		{
			Struck = Rock;
			Contact = Hit.ImpactPoint;
		}
		if (Surface->LineTraceComponent(Hit, Mouth, Body, Query) && Hit.Distance < NearestShelter)
		{
			Shelter = Rock;
			NearestShelter = Hit.Distance;
		}
	}
	// The second sweep starts almost end-on in the lock camera. Grow a short
	// tongue along the volume axis, then taper it into the developing flame.
	if (USplineMeshComponent* Jet = FinalBreath.Get())
	{
		constexpr float MuzzleDuration = .20f;
		const float Elapsed = GetWorld()->GetTimeSeconds() - VolumeStartTime;
		if (Elapsed < MuzzleDuration)
		{
			const double Distance = FMath::Min(1150., FVector::Distance(Mouth, Contact));
			const FVector Tip = Flight * Distance * FMath::SmoothStep(0.f, .085f, Elapsed);
			const float Width = 1.f - FMath::SmoothStep(.11f, MuzzleDuration, Elapsed);
			Jet->SetWorldLocation(Mouth);
			Jet->SetStartScale(FVector2D(.72f, .60f) * Width, false);
			Jet->SetEndScale(FVector2D(1.06f, .86f) * Width, false);
			Jet->SetStartAndEnd({}, Tip, Tip, Tip);
			Jet->SetVisibility(!Tip.IsNearlyZero());
		}
		else
		{
			Jet->DestroyComponent();
			FinalBreath.Reset();
		}
	}
	if (Struck != LastVolumeContact.Get())
	{
		LastVolumeContact = Struck;
		VolumeContactAge = FMath::Max(.16f, Age);
		if (Struck && FaceRecoil.IsValid())
		{
			const FVector Back = (Mouth - Contact).GetSafeNormal2D();
			// The contact point occupies (.10, .50, .14) inside the 900 cm recoil volume.
			FaceRecoil->SetWorldLocationAndRotation(Contact + Back * 362. + FVector::UpVector * 324., Back.Rotation());
			FaceRecoil->SetCustomPrimitiveDataFloat(0, GetWorld()->GetTimeSeconds());
			FaceRecoil->Activate(true);
		}
	}
	const float Yaw = Heading.Rotation().Yaw;
	BreathYawHistory.Emplace(Age, Yaw);
	while (BreathYawHistory.Num() > 1 && BreathYawHistory[1].X <= Age - .1f)
	{
		BreathYawHistory.RemoveAt(0, 1, EAllowShrinking::No);
	}
	// Material primitive data: clock, world mouth, normalized contact, pitch, turn wake,
	// eight rows of cover silhouette and the anatomical direction of the muzzle.
	float Data[36] = {};
	Data[0] = VolumeStartTime;
	Data[2] = Mouth.X;
	Data[3] = Mouth.Y;
	Data[11] = Mouth.Z;
	const FVector Impact = (Contact - Mouth) / Length;
	Data[4] = .055 + Impact.Dot(Flight);
	Data[5] = .50 + 2. * Impact.Dot(Side);
	Data[6] = .372 + 2. * Impact.Dot(Up);
	Data[7] = Struck ? 1.f : -1.f;
	Data[8] = Flight.Z;
	Data[9] = Struck ? VolumeContactAge : -1.f;
	Data[10] = FMath::Sin(FMath::DegreesToRadians(BreathYawHistory[0].Y - Yaw));
	if (const AknightMonsterCrystal* Cover = Shelter ? Shelter : Struck)
	{
		UpdateBreathSilhouette(*Cover, Mouth);
		FVector Origin, Extent;
		Cover->GetActorBounds(true, Origin, Extent);
		const FVector CenterDelta = (Origin - Mouth) / Length;
		Data[12] = CenterDelta.Dot(Flight);
		Data[13] = CenterDelta.Dot(Side);
		Data[14] = CenterDelta.Dot(Up);
		Data[15] = (Extent.Z + 3.) / Length;
		for (int32 I = 0; I < 16; ++I) Data[16 + I] = SilhouetteEdges[I] / Length;
	}
	const USkeletalMeshComponent* Mesh = Boss->GetMesh();
	const FVector Muzzle = Mouth - .5 * (Mesh->GetSocketLocation(TEXT("head")) + Mesh->GetSocketLocation(TEXT("jaw")));
	const FVector Outward = Muzzle.GetSafeNormal();
	Data[32] = Outward.Dot(Flight);
	Data[33] = Outward.Dot(Side);
	Data[34] = Outward.Dot(Up);
	Data[35] = Muzzle.Size() / Length;
	BreathVolume->SetWorldTransform(FTransform(Flight.Rotation(), Mouth + (.445 * Flight + .064 * Up) * Length,
		FVector(Length / 100., Length / 200., Length / 200.)));
	BreathVolume->SetCustomPrimitiveDataFloatArray(0, MakeArrayView(Data));
}
