#include "Raid/knightRaidFinishPresentation.h"

#include "Camera/knightCinematicCameraUtils.h"
#include "Camera/knightPlayerCameraManager.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Raid/knightRaidGameState.h"
#include "Raid/knightRaidIntroDefinition.h"
#include "Rendering/DrawElements.h"
#include "Settings/knightGameUserSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/SLeafWidget.h"
#include "knight.h"

namespace knightRaidFinish
{
	/** 슬로모션 동안 늘어뜨리는 효과음 클래스(하위 클래스 포함). */
	const TCHAR* const SFXClassPath = TEXT("/Game/Knight/Audio/Settings/SC_Knight_SFX.SC_Knight_SFX");

	/** 몸이 땅에 닿을 것으로 본 시간보다 이만큼(게임 초) 지나도 착지를 못 보면 그냥 쿵을 낸다. */
	constexpr float ImpactTimeout = 3.f;

	/**
	 * 레터박스 바를 넣는 플레이어 화면 ZOrder. HUD 레이아웃(UknightUISubsystem, 1000)보다 아래라서
	 * 연출 중에도 보이는 목표 패널·대화창 글자가 바에 잘리지 않고 바 위에 그려진다.
	 */
	constexpr int32 LetterboxZOrder = 900;

	/**
	 * 카메라 ConstrainedAspectRatio를 매 프레임 리사이즈하면 TSR/Lumen/HZB/VSM 렌더타겟이
	 * 매 프레임 재할당·히스토리 무효화되어 프레임이 급락한다.
	 * 대신 뷰포트 해상도는 고정한 채 경량 Slate Leaf 위젯으로 상하 레터박스 바만 그린다.
	 * 바는 플레이어 화면 레이어(LetterboxZOrder)에 넣는다. 뷰포트 오버레이에 넣으면 HUD 위를 덮어 글자를 반쯤 가린다.
	 */
	class SFinishLetterboxOverlay final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFinishLetterboxOverlay) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			SetVisibility(EVisibility::HitTestInvisible);
		}

		void SetBarFraction(float InFraction)
		{
			BarFraction = FMath::Clamp(InFraction, 0.f, 0.45f);
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D::ZeroVector;
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			if (BarFraction <= KINDA_SMALL_NUMBER)
			{
				return LayerId;
			}
			const FVector2D Size = AllottedGeometry.GetLocalSize();
			const float BarHeight = FMath::RoundToFloat(Size.Y * BarFraction);
			if (BarHeight < 1.f || Size.X < 1.f)
			{
				return LayerId;
			}
			const FSlateBrush* const SolidBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
			const FLinearColor Black(0.f, 0.f, 0.f, 1.f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(Size.X, BarHeight), FSlateLayoutTransform(FVector2f::ZeroVector)),
				SolidBrush, ESlateDrawEffect::None, Black);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(Size.X, BarHeight), FSlateLayoutTransform(FVector2f(0.f, Size.Y - BarHeight))),
				SolidBrush, ESlateDrawEffect::None, Black);
			return LayerId;
		}

	private:
		float BarFraction = 0.f;
	};

	struct FFinishPresentationRuntime
	{
		TSharedPtr<FStreamableHandle> PreloadHandle;
		TSharedPtr<SFinishLetterboxOverlay> LetterboxWidget;
		TWeakObjectPtr<UGameViewportClient> LetterboxViewport;
		TWeakObjectPtr<ULocalPlayer> LetterboxPlayer;
		bool bUseBoneBoundsFallback = false;
		uint64 CachedBodyCenterFrame = MAX_uint64;
		FVector CachedBodyCenter = FVector::ZeroVector;
	};

	TMap<TWeakObjectPtr<const UknightRaidFinishPresentation>, FFinishPresentationRuntime> GPresentationRuntimes;

	void DetachLetterbox(FFinishPresentationRuntime& Runtime)
	{
		ULocalPlayer* const Player = Runtime.LetterboxPlayer.Get();
		if (Runtime.LetterboxWidget.IsValid() && Runtime.LetterboxViewport.IsValid() && Player)
		{
			Runtime.LetterboxViewport->RemoveViewportWidgetForPlayer(Player, Runtime.LetterboxWidget.ToSharedRef());
		}
		Runtime.LetterboxWidget.Reset();
		Runtime.LetterboxViewport.Reset();
		Runtime.LetterboxPlayer.Reset();
	}

	void CleanupStaleRuntimes()
	{
		for (auto It = GPresentationRuntimes.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				DetachLetterbox(It.Value());
				if (It.Value().PreloadHandle.IsValid())
				{
					It.Value().PreloadHandle->ReleaseHandle();
				}
				It.RemoveCurrent();
			}
		}
	}

	void UpdateLetterboxOverlay(const UknightRaidFinishPresentation* Owner, float CurrentAspect, float GameplayAspect)
	{
		if (FFinishPresentationRuntime* const Runtime = GPresentationRuntimes.Find(Owner);
			Runtime && Runtime->LetterboxWidget.IsValid())
		{
			const float Fraction = (CurrentAspect > GameplayAspect + 0.001f && CurrentAspect > 0.01f)
				? 0.5f * (1.f - (GameplayAspect / CurrentAspect))
				: 0.f;
			Runtime->LetterboxWidget->SetBarFraction(Fraction);
		}
	}

	void RemoveLetterboxOverlay(const UknightRaidFinishPresentation* Owner)
	{
		if (FFinishPresentationRuntime* const Runtime = GPresentationRuntimes.Find(Owner))
		{
			DetachLetterbox(*Runtime);
		}
	}

	/**
	 * 카메라가 비출 몸의 범위. 보통은 메시 Bounds를 쓰고, Bounds가 뼈로 잰 범위보다 훨씬 크면(피직스 에셋 바디 때문에
	 * 흑관은 반경 175m, 뼈는 10m 안) 뼈 범위를 쓴다. 정상인 몬스터(잔열·잔향)의 카메라 거리는 그대로 둔다.
	 */
	FBoxSphereBounds GetBoneBounds(const USkeletalMeshComponent& Mesh, bool* bOutUsedBoneBounds = nullptr)
	{
		const TArray<FTransform>& Transforms = Mesh.GetComponentSpaceTransforms();
		if (Transforms.IsEmpty())
		{
			if (bOutUsedBoneBounds)
			{
				*bOutUsedBoneBounds = false;
			}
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
		const bool bOversized = Mesh.Bounds.SphereRadius > BoneBounds.SphereRadius * 2.f;
		if (bOutUsedBoneBounds)
		{
			*bOutUsedBoneBounds = bOversized;
		}
		return bOversized ? BoneBounds : Mesh.Bounds;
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
	bool bUsedBoneBounds = false;
	const FBoxSphereBounds Bounds = Mesh ? knightRaidFinish::GetBoneBounds(*Mesh, &bUsedBoneBounds) : FBoxSphereBounds(InMonster.GetActorLocation(), FVector(300.f), 300.f);
	knightRaidFinish::CleanupStaleRuntimes();
	knightRaidFinish::FFinishPresentationRuntime& Runtime = knightRaidFinish::GPresentationRuntimes.FindOrAdd(this);
	Runtime.bUseBoneBoundsFallback = bUsedBoneBounds;
	Runtime.CachedBodyCenterFrame = MAX_uint64;
	// 착지 순간 LoadSynchronous 히치를 없애기 위해 슬로모션(4.5~6초) 동안 이펙트·사운드 에셋을 비동기 프리로드한다.
	TArray<FSoftObjectPath> PreloadPaths;
	if (!Settings.ImpactEffect.IsNull()) PreloadPaths.Add(Settings.ImpactEffect.ToSoftObjectPath());
	if (!Settings.ImpactSound.IsNull()) PreloadPaths.Add(Settings.ImpactSound.ToSoftObjectPath());
	if (!Settings.WaterSplash.IsNull()) PreloadPaths.Add(Settings.WaterSplash.ToSoftObjectPath());
	if (!Settings.WaterSplashFall.IsNull()) PreloadPaths.Add(Settings.WaterSplashFall.ToSoftObjectPath());
	PreloadPaths.Add(FSoftObjectPath(knightRaidFinish::SFXClassPath));
	if (!PreloadPaths.IsEmpty())
	{
		Runtime.PreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(PreloadPaths);
	}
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
		if (Settings.LetterboxAspectRatio > 0.f)
		{
			const float CurrentAspect = FMath::Lerp(Settings.LetterboxAspectRatio, GameplayAspect, Alpha);
			knightRaidFinish::UpdateLetterboxOverlay(this, CurrentAspect, GameplayAspect);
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
		// 뷰포트 리사이즈(TSR/Lumen/VSM 재할당)를 피하기 위해 bConstrainAspectRatio는 끄고 Slate 레터박스 오버레이로 그린다.
		knightCinematicCamera::ConfigureCineCamera(Camera, InitialFOV, 6.3f, false);
		UCineCameraComponent* const View = Camera->GetCineCameraComponent();
		View->LensSettings.DiaphragmBladeCount = 5;
		if (bUseLetterbox)
		{
			UGameViewportClient* const Viewport = World->GetGameViewport();
			ULocalPlayer* const LocalPlayer = PC->GetLocalPlayer();
			if (Viewport && LocalPlayer)
			{
				knightRaidFinish::FFinishPresentationRuntime& Runtime = knightRaidFinish::GPresentationRuntimes.FindOrAdd(this);
				knightRaidFinish::RemoveLetterboxOverlay(this);
				Runtime.LetterboxWidget = SNew(knightRaidFinish::SFinishLetterboxOverlay);
				Runtime.LetterboxViewport = Viewport;
				Runtime.LetterboxPlayer = LocalPlayer;
				Viewport->AddViewportWidgetForPlayer(LocalPlayer, Runtime.LetterboxWidget.ToSharedRef(), knightRaidFinish::LetterboxZOrder);
			}
		}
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
	// 단순 콜리전 사용으로 컷 전환 시 복잡 삼각형 메시 스윕 부하를 제거한다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightFinishCamera), false, Target);
	Params.AddIgnoredActor(Player);
	const TArray<const AActor*> IgnoredForFloor = { Target, Player, Camera.Get() };
	auto ClearEye = [&](float Offset, float ShotAlpha)
	{
		const float Distance = BodyRadius * Shot.Distance * (1.f - Shot.DriftIn * ShotAlpha);
		const FVector Direction = FRotator(Shot.Pitch, MonsterYaw + Shot.Yaw + Shot.DriftYaw * ShotAlpha + Offset, 0.f).Vector();
		const FVector RawEye = (HeadBone.IsNone() ? Focus : Orbit) + Direction * Distance;
		const FVector SafeEye = knightCinematicCamera::ClampToSafeSpace(World, Focus, RawEye, IgnoredForFloor, 75.f, 45.f, &CameraSafeBounds);
		FHitResult Hit;
		if (World && World->SweepSingleByChannel(Hit, Focus, SafeEye, FQuat::Identity, ECC_Camera,
			FCollisionShape::MakeSphere(20.f), Params))
		{
			return knightCinematicCamera::ClampToSafeSpace(World, Focus, Hit.Location, IgnoredForFloor, 75.f, 45.f, &CameraSafeBounds);
		}
		return SafeEye;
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
	if (Settings.LetterboxAspectRatio > 0.f)
	{
		knightRaidFinish::UpdateLetterboxOverlay(this, Aspect, GameplayAspect);
	}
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
	// Shot 0 진입은 BeginSlow의 SetViewTargetWithBlend(Camera, 0.f)가 이미 컷 전환을 처리하므로 중복 플러시를 피한다.
	if (bNewShot && Index > 0)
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
	// 와이드 샷(20~35m)에서 플레이어까지 고속 블렌드(50m/s+)하면 VSM 그림자 페이지·가시성 컬링·Lumen 캐시가
	// 매 프레임 무효화되어 프레임이 급락한다. 근거리(6m 이하)만 블렌드하고 원거리는 컷 전환으로 깔끔히 복귀한다.
	const bool bShortBlend = Camera && FVector::DistSquared(Camera->GetActorLocation(), Pawn->GetPawnViewLocation()) <= FMath::Square(600.f);
	if (bShortBlend)
	{
		const float BlendGameTime = Settings.ReturnTime * (SlowDilation + 1.f) * 0.5f;
		PC->SetViewTargetWithBlend(Pawn, BlendGameTime, VTBlend_EaseInOut, 2.f);
	}
	else
	{
		PC->SetViewTarget(Pawn);
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
}

void UknightRaidFinishPresentation::BeginImpact()
{
	SetStage(EknightRaidFinishStage::Impact);
	knightRaidFinish::RemoveLetterboxOverlay(this);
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
		UNiagaraSystem* const Effect = Settings.ImpactEffect.Get() ? Settings.ImpactEffect.Get() : Settings.ImpactEffect.LoadSynchronous();
		if (Effect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Ground, FRotator::ZeroRotator, FVector(Settings.ImpactEffectScale), true, true,
				ENCPoolMethod::AutoRelease);
		}
		USoundBase* const Sound = Settings.ImpactSound.Get() ? Settings.ImpactSound.Get() : Settings.ImpactSound.LoadSynchronous();
		if (Sound)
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
	UNiagaraSystem* const Splash = Scale > 0.f
		? (Settings.WaterSplash.Get() ? Settings.WaterSplash.Get() : Settings.WaterSplash.LoadSynchronous())
		: nullptr;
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
	UNiagaraSystem* const Fall = Settings.WaterSplashFall.Get() ? Settings.WaterSplashFall.Get() : Settings.WaterSplashFall.LoadSynchronous();
	if (Fall)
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
	if (!Mesh)
	{
		return Target ? Target->GetActorLocation() : Focus;
	}
	knightRaidFinish::FFinishPresentationRuntime* const Runtime = knightRaidFinish::GPresentationRuntimes.Find(this);
	if (Runtime)
	{
		if (Runtime->CachedBodyCenterFrame == GFrameCounter)
		{
			return Runtime->CachedBodyCenter;
		}
		const FVector Center = Runtime->bUseBoneBoundsFallback
			? FVector(knightRaidFinish::GetBoneBounds(*Mesh).Origin)
			: FVector(Mesh->Bounds.Origin);
		Runtime->CachedBodyCenterFrame = GFrameCounter;
		Runtime->CachedBodyCenter = Center;
		return Center;
	}
	return FVector(knightRaidFinish::GetBoneBounds(*Mesh).Origin);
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
	USoundClass* SFX = FindObject<USoundClass>(nullptr, knightRaidFinish::SFXClassPath);
	if (!SFX)
	{
		SFX = LoadObject<USoundClass>(nullptr, knightRaidFinish::SFXClassPath);
	}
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
	knightRaidFinish::RemoveLetterboxOverlay(this);
	if (knightRaidFinish::FFinishPresentationRuntime* const Runtime = knightRaidFinish::GPresentationRuntimes.Find(this))
	{
		if (Runtime->PreloadHandle.IsValid())
		{
			Runtime->PreloadHandle->ReleaseHandle();
		}
		knightRaidFinish::GPresentationRuntimes.Remove(this);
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
