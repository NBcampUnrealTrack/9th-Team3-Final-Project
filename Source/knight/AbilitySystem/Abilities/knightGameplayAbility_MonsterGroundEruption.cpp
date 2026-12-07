#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterGroundEruption.h"

#include "Combat/KnightHapticsBridge.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "KnightCombatHaptics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "UObject/Package.h"
#include "knight.h"

void UknightGameplayAbility_MonsterGroundEruption::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	ScatterPoints.Reset();
	bErupted = false;
	NextWarningBeat = 0;
	bHasWarningCenter = false;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (!IsActive() || !Avatar || !World)
	{
		return;
	}
	// 불길이 솟을 자리를 지금 정해 두어 예고 효과와 실제 불길이 같은 곳에 난다.
	PickScatterPoints();
	WarningCenter = FindGround(Avatar->GetActorTransform().TransformPosition(AreaOffset));
	bHasWarningCenter = true;
	WarningSeed = FMath::FRandRange(0.f, 100.f);
	if (WindupTime <= 0.f)
	{
		return;
	}
	if (WarningDecal)
	{
		// 바닥 데칼은 위에서 아래로 투영한다. 몸 높이와 경사를 덮도록 깊게 둔다.
		// 수명을 WindupTime으로 걸면 타격이 한 프레임만 늦어도 분출 전에 사라지므로, 분출·종료 때 StopWarning이 지운다.
		UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(Avatar, WarningDecal, FVector(800.f, AreaRadius, AreaRadius),
			WarningCenter, FRotator(-90.f, 0.f, 0.f), 0.f);
		if (Decal)
		{
			Decal->SetFadeIn(0.f, WindupTime);
			Decal->SetFadeScreenSize(0.f);
			// 머티리얼에 Seed가 있으면 공격마다 무늬를 바꾼다.
			if (UMaterialInstanceDynamic* const Material = Decal->CreateDynamicMaterialInstance())
			{
				Material->SetScalarParameterValue(TEXT("Seed"), WarningSeed);
				// 차오름은 OnClockAdvanced가 판정 시계로 채운다. 페이드인은 Fill이 없는 머티리얼용으로 남겨 둔다.
				Material->SetScalarParameterValue(TEXT("Fill"), 0.f);
				WarningDecalMaterial = Material;
				static const FName BeatParameters[] = { TEXT("Beat0"), TEXT("Beat1"), TEXT("Beat2") };
				for (int32 Index = 0; Index < UE_ARRAY_COUNT(BeatParameters); ++Index)
				{
					Material->SetScalarParameterValue(BeatParameters[Index], WarningBeats.IsValidIndex(Index) ? WarningBeats[Index] : 2.f);
				}
			}
			WarningDecalComponent = Decal;
		}
	}
	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (WarningEffect && Quality >= WarningEffectMinQuality)
	{
		for (const FVector& Point : ScatterPoints)
		{
			if (UNiagaraComponent* const Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, WarningEffect, Point,
				FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease))
			{
				WarningEffectComponents.Add(Effect);
			}
		}
	}
	if (WarningSound)
	{
		WarningSoundComponent = UGameplayStatics::SpawnSoundAtLocation(Avatar, WarningSound, WarningCenter);
	}
}

void UknightGameplayAbility_MonsterGroundEruption::OnClockAdvanced(float PreviousElapsed)
{
	Super::OnClockAdvanced(PreviousElapsed);
	if (bErupted || WindupTime <= 0.f)
	{
		return;
	}
	// 히트스톱·감속으로 몬스터 시간이 늦어지면 차오름과 박자도 같이 늦어져, 가장자리에 닿는 순간이 곧 분출이 된다.
	const float Fill = FMath::Clamp(GetElapsed() / WindupTime, 0.f, 1.f);
	if (UMaterialInstanceDynamic* const Material = WarningDecalMaterial.Get())
	{
		Material->SetScalarParameterValue(TEXT("Fill"), Fill);
	}
	while (WarningBeats.IsValidIndex(NextWarningBeat) && Fill >= WarningBeats[NextWarningBeat])
	{
		const int32 Index = NextWarningBeat++;
		if (WarningBeats[Index] > 0.f && WarningBeats[Index] < 1.f)
		{
			PlayWarningBeat(Index);
		}
	}
}

