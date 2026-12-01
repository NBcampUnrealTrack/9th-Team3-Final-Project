#include "Character/knightWeaponWaterComponent.h"

#include "Components/MeshComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSettings.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

UknightWeaponWaterComponent::UknightWeaponWaterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 칼날 위치는 애니메이션이 뼈를 움직인 뒤에 읽어야 이번 프레임 자세와 맞는다.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Refraction(TEXT("/Game/SlashHitVFX/NS/NS_Trail_refraction.NS_Trail_refraction"));
	if (Refraction.Succeeded())
	{
		HideUnderwaterEffects.Add(Refraction.Object);
	}
}

void UknightWeaponWaterComponent::SetUnderwaterEffectsHidden(UMeshComponent* Mesh, bool bHidden)
{
	bEffectsHidden = bHidden;
	const AActor* const Owner = GetOwner();
	if (!Owner || HideUnderwaterEffects.IsEmpty())
	{
		return;
	}
	// 칼자국은 판정 메시(무기 또는 몸)에 붙어 나이트가 가진 컴포넌트로 생기므로, 나이트의 나이아가라를 모두 본다.
	TArray<UNiagaraComponent*> Effects;
	Owner->GetComponents<UNiagaraComponent>(Effects);
	for (UNiagaraComponent* const FX : Effects)
	{
		if (FX && HideUnderwaterEffects.Contains(FX->GetAsset()))
		{
			FX->SetVisibility(!bHidden);
		}
	}
}

UMeshComponent* UknightWeaponWaterComponent::FindWeaponMesh()
{
	if (UMeshComponent* const Cached = WeaponMesh.Get())
	{
		if (Cached->ComponentHasTag(WeaponMeshTag) && Cached->GetOwner() == GetOwner())
		{
			return Cached;
		}
	}
	WeaponMesh.Reset();
	LastPoints.Reset();
	if (const AActor* const Owner = GetOwner())
	{
		TArray<UMeshComponent*> Meshes;
		Owner->GetComponents<UMeshComponent>(Meshes);
		for (UMeshComponent* const Mesh : Meshes)
		{
			if (Mesh && Mesh->ComponentHasTag(WeaponMeshTag) && Mesh->DoesSocketExist(StartSocket) && Mesh->DoesSocketExist(EndSocket))
			{
				WeaponMesh = Mesh;
				return Mesh;
			}
		}
	}
	return nullptr;
}

float UknightWeaponWaterComponent::GetSpeedAlpha(float Speed) const
{
	return FMath::Clamp((Speed - MinSplashSpeed) / FMath::Max(MaxSplashSpeed - MinSplashSpeed, 1.f), 0.f, 1.f);
}

void UknightWeaponWaterComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UWorld* const World = GetWorld();
	UMeshComponent* const Mesh = bEnabled && World ? FindWeaponMesh() : nullptr;
	const int32 Samples = FMath::Max(BladeSamples, 2);
	if (!Mesh || !Mesh->IsVisible() || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		LastPoints.Reset();
		return;
	}

	const FVector Start = Mesh->GetSocketLocation(StartSocket);
	const FVector End = Mesh->GetSocketLocation(EndSocket);
	TArray<FVector, TInlineAllocator<12>> Points;
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		Points.Add(FMath::Lerp(Start, End, static_cast<float>(Index) / (Samples - 1)));
	}
	if (LastPoints.Num() != Samples)
	{
		LastPoints = Points;
		return;
	}

	const double Now = World->GetTimeSeconds();
	UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>();
	// 이번 프레임에 수면을 가장 빠르게 지나간 점 하나만 물보라를 낸다(칼날 여러 점이 한꺼번에 지나가도 한 번).
	float BestCrossSpeed = 0.f;
	FVector BestCrossPoint = FVector::ZeroVector;
	FVector BestCrossDirection = FVector::UpVector;
	float BestWakeSpeed = 0.f;
	FVector BestWakePoint = FVector::ZeroVector;
	bool bAnyUnder = false;
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		const FVector& Prev = LastPoints[Index];
		const FVector& Cur = Points[Index];
		float SurfaceZ = 0.f;
		if (!UknightWaterRippleSubsystem::FindWaterSurface(World, Cur, SurfaceZ))
		{
			continue;
		}
		const float Speed = FVector::Dist(Prev, Cur) / DeltaTime;
		const bool bPrevUnder = Prev.Z <= SurfaceZ;
		const bool bCurUnder = Cur.Z <= SurfaceZ;
		bAnyUnder |= bCurUnder;
		if (bPrevUnder != bCurUnder)
		{
			if (Speed > BestCrossSpeed)
			{
				// 수면을 지나간 자리: 두 점을 잇는 선과 수면이 만나는 곳.
				const float Height = Prev.Z - Cur.Z;
				const float T = FMath::Abs(Height) > KINDA_SMALL_NUMBER ? FMath::Clamp((Prev.Z - SurfaceZ) / Height, 0.f, 1.f) : 0.5f;
				BestCrossSpeed = Speed;
				BestCrossPoint = FMath::Lerp(Prev, Cur, T);
				BestCrossPoint.Z = SurfaceZ;
				BestCrossDirection = (Cur - Prev).GetSafeNormal2D();
			}
		}
		else if (bCurUnder && Speed > BestWakeSpeed)
		{
			BestWakeSpeed = Speed;
			BestWakePoint = FVector(Cur.X, Cur.Y, SurfaceZ);
		}
	}
	LastPoints = Points;

	// 칼날이 물에 잠긴 동안 굴절 칼자국을 숨긴다. 판정 구간마다 새로 붙으므로 잠긴 동안은 매 프레임 숨긴다.
	if (bAnyUnder)
	{
		SetUnderwaterEffectsHidden(Mesh, true);
	}
	else if (bEffectsHidden)
	{
		SetUnderwaterEffectsHidden(Mesh, false);
	}

	const bool bSplash = BestCrossSpeed > 0.f && BestCrossSpeed >= MinSplashSpeed
		&& (LastSplashTime < 0.0 || Now - LastSplashTime >= SplashCooldown);
	const bool bWake = Ripples && WakeMinSpeed > 0.f && BestWakeSpeed >= WakeMinSpeed && WakeRippleRadius > 0.f && WakeRippleDepth > 0.f
		&& (LastWakeTime < 0.0 || Now - LastWakeTime >= WakeInterval);
	if (!bSplash && !bWake)
	{
		return;
	}

	const UknightWaterRippleSettings* const Settings = GetDefault<UknightWaterRippleSettings>();
	UNiagaraSystem* LightSplash = SplashEffect;
	if (!LightSplash && (bSplash || WakeSplashScale > 0.f))
	{
		LightSplash = Settings->SplashSystem.LoadSynchronous();
	}
	if (bSplash)
	{
		LastSplashTime = Now;
		const float Alpha = GetSpeedAlpha(BestCrossSpeed);
		float Scale = FMath::Lerp(SplashMinScale, SplashMaxScale, Alpha);
		UNiagaraSystem* Splash = LightSplash;
		if (Alpha >= HeavySplashSpeedAlpha)
		{
			if (UNiagaraSystem* const Heavy = Settings->SplashHeavySystem.LoadSynchronous())
			{
				Splash = Heavy;
				Scale *= HeavySplashScaleRatio;
			}
		}
		if (Splash)
		{
			const FRotator Facing = BestCrossDirection.IsNearlyZero() ? FRotator::ZeroRotator : BestCrossDirection.Rotation();
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Splash, BestCrossPoint, Facing, FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
		}
		if (Ripples && SplashRippleRadius > 0.f && SplashRippleDepth > 0.f)
		{
			Ripples->AddImpulse(BestCrossPoint, SplashRippleRadius, SplashRippleDepth * FMath::Lerp(0.5f, 1.f, Alpha));
		}
	}
	if (bWake)
	{
		LastWakeTime = Now;
		Ripples->AddImpulse(BestWakePoint, WakeRippleRadius, WakeRippleDepth);
		if (LightSplash && WakeSplashScale > 0.f)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, LightSplash, BestWakePoint, FRotator::ZeroRotator,
				FVector(WakeSplashScale * FMath::Lerp(0.8f, 1.3f, GetSpeedAlpha(BestWakeSpeed))), true, true, ENCPoolMethod::AutoRelease);
		}
	}
}
