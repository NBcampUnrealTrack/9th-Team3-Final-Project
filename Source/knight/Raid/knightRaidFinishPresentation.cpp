#include "Raid/knightRaidFinishPresentation.h"

#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightPlayerCameraManager.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Settings/knightGameUserSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "TimerManager.h"
#include "knight.h"

namespace knightRaidFinish
{
	/** 슬로모션 동안 늘어뜨리는 효과음 클래스(하위 클래스 포함). */
	const TCHAR* const SFXClassPath = TEXT("/Game/Knight/Audio/Settings/SC_Knight_SFX.SC_Knight_SFX");

	/** 몸이 땅에 닿을 것으로 본 시간보다 이만큼(게임 초) 지나도 착지를 못 보면 그냥 쿵을 낸다. */
	constexpr float ImpactTimeout = 3.f;

	/**
	 * 카메라가 비출 몸의 범위. 보통은 메시 Bounds를 쓰고, Bounds가 뼈로 잰 범위보다 훨씬 크면(피직스 에셋 바디 때문에
	 * 흑관은 반경 175m, 뼈는 10m 안) 뼈 범위를 쓴다. 정상인 몬스터(잔열·잔향)의 카메라 거리는 그대로 둔다.
	 */
	FBoxSphereBounds GetBoneBounds(const USkeletalMeshComponent& Mesh)
	{
		const TArray<FTransform>& Transforms = Mesh.GetComponentSpaceTransforms();
		if (Transforms.IsEmpty())
		{
			return Mesh.Bounds;
		}
		const FTransform& ToWorld = Mesh.GetComponentTransform();
		FBox Box(ForceInit);
		for (const FTransform& Bone : Transforms)
		{
			Box += ToWorld.TransformPosition(Bone.GetLocation());
		}
		const FBoxSphereBounds BoneBounds(Box);
		// 뼈는 몸 표면 안쪽에 있어 Bounds가 조금 큰 것은 정상이다. 두 배 넘게 크면 몸이 아닌 것까지 잡힌 것으로 본다.
		return Mesh.Bounds.SphereRadius <= BoneBounds.SphereRadius * 2.f ? Mesh.Bounds : BoneBounds;
	}
}