void UknightGameplayAbility_MonsterGroundEruption::PlayWarningBeat(int32 Index)
{
	UWorld* const World = GetWorld();
	if (!IsActive() || !World || bErupted)
	{
		return;
	}
	if (WarningBeatEffect)
	{
		const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
		const int32 LastBeatIndex = WarningBeats.Num() - 1;
		if (!bFinalBeatOnlyAtLow || Quality >= 1 || Index == LastBeatIndex)
		{
			for (const FVector& Point : ScatterPoints)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, WarningBeatEffect, Point, FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
			}
		}
	}
	if (WarningBeatSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, WarningBeatSound, WarningCenter, 1.f, 1.f + WarningBeatPitchStep * Index);
	}
}

void UknightGameplayAbility_MonsterGroundEruption::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	StopWarning();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

FVector UknightGameplayAbility_MonsterGroundEruption::FindGround(const FVector& Location) const
{
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	const ACharacter* const Character = Cast<ACharacter>(Avatar);
	const float FootZ = Avatar ? Avatar->GetActorLocation().Z - (Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f) : Location.Z;
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterEruptionGround), false, Avatar);
	const FVector From(Location.X, Location.Y, FootZ + 1500.f);
	const FVector To(Location.X, Location.Y, FootZ - 1500.f);
	if (GetWorld() && GetWorld()->LineTraceSingleByObjectType(Hit, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return Hit.ImpactPoint;
	}
	return FVector(Location.X, Location.Y, FootZ);
}

void UknightGameplayAbility_MonsterGroundEruption::PickScatterPoints()
{
	ScatterPoints.Reset();
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar || !ScatterEffect)
	{
		return;
	}
	// 몸 둘레부터 범위 끝까지 고르게 흩는다. 방향은 등간격에 조금씩 흔든다.
	const FVector Center = Avatar->GetActorTransform().TransformPosition(AreaOffset);
	const float StartAngle = FMath::FRandRange(0.f, 2.f * PI);
	for (int32 Index = 0; Index < ScatterCount; ++Index)
	{
		const float Angle = StartAngle + 2.f * PI * Index / FMath::Max(ScatterCount, 1) + FMath::FRandRange(-0.2f, 0.2f);
		const float Radius = AreaRadius * FMath::Sqrt(FMath::FRandRange(0.15f, 0.9f));
		ScatterPoints.Add(FindGround(Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius));
	}
}

void UknightGameplayAbility_MonsterGroundEruption::StopWarning()
{
	if (UDecalComponent* const Decal = WarningDecalComponent.Get())
	{
		// 처치로 끊기면(처치 연출) 경고 원을 바로 지우지 않고 옅어지게 한다. 판정은 어빌리티와 함께 이미 꺼졌다.
		if (AknightMonsterCharacterBase::IsDefeatedMonster(GetAvatarActorFromActorInfo()))
		{
			Decal->SetFadeOut(0.f, 0.6f, false);
		}
		else
		{
			Decal->DestroyComponent();
		}
	}
	WarningDecalComponent.Reset();
	WarningDecalMaterial.Reset();
	for (const TWeakObjectPtr<UNiagaraComponent>& Effect : WarningEffectComponents)
	{
		if (Effect.IsValid())
		{
			Effect->Deactivate();
		}
	}
	WarningEffectComponents.Reset();
	if (UAudioComponent* const Sound = WarningSoundComponent.Get())
	{
		Sound->FadeOut(0.05f, 0.f);
	}
	WarningSoundComponent.Reset();
}

