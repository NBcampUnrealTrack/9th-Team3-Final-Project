#include "Raid/knightRaidIntroDirector.h"

#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "WaterBodyComponent.h"
#include "WaterBodyManager.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Sound/SoundBase.h"
#include "knight.h"

namespace
{
	// Downstroke of AN_Janhyang_V2_026_run: wing_ray1_04_L at source time 0.5833 s.
	// The pose is in-place. Travel moves the live boss, including its root, through the shot.
#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarWaterWake(TEXT("knight.Intro.WaterWake"), 1,
		TEXT("Compare the Janhyang entrance water response from the same camera. 0: original splash only."), ECVF_Cheat);
#endif
	bool UseWaterWake()
	{
#if !UE_BUILD_SHIPPING
		return CVarWaterWake.GetValueOnGameThread() != 0;
#else
		return true;
#endif
	}

	// Matches the UV-to-centimetre projection in M_Intro_Janhyang_Wake.
	constexpr int32 WakeSegments = 12;
	constexpr int32 WakeRows = 6;
	const FVector SkimTipCS(-13.83, -38.55, 24.17);

	FVector PassDirection(const FVector& Start, const FTransform& End)
	{
		return (End.GetLocation() - Start).GetSafeNormal2D(UE_SMALL_NUMBER, End.GetRotation().GetForwardVector());
	}

	FVector PassRoot(const FVector& Start, const FVector& End, float Phase)
	{
		return FMath::Lerp(Start, End, FMath::SmoothStep(0.f, 1.f, Phase));
	}
}

void AknightRaidIntroDirector::PrepareJanhyangPass()
{
	bHasWingContact = false;
	const FVector End = FinalTransform.GetLocation();
	const FVector ToPlayer = (PC->GetPawn()->GetActorLocation() - End).GetSafeNormal2D();
	if (!ToPlayer.IsNearlyZero())
	{
		FinalTransform.SetRotation(ToPlayer.Rotation().Quaternion());
	}
	const FVector Direction = PassDirection(WalkStart, FinalTransform);
	const FRotator Heading = Direction.Rotation();
	Boss->SetActorRotation(Heading, ETeleportType::TeleportPhysics);
	// This in-place clip follows a deterministic root rail. Prepare the wing mark
	// during the opening; the translucent material must be render-ready on contact.
	const FVector TipOffset = Boss->GetMesh()->GetRelativeTransform().TransformPosition(SkimTipCS) * Boss->GetActorScale3D();
	WingContact = PassRoot(WalkStart, End, WingSkimPhase) + Heading.RotateVector(TipOffset);
	float SurfaceZ = 0.f;
	bHasWingContact = UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), WingContact, SurfaceZ);
	if (bHasWingContact)
	{
		WingContact.Z = SurfaceZ;
		if (UseWaterWake()) StartJanhyangWake(WingContact, Direction);
	}
}

void AknightRaidIntroDirector::SampleJanhyangPass(float TravelTime)
{
	const float Phase = FMath::Clamp(TravelTime / Definition->WalkDuration, 0.f, 1.f);
	const FVector End = FinalTransform.GetLocation();
	const FQuat Heading = PassDirection(WalkStart, FinalTransform).Rotation().Quaternion();
	const FQuat Facing = FQuat::Slerp(Heading, FinalTransform.GetRotation(), FMath::SmoothStep(.63f, 1.f, Phase));
	FVector Root = PassRoot(WalkStart, End, Phase);
	// Shape one descending and rising wing sweep. Use the mesh's actual scale and
	// capsule offset so the downstroke meets the lake even if the placed boss moves.
	const FVector TipOffset = Heading.RotateVector(Boss->GetMesh()->GetRelativeTransform().TransformPosition(SkimTipCS)
		* Boss->GetActorScale3D());
	const FVector NominalTip = Root + TipOffset;
	float SurfaceZ = 0.f;
	if (UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), NominalTip, SurfaceZ))
	{
		const float Dip = FMath::SmoothStep(0.f, WingSkimPhase, Phase) * (1.f - FMath::SmoothStep(WingSkimPhase, 1.f, Phase));
		// A placed mesh may already sit lower than the sampled contact pose. Correct
		// in either direction so the wing skims the surface instead of burying the body.
		Root.Z += (SurfaceZ - NominalTip.Z) * Dip;
	}
	Boss->SetActorLocationAndRotation(Root, Facing, false, nullptr, ETeleportType::TeleportPhysics);
	Pose(Definition->Walk, Phase * Definition->Walk->GetPlayLength());
}