bool UknightRaidFinishPresentation::Start(AknightMonsterCharacterBase& InMonster, APlayerController& InPlayerController, AknightRaidGameState& InRaidState,
	const FknightRaidFinishSettings& InSettings, bool bFindClearShotAngles, FName SubjectHead)
{
	UWorld* const World = InMonster.GetWorld();
	if (!World || !InSettings.bEnabled || !InPlayerController.GetPawn() || InSettings.Shots.IsEmpty())
	{
		return false;
	}
	Settings = InSettings;
	Monster = &InMonster;
	PlayerController = &InPlayerController;
	RaidState = &InRaidState;
	DeathGameTime = World->GetTimeSeconds();
	bFindClearAngles = bFindClearShotAngles;
	LastGameplayEye = InPlayerController.PlayerCameraManager ? InPlayerController.PlayerCameraManager->GetCameraLocation() : InPlayerController.GetPawn()->GetPawnViewLocation();
	GameplayFOV = InPlayerController.PlayerCameraManager ? InPlayerController.PlayerCameraManager->GetFOVAngle() : 90.f;
	int32 Width = 0, Height = 0;
	InPlayerController.GetViewportSize(Width, Height);
	GameplayAspect = Height > 0 && Width > 0 ? static_cast<float>(Width) / Height : 16.f / 9.f;

	const USkeletalMeshComponent* const Mesh = InMonster.GetMesh();
	const FBoxSphereBounds Bounds = Mesh ? knightRaidFinish::GetBoneBounds(*Mesh) : FBoxSphereBounds(InMonster.GetActorLocation(), FVector(300.f), 300.f);
	BodyRadius = FMath::Clamp(static_cast<float>(FMath::Max3(Bounds.BoxExtent.X, Bounds.BoxExtent.Y, Bounds.BoxExtent.Z)), 300.f, 4000.f);
	BodyHalfHeight = FMath::Max(static_cast<float>(Bounds.BoxExtent.Z), 100.f);
	MonsterYaw = InMonster.GetActorRotation().Yaw;
	Focus = Bounds.Origin;
	const UknightRaidDefinition* Raid = InRaidState.GetRaidDefinition();
	if (SubjectHead.IsNone() && Raid && Raid->Entrance)
		SubjectHead = Raid->Entrance->HeadBone;
	HeadBone = Mesh && !SubjectHead.IsNone() && Mesh->DoesSocketExist(SubjectHead) ? SubjectHead : NAME_None;
	if (!HeadBone.IsNone())
	{
		OrbitOffset = (Mesh->GetSocketLocation(HeadBone) - InMonster.GetActorLocation()).GetClampedToMaxSize(BodyRadius) * .45;
		Focus = InMonster.GetActorLocation() + OrbitOffset;
	}

	// 토벌 연출 중 카메라가 수면·바닥 아래나 경기장 밖으로 이탈하지 않도록 이동 가능 영역(Bounds)을 정의한다.
	const FVector PlayerLoc = InPlayerController.GetPawn()->GetActorLocation();
	const FVector ArenaCenter = (Focus + PlayerLoc) * 0.5f;
	const float MaxHorizontalReach = FMath::Max(BodyRadius * 3.8f, static_cast<float>(FVector::Dist2D(Focus, PlayerLoc)) + 1600.f);
	float MinSafeZ = FMath::Min(PlayerLoc.Z, Focus.Z) - 600.f;
	float WaterSurfaceZ = 0.f;
	if (UknightWaterRippleSubsystem::FindWaterSurface(World, Focus, WaterSurfaceZ)
		|| UknightWaterRippleSubsystem::FindWaterSurface(World, PlayerLoc, WaterSurfaceZ))
	{
		MinSafeZ = WaterSurfaceZ + 75.f;
	}
	const float MaxSafeZ = FMath::Max(Focus.Z, PlayerLoc.Z) + BodyRadius * 2.6f + 1600.f;
	CameraSafeBounds = FBox(
		FVector(ArenaCenter.X - MaxHorizontalReach, ArenaCenter.Y - MaxHorizontalReach, MinSafeZ),
		FVector(ArenaCenter.X + MaxHorizontalReach, ArenaCenter.Y + MaxHorizontalReach, MaxSafeZ));

	// 공중에서 죽으면 떨어지는 시간이 사망 몽타주의 착지보다 길 수 있다.
	ExpectedImpactTime = Settings.ImpactTime;
	if (const UknightMonsterHoverComponent* const Hover = InMonster.GetHoverComponent(); Hover && Hover->IsFallingToGround())
	{
		ExpectedImpactTime = FMath::Max(ExpectedImpactTime, Hover->GetFallDuration());
	}

	// 땅에 닿는 순간 = 슬로모션(배율 × 길이) + 복귀(평균 배율 × 길이) + 원래 속도 NormalSpeedLead.
	const float Return = Settings.ReturnTime;
	const float Lead = Settings.NormalSpeedLead;
	SlowDuration = Settings.SlowTime;
	SlowDilation = (ExpectedImpactTime - Return * 0.5f - Lead) / (SlowDuration + Return * 0.5f);
	if (SlowDilation < Settings.MinSlowDilation)
	{
		// 너무 빨리 쓰러진다: 배율을 지키고 슬로모션을 줄인다.
		SlowDilation = Settings.MinSlowDilation;
		SlowDuration = FMath::Clamp((ExpectedImpactTime - Return * (SlowDilation + 1.f) * 0.5f - Lead) / SlowDilation, 0.5f, Settings.SlowTime);
	}
	SlowDilation = FMath::Min(SlowDilation, Settings.MaxSlowDilation);

	// 막타 히트스톱과 흰 섬광. 카메라 페이드는 게임 시간으로 흐르므로 이어질 슬로모션 배율로 길이를 맞춘다.
	UGameplayStatics::SetGlobalTimeDilation(World, Settings.HitStopDilation);
	bHitStop = true;
	if (APlayerCameraManager* const CameraManager = InPlayerController.PlayerCameraManager; CameraManager && Settings.FlashAlpha > 0.f)
	{
		const float FlashGameTime = Settings.HitStopTime * Settings.HitStopDilation + FMath::Max(Settings.FlashTime - Settings.HitStopTime, 0.f) * SlowDilation;
		CameraManager->StartCameraFade(Settings.FlashAlpha, 0.f, FMath::Max(FlashGameTime, 0.01f), FLinearColor::White, false, false);
	}
	InPlayerController.SetIgnoreMoveInput(true);
	InPlayerController.SetIgnoreLookInput(true);
	bInputIgnored = true;

	bWasFalling = !HasLanded();
	LastWaterSplashTime = -1.0;
	LastPresentationTick = FPlatformTime::Seconds();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::Tick));
	SetStage(EknightRaidFinishStage::Slow);
	UE_LOG(Logknight, Log, TEXT("Finish presentation: %s down, impact expected %.2fs after death, slow x%.2f for %.1fs, body radius %.0f."),
		*InMonster.GetName(), ExpectedImpactTime, SlowDilation, SlowDuration, BodyRadius);
	return true;
}

