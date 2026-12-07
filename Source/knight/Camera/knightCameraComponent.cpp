#include "Camera/knightCameraComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Camera/knightCameraFadeHandler.h"
#include "Camera/knightCameraMode.h"
#include "Camera/knightCameraOcclusionHandler.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Combat/knightTargetLockComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/TargetableInterface.h"
#include "knight.h"

namespace
{
	// Cap 아래 Knee 폭부터 점점 덜 올라가다 Cap에 닿지 않고 다가간다(값과 기울기가 모두 이어짐).
	float SoftCap(float Value, float Cap, float Knee)
	{
		if (Knee <= KINDA_SMALL_NUMBER)
		{
			return FMath::Min(Value, Cap);
		}
		const float KneeStart = Cap - Knee;
		return Value <= KneeStart ? Value : Cap - Knee * FMath::Exp(-(Value - KneeStart) / Knee);
	}

	// 보스 하단 구도 값 화면 표시(조절용). 배 높이·방향·시점 배율과 실제로 더 올려다본 각도를 보여 준다.
	TAutoConsoleVariable<int32> CVarDebugUnderBoss(TEXT("knight.Camera.DebugUnderBoss"), 0,
		TEXT("1 = 보스 하단 구도 값(몸 아래 정도, 배 높이, 방향·배 높이·시점 배율, 더 올려다본 각도)을 화면에 표시, 0 = 끔."),
		ECVF_Cheat);

	// 보스 가림 구도 켜고 끄기(PIE·패키지에서 비교용). BP의 bBossCoverFraming과 둘 다 켜져야 동작한다.
	// 기본은 끔: 가림 판정이 몬스터 피격 바디(물리 에셋)를 쓰는데 흑관 날개 막에는 바디가 없어, 날개가 나이트를 다 가려도
	// 표본 선이 하나도 막히지 않았다. 그 경우는 가려진 나이트 실루엣이 맡고, 이것은 다리·몸통 가림에서 체감을 본 뒤 켠다.
	TAutoConsoleVariable<int32> CVarBossCoverFraming(TEXT("knight.Camera.BossCoverFraming"), 0,
		TEXT("1 = 거대 몬스터 몸이 나이트를 가리면 카메라를 위로 돌려 내려다봄, 0 = 끔(기본)."),
		ECVF_Cheat);

	// 카메라 볼륨(AknightCameraVolume) 켜고 끄기(PIE·패키지에서 비교용).
	TAutoConsoleVariable<int32> CVarCameraVolume(TEXT("knight.Camera.Volume"), 1,
		TEXT("1 = 카메라 볼륨 안에서 카메라 거리·높이·벽 판정 반경을 바꿈, 0 = 볼륨 무시."),
		ECVF_Cheat);

	// 카메라 볼륨 값 화면 표시(조절용).
	TAutoConsoleVariable<int32> CVarDebugCameraVolume(TEXT("knight.Camera.DebugVolume"), 0,
		TEXT("1 = 지금 카메라 볼륨, 섞인 정도, 거리 배율·높이·벽 판정 반경을 화면에 표시, 0 = 끔."),
		ECVF_Cheat);

	// 공격 휘두르기 카메라 연출 켜고 끄기(PIE에서 비교용). BP의 bAttackCameraKick과 둘 다 켜져야 동작한다.
	TAutoConsoleVariable<int32> CVarAttackCameraKick(TEXT("knight.Camera.AttackKick"), 1,
		TEXT("1 = 공격 휘두르기 카메라 연출(준비 동작 조임, 휘두를 때 시야각 튐·앞으로 밀기), 0 = 끔."),
		ECVF_Cheat);

	// 공격 휘두르기 카메라 킥에 적용할 화면 흔들림 설정 배율을 조회한다(매니저가 없으면 기본 1).
	float ResolveAttackKickShakeScale(const AActor* Owner)
	{
		const APawn* const Pawn = Cast<APawn>(Owner);
		const APlayerController* const PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		const AknightPlayerCameraManager* const CameraManager = PC ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
		return CameraManager ? FMath::Clamp(CameraManager->GetShakeScale(), 0.f, 2.f) : 1.f;
	}

	// 매 프레임 TActorIterator 순회를 피하기 위해 월드별 카메라 볼륨 목록을 짧은 주기로 캐시한다.
	struct FknightCameraVolumeCache
	{
		TWeakObjectPtr<UWorld> World;
		double LastRefreshRealTime = -1.0;
		TArray<TWeakObjectPtr<AknightCameraVolume>> Volumes;
	};

	const TArray<TWeakObjectPtr<AknightCameraVolume>>& GetCachedCameraVolumes(UWorld* World)
	{
		static TArray<FknightCameraVolumeCache> Caches;
		static const TArray<TWeakObjectPtr<AknightCameraVolume>> EmptyVolumes;
		if (!World)
		{
			return EmptyVolumes;
		}

		for (int32 Index = Caches.Num() - 1; Index >= 0; --Index)
		{
			if (!Caches[Index].World.IsValid())
			{
				Caches.RemoveAtSwap(Index);
			}
		}

		FknightCameraVolumeCache* Found = nullptr;
		for (FknightCameraVolumeCache& Entry : Caches)
		{
			if (Entry.World.Get() == World)
			{
				Found = &Entry;
				break;
			}
		}
		if (!Found)
		{
			Found = &Caches.AddDefaulted_GetRef();
			Found->World = World;
		}

		const double Now = World->GetRealTimeSeconds();
		constexpr double RefreshIntervalSeconds = 1.0;
		if (Found->LastRefreshRealTime < 0.0 || Now < Found->LastRefreshRealTime || (Now - Found->LastRefreshRealTime) >= RefreshIntervalSeconds)
		{
			Found->Volumes.Reset();
			for (TActorIterator<AknightCameraVolume> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					Found->Volumes.Add(*It);
				}
			}
			Found->LastRefreshRealTime = Now;
		}
		return Found->Volumes;
	}
}