void UknightGameplayAbility_MonsterGroundEruption::SpawnAfterglow()
{
	// 예고 데칼이 없던 공격(WindupTime 0, 예고 중 데칼 미생성)에는 식는 균열도 없다.
	if (!WarningDecal || AfterglowTime <= 0.f || !WarningDecalComponent.IsValid())
	{
		return;
	}
	if (UknightCombatLibrary::GetEffectsQualityLevel() < AfterglowMinQuality)
	{
		return;
	}
	UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(GetAvatarActorFromActorInfo(), AfterglowDecal ? AfterglowDecal : WarningDecal,
		FVector(800.f, AreaRadius, AreaRadius), WarningCenter, FRotator(-90.f, 0.f, 0.f), 0.f);
	if (!Decal)
	{
		return;
	}
	Decal->SetFadeScreenSize(0.f);
	// 페이드아웃의 1 → 0을 머티리얼이 식는 정도로 읽는다. 데칼만 지우고 주인 액터는 남긴다.
	Decal->SetFadeOut(0.f, AfterglowTime, false);
	if (Decal->GetFadeDuration() <= 0.f)
	{
		// r.Decal.FadeDurationScale이 0이면 페이드가 꺼지므로 수명만 따로 건다.
		Decal->SetLifeSpan(AfterglowTime);
	}
	if (UMaterialInstanceDynamic* const Material = Decal->CreateDynamicMaterialInstance())
	{
		Material->SetScalarParameterValue(TEXT("Seed"), WarningSeed);
		Material->SetScalarParameterValue(TEXT("Cooling"), 1.f);
	}
}

FVector UknightGameplayAbility_MonsterGroundEruption::GetImpactCenter() const
{
	const FVector AreaCenter = Super::GetImpactCenter();
	if (!bHasWarningCenter)
	{
		return AreaCenter;
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: impact at warning center, %.0f cm from the current area center."), *GetName(), FVector::Dist2D(AreaCenter, WarningCenter));
	return FVector(WarningCenter.X, WarningCenter.Y, AreaCenter.Z);
}

void UknightGameplayAbility_MonsterGroundEruption::OnImpact()
{
	Super::OnImpact();

	// ActiveTime 동안 판정은 여러 번 오지만 불길은 첫 타격 한 번만 세운다.
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	UWorld* const World = GetWorld();
	if (bErupted || !Avatar || !World)
	{
		return;
	}
	bErupted = true;
	static const FName GroundFirePackage(TEXT("/Game/Knight/Creatures/Janyeol/Abilities/GA_Janyeol_GroundFire"));
	if (GetClass()->GetOutermost()->GetFName() == GroundFirePackage)
	{
		UKnightHapticsBridge::PlayWorldEvent(Avatar, EKnightHapticEvent::JanyeolGroundFire);
	}
	SpawnAfterglow();
	StopWarning();
	const FVector Ground = bHasWarningCenter ? WarningCenter : FindGround(Avatar->GetActorTransform().TransformPosition(AreaOffset));
	if (EruptionSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, EruptionSound, Ground);
	}
	const int32 Quality = UknightCombatLibrary::GetEffectsQualityLevel();
	for (int32 Index = 0; Index < ImpactEffects.Num(); ++Index)
	{
		if (Index > 0 && Quality < SecondaryImpactEffectsMinQuality)
		{
			continue;
		}
		if (UNiagaraSystem* const Effect = ImpactEffects[Index])
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Ground, FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (!ScatterEffect)
	{
		return;
	}
	if (ScatterPoints.IsEmpty())
	{
		PickScatterPoints();
	}
	const bool bVaryHeight = Quality >= 2;
	const float MinHeightScale = FMath::Min(HighScatterHeightScaleRange.X, HighScatterHeightScaleRange.Y);
	const float MaxHeightScale = FMath::Max(HighScatterHeightScaleRange.X, HighScatterHeightScaleRange.Y);
	for (const FVector& Point : ScatterPoints)
	{
		const FVector ScatterScale = bVaryHeight
			? FVector(1.f, 1.f, FMath::FRandRange(MinHeightScale, MaxHeightScale))
			: LowScatterScale;
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, ScatterEffect, Point, FRotator::ZeroRotator, ScatterScale, true, true, ENCPoolMethod::AutoRelease);
	}
	// 열기는 굴절이라 겹칠수록 비싸다. 고른 자리 중 HeatEffectCount곳에만 고르게 나눠 띄운다.
	const int32 HeatCount = (HeatEffect && Quality >= HeatEffectMinQuality) ? FMath::Min(HeatEffectCount, ScatterPoints.Num()) : 0;
	for (int32 Index = 0; Index < HeatCount; ++Index)
	{
		const FVector& Point = ScatterPoints[Index * ScatterPoints.Num() / HeatCount];
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, HeatEffect, Point, FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
	}
}