void UknightRaidFinishPresentation::SetStage(EknightRaidFinishStage NewStage)
{
	Stage = NewStage;
	StageTime = 0.f;
	if (AknightRaidGameState* const State = RaidState.Get())
	{
		State->SetFinishStage(NewStage);
	}
	UE_LOG(Logknight, Log, TEXT("Finish presentation: stage %s."), *UEnum::GetValueAsString(NewStage));
}

bool UknightRaidFinishPresentation::Tick(float /*TickerDelta*/)
{
	UWorld* const World = GetWorld() ? GetWorld() : (Monster.IsValid() ? Monster->GetWorld() : nullptr);
	if (!World || !PlayerController.IsValid())
	{
		Stop();
		return false;
	}
	// The core tick's delta can include loading before this presentation was registered.
	const double Now = FPlatformTime::Seconds();
	const float Elapsed = static_cast<float>(Now - LastPresentationTick);
	LastPresentationTick = Now;
	if (World->IsPaused())
	{
		return true;
	}
	StageTime += Elapsed;
	const float SinceDeath = static_cast<float>(World->GetTimeSeconds() - DeathGameTime);
	// 공중에서 떨어진 몸이 물에 닿는 순간. 쿵(사망 몽타주의 쓰러짐)은 따로 BeginImpact에서 낸다.
	if (bWasFalling && HasLanded())
	{
		bWasFalling = false;
		SplashOnWater(Settings.FallWaterSplashScale);
	}

	switch (Stage)
	{
	case EknightRaidFinishStage::Slow:
		if (bHitStop && StageTime >= Settings.HitStopTime)
		{
			bHitStop = false;
			// Start the shot clock when the camera actually takes over, even after a hitch.
			StageTime = Settings.HitStopTime;
			BeginSlow();
			LastPresentationTick = FPlatformTime::Seconds();
			break;
		}
		if (!bHitStop)
		{
			UpdateShot();
			if (StageTime >= Settings.HitStopTime + SlowDuration)
			{
				BeginReturn();
			}
		}
		break;
	case EknightRaidFinishStage::Return:
	{
		const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Min(StageTime / Settings.ReturnTime, 1.f));
		if (Camera && Settings.LetterboxAspectRatio > 0.f)
		{
			UCineCameraComponent* Lens = Camera->GetCineCameraComponent();
			Lens->Filmback.SensorHeight = Lens->Filmback.SensorWidth / FMath::Lerp(Settings.LetterboxAspectRatio, GameplayAspect, Alpha);
		}
		UGameplayStatics::SetGlobalTimeDilation(World, FMath::Lerp(SlowDilation, 1.f, Alpha));
		if (Alpha >= 1.f && ((SinceDeath >= ExpectedImpactTime && HasLanded()) || SinceDeath >= ExpectedImpactTime + knightRaidFinish::ImpactTimeout))
		{
			BeginImpact();
		}
		break;
	}
	case EknightRaidFinishStage::Impact:
		if (StageTime >= Settings.SettleTime)
		{
			SetStage(EknightRaidFinishStage::Banner);
		}
		break;
	case EknightRaidFinishStage::Banner:
		if (StageTime >= Settings.BannerTime + Settings.LingerTime)
		{
			SetStage(EknightRaidFinishStage::Done);
			Stop();
			if (OnDone)
			{
				OnDone();
			}
			return false;
		}
		break;
	default:
		break;
	}
	return true;
}