void UknightCameraComponent::StartAttackWindup(float Strength)
{
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	WindupStartTime = World->GetRealTimeSeconds();
	WindupStrength = FMath::Max(0.f, Strength);
}

void UknightCameraComponent::StartAttackSwing(float Strength)
{
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	// 남아 있던 조임·앞 공격 연출은 휘두르는 동안 부드럽게 푼다(한 번에 풀면 화면이 툭 끊겼다).
	// (출력을 멤버에 바로 받으면 계산 중에 이전 값을 0으로 덮으므로 임시 변수로 받는다.)
	float CurrentFOV = 0.f;
	float CurrentPush = 0.f;
	EvaluateAttackKick(CurrentFOV, CurrentPush);
	CarriedFOVAtSwing = CurrentFOV;
	CarriedPushAtSwing = CurrentPush;
	WindupStartTime = -1.0;
	SwingStartTime = World->GetRealTimeSeconds();
	SwingStrength = FMath::Max(0.f, Strength);
}

void UknightCameraComponent::EvaluateAttackKick(float& OutFOV, float& OutPush) const
{
	OutFOV = 0.f;
	OutPush = 0.f;
	const UWorld* const World = GetWorld();
	if (!World || !bAttackCameraKick || CVarAttackCameraKick.GetValueOnGameThread() == 0)
	{
		return;
	}
	// 실제 시간 기준: 히트스탑·그로기 슬로 중에도 연출 길이가 바뀌지 않게.
	// 모든 변화는 SmoothStep(천천히 시작해 천천히 멈춤)으로 — 한 프레임에 튀면 인위적으로 보였다.
	const double Now = World->GetRealTimeSeconds();
	if (WindupStartTime >= 0.0 && Now - WindupStartTime < WindupTimeout)
	{
		const float Blend = FMath::SmoothStep(0.f, 1.f, static_cast<float>((Now - WindupStartTime) / WindupBlendTime));
		OutFOV += WindupFOV * WindupStrength * Blend;
	}
	if (SwingStartTime >= 0.0 && Now - SwingStartTime < SwingKickDuration)
	{
		// SwingRiseTime 동안 0 → 최대로 올라가고, 남은 시간 동안 최대 → 0으로 내려온다. 준비 동작 조임은 올라가는 동안 풀린다.
		const float Elapsed = static_cast<float>(Now - SwingStartTime);
		const float Rise = FMath::SmoothStep(0.f, 1.f, Elapsed / SwingRiseTime);
		const float Fall = 1.f - FMath::SmoothStep(0.f, 1.f, (Elapsed - SwingRiseTime) / FMath::Max(SwingKickDuration - SwingRiseTime, KINDA_SMALL_NUMBER));
		const float Kick = SwingStrength * (Elapsed < SwingRiseTime ? Rise : Fall);
		OutFOV += SwingFOV * Kick + CarriedFOVAtSwing * (1.f - Rise);
		OutPush += SwingPush * Kick + CarriedPushAtSwing * (1.f - Rise);
	}
}

void UknightCameraComponent::SetExternalFraming(const FknightCameraFraming& Framing, float BlendTime)
{
	// 처음 들어오거나 다 돌아온 뒤에는 따라갈 초점을 새 자리에서 시작한다(예전 자리에서 휙 돌아오지 않게).
	if (!bFramingFocusValid || CurrentFraming.FocusWeight <= KINDA_SMALL_NUMBER)
	{
		CurrentFraming.FocusLocation = Framing.FocusLocation;
	}
	TargetFraming = Framing;
	FramingBlendTime = FMath::Max(0.05f, BlendTime);
	bFramingFocusValid = true;
	if (Framing.MaxArmLength > 0.f)
	{
		CurrentFraming.MaxArmLength = Framing.MaxArmLength;
	}
}

void UknightCameraComponent::ClearExternalFraming(float BlendTime)
{
	const FVector LastFocus = TargetFraming.FocusLocation;
	TargetFraming = FknightCameraFraming();
	TargetFraming.FocusLocation = LastFocus;
	FramingBlendTime = FMath::Max(0.05f, BlendTime);
}