void AknightRaidIntroDirector::StartJanhyangWake(const FVector& Contact, const FVector& Heading)
{
	if (!Definition->WaterWakeMaterial) return;
	FWaterBodyManager::ForEachWaterBodyComponent(GetWorld(), [this, &Contact](UWaterBodyComponent* Lake)
	{
		if (Lake && Lake->Bounds.GetBox().IsInsideOrOnXY(Contact))
		{
			const auto Water = Lake->TryQueryWaterInfoClosestToWorldLocation(Contact, EWaterBodyQueryFlags::ComputeLocation);
			if (Water.HasValue() && !Water.GetValue().IsInExclusionVolume()
				&& FMath::Abs(Water.GetValue().GetWaterPlaneLocation().Z - Contact.Z) < 1.)
			{
				WakeLake = Lake;
				return false;
			}
		}
		return true;
	});
	if (!WakeLake.IsValid()) return;

	UProceduralMeshComponent* Sheet = NewObject<UProceduralMeshComponent>(this, TEXT("EntranceWaterWake"), RF_Transient);
	Sheet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sheet->SetGenerateOverlapEvents(false);
	Sheet->SetCanEverAffectNavigation(false);
	Sheet->SetCastShadow(false);
	Sheet->SetWorldLocationAndRotation(Contact, Heading.Rotation());
	TArray<FVector> Points;
	TArray<FVector2D> UV;
	TArray<int32> Indices;
	for (int32 X = 0; X <= WakeSegments; ++X)
	{
		for (int32 Y = 0; Y <= WakeRows; ++Y)
		{
			const double U = double(X) / WakeSegments, V = double(Y) / WakeRows;
			Points.Emplace(-350. + 1820. * U, -510. + 1020. * V, 7.);
			UV.Emplace(U, V);
			if (X < WakeSegments && Y < WakeRows)
			{
				const int32 A = X * (WakeRows + 1) + Y, B = A + WakeRows + 1;
				Indices.Append({ A, A+1, B, B, A+1, B+1 });
			}
		}
	}
	Sheet->CreateMeshSection_LinearColor(0, Points, Indices, {}, UV, {}, {}, false);
	UMaterialInstanceDynamic* const Material = Sheet->CreateDynamicMaterialInstance(0, Definition->WaterWakeMaterial);
	Material->SetScalarParameterValue(TEXT("SecondsFromContact"), -1.f);
	WaterWake = Sheet;
	Sheet->RegisterComponent();
	UpdateJanhyangSurface();
	UE_LOG(Logknight, Log, TEXT("Janhyang wake anchored: location=%s direction=%s material=%s"),
		*Contact.ToCompactString(), *Heading.ToCompactString(), *GetNameSafe(Definition->WaterWakeMaterial));
}

void AknightRaidIntroDirector::UpdateJanhyangSurface()
{
	if (!WaterWake.IsValid() || !WakeLake.IsValid()) return;
	// Fit the patch to the *local* lake. The simulation RT follows the player and the
	// actual wing contact in L_Raid02 is 62 m outside its centre along X (40 m half-extent).
	if (!WakeLake->HasWaves()) return;
	const FTransform ToWorld = WaterWake->GetComponentTransform();
	const FProcMeshSection* Section = WaterWake->GetProcMeshSection(0);
	TArray<FVector> Points;
	Points.Reserve(Section->ProcVertexBuffer.Num());
	for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
	{
		FVector P = Vertex.Position;
		const FVector At = ToWorld.TransformPosition(P);
		const auto Water = WakeLake->TryQueryWaterInfoClosestToWorldLocation(At,
			EWaterBodyQueryFlags::ComputeLocation | EWaterBodyQueryFlags::IncludeWaves);
		if (Water.HasValue()) P.Z = Water.GetValue().GetWaterSurfaceLocation().Z - ToWorld.GetLocation().Z + 7.;
		Points.Add(P);
	}
	WaterWake->UpdateMeshSection_LinearColor(0, Points, {}, {}, {}, {});
}