void UknightRaidFinishPresentation::BeginSlow()
{
	APlayerController* const PC = PlayerController.Get();
	UWorld* const World = PC ? PC->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	UGameplayStatics::SetGlobalTimeDilation(World, SlowDilation);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	Camera = World->SpawnActor<ACineCameraActor>(Focus, FRotator::ZeroRotator, Params);
	if (Camera)
	{
		const float InitialFOV = Settings.Shots.IsEmpty() ? 55.f : Settings.Shots[0].FieldOfView;
		const bool bUseLetterbox = Settings.LetterboxAspectRatio > 0.f;
		knightCinematicCamera::ConfigureCineCamera(Camera, InitialFOV, 5.6f, bUseLetterbox);
		UCineCameraComponent* const View = Camera->GetCineCameraComponent();
		const float SavedShutter = View->PostProcessSettings.CameraShutterSpeed;
		const bool bSavedShutter = View->PostProcessSettings.bOverride_CameraShutterSpeed;
		View->PostProcessSettings = Settings.SlowPostProcess;
		View->PostProcessBlendWeight = 1.f;
		// SlowPostProcess 복사 시 조리개 보정 셔터 스피드가 덮어씌워지지 않도록 유지한다.
		if (bSavedShutter && !View->PostProcessSettings.bOverride_CameraShutterSpeed)
		{
			View->PostProcessSettings.bOverride_CameraShutterSpeed = true;
			View->PostProcessSettings.CameraShutterSpeed = SavedShutter;
		}
		// 기존 SlowPostProcess에 지정되지 않은 필름 블러·조리개·비네트 항목만 시네 카메라 룩으로 보강한다.
		View->PostProcessSettings.bOverride_DepthOfFieldFstop = true;
		View->PostProcessSettings.DepthOfFieldFstop = View->CurrentAperture;
		const UknightGameUserSettings* const Graphics = UknightGameUserSettings::Get();
		const bool bAllowMotionBlur = !Graphics || Graphics->IsMotionBlurEnabled();
		if (!bAllowMotionBlur)
		{
			View->PostProcessSettings.bOverride_MotionBlurAmount = true;
			View->PostProcessSettings.MotionBlurAmount = 0.f;
		}
		else if (!View->PostProcessSettings.bOverride_MotionBlurAmount)
		{
			View->PostProcessSettings.bOverride_MotionBlurAmount = true;
			View->PostProcessSettings.MotionBlurAmount = 0.08f;
		}
		if (!View->PostProcessSettings.bOverride_VignetteIntensity)
		{
			View->PostProcessSettings.bOverride_VignetteIntensity = true;
			View->PostProcessSettings.VignetteIntensity = 0.42f;
		}
		ShotIndex = INDEX_NONE;
		UpdateShot();
		PC->SetViewTargetWithBlend(Camera, 0.f);
	}
	PushSlowSound();
}