void UknightCameraComponent::ApplyExternalFraming(float DeltaTime, FknightCameraModeView& ModeView)
{
	FMath::CriticallyDampedSmoothing(CurrentFraming.ExtraArmLength, FramingArmRate, TargetFraming.ExtraArmLength, 0.f, DeltaTime, FramingBlendTime);
	FMath::CriticallyDampedSmoothing(CurrentFraming.ExtraFOV, FramingFOVRate, TargetFraming.ExtraFOV, 0.f, DeltaTime, FramingBlendTime);
	FMath::CriticallyDampedSmoothing(CurrentFraming.ExtraPitch, FramingPitchRate, TargetFraming.ExtraPitch, 0.f, DeltaTime, FramingBlendTime);
	FMath::CriticallyDampedSmoothing(CurrentFraming.FocusWeight, FramingFocusRate, TargetFraming.FocusWeight, 0.f, DeltaTime, FramingBlendTime);
	CurrentFraming.FocusWeight = FMath::Clamp(CurrentFraming.FocusWeight, 0.f, 1.f);
	// 대상이 순간이동해도(흑관 순간이동) 시점이 한 번에 돌지 않게 초점도 따라간다.
	CurrentFraming.FocusLocation = FMath::VInterpTo(CurrentFraming.FocusLocation, TargetFraming.FocusLocation, DeltaTime, 4.f);

	const bool bAnyFraming = FMath::Abs(CurrentFraming.ExtraArmLength) > 0.5f || FMath::Abs(CurrentFraming.ExtraPitch) > 0.01f
		|| CurrentFraming.FocusWeight > 0.001f;
	if (!bAnyFraming)
	{
		return;
	}

	// 초점 쪽으로 돌리고(피벗에서 본 방향) 올려다본다. 피벗에서 카메라까지의 오프셋(어깨 너머 옆 오프셋 포함)을
	// 돌린 만큼만 돌려서 나이트는 화면의 같은 자리에 남는다(보스 하단 구도와 같은 방식).
	FRotator Rotation = ModeView.Rotation;
	const FVector ToFocus = CurrentFraming.FocusLocation - ModeView.PivotLocation;
	if (CurrentFraming.FocusWeight > 0.001f && !ToFocus.IsNearlyZero())
	{
		// 좌우·상하 각도 차이를 따로 섞는다. 초점이 등 뒤로 갈수록 덜 끌어 정확히 뒤(180도)에서는 0이 된다.
		// 예전에는 두 회전을 최단 경로로 섞어서(Slerp) 초점이 거의 등 뒤일 때 도는 방향이 한 프레임에 뒤집혀
		// 카메라가 반대편으로 순간이동했다(보스와 겹치지 않아도 보스를 등지게 시점을 돌리면 생겼다).
		const FRotator FocusRotation = ToFocus.Rotation();
		const float DeltaYaw = FMath::FindDeltaAngleDegrees(Rotation.Yaw, FocusRotation.Yaw);
		const float DeltaPitch = FMath::FindDeltaAngleDegrees(Rotation.Pitch, FocusRotation.Pitch);
		const float Facing = FMath::Clamp((180.f - FMath::Abs(DeltaYaw)) / 90.f, 0.f, 1.f);
		const float Weight = CurrentFraming.FocusWeight * FMath::SmoothStep(0.f, 1.f, Facing);
		Rotation.Yaw += DeltaYaw * Weight;
		Rotation.Pitch += DeltaPitch * Weight;
	}
	Rotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Rotation.Pitch) + CurrentFraming.ExtraPitch, -80.f, 70.f);

	const FQuat Delta = Rotation.Quaternion() * ModeView.Rotation.Quaternion().Inverse();
	const FVector Offset = Delta.RotateVector(ModeView.Location - ModeView.PivotLocation);
	float PullBack = FMath::Max(0.f, CurrentFraming.ExtraArmLength);
	if (CurrentFraming.MaxArmLength > 0.f)
	{
		PullBack = FMath::Min(PullBack, FMath::Max(0.f, CurrentFraming.MaxArmLength - Offset.Size()));
	}
	ModeView.Rotation = Rotation;
	ModeView.Location = ModeView.PivotLocation + Offset - Rotation.Vector() * PullBack;
}

UknightCameraComponent::UknightCameraComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	OcclusionHandler = CreateDefaultSubobject<UknightCameraOcclusionHandler>(TEXT("OcclusionHandler"));
	FadeHandler = CreateDefaultSubobject<UknightCameraFadeHandler>(TEXT("FadeHandler"));
}

void UknightCameraComponent::OnRegister()
{
	Super::OnRegister();
	if (!ModeStack)
	{
		ModeStack = NewObject<UknightCameraModeStack>(this);
	}
}

void UknightCameraComponent::OnUnregister()
{
	if (FadeHandler)
	{
		FadeHandler->RestoreAll();
	}
	Super::OnUnregister();
}

void UknightCameraComponent::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
	if (!DefaultCameraMode || !ModeStack)
	{
		Super::GetCameraView(DeltaTime, DesiredView);
		return;
	}

	ModeStack->PushCameraMode(DetermineCameraMode());
	FknightCameraModeView ModeView;
	if (!ModeStack->EvaluateStack(DeltaTime, ModeView))
	{
		Super::GetCameraView(DeltaTime, DesiredView);
		return;
	}

	// 거대 몬스터 몸 아래: 피벗을 중심으로 카메라를 아래로 돌려 위를 올려다본다(조작 회전은 그대로, 시점만).
	// 스프링으로 따라간 값에 SmoothStep을 한 번 더 걸어 시작과 끝이 천천히 붙고 떨어지게 한다.
	const float UnderBoss = FMath::SmoothStep(0.f, 1.f, EvaluateUnderBossAlpha(DeltaTime));
	// 각도 배율 스프링은 매 프레임 돌린다(하단 구도에 다시 들어갈 때 오래된 값에서 출발하지 않게).
	const float AngleScale = EvaluateUnderAngleScale(DeltaTime, ModeView.Rotation);
	// 더 올려다볼 각도 = UnderPitchUp × 몸 아래 정도 × (바라보는 방향 × 배 높이) × 원래 시점 각도.
	// 상한은 딱 자르지 않고 UnderPitchSoftKnee 폭부터 점점 덜 올라가게 하고, 합친 각도를 스프링으로 한 번 더 따라간다
	// (여러 보정이 동시에 바뀌면 각도가 휙휙 바뀌었다).
	const float BasePitch = FRotator::NormalizeAxis(ModeView.Rotation.Pitch);
	{
		const float LookAlpha = FMath::SmoothStep(UnderLookDownPitch, FMath::Max(UnderLookUpPitch, UnderLookDownPitch + 1.f), BasePitch);
		const float LookScale = FMath::Lerp(UnderLookDownPitchScale, UnderLookUpPitchScale, LookAlpha);
		const float RawPitch = BasePitch + UnderPitchUp * UnderBoss * AngleScale * LookScale;
		const float TargetExtraPitch = FMath::Max(0.f, SoftCap(RawPitch, UnderMaxPitch, UnderPitchSoftKnee) - BasePitch);
		FMath::CriticallyDampedSmoothing(SmoothedUnderExtraPitch, UnderExtraPitchRate, TargetExtraPitch, 0.f, DeltaTime, UnderPitchSmoothTime);
		SmoothedUnderExtraPitch = FMath::Max(0.f, SmoothedUnderExtraPitch);
#if !UE_BUILD_SHIPPING
		if (CVarDebugUnderBoss.GetValueOnGameThread() != 0 && GEngine)
		{
			GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 7210, 0.f, FColor::Cyan, FString::Printf(
				TEXT("UnderBoss %.2f | boss %s belly %.0fcm | dir x%.2f height x%.2f (smoothed x%.2f) look x%.2f | extra %.1f / target %.1f deg"),
				UnderBoss, *GetNameSafe(LastUnderActor.Get()), LastUnderBellyHeight, LastUnderDirectionScale, LastUnderHeightScale,
				AngleScale, LookScale, SmoothedUnderExtraPitch, TargetExtraPitch));
		}