void AknightRaidIntroDirector::StopJanhyangWake()
{
	if (WaterWake.IsValid()) WaterWake->DestroyComponent();
	WaterWake.Reset();
	WakeLake.Reset();
}

void AknightRaidIntroDirector::TickJanhyangCues(float PreviousTime, float Time)
{
	const float PassStart = Definition->CloseDuration;
	const float RushTime = PassStart + Definition->WalkDuration * .13f;
	if (PreviousTime < RushTime && Time >= RushTime && Definition->WaterPassSound)
	{
		ShotSounds.Add(UGameplayStatics::SpawnSoundAttached(Definition->WaterPassSound, Boss->GetMesh()));
	}
	const float ContactTime = PassStart + Definition->WalkDuration * WingSkimPhase;
	if (Time < ContactTime || !bHasWingContact) return;
	const FVector Direction = PassDirection(WalkStart, FinalTransform);
	if (PreviousTime < ContactTime)
	{
		const FRotator Heading = Direction.Rotation();
		if (!UseWaterWake())
			if (auto* Ripples = GetWorld()->GetSubsystem<UknightWaterRippleSubsystem>())
				Ripples->AddImpulse(WingContact, 165.f, -13.f);

		if (Definition->WaterPassSplash)
		{
			if (UseWaterWake())
			{
				auto SpawnSpray = [&](bool bDroplets)
				{
					// The asset exposes no user spawn parameters. Split its actual renderer handles
					// on two instances so fine drops rake back without stretching the upright sheet.
					const FRotator Rotation = FRotationMatrix::MakeFromZ(bDroplets
						? FVector::UpVector * .58 - Direction * .82 : FVector::UpVector).Rotator();
					const FVector Scale = bDroplets ? FVector(1.65, 1.65, 2.7) : FVector(1.12, 1.12, 2.15);
					auto* Spray = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Definition->WaterPassSplash,
						WingContact, Rotation, Scale, true, false, ENCPoolMethod::None, false);
					if (!Spray) return;
					Spray->SetEmitterEnable(TEXT("PEN_Waterdrops"), bDroplets);
					Spray->SetEmitterEnable(TEXT("PEN_WaterWaves"), !bDroplets);
					Spray->SetEmitterEnable(TEXT("PEN_WaterMistSplash"), false);
					Spray->Activate();
					ShotEffects.Add(Spray);
				};
				SpawnSpray(false);
				SpawnSpray(true);
			}
			else
				ShotEffects.Add(UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Definition->WaterPassSplash,
					WingContact, Heading, FVector(1.3f), true, true, ENCPoolMethod::None, false));
		}
		UE_LOG(Logknight, Log, TEXT("Janhyang encounter wing skim: %.3fs, water contact %s"), ContactTime, *WingContact.ToCompactString());
	}
	if (WaterWake.IsValid())
	{
		const float Age = Time - ContactTime;
		if (Age > 3.65f) { StopJanhyangWake(); return; }
		if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(WaterWake->GetMaterial(0)))
			Material->SetScalarParameterValue(TEXT("SecondsFromContact"), Age);
		if (FMath::FloorToInt(Age * 12.f) != FMath::FloorToInt((PreviousTime - ContactTime) * 12.f))
			UpdateJanhyangSurface();
	}
}