void UknightRaidFinishPresentation::UpdateShot()
{
	const AknightMonsterCharacterBase* const Target = Monster.Get();
	if (!Camera || !Target || Settings.Shots.IsEmpty())
	{
		return;
	}
	const float SlowTime = FMath::Max(StageTime - Settings.HitStopTime, 0.f);
	const float ShotLength = FMath::Max(SlowDuration / Settings.Shots.Num(), 0.01f);
	const int32 Index = FMath::Min(FMath::FloorToInt32(SlowTime / ShotLength), Settings.Shots.Num() - 1);
	const float Alpha = FMath::Clamp((SlowTime - Index * ShotLength) / ShotLength, 0.f, 1.f);
	const FknightRaidFinishShot& Shot = Settings.Shots[Index];

	// 컷이 바뀌면 바라보는 점을 바로 옮기고, 컷 안에서는 떨어지는 몸을 부드럽게 따라간다.
	const FVector Orbit = HeadBone.IsNone() ? GetBodyCenter() : Target->GetActorLocation() + OrbitOffset;
	FVector Wanted = Orbit + FVector::UpVector * Shot.FocusHeight * BodyHalfHeight;
	if (!HeadBone.IsNone() && Target->GetMesh())
	{
		// The wings and tail can swing across the entire shot during the death montage.
		// Track the authored face in the detail cut, then the space between face and torso.
		Wanted = FMath::Lerp(Wanted, Target->GetMesh()->GetSocketLocation(HeadBone), Index == 0 ? .92 : .50);
	}
	const float RealDelta = FMath::Max(FApp::GetDeltaTime(), 0.f);
	const bool bNewShot = Index != ShotIndex;
	Focus = bNewShot ? Wanted : FMath::VInterpTo(Focus, Wanted, RealDelta, 6.f);
	ShotIndex = Index;

	UWorld* const World = Target->GetWorld();
	const APawn* const Player = PlayerController.IsValid() ? PlayerController->GetPawn() : nullptr;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightFinishCamera), bFindClearAngles, Target);
	Params.AddIgnoredActor(Player);
	const TArray<const AActor*> IgnoredForFloor = { Target, Player, Camera.Get() };
	auto ClearEye = [&](float Offset, float ShotAlpha)
	{
		const float Distance = BodyRadius * Shot.Distance * (1.f - Shot.DriftIn * ShotAlpha);
		const FVector Direction = FRotator(Shot.Pitch, MonsterYaw + Shot.Yaw + Shot.DriftYaw * ShotAlpha + Offset, 0.f).Vector();
		const FVector RawEye = (HeadBone.IsNone() ? Focus : Orbit) + Direction * Distance;
		const FVector SafeEye = knightCinematicCamera::ClampToSafeSpace(World, Focus, RawEye, IgnoredForFloor, 75.f, 45.f, &CameraSafeBounds);
		FHitResult Hit;
		FVector Resolved = World && World->SweepSingleByChannel(Hit, Focus, SafeEye, FQuat::Identity, ECC_Camera,
			FCollisionShape::MakeSphere(20.f), Params) ? Hit.Location : SafeEye;
		return knightCinematicCamera::ClampToSafeSpace(World, Focus, Resolved, IgnoredForFloor, 75.f, 45.f, &CameraSafeBounds);
	};
	if (bFindClearAngles && bNewShot)
	{
		// Keep the cut wide enough to see the fall when the authored angle runs into a tunnel wall.
		// Choose once per cut so moving bones and wall edges cannot flip the camera mid-shot.
		const FVector Head = !HeadBone.IsNone() && Target->GetMesh() ? Target->GetMesh()->GetSocketLocation(HeadBone) : Focus;
		const FVector Chest = (Head + Target->GetActorLocation()) * .5;
		// Leave room around the subject for the falling pose. A camera outside a pipe
		// can still lose the face behind it halfway through the orbit.
		const auto SubjectMargin = FCollisionShape::MakeSphere(35.f);
		float BestScore = -TNumericLimits<float>::Max();
		for (int32 I = 0; I < 16; ++I)
		{
			const float Offset = FRotator::NormalizeAxis(I * 22.5f);
			float WorstView = TNumericLimits<float>::Max();
			for (float Sample : {Alpha, (Alpha + 1.f) * .5f, 1.f})
			{
				const FVector Eye = ClearEye(Offset, Sample);
				const float Distance = BodyRadius * Shot.Distance * (1.f - Shot.DriftIn * Sample);
				float Score = FVector::Distance(Focus, Eye) / FMath::Max(1.f, Distance);
				if (World->SweepTestByChannel(Eye, Head, FQuat::Identity, ECC_Visibility, SubjectMargin, Params))
					Score -= 3.f;
				if (World->SweepTestByChannel(Eye, Chest, FQuat::Identity, ECC_Visibility, SubjectMargin, Params))
					Score -= 2.f;
				if (Player && FMath::PointDistToSegment(Player->GetPawnViewLocation(), Focus, Eye) < Player->GetSimpleCollisionRadius() + 35.f)
					Score -= .25f;
				WorstView = FMath::Min(WorstView, Score);
			}
			const float Score = WorstView - FMath::Abs(Offset) / 1800.f;
			if (Score > BestScore)
			{
				BestScore = Score;
				ClearYawOffset = Offset;
			}
			if (I == 0 && WorstView >= .96f)
				break;
		}
	}
	FVector Location = ClearEye(ClearYawOffset, Alpha);
	// If the corpse is wedged under level geometry, the player's last actual camera is a known playable viewpoint.
	if (bFindClearAngles && FVector::DistSquared(Focus, Location) < FMath::Square(BodyRadius * .9f))
	{
		Location = knightCinematicCamera::ClampToSafeSpace(World, Focus, LastGameplayEye, IgnoredForFloor, 75.f, 45.f, &CameraSafeBounds);
	}
	if (bFindClearAngles && bNewShot)
		UE_LOG(Logknight, Verbose, TEXT("Finish presentation: shot %d, yaw offset %.1f, camera %.0f cm from target."), Index + 1, ClearYawOffset, FVector::Distance(Focus, Location));
	UCineCameraComponent* const CineView = Camera->GetCineCameraComponent();
	const float Entry = FMath::SmoothStep(0.f, FMath::Min(.35f, ShotLength), SlowTime);
	const float Aspect = Settings.LetterboxAspectRatio > 0.f
		? FMath::Lerp(GameplayAspect, Settings.LetterboxAspectRatio, Entry) : GameplayAspect;
	CineView->Filmback.SensorHeight = CineView->Filmback.SensorWidth / Aspect;
	FVector Aim = Focus;
	float ShotFOV = Shot.FieldOfView;
	if (Index > 0)
	{
		// Include the fall vertically inside the actual gate, even if collision shortened the dolly.
		const double DistanceToBody = FVector::Dist(Location, Focus);
		double HalfHeight = BodyHalfHeight * .85;
		if (Player && Index == Settings.Shots.Num() - 1)
		{
			const FVector PlayerChest = (Player->GetActorLocation() + Player->GetPawnViewLocation()) * .5;
			const FVector ToPlayer = PlayerChest - Focus;
			// The wide shot shares the frame with a nearby fighter. Keep a distant fighter off camera.
			const double Weight = .42 * (1. - FMath::SmoothStep<double>(BodyRadius, BodyRadius * 2.5, ToPlayer.Size()));
			Aim += ToPlayer * Weight;
			HalfHeight += FMath::Abs(ToPlayer.Z) * Weight;
		}
		const float FitFOV = FMath::RadiansToDegrees(2. * FMath::Atan2(Aspect * HalfHeight, FMath::Max(1., DistanceToBody)));
		ShotFOV = FMath::Max(ShotFOV, FMath::Min(FitFOV, 80.f));
	}
	Camera->SetActorLocationAndRotation(Location, (Aim - Location).Rotation());
	knightCinematicCamera::SetCinematicFOV(CineView, FMath::Lerp(GameplayFOV, ShotFOV, Entry));
	CineView->FocusSettings.FocusMethod = Index == 0 ? ECameraFocusMethod::Manual : ECameraFocusMethod::Disable;
	if (Index == 0) knightCinematicCamera::UpdateManualFocus(CineView, Location, Focus);
	if (bNewShot)
	{
		Camera->GetCameraComponent()->NotifyCameraCut();
		if (PlayerController.IsValid() && PlayerController->PlayerCameraManager)
			PlayerController->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
}