#endif
	}
	if (UnderBoss > KINDA_SMALL_NUMBER || SmoothedUnderExtraPitch > KINDA_SMALL_NUMBER)
	{
		FRotator UnderRotation = ModeView.Rotation;
		// 플레이어가 시점을 들어 올리는 동안(스프링이 따라오기 전)에도 상한에서 딱 걸리지 않게 같은 완만한 상한을 쓴다.
		UnderRotation.Pitch = FMath::Max(BasePitch, SoftCap(BasePitch + SmoothedUnderExtraPitch, UnderMaxPitch, UnderPitchSoftKnee));
		// 피벗에서 카메라까지의 오프셋(어깨 너머 옆·위 오프셋 포함)을 피치가 바뀐 만큼만 돌린다.
		// 예전에는 '피벗 바로 뒤'에 카메라를 새로 놓아서, 하단 구도가 켜지는 순간 어깨 오프셋(옆 40~50cm)이 한 프레임에
		// 사라져 카메라가 옆으로 순간이동했다(꺼질 때는 반대로). 돌리는 양이 0이면 원래 위치 그대로라 이어진다.
		const FQuat PitchDelta = UnderRotation.Quaternion() * ModeView.Rotation.Quaternion().Inverse();
		const FVector Offset = ModeView.Location - ModeView.PivotLocation;
		ModeView.Rotation = UnderRotation;
		FVector UnderLocation = ModeView.PivotLocation + PitchDelta.RotateVector(Offset) * FMath::Lerp(1.f, UnderArmScale, UnderBoss);
		// 바닥에 닿지 않을 만큼만 내려간다(닿으면 벽 판정이 순간적으로 당겨 끊긴다). 그 높이에서 위를 올려다본다.
		if (const ACharacter* const OwnerCharacter = Cast<ACharacter>(GetOwner()))
		{
			const float HalfHeight = OwnerCharacter->GetCapsuleComponent() ? OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
			const float MinZ = OwnerCharacter->GetActorLocation().Z - HalfHeight + UnderMinCameraHeight;
			UnderLocation.Z = FMath::Max(UnderLocation.Z, FMath::Min(MinZ, ModeView.Location.Z));
		}
		ModeView.Location = UnderLocation;
	}

	// 거대 몬스터 몸(다리·날개)이 나이트를 가리면: 피벗을 중심으로 카메라를 위로 돌려 내려다본다(나이트는 화면의 같은 자리).
	// 몸 아래에서는 하단 구도가 맡는다. 가림 비율은 지난 프레임 페이드 핸들러 값이다.
	const float BossCover = FMath::SmoothStep(0.f, 1.f, EvaluateBossCoverAlpha(DeltaTime, UnderBoss));
	if (BossCover > KINDA_SMALL_NUMBER)
	{
		const float CurrentPitch = FRotator::NormalizeAxis(ModeView.Rotation.Pitch);
		FRotator CoverRotation = ModeView.Rotation;
		CoverRotation.Pitch = FMath::Max(CurrentPitch - CoverPitchDown * BossCover, FMath::Min(CoverMinPitch, CurrentPitch));
		const FQuat PitchDelta = CoverRotation.Quaternion() * ModeView.Rotation.Quaternion().Inverse();
		ModeView.Location = ModeView.PivotLocation + PitchDelta.RotateVector(ModeView.Location - ModeView.PivotLocation);
		ModeView.Rotation = CoverRotation;
	}
#if !UE_BUILD_SHIPPING
	if (CVarDebugUnderBoss.GetValueOnGameThread() != 0 && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 7211, 0.f, FColor::Cyan, FString::Printf(
			TEXT("BossCover %.2f | cover %.2f by %s | pitch down %.1f deg"), BossCover,
			FadeHandler ? FadeHandler->GetMonsterCoverFraction() : 0.f, *GetNameSafe(FadeHandler ? FadeHandler->GetMonsterCoverActor() : nullptr),
			CoverPitchDown * BossCover));
	}
