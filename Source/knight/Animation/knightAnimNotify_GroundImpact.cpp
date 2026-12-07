#include "Animation/knightAnimNotify_GroundImpact.h"

#include "Combat/KnightHapticsBridge.h"
#include "Combat/knightCombatLibrary.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Environment/knightWaterRippleSettings.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "TimerManager.h"

void UknightAnimNotify_GroundImpact::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	UWorld* const World = MeshComp ? MeshComp->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	const FVector Source = !Bone.IsNone() && MeshComp->DoesSocketExist(Bone) ? MeshComp->GetSocketLocation(Bone) : MeshComp->GetComponentLocation();
	FVector Epicenter = Source;
	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
	const float EffectiveDustScale = DustScale * (Quality == 1 ? MediumDustScaleMultiplier : 1.f);

	// 발은 바닥에 거의 닿아 있고 가슴은 높이 떠 있으니, 바로 아래 지형을 찾아 그 위에 먼지를 놓는다.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightGroundImpact), false, MeshComp->GetOwner());
	const bool bGround = World->LineTraceSingleByObjectType(Hit, Source + FVector(0.f, 0.f, 300.f), Source - FVector(0.f, 0.f, MaxGroundDistance),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params);

	// 얕은 물 아래 바닥을 찍었으면 수면에서 터뜨리고 물결을 낸다.
	float SurfaceZ = 0.f;
	const bool bWater = UknightWaterRippleSubsystem::FindWaterSurface(World, Source, SurfaceZ) && Source.Z - SurfaceZ <= MaxGroundDistance
		&& (!bGround || Hit.ImpactPoint.Z <= SurfaceZ + 1.f);
	if (bWater)
	{
		Epicenter = FVector(Source.X, Source.Y, SurfaceZ);
		const float SplashMult = Quality == 1 ? MediumWaterSplashScaleMultiplier
			: (Quality == 2 ? HighWaterSplashScaleMultiplier : 1.f);
		if (Quality >= WaterSplashMinQuality && SplashMult > 0.f)
		{
			if (WaterSplash)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, WaterSplash, Epicenter, FRotator::ZeroRotator,
					FVector(WaterSplashScale * SplashMult), true, true, ENCPoolMethod::AutoRelease);
			}
			else
			{
				// 발 첨벙과 같은 이펙트를 찍은 부위 크기에 맞춰, 가장 세게 부딪힌 배율에 WaterSplashScale을 곱해 쓴다.
				// 내려찍기는 큰 동작이라 움직임 첨벙을 줄이는 SplashScale은 곱하지 않는다.
				// 단, 사람 크기 부위(SplashHeavyMinBodySize 미만, 기사 구르기)는 발 첨벙처럼 SplashSystem에 SplashScale을 곱하고 SplashLightMaxScale에서 멈춘다.
				// 부위에 바디가 없으면 캡슐 반지름의 1/3 정도를 부위 크기로 본다.
				const UknightWaterRippleSettings* const Settings = GetDefault<UknightWaterRippleSettings>();
				float Size = UknightWaterRippleSubsystem::GetBodyHalfWidth(MeshComp, Bone);
				if (Size <= 0.f)
				{
					const ACharacter* const Character = Cast<ACharacter>(MeshComp->GetOwner());
					Size = Character ? Character->GetCapsuleComponent()->GetScaledCapsuleRadius() * 0.35f : Settings->SplashReferenceBodySize;
				}
				const bool bLight = Size < Settings->SplashHeavyMinBodySize;
				UNiagaraSystem* const Splash = (bLight ? Settings->SplashSystem : Settings->SplashHeavySystem).LoadSynchronous();
				if (Splash)
				{
					float Scale = FMath::Min(Size / Settings->SplashReferenceBodySize * Settings->SplashSpeedScaleRange.Y, Settings->SplashMaxScale) * WaterSplashScale * SplashMult;
					if (bLight)
					{
						Scale = FMath::Min(Scale * Settings->SplashScale, Settings->SplashLightMaxScale);
					}
					UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Splash, Epicenter, FRotator::ZeroRotator, FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
				}
				else if (Dust && Quality >= DustMinQuality && EffectiveDustScale > 0.f)
				{
					UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Dust, Epicenter, FRotator::ZeroRotator, FVector(EffectiveDustScale), true, true, ENCPoolMethod::AutoRelease);
				}
			}
		}
		if (UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>())
		{
			Ripples->AddImpulse(Epicenter, RippleRadius, RippleDepth);
		}
	}
	else if (bGround)
	{
		Epicenter = Hit.ImpactPoint;
		if (Dust && Quality >= DustMinQuality && EffectiveDustScale > 0.f)
		{
			// 내려찍기마다 컴포넌트를 새로 만들지 않게 풀에서 꺼내 쓴다.
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Dust, Epicenter, FRotator::ZeroRotator, FVector(EffectiveDustScale), true, true, ENCPoolMethod::AutoRelease);
		}
		const float OwnerYaw = MeshComp->GetOwner() ? MeshComp->GetOwner()->GetActorRotation().Yaw : 0.f;
		if (Debris && Quality >= DebrisMinQuality && DebrisScale > 0.f)
		{
			// 지속형 파편도 내려찍은 순간에만 방출하고, 이미 튄 입자는 원래 수명까지 보여 준다.
			if (UNiagaraComponent* Particles = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Debris, Epicenter,
				FRotator(0.f, OwnerYaw, 0.f), FVector(DebrisScale), true, true, ENCPoolMethod::None))
			{
				FTimerHandle Timer;
				World->GetTimerManager().SetTimer(Timer, Particles, &UNiagaraComponent::Deactivate, 0.25f, false);
			}
		}
		if (Decal && Quality >= DecalMinQuality && World->IsGameWorld())
		{
			const float DecalMult = Quality == 1 ? MediumDecalLifeMultiplier : 1.f;
			const float EffectiveLifeTime = DecalLifeTime * DecalMult;
			const float EffectiveFadeTime = DecalFadeTime * DecalMult;
			// 바닥에 수직으로 내려 비춘다. 데칼의 Y(길이)가 몬스터 정면에서 DecalYaw만큼 돈 방향을 따른다.
			if (UDecalComponent* const DecalComponent = UGameplayStatics::SpawnDecalAtLocation(World, Decal, DecalSize, Epicenter,
				FRotator(-90.f, OwnerYaw + DecalYaw, 0.f), EffectiveLifeTime + EffectiveFadeTime))
			{
				DecalComponent->SetFadeOut(EffectiveLifeTime, EffectiveFadeTime, false);
				DecalComponent->SetFadeScreenSize(0.f);
			}
		}
	}

	// 모션 전시 맵의 전시 나이트는 화면 효과(충격파·흔들림)를 내지 않는다. 흙먼지·물보라는 위에서 그대로 낸다.
	if (UknightCombatLibrary::IsShowcaseActor(MeshComp))
	{
		return;
	}
	if (bGround || bWater)
	{
		UKnightHapticsBridge::PlayKnightGroundContact(MeshComp, Animation, EventReference, EKnightHapticEvent::KnightRoll);
		if (HapticEvent != EKnightHapticEvent::Count)
		{
			UKnightHapticsBridge::PlayWorldEvent(MeshComp, HapticEvent);
		}
	}
	UknightCameraModifier_RoarShockwave::AddBurstForLocalPlayers(World, Epicenter, ScreenShockwave);

	if (!Shake || ShakeScale <= 0.f || !World->IsGameWorld())
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* const PC = It->Get();
		AknightPlayerCameraManager* const Camera = PC && PC->IsLocalController() ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
		if (!Camera)
		{
			continue;
		}
		const float Distance = FVector::Dist(Camera->GetCameraLocation(), Epicenter);
		const float Falloff = Distance <= InnerRadius ? 1.f : 1.f - FMath::Clamp((Distance - InnerRadius) / FMath::Max(OuterRadius - InnerRadius, 1.f), 0.f, 1.f);
		if (Falloff > 0.f)
		{
			Camera->StartCameraShake(Shake, ShakeScale * Falloff);
		}
	}
}

FString UknightAnimNotify_GroundImpact::GetNotifyName_Implementation() const
{
	return TEXT("Ground Impact");
}