void UknightRaidFinishPresentation::BeginReturn()
{
	SetStage(EknightRaidFinishStage::Return);
	PopSlowSound();
	APlayerController* const PC = PlayerController.Get();
	APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !Pawn)
	{
		return;
	}
	// 돌아온 시점이 몬스터를 보게: 플레이어 카메라는 컨트롤 회전을 따른다.
	const FVector ToMonster = GetBodyCenter() - Pawn->GetActorLocation();
	FRotator Facing = ToMonster.Rotation();
	Facing.Pitch = FMath::Clamp(Facing.Pitch, -20.f, 10.f);
	Facing.Roll = 0.f;
	PC->SetControlRotation(Facing);
	// 블렌드는 게임 시간으로 흐른다. 복귀 동안 배율의 평균만큼 짧게 준다.
	const float BlendGameTime = Settings.ReturnTime * (SlowDilation + 1.f) * 0.5f;
	PC->SetViewTargetWithBlend(Pawn, BlendGameTime, VTBlend_EaseInOut, 2.f);
}

void UknightRaidFinishPresentation::BeginImpact()
{
	SetStage(EknightRaidFinishStage::Impact);
	UWorld* const World = PlayerController.IsValid() ? PlayerController->GetWorld() : nullptr;
	if (World)
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.f);
	}
	if (AknightPlayerCameraManager* const CameraManager = PlayerController.IsValid() ? Cast<AknightPlayerCameraManager>(PlayerController->PlayerCameraManager) : nullptr)
	{
		CameraManager->PlayHeavyImpactShake(Settings.ImpactShake);
	}
	if (const AknightMonsterCharacterBase* const Target = Monster.Get(); Target && World)
	{
		const UCapsuleComponent* const Capsule = Target->GetCapsuleComponent();
		const FVector Feet = Target->GetActorLocation() - FVector(0.f, 0.f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
		const FVector Ground(GetBodyCenter().X, GetBodyCenter().Y, Feet.Z);
		SplashOnWater(Settings.ImpactWaterSplashScale);
		if (UNiagaraSystem* const Effect = Settings.ImpactEffect.LoadSynchronous())
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Ground, FRotator::ZeroRotator, FVector(Settings.ImpactEffectScale), true, true,
				ENCPoolMethod::AutoRelease);
		}
		if (USoundBase* const Sound = Settings.ImpactSound.LoadSynchronous())
		{
			UGameplayStatics::PlaySoundAtLocation(World, Sound, Ground);
		}
	}
	RestoreInput();
	if (OnImpact)
	{
		OnImpact();
	}
}