#endif

	// 다른 시스템이 잠시 바꾼 구도(보스 최후 궁극기 등). 벽 판정 전에 더해야 벽에 막힐 때 당겨진다.
	ApplyExternalFraming(DeltaTime, ModeView);

	// 몬스터에 붙으면 카메라를 뒤·위로 빼고 시야각을 넓힌다(벽 판정 전에 빼야 벽에 막힐 때 당겨진다).
	// 락온 모드가 이미 거리를 늘렸으면 CloseTargetMaxArmLength까지 남은 만큼만 뺀다. 몸 아래에서는 올리지 않는다.
	const float CloseTarget = EvaluateCloseTargetAlpha(DeltaTime);
	const float CurrentArm = FVector::Dist(ModeView.PivotLocation, ModeView.Location);
	const float PullBack = FMath::Min(CloseTargetPullBack * CloseTarget, FMath::Max(0.f, CloseTargetMaxArmLength - CurrentArm));
	ModeView.Location += -ModeView.Rotation.Vector() * PullBack + FVector::UpVector * (CloseTargetRaise * CloseTarget * (1.f - UnderBoss));

	// 카메라 볼륨(좁은 통로 등): 다른 보정을 다 더한 뒤 거리·높이를 바꾼다(마지막에 해야 상한이 모든 보정에 걸린다).
	// 벽 판정 반경과 '나이트가 보이게 당기기'는 벽 판정 핸들러에 넘긴다.
	UpdateCameraVolume(DeltaTime);
	if (VolumeAlpha > KINDA_SMALL_NUMBER)
	{
		const FVector Height = FVector::UpVector * (VolumeSettings.HeightOffset * VolumeAlpha);
		ModeView.PivotLocation += Height;
		ModeView.Location += Height;
		const FVector Arm = ModeView.Location - ModeView.PivotLocation;
		float ArmLength = Arm.Size() * FMath::Lerp(1.f, VolumeSettings.ArmLengthScale, VolumeAlpha);
		if (VolumeSettings.MaxArmLength > 0.f)
		{
			ArmLength = FMath::Lerp(ArmLength, FMath::Min(ArmLength, VolumeSettings.MaxArmLength), VolumeAlpha);
		}
		ModeView.Location = ModeView.PivotLocation + Arm.GetSafeNormal() * ArmLength;
	}
	if (OcclusionHandler)
	{
		const float VolumeProbeRadius = VolumeSettings.ProbeRadius > 0.f
			? FMath::Lerp(OcclusionHandler->GetDefaultProbeRadius(), VolumeSettings.ProbeRadius, VolumeAlpha) : 0.f;
		OcclusionHandler->SetVolumeOverrides(VolumeProbeRadius, VolumeSettings.bKeepKnightVisible && VolumeAlpha > 0.5f);
	}

	const FVector CameraLocation = OcclusionHandler
		? OcclusionHandler->ResolveCameraLocation(GetOwner(), ModeView.PivotLocation, ModeView.Location, DeltaTime, FadeHandler)
		: ModeView.Location;
	if (FadeHandler)
	{
		FadeHandler->UpdateFade(GetOwner(), ModeView.PivotLocation, CameraLocation, DeltaTime);
	}

	// 벽에 막혀 당겨진 만큼 시야각을 넓히고, 공격 휘두르기 연출(시야각 + 앞으로 밀기)을 더한다.
	// 공격 킥은 최종 적용 시점에만 화면 흔들림 배율을 곱해 연속 공격 이월값(CarriedFOV/Push)이 중복 축소되지 않게 한다.
	// 벽 근접과 몬스터 근접은 둘 다 '너무 가까워 좁아 보임'을 푸는 것이라 더하지 않고 큰 쪽만 쓴다(둘 다 켜지면 22도까지 벌어졌다).
	float KickFOV = 0.f;
	float KickPush = 0.f;
	const float AttackKickScale = ResolveAttackKickShakeScale(GetOwner());
	if (AttackKickScale > KINDA_SMALL_NUMBER)
	{
		EvaluateAttackKick(KickFOV, KickPush);
		KickFOV *= AttackKickScale;
		KickPush *= AttackKickScale;
	}
	const float CloseUpFOV = FMath::Max(OcclusionHandler ? OcclusionHandler->GetCloseUpExtraFOV() : 0.f, CloseTargetExtraFOV * CloseTarget);
	// 보스 몸 아래에서는 시야각을 조금 넓혀 배 아래에서도 몸 전체 윤곽이 들어오게 한다.
	const float ViewFOV = FMath::Clamp(ModeView.FieldOfView + CloseUpFOV + KickFOV + UnderExtraFOV * UnderBoss + CurrentFraming.ExtraFOV
		+ VolumeSettings.ExtraFOV * VolumeAlpha, 5.f, 170.f);
	const FVector ViewLocation = CameraLocation + ModeView.Rotation.Vector() * KickPush;

	// Keep the component transform in sync so anything reading it (audio listener, debug) agrees with the view.
	SetWorldLocationAndRotation(ViewLocation, ModeView.Rotation);
	FieldOfView = ViewFOV;

	DesiredView.Location = ViewLocation;
	DesiredView.Rotation = ModeView.Rotation;
	DesiredView.FOV = ViewFOV;

	DesiredView.OrthoWidth = OrthoWidth;
	DesiredView.OrthoNearClipPlane = OrthoNearClipPlane;
	DesiredView.OrthoFarClipPlane = OrthoFarClipPlane;
	DesiredView.AspectRatio = AspectRatio;
	DesiredView.bConstrainAspectRatio = bConstrainAspectRatio;
	DesiredView.bUseFieldOfViewForLOD = bUseFieldOfViewForLOD;
	DesiredView.ProjectionMode = ProjectionMode;
	DesiredView.PostProcessBlendWeight = PostProcessBlendWeight;
	if (PostProcessBlendWeight > 0.f)
	{
		DesiredView.PostProcessSettings = PostProcessSettings;
	}
}

