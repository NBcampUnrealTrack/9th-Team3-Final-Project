#include "Animation/knightAnimNotifyState_FireLight.h"

#include "Animation/knightAnimNotifyState_MonsterNiagara.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"

UknightAnimNotifyState_FireLight::UknightAnimNotifyState_FireLight()
{
#if WITH_EDITORONLY_DATA
	bShouldFireInEditor = true;
#endif
}

void UknightAnimNotifyState_FireLight::PostLoad()
{
	Super::PostLoad();
	// 기존 몽타주 에셋에 저장된 과도한 감쇠 반경·세기·급격한 점등을 완화한다.
	if (Intensity > 18000.f)
	{
		Intensity = FMath::Min(Intensity * 0.25f, 15000.f);
	}
	if (AttenuationRadius > 1800.f)
	{
		AttenuationRadius = FMath::Min(AttenuationRadius * 0.5f, 1600.f);
	}
	if (FadeIn > 0.f && FadeIn < 0.35f)
	{
		FadeIn = 0.45f;
	}
}

void UknightAnimNotifyState_FireLight::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (!MeshComp || !MeshComp->GetWorld())
	{
		return;
	}
	// 앞 구간이 끊긴 채 다시 시작하면 남은 라이트부터 치운다.
	RemoveLight(MeshComp);

	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (Quality < MinEffectsQuality)
	{
		return;
	}
	const float IntensityScale = Quality <= 0 ? LowIntensityScale : (Quality == 1 ? MediumIntensityScale : (Quality == 2 ? HighIntensityScale : 1.f));
	const float RadiusScale = Quality <= 0 ? LowRadiusScale : (Quality == 1 ? MediumRadiusScale : (Quality == 2 ? HighRadiusScale : 1.f));
	if (IntensityScale <= 0.f || RadiusScale <= 0.f)
	{
		return;
	}

	UPointLightComponent* const Light = NewObject<UPointLightComponent>(MeshComp->GetOwner() ? static_cast<UObject*>(MeshComp->GetOwner()) : MeshComp);
	Light->SetMobility(EComponentMobility::Movable);
	Light->bUseInverseSquaredFalloff = true;
	Light->IntensityUnits = ELightUnits::Candelas;
	Light->SetLightColor(bUseEnragedColor && UknightAnimNotifyState_MonsterNiagara::IsOwnerEnraged(MeshComp->GetOwner()) ? EnragedColor : Color);
	Light->SetAttenuationRadius(AttenuationRadius * RadiusScale);
	Light->SetCastShadows(bCastShadows);
	Light->SetIntensity(0.f);

	// 소켓 공간의 거리는 메시 스케일을 받으므로 월드 cm인 Distance를 스케일로 나눈다.
	const FName Socket = MeshComp->DoesSocketExist(SocketName) ? SocketName : NAME_None;
	const float Scale = FMath::Max(MeshComp->GetSocketTransform(Socket).GetScale3D().X, KINDA_SMALL_NUMBER);
	Light->SetupAttachment(MeshComp, Socket);
	Light->SetRelativeLocation(LocationOffset + RotationOffset.RotateVector(FVector(Distance / Scale, 0.f, 0.f)));
	Light->RegisterComponent();

	FActiveLight& Active = ActiveLights.Add(MeshComp);
	Active.Light = Light;
	Active.Duration = TotalDuration;
	Active.IntensityScale = IntensityScale;
	UpdateLight(Active);
}

void UknightAnimNotifyState_FireLight::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);
	if (FActiveLight* const Active = ActiveLights.Find(MeshComp))
	{
		Active->Elapsed += FrameDeltaTime;
		UpdateLight(*Active);
	}
}

void UknightAnimNotifyState_FireLight::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	RemoveLight(MeshComp);
}

void UknightAnimNotifyState_FireLight::RemoveLight(USkeletalMeshComponent* MeshComp)
{
	FActiveLight Active;
	if (ActiveLights.RemoveAndCopyValue(MeshComp, Active) && Active.Light.IsValid())
	{
		Active.Light->DestroyComponent();
	}
	// 메시가 먼저 사라진 항목도 정리한다.
	for (auto It = ActiveLights.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UknightAnimNotifyState_FireLight::UpdateLight(const FActiveLight& Active) const
{
	UPointLightComponent* const Light = Active.Light.Get();
	if (!Light)
	{
		return;
	}
	float Envelope = 1.f;
	if (IntensityCurve)
	{
		const float Alpha = Active.Duration > 0.f ? FMath::Clamp(Active.Elapsed / Active.Duration, 0.f, 1.f) : 1.f;
		Envelope = FMath::Max(0.f, IntensityCurve->GetFloatValue(Alpha));
	}
	else
	{
		const float RawIn = FadeIn > 0.f ? FMath::Clamp(Active.Elapsed / FadeIn, 0.f, 1.f) : 1.f;
		const float RawOut = FadeOut > 0.f ? FMath::Clamp((Active.Duration - Active.Elapsed) / FadeOut, 0.f, 1.f) : 1.f;
		const float In = FadeIn > 0.f ? FMath::InterpEaseInOut(0.f, 1.f, RawIn, FadeCurveExponent) : 1.f;
		const float Out = FadeOut > 0.f ? FMath::SmoothStep(0.f, 1.f, RawOut) : 1.f;
		Envelope = FMath::Min(In, Out);
	}
	const float Noise = 0.5f + 0.5f * FMath::PerlinNoise1D(Active.Elapsed * FlickerSpeed);
	Light->SetIntensity(Intensity * Active.IntensityScale * Envelope * (1.f - Flicker * Noise));
}

FString UknightAnimNotifyState_FireLight::GetNotifyName_Implementation() const
{
	return TEXT("Fire Light");
}