void UknightRaidFinishPresentation::SplashOnWater(float Scale)
{
	const AknightMonsterCharacterBase* const Target = Monster.Get();
	UWorld* const World = Target ? Target->GetWorld() : nullptr;
	UNiagaraSystem* const Splash = Scale > 0.f ? Settings.WaterSplash.LoadSynchronous() : nullptr;
	// 떨어져 닿자마자 쿵이 오면 같은 물보라가 겹친다.
	if (!World || !Splash || (LastWaterSplashTime >= 0.0 && World->GetRealTimeSeconds() - LastWaterSplashTime < 0.5))
	{
		return;
	}
	const FVector Center = GetBodyCenter();
	float SurfaceZ = 0.f;
	const UCapsuleComponent* const Capsule = Target->GetCapsuleComponent();
	const float FeetZ = Target->GetActorLocation().Z - (Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
	// 수면이 발보다 한참 아래면(물 위 다리, 높은 지형) 물에 쓰러진 게 아니다.
	if (!UknightWaterRippleSubsystem::FindWaterSurface(World, Center, SurfaceZ) || FeetZ > SurfaceZ + 100.f)
	{
		return;
	}
	const FVector Location(Center.X, Center.Y, SurfaceZ);
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Splash, Location, FRotator::ZeroRotator, FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
	if (UNiagaraSystem* const Fall = Settings.WaterSplashFall.LoadSynchronous())
	{
		// 솟구친 물이 쏟아지는 때. 슬로모션이면 같이 늦어지게 게임 시간 타이머로 건다.
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(World, [World, Fall, Location, Scale]
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Fall, Location, FRotator::ZeroRotator, FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
		}), FMath::Max(Settings.WaterSplashFallDelay, 0.01f), false);
	}
	if (UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>(); Ripples && Settings.WaterRippleDepth > 0.f)
	{
		Ripples->AddImpulse(Location, Settings.WaterRippleRadius * Scale, Settings.WaterRippleDepth);
	}
	LastWaterSplashTime = World->GetRealTimeSeconds();
	UE_LOG(Logknight, Log, TEXT("Finish presentation: %s water splash x%.2f (stage %s)."), *Target->GetName(), Scale, *UEnum::GetValueAsString(Stage));
}