float UknightCameraComponent::EvaluateCloseTargetAlpha(float DeltaTime)
{
	float Target = 0.f;
	const AActor* const Owner = GetOwner();
	const UWorld* const World = GetWorld();
	if (bCloseTargetFraming && Owner && World)
	{
		// 기준 몬스터: 락온 대상, 아니면 주기적으로 찾은 가장 가까운 몬스터.
		const UknightTargetLockComponent* const TargetLock = Owner->FindComponentByClass<UknightTargetLockComponent>();
		AActor* Candidate = TargetLock ? TargetLock->GetLockedTarget() : nullptr;
		if (!Candidate)
		{
			const double Now = World->GetTimeSeconds();
			if (Now >= NextCloseTargetSearchTime)
			{
				NextCloseTargetSearchTime = Now + 0.25;
				CachedCloseTarget = FindClosestTargetable(Owner, CloseTargetSearchRadius);
			}
			Candidate = CachedCloseTarget.Get();
		}

		const bool bTargetable = Candidate && Candidate->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			&& ITargetableInterface::Execute_CanBeTargeted(Candidate);
		if (bTargetable && CloseTargetStartDistance > CloseTargetFullDistance)
		{
			// 몸 표면까지의 수평 거리(캡슐이 없으면 중심 거리).
			const ACharacter* const TargetCharacter = Cast<ACharacter>(Candidate);
			const float BodyRadius = TargetCharacter && TargetCharacter->GetCapsuleComponent()
				? TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
			const float Gap = FVector::Dist2D(Owner->GetActorLocation(), Candidate->GetActorLocation()) - BodyRadius;
			const float Closeness = 1.f - FMath::Clamp((Gap - CloseTargetFullDistance) / (CloseTargetStartDistance - CloseTargetFullDistance), 0.f, 1.f);
			const float SizeScale = FMath::Clamp(ITargetableInterface::Execute_QueryTargetRadius(Candidate) / CloseTargetReferenceRadius, 0.f, 1.f);
			Target = FMath::SmoothStep(0.f, 1.f, Closeness) * SizeScale;
		}
	}
	SmoothedCloseTarget = FMath::FInterpTo(SmoothedCloseTarget, Target, DeltaTime, CloseTargetBlendSpeed);
	return SmoothedCloseTarget;
}

float UknightCameraComponent::EvaluateBossCoverAlpha(float DeltaTime, float UnderBoss)
{
	float Target = 0.f;
	const UWorld* const World = GetWorld();
	if (bBossCoverFraming && CVarBossCoverFraming.GetValueOnGameThread() != 0 && FadeHandler && World)
	{
		const double Now = World->GetTimeSeconds();
		AActor* const Cover = FadeHandler->GetMonsterCoverActor();
		const bool bLargeMonster = Cover && Cover->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			&& ITargetableInterface::Execute_QueryTargetRadius(Cover) >= CoverMinTargetRadius;
		// 몸 아래에서는 배·다리가 표본 선을 늘 막아서, 거기서 켜지면 하단 구도(올려다봄)와 반대로 돈다.
		if (bLargeMonster && UnderBoss < 0.05f && FadeHandler->GetMonsterCoverFraction() >= CoverMinFraction)
		{
			LastBossCoverTime = Now;
		}
		if (UnderBoss < 0.05f && LastBossCoverTime >= 0.0 && Now - LastBossCoverTime <= CoverHoldTime)
		{
			Target = 1.f;
		}
	}
	FMath::CriticallyDampedSmoothing(SmoothedBossCover, BossCoverRate, Target, 0.f, DeltaTime, CoverSmoothTime);
	SmoothedBossCover = FMath::Clamp(SmoothedBossCover, 0.f, 1.f);
	return SmoothedBossCover;
}