void AknightRaidIntroDirector::FrameJanhyang(float DeltaSeconds, bool bInitial, FVector& Eye, FVector& Aim, float& FOV)
{
	const FVector End = FinalTransform.GetLocation();
	const FVector Travel = PassDirection(WalkStart, FinalTransform);
	FVector Side(-Travel.Y, Travel.X, 0.);
	const FVector ToPlayer = FinalTransform.GetRotation().GetForwardVector();
	if (FVector::DotProduct(Side, ToPlayer) < 0.) Side *= -1.;

	const float Phase = FMath::Clamp((Elapsed - Definition->CloseDuration) / Definition->WalkDuration, 0.f, 1.f);
	// The opening holds its wide view so the viewer can establish the direction of travel.
	const float Pan = FMath::SmoothStep(.42f, .98f, Phase);
	const FVector Rail = FMath::Lerp(Definition->CloseOffset, Definition->WideOffset, Pan);
	const FVector Anchor = FMath::Lerp(WalkStart, End, FMath::Lerp(.22, .80, static_cast<double>(Pan)));
	Eye = Anchor + Travel * Rail.X + Side * Rail.Y;
	float WaterZ = 0.f;
	if (!UknightWaterRippleSubsystem::FindWaterSurface(GetWorld(), Eye, WaterZ))
		WaterZ = WalkStart.Z - Boss->GetSimpleCollisionHalfHeight();
	Eye.Z = WaterZ + Rail.Z;
	const FVector CloseFocus = Aim;
	Aim = FMath::Lerp(WalkStart, End, FMath::Lerp(.22, 1., static_cast<double>(Pan)));
	// Frame the entire raised wing against the sky, keeping the lake in the bottom third.
	Aim.Z = FMath::Lerp(static_cast<double>(WaterZ), InitialHead.Z, .64) + Definition->CloseOffset.Z * 2.5;
	const float Finish = FMath::SmoothStep(Definition->CloseDuration + Definition->WalkDuration * .82f,
		Definition->CloseDuration + Definition->WalkDuration + 1.1f, Elapsed);
	// End on the player's side of the action, looking into the face after it turns.
	FVector ShoulderSide(-ToPlayer.Y, ToPlayer.X, 0.);
	if (FVector::DotProduct(ShoulderSide, Side) < 0.) ShoulderSide *= -1.;
	FVector FinalEye = End + ToPlayer * Definition->RoarOffset.X + ShoulderSide * Definition->RoarOffset.Y;
	FinalEye.Z = WaterZ + Definition->RoarOffset.Z;
	Eye = FMath::Lerp(Eye, FinalEye, Finish);
	Aim = FMath::Lerp(Aim, FVector(CloseFocus.X, CloseFocus.Y, FMath::Lerp(static_cast<double>(WaterZ), CloseFocus.Z, .82)), Finish);

	const float Opening = FMath::SmoothStep(0.f, .6f, Elapsed);
	FOV = Definition->FieldOfView + 5.f * (1.f - Opening) + 3.f * Pan - 8.f * Finish;
	// Cut on the early wing stroke. Complete the short push *before* the tip meets the
	// water, then hold a world-space mark while the animal and spray leave the frame.
	const float Contact = Definition->CloseDuration + Definition->WalkDuration * WingSkimPhase;
	const float Insert = Contact - .72f;
	const float LensSet = Contact - .10f;
	const float WakeHoldEnd = Contact + 1.53f;
	const float EndInsert = WakeHoldEnd + .22f;
	if (bHasWingContact && Elapsed >= Insert)
	{
		const float Push = FMath::SmoothStep(Insert, LensSet, Elapsed);
		const float Release = FMath::SmoothStep(WakeHoldEnd, EndInsert + .42f, Elapsed);
		const float ContactFOV = Definition->FieldOfView - 16.f;
		FOV = FMath::Lerp(FOV, ContactFOV, Push * (1.f - Release));
		if (Elapsed < EndInsert)
		{
			// Look diagonally along the pass. From directly across the lake the nearer
			// right wing overlaps the left tip and hides the first droplets.
			const FVector SurfaceEye = WingContact + Side * 1360. - Travel * 1050. + FVector::UpVector * 670.;
			const FVector SurfaceAim = WingContact - Travel * 190. + FVector::UpVector * 125.;
			Eye = SurfaceEye + (1.f - Push) * (Side * 145. - Travel * 48.);
			Aim = SurfaceAim + (1.f - Push) * (FVector::UpVector * 275. - Travel * 295.);
		}
		if (PC->PlayerCameraManager && !bInitial &&
			(Elapsed - DeltaSeconds < Insert || (Elapsed - DeltaSeconds < EndInsert && Elapsed >= EndInsert)))
			PC->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	if (bInitial && UseWaterWake())
	{
		FPostProcessSettings& PP = Camera->GetCineCameraComponent()->PostProcessSettings;
		PP.bOverride_ColorGainShadows = true;
		PP.ColorGainShadows = FVector4(.965, 1.012, 1.045, 1.);
	}
}