FVector UknightRaidFinishPresentation::GetBodyCenter() const
{
	const AknightMonsterCharacterBase* const Target = Monster.Get();
	const USkeletalMeshComponent* const Mesh = Target ? Target->GetMesh() : nullptr;
	return Mesh ? FVector(knightRaidFinish::GetBoneBounds(*Mesh).Origin) : (Target ? Target->GetActorLocation() : Focus);
}

bool UknightRaidFinishPresentation::HasLanded() const
{
	const AknightMonsterCharacterBase* const Target = Monster.Get();
	if (!Target)
	{
		return true;
	}
	const UknightMonsterHoverComponent* const Hover = Target->GetHoverComponent();
	return !Target->IsFallingToDeath() && !(Hover && Hover->IsFallingToGround());
}

void UknightRaidFinishPresentation::PushSlowSound()
{
	USoundClass* const SFX = LoadObject<USoundClass>(nullptr, knightRaidFinish::SFXClassPath);
	if (!SFX || bSoundPushed)
	{
		return;
	}
	if (!SlowSoundMix)
	{
		SlowSoundMix = NewObject<USoundMix>(this, TEXT("FinishSlowMix"));
		SlowSoundMix->FadeInTime = 0.f;
		SlowSoundMix->FadeOutTime = 0.3f;
	}
	UGameplayStatics::SetSoundMixClassOverride(this, SlowSoundMix, SFX, Settings.SlowSFXVolume, Settings.SlowSFXPitch, 0.15f, true);
	UGameplayStatics::PushSoundMixModifier(this, SlowSoundMix);
	bSoundPushed = true;
}

void UknightRaidFinishPresentation::PopSlowSound()
{
	if (bSoundPushed && SlowSoundMix)
	{
		UGameplayStatics::PopSoundMixModifier(this, SlowSoundMix);
	}
	bSoundPushed = false;
}

void UknightRaidFinishPresentation::RestoreInput()
{
	if (bInputIgnored && PlayerController.IsValid())
	{
		PlayerController->SetIgnoreMoveInput(false);
		PlayerController->SetIgnoreLookInput(false);
	}
	bInputIgnored = false;
}

void UknightRaidFinishPresentation::Stop()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	APlayerController* const PC = PlayerController.Get();
	if (UWorld* const World = PC ? PC->GetWorld() : nullptr)
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.f);
	}
	if (PC && Camera && PC->GetViewTarget() == Camera && PC->GetPawn())
	{
		PC->SetViewTarget(PC->GetPawn());
	}
	PopSlowSound();
	RestoreInput();
	if (Camera)
	{
		Camera->Destroy();
		Camera = nullptr;
	}
}