float UknightCameraComponent::EvaluateUnderBossAlpha(float DeltaTime)
{
	float Target = 0.f;
	const ACharacter* const Owner = Cast<ACharacter>(GetOwner());
	UWorld* const World = GetWorld();
	if (bUnderBossFraming && Owner && World && UnderCheckHeight > 0.f)
	{
		// 머리 위 여러 지점(가운데 + 앞뒤좌우 UnderProbeSpread)에서 구를 쓸어 올려 몬스터 몸(메시 물리 바디)에 닿는 비율을 잰다.
		// 몸 가장자리에서는 일부만 닿아 구도가 조금만 바뀌고, 배 한가운데로 들어갈수록 끝까지 바뀐다(켜짐/꺼짐이 아니라 점점).
		// 단, 나이트 바로 위(가운데)가 몸에 덮여 있을 때만 켠다. 앞쪽 지점만 닿는 경우(몬스터 얼굴 앞에 서 있을 때 머리·턱이
		// 앞 지점 위에 걸림)에도 켜져서, 락온하고 정면으로 다가가기만 해도 카메라가 낮아지고 당겨지던 문제.
		const float HalfHeight = Owner->GetCapsuleComponent() ? Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		const FVector Head = Owner->GetActorLocation() + FVector(0.f, 0.f, HalfHeight);
		const FRotator Yaw(0.f, Owner->GetControlRotation().Yaw, 0.f);
		const FVector Forward = Yaw.Vector();
		const FVector Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);
		const FVector Offsets[] = { FVector::ZeroVector, Forward, -Forward, Right, -Right };
		const float Weights[] = { 2.f, 1.f, 1.f, 1.f, 1.f };

		FCollisionObjectQueryParams ObjectParams;
		ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
		ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightCameraUnderBoss), false, Owner);
		float Covered = 0.f;
		float Total = 0.f;
		bool bCenterCovered = false;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Offsets); ++Index)
		{
			Total += Weights[Index];
			const FVector Start = Head + Offsets[Index] * UnderProbeSpread;
			TArray<FHitResult> Hits;
			World->SweepMultiByObjectType(Hits, Start, Start + FVector(0.f, 0.f, UnderCheckHeight), FQuat::Identity, ObjectParams,
				FCollisionShape::MakeSphere(UnderCheckRadius), Params);
			for (const FHitResult& Hit : Hits)
			{
				AActor* const Actor = Hit.GetActor();
				if (Actor && Actor->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
					&& ITargetableInterface::Execute_CanBeTargeted(Actor)
					&& ITargetableInterface::Execute_QueryTargetRadius(Actor) >= UnderMinTargetRadius)
				{
					Covered += Weights[Index];
					if (Index == 0)
					{
						// 바로 위를 덮은 보스와 배 높이(하단 구도 각도 보정에 씀).
						bCenterCovered = true;
						LastUnderActor = Actor;
						LastUnderBellyHeight = Hit.Distance;
					}
					break;
				}
			}
		}
		const float Coverage = bCenterCovered && Total > 0.f ? Covered / Total : 0.f;
		const double Now = World->GetTimeSeconds();
		if (Coverage > 0.f)
		{
			LastUnderBossTime = Now;
			LastUnderCoverage = Coverage;
			Target = Coverage;
		}
		else if (LastUnderBossTime >= 0.0 && Now - LastUnderBossTime <= UnderHoldTime)
		{
			// 잠깐 몸에서 벗어나도(다리 사이 등) 마지막 비율을 유지해 구도가 깜빡이지 않게.
			Target = LastUnderCoverage;
		}
	}
	// 임계 감쇠 스프링: 들어갈 때·나올 때 모두 속도가 0에서 시작해 0으로 끝난다(지수 보간은 출발이 확 튀었다).
	FMath::CriticallyDampedSmoothing(SmoothedUnderBoss, UnderBossRate, Target, 0.f, DeltaTime, UnderSmoothTime);
	SmoothedUnderBoss = FMath::Clamp(SmoothedUnderBoss, 0.f, 1.f);
	return SmoothedUnderBoss;
}

float UknightCameraComponent::EvaluateUnderAngleScale(float DeltaTime, const FRotator& ViewRotation)
{
	float Target = 1.f;
	const AActor* const Owner = GetOwner();
	const AActor* const Boss = LastUnderActor.Get();
	if (Owner && Boss)
	{
		// 바라보는 방향: 보스 몸 한가운데(중심) 쪽을 보면 1, 바깥을 보면 UnderAwayPitchScale. 중심 바로 아래에서는 1로 수렴.
		FVector ToBody = Boss->GetActorLocation() - Owner->GetActorLocation();
		ToBody.Z = 0.f;
		const float Distance = ToBody.Size();
		float DirectionScale = 1.f;
		if (Distance > KINDA_SMALL_NUMBER)
		{
			const float Facing = FVector::DotProduct(FRotator(0.f, ViewRotation.Yaw, 0.f).Vector(), ToBody / Distance);
			const float FacingScale = FMath::Lerp(UnderAwayPitchScale, 1.f, FMath::SmoothStep(-1.f, 1.f, Facing));
			DirectionScale = FMath::Lerp(1.f, FacingScale, FMath::Clamp(Distance / FMath::Max(UnderDirectionRadius, 1.f), 0.f, 1.f));
		}

		// 배 높이: 낮게 깔릴수록 더, 높이 떠 있을수록 덜 올려다본다.
		const float HeightAlpha = FMath::Clamp((LastUnderBellyHeight - UnderLowBellyHeight)
			/ FMath::Max(UnderHighBellyHeight - UnderLowBellyHeight, 1.f), 0.f, 1.f);
		const float HeightScale = FMath::Lerp(UnderLowBellyPitchScale, UnderHighBellyPitchScale, FMath::SmoothStep(0.f, 1.f, HeightAlpha));

		Target = DirectionScale * HeightScale;
		LastUnderDirectionScale = DirectionScale;
		LastUnderHeightScale = HeightScale;
	}
	// 배 높이는 몸이 움직이면 계단처럼 바뀌므로 스프링으로 따라간다.
	FMath::CriticallyDampedSmoothing(SmoothedUnderAngleScale, UnderAngleScaleRate, Target, 0.f, DeltaTime, UnderAngleSmoothTime);
	return FMath::Max(0.f, SmoothedUnderAngleScale);
}

AActor* UknightCameraComponent::FindClosestTargetable(const AActor* Owner, float Radius)
{
	UWorld* const World = Owner ? Owner->GetWorld() : nullptr;
	if (!World || Radius <= 0.f)
	{
		return nullptr;
	}
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightCameraCloseTarget), false, Owner);
	World->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius), Params);

	AActor* Closest = nullptr;
	float ClosestDistSq = TNumericLimits<float>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const Actor = Overlap.GetActor();
		if (!Actor || Actor == Owner || !Actor->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			|| !ITargetableInterface::Execute_CanBeTargeted(Actor))
		{
			continue;
		}
		const float DistSq = FVector::DistSquared2D(Owner->GetActorLocation(), Actor->GetActorLocation());
		if (DistSq < ClosestDistSq)
		{
			ClosestDistSq = DistSq;
			Closest = Actor;
		}
	}
	return Closest;
}

TSubclassOf<UknightCameraMode> UknightCameraComponent::DetermineCameraMode() const
{
	const UWorld* const World = GetWorld();
	if (TemporaryMode && World && World->GetTimeSeconds() < TemporaryModeEndTime)
	{
		return TemporaryMode;
	}
	if (const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner()))
	{
		for (const FknightCameraModeRule& Rule : CameraModeRules)
		{
			if (Rule.CameraMode && Rule.RequiredTag.IsValid() && ASC->HasMatchingGameplayTag(Rule.RequiredTag))
			{
				return Rule.CameraMode;
			}
		}
	}
	return DefaultCameraMode;
}

void UknightCameraComponent::SetTemporaryCameraMode(TSubclassOf<UknightCameraMode> CameraMode, float Duration)
{
	const UWorld* const World = GetWorld();
	if (!CameraMode || !World || Duration <= 0.f)
	{
		return;
	}
	TemporaryMode = CameraMode;
	TemporaryModeEndTime = World->GetTimeSeconds() + Duration;
}

void UknightCameraComponent::ClearTemporaryCameraMode()
{
	TemporaryMode = nullptr;
	TemporaryModeEndTime = 0.0;
}

UknightCameraMode* UknightCameraComponent::GetActiveCameraMode() const
{
	return ModeStack ? ModeStack->GetTopMode() : nullptr;
}


void UknightCameraComponent::UpdateCameraVolume(float DeltaTime)
{
	const AActor* const Owner = GetOwner();
	UWorld* const World = GetWorld();
	AknightCameraVolume* Best = nullptr;
	if (Owner && World && CVarCameraVolume.GetValueOnGameThread() != 0)
	{
		const FVector OwnerLocation = Owner->GetActorLocation();
		const TArray<TWeakObjectPtr<AknightCameraVolume>>& Volumes = GetCachedCameraVolumes(World);
		for (const TWeakObjectPtr<AknightCameraVolume>& VolumePtr : Volumes)
		{
			AknightCameraVolume* const Volume = VolumePtr.Get();
			if (IsValid(Volume) && Volume->ContainsPoint(OwnerLocation) && (!Best || Volume->GetPriority() > Best->GetPriority()))
			{
				Best = Volume;
			}
		}
	}

	if (Best != ActiveVolume.Get())
	{
		UE_LOG(LogknightCamera, Log, TEXT("camera volume: %s"), Best ? *Best->GetName() : TEXT("none"));
		// 들어갈 때는 새 볼륨의 BlendInTime, 나올 때는 나온 볼륨의 BlendOutTime으로 옮겨 간다.
		if (Best)
		{
			VolumeBlendTime = Best->GetBlendInTime();
		}
		else if (const AknightCameraVolume* const Previous = ActiveVolume.Get())
		{
			VolumeBlendTime = Previous->GetBlendOutTime();
		}
		ActiveVolume = Best;
	}

	if (Best)
	{
		// 볼륨 밖에서 들어오면(섞인 정도 0) 새 값으로 바로 바꾸고, 볼륨에서 볼륨으로 옮기면 값도 서서히 옮긴다(화면이 튀지 않게).
		const FknightCameraVolumeSettings& Target = Best->GetSettings();
		const float Follow = VolumeAlpha <= KINDA_SMALL_NUMBER ? 1.f : 1.f - FMath::Exp(-DeltaTime / FMath::Max(VolumeBlendTime * 0.5f, 0.01f));
		VolumeSettings.ArmLengthScale = FMath::Lerp(VolumeSettings.ArmLengthScale, Target.ArmLengthScale, Follow);
		VolumeSettings.MaxArmLength = Target.MaxArmLength;
		VolumeSettings.HeightOffset = FMath::Lerp(VolumeSettings.HeightOffset, Target.HeightOffset, Follow);
		VolumeSettings.ExtraFOV = FMath::Lerp(VolumeSettings.ExtraFOV, Target.ExtraFOV, Follow);
		VolumeSettings.ProbeRadius = Target.ProbeRadius;
		VolumeSettings.bKeepKnightVisible = Target.bKeepKnightVisible;
	}
	FMath::CriticallyDampedSmoothing(VolumeAlpha, VolumeAlphaRate, Best ? 1.f : 0.f, 0.f, DeltaTime, VolumeBlendTime);
	VolumeAlpha = FMath::Clamp(VolumeAlpha, 0.f, 1.f);

#if !UE_BUILD_SHIPPING
	if (CVarDebugCameraVolume.GetValueOnGameThread() != 0 && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 7212, 0.f, FColor::Cyan, FString::Printf(
			TEXT("CameraVolume %s | alpha %.2f | arm x%.2f max %.0f | height %.0f | fov +%.1f | probe %.0f | keep visible %d"),
			*GetNameSafe(ActiveVolume.Get()), VolumeAlpha, VolumeSettings.ArmLengthScale, VolumeSettings.MaxArmLength,
			VolumeSettings.HeightOffset, VolumeSettings.ExtraFOV, VolumeSettings.ProbeRadius, VolumeSettings.bKeepKnightVisible ? 1 : 0));
	}
#endif
}
