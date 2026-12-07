#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_HeavyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Burn.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Engine/BlockingVolume.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Sound/SoundAttenuation.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Raid/knightRaidGameMode.h"
#include "Sound/SoundBase.h"
#include "NavigationSystem.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
	bool FindFloor(AknightMonsterCharacterBase& Boss, const FVector& At, FVector& Out)
	{
		// Start near the navigable surface so overhead arena geometry cannot mask the floor.
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Boss.GetWorld());
		FNavLocation Floor;
		const bool bProjected = Nav && Nav->ProjectPointToNavigation(At, Floor, FVector(220, 220, 650));
		const FVector Anchor = bProjected ? Floor.Location : At;
		FHitResult Hit;
		const FVector Up(0, 0, bProjected ? 80.f : 400.f);
		if (!Boss.GetWorld()->LineTraceSingleByObjectType(Hit, Anchor + Up, Anchor - FVector(0, 0, 850), FCollisionObjectQueryParams(ECC_WorldStatic),
			FCollisionQueryParams(SCENE_QUERY_STAT(CoreOverloadFloor), false, &Boss)) || !Boss.GetCharacterMovement()->IsWalkable(Hit))
		{
			return false;
		}
		Out = Hit.ImpactPoint;
		return true;
	}

	/**
	 * 위에서 아래로 바닥을 찾는다. 투명벽(BlockingVolume·InvisibleWall 프로필)은 건너뛴다(불길이 투명벽을 타고 올라가지 않게).
	 * 찾으면 Out에 맞은 높이.
	 */
	bool TraceFloorZ(const UWorld& World, const FVector& From, const FVector& To, const FCollisionQueryParams& Params, float& Out)
	{
		TArray<FHitResult> Hits;
		World.LineTraceMultiByObjectType(Hits, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* const Component = Hit.GetComponent();
			const FName Profile = Component ? Component->GetCollisionProfileName() : NAME_None;
			if (Hit.GetActor() && Hit.GetActor()->IsA<ABlockingVolume>()) continue;
			if (Profile == TEXT("InvisibleWall") || Profile == TEXT("InvisibleWallDynamic")) continue;
			Out = Hit.ImpactPoint.Z;
			return true;
		}
		return false;
	}

	/**
	 * From에서 To까지 땅을 따라 걸어가는 길(2m마다 땅 위 1m 높이)이 투명벽(BlockingVolume) 안을 지나는지.
	 * 불기둥을 갈 수 없는 경기장 밖에 놓지 않으려고 쓴다.
	 */
	bool CrossesBlockingVolume(const UWorld& World, const FVector& From, const FVector& To, float ReferenceZ, const FCollisionQueryParams& Params)
	{
		TArray<ABlockingVolume*, TInlineAllocator<8>> Volumes;
		for (TActorIterator<ABlockingVolume> It(&World); It; ++It) Volumes.Add(*It);
		if (Volumes.IsEmpty()) return false;
		const float Length = FVector::Dist2D(From, To);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / 200.f));
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			FVector At = FMath::Lerp(From, To, float(Step) / float(Steps));
			float Z = ReferenceZ;
			TraceFloorZ(World, FVector(At.X, At.Y, ReferenceZ + 1500.f), FVector(At.X, At.Y, ReferenceZ - 1500.f), Params, Z);
			At.Z = Z + 100.f;
			for (const ABlockingVolume* const Volume : Volumes)
			{
				if (Volume->EncompassesPoint(At)) return true;
			}
		}
		return false;
	}

	/** 불 자리 바위·발판 방향: 땅 평면(Normal)에 눕히고 그 위에서 Yaw만큼 돌린다. */
	FQuat VentTilt(const FVector& Normal, float Yaw)
	{
		return FRotationMatrix::MakeFromZX(Normal, FRotator(0.f, Yaw, 0.f).Vector()).ToQuat();
	}

	/** 반복 이펙트를 한 번 띄우고 Seconds 뒤 끈다(잔열 나이아가라는 모두 반복이라 직접 꺼야 한다). */
	UNiagaraComponent* SpawnBriefly(UWorld& World, UNiagaraSystem* Effect, const FVector& Location, float Seconds, float Scale = 1.f)
	{
		UNiagaraComponent* const Component = Effect ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(&World, Effect, Location, FRotator::ZeroRotator,
			FVector(Scale), true, true, ENCPoolMethod::None) : nullptr;
		if (Component)
		{
			FTimerHandle Handle;
			World.GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Component, [Component]() { Component->Deactivate(); }), Seconds, false);
		}
		return Component;
	}

	/** 고리 재질 데칼 하나(바닥을 내려다봄). 원의 반지름·띠 두께는 재질 파라미터로 정한다. */
	UDecalComponent* SpawnRingDecal(UWorld& World, UMaterialInterface* Material, const FVector& Location, float Extent, UMaterialInstanceDynamic*& OutMaterial)
	{
		UDecalComponent* const Decal = Material
			? UGameplayStatics::SpawnDecalAtLocation(&World, Material, FVector(500.f, Extent, Extent), Location, FRotator(-90.f, 0.f, 0.f), 0.f)
			: nullptr;
		OutMaterial = Decal ? Decal->CreateDynamicMaterialInstance() : nullptr;
		return Decal;
	}

	void SetRingParams(UMaterialInstanceDynamic& Material, const FVector& Center, float Radius, float HalfWidth, const FLinearColor& Color,
		float Intensity, float Opacity)
	{
		Material.SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
		Material.SetScalarParameterValue(TEXT("RingRadius"), Radius);
		Material.SetScalarParameterValue(TEXT("HalfWidth"), HalfWidth);
		Material.SetScalarParameterValue(TEXT("GapHalfAngle"), 0.f);
		Material.SetVectorParameterValue(TEXT("Color"), Color);
		Material.SetScalarParameterValue(TEXT("Intensity"), Intensity);
		Material.SetScalarParameterValue(TEXT("Opacity"), Opacity);
	}

	/** 불벽 고리 조각 수: 파동(반지름 최대 40m), 화염지대 경계(최대 28m). */
	constexpr int32 WaveWallSegments = 96;
	constexpr int32 CookEdgeSegments = 96;
	/** 고르지 않은 바닥에서 떠 보이지 않게 조각마다 아래로 묻는 깊이(cm). 재질의 Bury 파라미터와 같다. */
	constexpr float FireWallBury = 100.f;
	/** 불벽 겹 수와 겹 사이(cm). 위쪽이 안으로 꺾이는 띠 재질에서는 두 겹이 나란한 줄 두 개로 보여 한 겹만 세운다. */
	constexpr int32 FireWallLayers = 1;
	constexpr float FireWallLayerGap = 45.f;

	/** 고리 조각을 세울 바닥 높이(위아래로 넓게 찾는다. 사발처럼 가장자리가 높은 경기장 대비). 못 찾으면 기준 높이. */
	float RingGroundZ(const UWorld& World, const FVector& At, float ReferenceZ, const AActor* Ignore)
	{
		float Z = ReferenceZ;
		TraceFloorZ(World, FVector(At.X, At.Y, ReferenceZ + 1500.f), FVector(At.X, At.Y, ReferenceZ - 1500.f),
			FCollisionQueryParams(SCENE_QUERY_STAT(CoreOverloadRing), false, Ignore), Z);
		return Z;
	}

	/** 플레이어 발이 그 자리 바닥에서 떠 있는 높이(cm). 바닥을 못 찾으면 0. */
	float FeetAboveGround(const UWorld& World, const APawn& Player, const AActor* Ignore)
	{
		const FVector Feet = Player.GetActorLocation() - FVector(0.f, 0.f, Player.GetSimpleCollisionHalfHeight());
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CoreOverloadFeet), false, Ignore);
		Params.AddIgnoredActor(&Player);
		float Z = Feet.Z;
		return TraceFloorZ(World, Feet + FVector(0.f, 0.f, 50.f), Feet - FVector(0.f, 0.f, 3000.f), Params, Z) ? Feet.Z - Z : 0.f;
	}

	/**
	 * 바닥 원 둘레에 세우는 불벽 고리: 세운 판(100x100, 기본 SM_Janyeol_FireWallStrip)을 Segments개 인스턴스로 이어 붙인다.
	 * 재질(M_Janyeol_CoreFireWall)은 인스턴스 커스텀 데이터 0번(그 조각의 바닥 높이)으로 불꽃 높이를 재므로 조각마다 바닥 높이가 달라도 된다.
	 * SetFireWallShape로 맞춘다.
	 */
	UInstancedStaticMeshComponent* SpawnFireWall(AActor& Owner, UObject& MaterialOuter, UStaticMesh* Mesh, UMaterialInterface* Material, int32 Segments,
		UMaterialInstanceDynamic*& OutMaterial)
	{
		OutMaterial = nullptr;
		if (!Mesh || !Material || Segments <= 0)
		{
			return nullptr;
		}
		UInstancedStaticMeshComponent* const Wall = NewObject<UInstancedStaticMeshComponent>(&Owner);
		Wall->SetStaticMesh(Mesh);
		Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Wall->SetCastShadow(false);
		Wall->SetUsingAbsoluteLocation(true);
		Wall->SetUsingAbsoluteRotation(true);
		Wall->SetUsingAbsoluteScale(true);
		Wall->SetWorldTransform(FTransform::Identity);
		// 인스턴스마다 0번 = 그 조각의 바닥 높이(Center 기준 cm, 재질이 불꽃 높이를 잰다), 1번 = 겹 번호(불꽃 무늬를 어긋나게).
		Wall->NumCustomDataFloats = 2;
		Wall->RegisterComponent();
		TArray<FTransform> Initial;
		Initial.Init(FTransform(FQuat::Identity, Owner.GetActorLocation(), FVector(0.01f)), Segments * FireWallLayers);
		Wall->AddInstances(Initial, false, true);
		OutMaterial = UMaterialInstanceDynamic::Create(Material, &MaterialOuter);
		Wall->SetMaterial(0, OutMaterial);
		OutMaterial->SetScalarParameterValue(TEXT("Bury"), FireWallBury);
		return Wall;
	}

	/** 고리 조각을 Center 둘레 반지름 Radius에, 각자 그 자리 바닥에서 Height(cm) 높이로 세운다. */
	void SetFireWallShape(UInstancedStaticMeshComponent& Wall, UMaterialInstanceDynamic* Material, const FVector& Center, float Radius, float Height)
	{
		const UWorld* const World = Wall.GetWorld();
		const int32 Count = Wall.GetInstanceCount() / FireWallLayers;
		if (!World || Count <= 0)
		{
			return;
		}
		Radius = FMath::Max(Radius, 1.f);
		const float Total = FMath::Max(Height, 1.f) + FireWallBury;
		// 조각마다 바닥을 찾고, 이웃 조각들과 평균을 내 계단처럼 어긋나지 않게 한다(어긋나면 조각 경계가 세로줄로 보인다).
		// 바닥은 GroundSampleStep 조각마다 한 번만 찾고 사이는 잇는다(파동은 매 프레임 다시 세우므로 찾는 횟수를 줄인다).
		constexpr int32 GroundSampleStep = 3;
		const int32 Samples = FMath::Max(1, Count / GroundSampleStep);
		TArray<float> SampleZ;
		SampleZ.SetNum(Samples);
		for (int32 Sample = 0; Sample < Samples; ++Sample)
		{
			const float Angle = 2.f * PI * (float(Sample * GroundSampleStep) + 0.5f) / float(Count);
			SampleZ[Sample] = RingGroundZ(*World, Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius, Center.Z, Wall.GetOwner());
		}
		TArray<float> Grounds;
		Grounds.SetNum(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float At = float(Index) / float(GroundSampleStep);
			const int32 A = FMath::FloorToInt(At) % Samples;
			Grounds[Index] = FMath::Lerp(SampleZ[A], SampleZ[(A + 1) % Samples], At - FMath::FloorToFloat(At));
		}
		constexpr int32 SmoothSpan = 2;
		TArray<FTransform> Transforms;
		Transforms.Reserve(Count * FireWallLayers);
		for (int32 Layer = 0; Layer < FireWallLayers; ++Layer)
		{
			// 안쪽 겹일수록 조금 작은 원에(반지름이 작으면 안쪽 겹은 생략하듯 아주 작게).
			const float LayerRadius = FMath::Max(Radius - FireWallLayerGap * float(Layer), 1.f);
			const float LayerChord = 2.f * LayerRadius * FMath::Sin(PI / float(Count));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Angle = 2.f * PI * (float(Index) + 0.5f) / float(Count);
				const FVector Radial(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
				const FVector Tangent(-Radial.Y, Radial.X, 0.f);
				// 조각은 현(이웃 두 꼭짓점을 잇는 선)의 가운데에 현 길이 그대로 세운다. 겹치면 겹친 곳이 밝은 세로줄로 보인다.
				FVector Point = Center + Radial * (LayerRadius * FMath::Cos(PI / float(Count)));
				float Ground = 0.f;
				for (int32 Offset = -SmoothSpan; Offset <= SmoothSpan; ++Offset)
				{
					Ground += Grounds[(Index + Offset + Count) % Count];
				}
				Ground /= float(2 * SmoothSpan + 1);
				const int32 Instance = Layer * Count + Index;
				Wall.SetCustomDataValue(Instance, 0, Ground - Center.Z, false);
				Wall.SetCustomDataValue(Instance, 1, float(Layer), false);
				Point.Z = Ground - FireWallBury + Total * 0.5f;
				// 평면 로컬 X = 둘레 방향, 로컬 Y = 위, 로컬 Z(법선) = 바깥.
				const FQuat Rotation = FRotationMatrix::MakeFromXY(Tangent, FVector::UpVector).ToQuat();
				Transforms.Add(FTransform(Rotation, Point, FVector(LayerChord / 100.f, Total / 100.f, 1.f)));
			}
		}
		Wall.BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
			Material->SetScalarParameterValue(TEXT("RingRadius"), Radius);
			Material->SetScalarParameterValue(TEXT("Height"), FMath::Max(Height, 1.f));
		}
	}

	APawn* FirstPlayer(const UWorld& World)
	{
		const APlayerController* const PC = World.GetFirstPlayerController();
		return PC ? PC->GetPawn() : nullptr;
	}

	void ApplyEffectTo(UAbilitySystemComponent& Source, AActor& Target, TSubclassOf<UGameplayEffect> Effect)
	{
		UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Target);
		if (!Effect || !TargetASC || TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead)
			|| TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable))
		{
			return;
		}
		FGameplayEffectContextHandle Context = Source.MakeEffectContext();
		Context.AddInstigator(Source.GetAvatarActor(), Source.GetAvatarActor());
		const FGameplayEffectSpecHandle Spec = Source.MakeOutgoingSpec(Effect, 1.f, Context);
		if (Spec.IsValid())
		{
			Source.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
		}
	}
}

UknightGameplayAbility_JanyeolCoreOverload::UknightGameplayAbility_JanyeolCoreOverload(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	BodyDropMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_BodyDrop.AM_Janyeol_BodyDrop"));
	RoarMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_Roar.AM_Janyeol_Roar"));
	RoarSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Roar_Enrage.S_Janyeol_Roar_Enrage"));
	HurtMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Montages/AM_Janyeol_Hit.AM_Janyeol_Hit"));
	ExhaustedAnim = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Animations/V2/AN_Janyeol_V2_015_idle.AN_Janyeol_V2_015_idle"));
	ExhaustedSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Down_GroggyBreath.S_Janyeol_Down_GroggyBreath"));

	// 노심 타격: 약공격 4타, 대쉬 찌르기, 차지 해방(풀차지만), 무기 스킬.
	// 부위 태그(CoreBreakParts·CoreLockPart)는 태그 목록이 다 읽히기 전이라 여기서 못 만든다. 비어 있으면 시작할 때 채운다(ActivateAbility).
	DeflectCue = knightGameplayTags::GameplayCue_Guard;
	CoreBreakAbilities = {
		TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(TEXT("/Game/Knight/Abilities/GA_Knight_Attack_4.GA_Knight_Attack_4_C"))),
		TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(TEXT("/Game/Knight/Abilities/GA_Knight_RunAttack.GA_Knight_RunAttack_C"))),
		TSoftClassPtr<UGameplayAbility>(FSoftObjectPath(TEXT("/Game/Knight/Abilities/GA_Knight_HeavyAttack.GA_Knight_HeavyAttack_C"))),
	};

	// 화염지대 반지름: 1회차 몸 주변 7.5m, 2회차 17m, 3회차 30.5m(밀려난 거리 실측 약 27m보다 바깥, 착지하면 이미 지대 안).
	CookRadiusByRound = { 750.f, 2300.f, 3800.f };
	CookBurnEffect = UknightGameplayEffect_CoreZoneBurn::StaticClass();
	CookMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreCrackZone.M_Janyeol_CoreCrackZone"));
	CookOverlayMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreLavaFlow.M_Janyeol_CoreLavaFlow"));
	CookHeatEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireHeat.NS_Janyeol_GroundFireHeat"));
	CookIgniteEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireEruption.NS_Janyeol_GroundFireEruption"));

	// 불 뿜는 자리: 새로 넓어진 띠에 0 → 4 → 6개, 닿으면 브레스 화상.
	VentCountByRound = { 0, 7, 10 };
	VentWarnEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireWarning.NS_Janyeol_GroundFireWarning"));
	VentCrackMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Meshes/SM_Janyeol_VentCrack.SM_Janyeol_VentCrack"));
	VentCrackMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_VentCrack.M_Janyeol_VentCrack"));
	VentFireEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_CorePillarLoop.NS_Janyeol_CorePillarLoop"));
	VentViewFadeCollection = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/MPC_Janyeol_CoreOverload.MPC_Janyeol_CoreOverload"));
	VentStartSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_GroundFire_Eruption.S_Janyeol_GroundFire_Eruption"));
	VentFireLoopSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Breath_Fire_Loop.S_Janyeol_Breath_Fire_Loop"));
	GroundBreakSound = FSoftObjectPath(TEXT("/Game/External/__AoeVFX/_GenericSource/SFX/sfx_Hit_hammer_Cue_LavaRock.sfx_Hit_hammer_Cue_LavaRock"));
	GroundBreakAttenuation = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/Audio/ATT_Monster_Voice.ATT_Monster_Voice"));

	// 파동: 처음이 가장 빠르다. 시작 간격 1.8 → 1.6 → 1.4초에서 1초마다 0.06초씩 늘어 최대 3.0 → 2.6 → 2.2초(±25%, 최소 1.4초).
	// 처음 속도 1250 → 1450 → 1650(멀리 갈수록 절반까지 느려짐), 틈 1·2·3개 비율 5:3.5:1.5(하나는 플레이어 쪽 120° 안).
	WaveIntervalByRound = { 1.8f, 1.6f, 1.4f };
	WaveIntervalMaxByRound = { 3.f, 2.6f, 2.2f };
	WaveSpeedByRound = { 1875.f, 2175.f, 2475.f };
	CoreHealthByRound = { 200.f };
	WaveGapCountWeights = { 0.5f, 0.35f, 0.15f };
	WaveBurnEffect = UknightGameplayEffect_CoreHeatBurn::StaticClass();
	WaveMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreWave.M_Janyeol_CoreWave"));
	WaveWallMesh = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Meshes/SM_Janyeol_FireWallStrip.SM_Janyeol_FireWallStrip"));
	WaveWallMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreFireWallBand.M_Janyeol_CoreFireWallBand"));
	WaveSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_GroundFire_Rumble.S_Janyeol_GroundFire_Rumble"));

	// 밀어내기 불 반구.
	DomeMesh = FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	DomeMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreDome.M_Janyeol_CoreDome"));

	CoreGlowEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_BreathCharge.NS_Janyeol_BreathCharge"));
	CoreBurstEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Systems/NS_Janyeol_GroundFireEruption.NS_Janyeol_GroundFireEruption"));
	CoreScreamSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Down_Howl.S_Janyeol_Down_Howl"));
	ShockwaveSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Slam_Heavy_01.S_Janyeol_Slam_Heavy_01"));
	ShockwaveShake = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/Effects/CS_Monster_GroundImpact.CS_Monster_GroundImpact_C"));
	WaveWarnShake = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/Effects/CS_Monster_GroundImpact.CS_Monster_GroundImpact_C"));
	WaveWarnSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Core_Heartbeat.S_Janyeol_Core_Heartbeat"));
	HeatOverlayMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreHeat.M_Janyeol_CoreHeat"));
	HeatRoundColors = { FLinearColor(1.f, 0.04f, 0.01f), FLinearColor(1.f, 0.18f, 0.02f), FLinearColor(1.f, 0.28f, 0.04f) };
	HeatRoundIntensities = { 2.5f, 5.f, 10.f };
	ArmorShedBones = { TEXT("scapula_l"), TEXT("scapula_r"), TEXT("spine_02") };
	ArmorShedEffect = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Shared/VFX/NS_Janyeol_HitScale.NS_Janyeol_HitScale"));
	ArmorShedSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/SC_Janyeol_Part_Break.SC_Janyeol_Part_Break"));
	CoolSound = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/Sounds/S_Janyeol_Death_FireOut.S_Janyeol_Death_FireOut"));
	RingMaterial = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Janyeol/VFX/Materials/M_Janyeol_CoreRing.M_Janyeol_CoreRing"));
}

bool UknightGameplayAbility_JanyeolCoreOverload::CanContinue() const
{
	// 패턴 중(Active), 또는 3회차 뒤 쓰러져 처형을 기다리는 동안(Down 단계 + ExecutionReady).
	return Boss.IsValid() && (Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active)
		|| (Stage == EknightCoreOverloadStage::Down && Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::ExecutionReady)));
}

void UknightGameplayAbility_JanyeolCoreOverload::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !CanContinue())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	FVector Home = Boss->GetHomeLocation();
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Home))
		{
			Home.X = Bounds.GetCenter().X;
			Home.Y = Bounds.GetCenter().Y;
			break;
		}
	}
	if (!FindFloor(*Boss, Home, Center) && !FindFloor(*Boss, Boss->GetHomeLocation(), Center))
	{
		UE_LOG(LogknightAI, Error, TEXT("Core overload: no walkable arena center."));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	Round = 0;
	PatternTime = 0.f;
	bHasLastPlayerLocation = false;
	// 기본 부위: 에너지 핵(노심 노출 중 가슴 뼈)·몸통·양 앞다리, 락온은 에너지 핵.
	if (CoreBreakParts.IsEmpty())
	{
		for (const TCHAR* const Part : { TEXT("Monster.Part.Janyeol.Core"), TEXT("Monster.Part.Janyeol.Body"), TEXT("Monster.Part.Janyeol.ForelegL"),
			TEXT("Monster.Part.Janyeol.ForelegR") })
		{
			CoreBreakParts.AddTag(FGameplayTag::RequestGameplayTag(Part, false));
		}
	}
	if (!CoreLockPart.IsValid())
	{
		CoreLockPart = FGameplayTag::RequestGameplayTag(TEXT("Monster.Part.Janyeol.Core"), false);
		if (!CoreLockPart.IsValid())
		{
			CoreLockPart = FGameplayTag::RequestGameplayTag(TEXT("Monster.Part.Janyeol.Body"), false);
		}
	}
	// 에너지 핵 지점: 가슴 뼈에서 배 쪽으로 CoreDrop만큼(메시 배율을 나눠 로컬 단위로).
	if (USkeletalMeshComponent* const Mesh = Boss->GetMesh(); Mesh && !IsValid(CorePoint))
	{
		CorePoint = NewObject<USceneComponent>(Boss.Get(), TEXT("EnergyCorePoint"));
		CorePoint->SetupAttachment(Mesh, CoreBone);
		CorePoint->SetRelativeLocation(FVector(0.f, 0.f, CoreDrop / FMath::Max(Mesh->GetComponentScale().Z, 0.01f)));
		CorePoint->RegisterComponent();
	}
	RemoveHeat();
	Boss->OnFinalUltimateChanged.AddUniqueDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	// 무적 중 막힌 타격으로 노심 타격을 가려낸다.
	BlockedHitHandle = Boss->OnHitWhileInvulnerable.AddUObject(this, &ThisClass::HandleBlockedHit);
	LastTick = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	StartRound();
}

void UknightGameplayAbility_JanyeolCoreOverload::SetStage(EknightCoreOverloadStage NewStage)
{
	Stage = NewStage;
	StageTime = 0.f;
	bCoreBreakPending = false;
	bPushLaunched = NewStage == EknightCoreOverloadStage::Roar;
	if (NewStage != EknightCoreOverloadStage::CoreExposed)
	{
		FadeOutWaves();
	}
	else
	{
		// 파동 단계: 첫 파동은 조금 뒤에(포효·착지 직후 바로 맞지 않게).
		Ring = 0;
		NextWaveTime = 0.8f;
		// 에너지 핵 체력을 이번 회차 값으로 채운다.
		CoreHealthMax = GetCoreHealthForRound();
		CoreHealth = CoreHealthMax;
	}
	// 노심 노출 동안만 공격이 몸에 닿게 하고(무적이라 피해는 없고 노심 타격 판정만 받는다), 락온은 에너지 핵 하나만.
	if (Boss.IsValid())
	{
		const bool bExposed = NewStage == EknightCoreOverloadStage::CoreExposed || NewStage == EknightCoreOverloadStage::Down;
		Boss->SetUltimateHitWindowOpen(bExposed);
		Boss->SetUltimateLockOnPoint(bExposed ? CoreBone : NAME_None, CoreLockPart, bExposed ? CorePoint.Get() : nullptr);
		// 에너지 핵 부위(DA_Janyeol_Parts)는 이 태그가 있을 때만 드러난다(없으면 몸통으로 맞는다).
		SetCoreExposedTag(bExposed);
	}
	// 노심 노출: 칠 수 있는 동안 가슴이 빛나며 박동한다. 3회차는 장갑이 다 벗겨져 회차 내내 드러나 있다(낮음 품질의 Down에서는 처형 대기 시 빛을 끈다).
	const bool bShowDownCore = NewStage != EknightCoreOverloadStage::Down || UknightCombatLibrary::GetEffectsQualityLevel() >= 1;
	if (NewStage == EknightCoreOverloadStage::CoreExposed || (Round >= RoundCount && NewStage != EknightCoreOverloadStage::Inactive && bShowDownCore))
	{
		StartCoreGlow();
	}
	else
	{
		StopCoreGlow(false);
	}
	OnStageChanged.Broadcast(Stage, Round, Ring);
}

void UknightGameplayAbility_JanyeolCoreOverload::StartRound()
{
	if (!CanContinue() || Round >= RoundCount)
	{
		K2_EndAbility();
		return;
	}
	++Round;
	SetRoundHeat(Round);
	if (Round == 1)
	{
		// 패턴 내내 이 방향을 본다(플레이어를 따라 돌지 않는다).
		APawn* const Player = FirstPlayer(*GetWorld());
		ApproachYaw = Player ? (Player->GetActorLocation() - Center).Rotation().Yaw : Boss->GetActorRotation().Yaw;
		LockedYaw = ApproachYaw;
	}
	Boss->SetActorRotation(FRotator(0.f, LockedYaw, 0.f));
	if (Round == 1)
	{
		// 처음 한 번만 가운데로 몸을 박는다. 착지하면 포효(BeginRoar).
		JumpStart = Boss->GetActorLocation();
		bJumping = true;
		Boss->GetCharacterMovement()->StopMovementImmediately();
		Boss->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
		PlayingMontage = BodyDropMontage.LoadSynchronous();
		Boss->PlayAnimMontage(PlayingMontage);
		SetStage(EknightCoreOverloadStage::BodyDrop);
	}
	else
	{
		// 2·3회차: 점프 없이 바로 파동. 화염지대와 새로 넓어진 띠의 불 뿜는 자리는 밀어내는 포효 때(LaunchPush) 이미 넓혔다.
		if (!bNextRoundGrown)
		{
			GrowForRound(Round);
		}
		bNextRoundGrown = false;
		SetStage(EknightCoreOverloadStage::CoreExposed);
	}
	if (IsActive() && (!Boss.IsValid() || !Boss->StartFinalUltimateRound(Round))) K2_EndAbility();
}

void UknightGameplayAbility_JanyeolCoreOverload::BeginRoar()
{
	// 노심 오버클록: 포효하며 불 반구로 밀어내고, 발밑에서 불길이 확 튀며 주변 땅이 붉게 익기 시작한다.
	LaunchPush(FirstPlayer(*GetWorld()));
	SetCookRadius(CookRadiusByRound.IsValidIndex(Round - 1) ? CookRadiusByRound[Round - 1] : 600.f, true);
	PlaceVents(0.f, CookRadius, VentCountByRound.IsValidIndex(Round - 1) ? VentCountByRound[Round - 1] : 0);
	// 1회차 화염지대도 포효의 불 반구와 함께 퍼진다.
	CookGrowFrom = CookRadiusShown;
	CookGrowAge = 0.f;
	SetStage(EknightCoreOverloadStage::Roar);
}

void UknightGameplayAbility_JanyeolCoreOverload::LaunchPush(APawn* Player)
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	PlayingMontage = RoarMontage.LoadSynchronous();
	if (PlayingMontage)
	{
		Boss->PlayAnimMontage(PlayingMontage);
	}
	if (USoundBase* const Sound = RoarSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Boss->GetActorLocation(), RoarVolume);
	}
	PlayGroundBreak(Boss->GetActorLocation());
	StartShockwave();
	StartDome();
	// 노심을 맞고 밀어내는 포효(1·2회차 끝): 포효와 함께 다음 회차 화염지대가 넓어지고, 날아가는 동안 불 뿜는 자리가 생기기 시작한다.
	if (Stage == EknightCoreOverloadStage::Push && Round < RoundCount)
	{
		GrowForRound(Round + 1);
		bNextRoundGrown = true;
		CookGrowFrom = CookRadiusShown;
		CookGrowAge = 0.f;
	}
	if (Player)
	{
		Push.StartAway(*Boss, *Player, PushSpeed, PushTime);
		// 평평하게 미끄러지지 않게 살짝 띄운다(밀기는 수평으로 계속, 높이는 중력으로 떨어진다).
		if (ACharacter* const Character = Cast<ACharacter>(Player); Character && PushLiftSpeed > 0.f)
		{
			Character->LaunchCharacter(FVector(0.f, 0.f, PushLiftSpeed), false, true);
		}
		// 날아가는 동안은 무적(파동·불기둥·화염지대에 맞지 않게). 착지하고 조금 뒤 풀린다.
		StartPushInvulnerable(*Player);
	}
	bPushLaunched = true;
	bPushCorrected = false;
}

bool UknightGameplayAbility_JanyeolCoreOverload::CorrectPushDistance()
{
	APawn* const Player = FirstPlayer(*GetWorld());
	if (bPushCorrected || !Player || !Boss.IsValid() || PushMinDistance <= 0.f)
	{
		return false;
	}
	bPushCorrected = true;
	const float Distance = FVector::Dist2D(Player->GetActorLocation(), Boss->GetActorLocation());
	if (Distance >= PushMinDistance)
	{
		return false;
	}
	// 모자란 거리만큼 같은 방향(잔열에서 바깥)으로 짧게 더 민다. 무적도 그만큼 늘린다.
	const float Time = FMath::Max(PushCorrectTime, 0.05f);
	Push.StartAway(*Boss, *Player, (PushMinDistance - Distance) / Time, Time);
	StartPushInvulnerable(*Player);
	UE_LOG(LogknightAI, Log, TEXT("Core overload round %d: push fell short (%.0fcm), pushing %.0fcm more"), Round, Distance, PushMinDistance - Distance);
	return true;
}

void UknightGameplayAbility_JanyeolCoreOverload::SetCoreExposedTag(bool bExposed)
{
	UAbilitySystemComponent* const ASC = Boss.IsValid() ? Boss->GetAbilitySystemComponent() : nullptr;
	if (!ASC || bCoreTagApplied == bExposed)
	{
		return;
	}
	if (bExposed)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_CoreExposed);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_CoreExposed);
	}
	bCoreTagApplied = bExposed;
}

FVector UknightGameplayAbility_JanyeolCoreOverload::GetCoreLocation() const
{
	if (IsValid(CorePoint))
	{
		return CorePoint->GetComponentLocation();
	}
	const AknightMonsterCharacterBase* const Monster = Boss.Get();
	return Monster ? (Monster->GetMesh() ? Monster->GetMesh()->GetSocketLocation(CoreBone) : Monster->GetActorLocation()) : FVector::ZeroVector;
}

USceneComponent* UknightGameplayAbility_JanyeolCoreOverload::GetCoreAttachParent(FName& OutSocket) const
{
	if (IsValid(CorePoint))
	{
		OutSocket = NAME_None;
		return CorePoint;
	}
	OutSocket = CoreBone;
	return Boss.IsValid() ? Boss->GetMesh() : nullptr;
}

void UknightGameplayAbility_JanyeolCoreOverload::StartExhausted()
{
	bExhausted = true;
	UAnimInstance* const Anim = Boss.IsValid() && Boss->GetMesh() ? Boss->GetMesh()->GetAnimInstance() : nullptr;
	if (UAnimSequenceBase* const Sequence = ExhaustedAnim.LoadSynchronous(); Anim && Sequence)
	{
		PlayingMontage = Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.35f, 0.25f, ExhaustedPlayRate, 1000);
	}
	if (USoundBase* const Sound = ExhaustedSound.LoadSynchronous(); Sound && Boss.IsValid())
	{
		FName Socket;
		USceneComponent* const Parent = GetCoreAttachParent(Socket);
		ExhaustedAudio = UGameplayStatics::SpawnSoundAttached(Sound, Parent, Socket, FVector::ZeroVector, EAttachLocation::SnapToTarget,
			true, ExhaustedVolume);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::PlayCoreHurt()
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	const FVector Chest = GetCoreLocation();
	// 노심에서 불티가 터지며 비명.
	SpawnBriefly(*World, CoreBurstEffect.LoadSynchronous(), Chest, 1.2f);
	if (USoundBase* const Scream = CoreScreamSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Scream, Chest, CoreScreamVolume);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::Step()
{
	if (!CanContinue())
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTick) * Boss->CustomTimeDilation;
	LastTick = Now;
	if (Delta <= 0.f) return;
	StageTime += Delta;
	// 패턴 내내 같은 방향(몽타주·AI가 돌려도 되돌린다).
	if (!FMath::IsNearlyEqual(Boss->GetActorRotation().Yaw, LockedYaw, 0.5f))
	{
		Boss->SetActorRotation(FRotator(0.f, LockedYaw, 0.f));
	}
	TickCorePresentation(Delta);
	TickHeat(Delta);
	TickDome(Delta);
	PatternTime += Delta;
	TickVents(Delta);
	if (CookRadius > 0.f)
	{
		TickCookedGround(Delta);
	}
	TrackPlayerJump();
	TickPushInvulnerable(Delta);
	TickWaves(Delta);
	switch (Stage)
	{
	case EknightCoreOverloadStage::BodyDrop:
	{
		UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
		if (bJumping)
		{
			// The landing impact notify in the existing BodyDrop montage is at 0.66 montage seconds.
			const float Position = Anim && PlayingMontage && Anim->Montage_IsPlaying(PlayingMontage)
				? Anim->Montage_GetPosition(PlayingMontage) : StageTime;
			const float Alpha = FMath::Clamp(Position / 0.66f, 0.f, 1.f);
			FVector Point = FMath::Lerp(JumpStart, Center + FVector::UpVector * (Boss->GetSimpleCollisionHalfHeight() + 2.f), Alpha);
			Point.Z += 4.f * Alpha * (1.f - Alpha) * 620.f;
			Boss->SetActorLocation(Point, true);
			if (Alpha >= 1.f)
			{
				bJumping = false;
				Boss->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			}
		}
		// 일어나는 끝무렵(남은 0.35초)에 바로 포효로 잇는다(일어나 멀뚱히 서 있지 않게).
		const bool bMontageEnding = !Anim || !PlayingMontage || !Anim->Montage_IsPlaying(PlayingMontage)
			|| Anim->Montage_GetPosition(PlayingMontage) >= PlayingMontage->GetPlayLength() - 0.35f;
		if (!bJumping && bMontageEnding)
		{
			BeginRoar();
		}
		break;
	}
	case EknightCoreOverloadStage::Roar:
	{
		// 밀어내기가 끝나고 포효가 거의 끝나면 파동을 시작한다(몽타주가 길어도 2.4초를 넘기지 않는다).
		TickPushSubstepped(Delta);
		const float Length = PlayingMontage ? PlayingMontage->GetPlayLength() * 0.85f : 1.8f;
		if (!Push.IsActive() && !CorrectPushDistance() && StageTime >= FMath::Min(Length, 2.4f)) SetStage(EknightCoreOverloadStage::CoreExposed);
		break;
	}
	case EknightCoreOverloadStage::Push:
		// 노심을 맞고 아파한 뒤(HurtDuration) 포효하며 밀어낸다. 밀기와 반구가 끝나면 다음 회차.
		if (!bPushLaunched && StageTime >= HurtDuration)
		{
			LaunchPush(PushTarget.Get());
		}
		TickPushSubstepped(Delta);
		if (bPushLaunched && !Push.IsActive() && !CorrectPushDistance() && DomeTime < 0.f) StartRound();
		break;
	case EknightCoreOverloadStage::Down:
		// 4페이즈: 아파함이 끝나면 서서 헐떡인다. 숨소리가 끝나면 다시 낸다.
		if (!bExhausted && StageTime >= HurtDuration)
		{
			StartExhausted();
		}
		if (ExhaustedAudio && !ExhaustedAudio->IsPlaying())
		{
			ExhaustedAudio->Play();
		}
		if (!bExecutionOffered && StageTime >= ExecutionReadyDelay)
		{
			bExecutionOffered = true;
			if (!Boss->FinishFinalUltimate(true))
			{
				// 처형 준비로 넘어가지 못하면 예전처럼 바로 처형으로.
				Boss->BeginFinalExecution(true);
				if (IsActive()) K2_EndAbility();
			}
		}
		break;
	default:
		break;
	}
}

bool UknightGameplayAbility_JanyeolCoreOverload::CanStabCore(APawn* Player, int32 ExpectedRound) const
{
	return Stage == EknightCoreOverloadStage::CoreExposed && Round == ExpectedRound && CanContinue()
		&& IsValid(Player) && Player->IsPlayerControlled() && Player->GetWorld() == GetWorld()
		&& FVector::DistSquared2D(Player->GetActorLocation(), Boss->GetActorLocation()) <= FMath::Square(CoreReach)
		&& FMath::Abs(Player->GetActorLocation().Z - Boss->GetActorLocation().Z) <= Boss->GetSimpleCollisionHalfHeight() + Player->GetSimpleCollisionHalfHeight();
}

bool UknightGameplayAbility_JanyeolCoreOverload::ConfirmCoreStab(APawn* Player, int32 ExpectedRound)
{
	return CanStabCore(Player, ExpectedRound) && ApplyCoreStab(Player, ExpectedRound);
}

bool UknightGameplayAbility_JanyeolCoreOverload::ApplyCoreStab(APawn* Player, int32 ExpectedRound)
{
	if (!IsValid(Player) || !CanContinue() || Stage != EknightCoreOverloadStage::CoreExposed || Round != ExpectedRound) return false;
	if (Round == RoundCount)
	{
		// 3회차: 노심이 버티지 못하고 잔열이 아파한 뒤 서서 헐떡인다(4페이즈, 쓰러지지 않음). 노심에 강한 공격이 맞으면 처형 컷 →
		// 사망 몽타주로 쓰러지며 식고 정산(HandleBlockedHit). 파동·불기둥·화염지대는 모두 천천히 줄어들며 꺼지고 잔열만 남는다.
		FadeOutWaves();
		FadeOutVents();
		FadeOutCookedGround();
		PlayCoreHurt();
		const FVector Chest = GetCoreLocation();
		UE_LOG(LogknightAI, Log, TEXT("Core overload: round 3 core broken at %s, exhausted"), *Chest.ToCompactString());
		PlayingMontage = HurtMontage.LoadSynchronous();
		if (PlayingMontage)
		{
			Boss->PlayAnimMontage(PlayingMontage);
		}
		// 처형 준비(FinishFinalUltimate)는 헐떡임을 ExecutionReadyDelay초 보여 준 뒤에 연다(Step의 Down 단계).
		bExecutionOffered = false;
		SetStage(EknightCoreOverloadStage::Down);
		return true;
	}
	// 1·2회차: 노심이 맞아 비명을 지르며 아파하고(HurtDuration), 그 뒤 포효하며 불 반구로 밀어낸다(Step의 Push 단계).
	FadeOutWaves();
	PlayCoreHurt();
	if (Round == 1)
	{
		ShedArmor();
	}
	PlayingMontage = HurtMontage.LoadSynchronous();
	if (PlayingMontage)
	{
		Boss->PlayAnimMontage(PlayingMontage);
	}
	PushTarget = Player;
	SetStage(EknightCoreOverloadStage::Push);
	return true;
}

bool UknightGameplayAbility_JanyeolCoreOverload::IsCoreBreakAttack(const UGameplayAbility* SourceAbility) const
{
	if (!SourceAbility)
	{
		return false;
	}
	if (bWeaponSkillBreaksCore && SourceAbility->IsA<UknightGameplayAbility_WeaponSkill>())
	{
		return true;
	}
	const UClass* const Class = SourceAbility->GetClass();
	for (const TSoftClassPtr<UGameplayAbility>& Allowed : CoreBreakAbilities)
	{
		const UClass* const AllowedClass = Allowed.LoadSynchronous();
		if (!AllowedClass || !Class->IsChildOf(AllowedClass))
		{
			continue;
		}
		// 차지 해방은 풀차지만.
		if (const UknightGameplayAbility_HeavyAttack* const Heavy = Cast<UknightGameplayAbility_HeavyAttack>(SourceAbility))
		{
			float Charge = 0.f;
			Heavy->GetHapticReleaseAlpha(Charge);
			return Charge >= CoreBreakChargeAlpha;
		}
		return true;
	}
	return false;
}

float UknightGameplayAbility_JanyeolCoreOverload::GetCoreHealthForRound() const
{
	if (CoreHealthByRound.IsEmpty())
	{
		return 0.f;
	}
	return FMath::Max(0.f, CoreHealthByRound[FMath::Clamp(Round - 1, 0, CoreHealthByRound.Num() - 1)]);
}

void UknightGameplayAbility_JanyeolCoreOverload::HandleBlockedHit(AActor* Attacker, const FHitResult& Hit, const UGameplayAbility* SourceAbility,
	float EstimatedDamage)
{
	APawn* const Player = Cast<APawn>(Attacker);
	if (!Boss.IsValid() || (Stage != EknightCoreOverloadStage::CoreExposed && Stage != EknightCoreOverloadStage::Down)
		|| bCoreBreakPending || !Player || !Player->IsPlayerControlled())
	{
		return;
	}
	const FVector Core = GetCoreLocation();
	const FVector Point = Hit.ImpactPoint.IsNearlyZero() ? Hit.Location : Hit.ImpactPoint;
	const float Distance = FVector::Dist2D(Point, Core);
	const FGameplayTag Part = Boss->ResolveHitPart(Hit);
	const bool bOnCore = (CoreBreakParts.IsEmpty() || Part.MatchesAny(CoreBreakParts)) && Distance <= CoreHitRadius;
	const bool bStrong = IsCoreBreakAttack(SourceAbility);
	// 강한 공격이 아닌 핵 타격은 에너지 핵 체력을 깎는다(1~3회차 노심 노출 중, 핵 체력이 켜져 있을 때만).
	bool bCoreDepleted = false;
	if (bOnCore && !bStrong && Stage == EknightCoreOverloadStage::CoreExposed && CoreHealthMax > 0.f)
	{
		CoreHealth = FMath::Max(0.f, CoreHealth - FMath::Max(0.f, EstimatedDamage));
		bCoreDepleted = CoreHealth <= 0.f;
	}
	const bool bAccepted = bOnCore && (bStrong || bCoreDepleted);
	UE_LOG(LogknightAI, Log, TEXT("Core overload round %d: blocked hit by %s on %s, %.0fcm from core (flat), strong %d, damage %.1f, core health %.0f/%.0f -> %s"),
		Round, *GetNameSafe(SourceAbility ? SourceAbility->GetClass() : nullptr), *Part.ToString(), Distance, bStrong ? 1 : 0,
		EstimatedDamage, CoreHealth, CoreHealthMax,
		bAccepted ? (bStrong ? TEXT("core break") : TEXT("core break (core health 0)")) : TEXT("ignored"));
	// 먹히지 않은 공격: 맞은 자리에서 가드처럼 불꽃이 튀고 쇳소리가 난다(같은 공격의 여러 판정은 한 번만).
	const auto PlayDeflect = [this, Player, Point]()
	{
		UAbilitySystemComponent* const BossASC = Boss->GetAbilitySystemComponent();
		const float Now = GetWorld()->GetTimeSeconds();
		if (BossASC && DeflectCue.IsValid() && Now - LastDeflectTime >= DeflectCueGap)
		{
			LastDeflectTime = Now;
			FGameplayCueParameters Cue;
			Cue.Location = Point;
			Cue.Normal = (Player->GetActorLocation() - Point).GetSafeNormal();
			Cue.Instigator = Player;
			Cue.EffectCauser = Player;
			BossASC->ExecuteGameplayCue(DeflectCue, Cue);
		}
	};
	if (!bAccepted)
	{
		PlayDeflect();
		return;
	}
	// 찌르기 컷·처형을 요청하는 동안 원 파동을 멈춘다. 레이드 궁극기가 아니면(미리보기) 바로 적용한다.
	bCoreBreakPending = true;
	FadeOutWaves();
	AknightRaidGameMode* const Raid = GetWorld()->GetAuthGameMode<AknightRaidGameMode>();
	bool bRequested = false;
	if (Raid && Raid->GetUltimateBoss() == Boss.Get())
	{
		bRequested = Raid->TryRequestCoreBreak(Player);
	}
	else if (Stage == EknightCoreOverloadStage::Down)
	{
		// 미리보기: 쓰러진 노심을 치면 바로 처형.
		bRequested = Boss->BeginFinalExecution();
	}
	else
	{
		bRequested = ConfirmCoreStab(Player, Round);
	}
	if (!bRequested && IsActive() && (Stage == EknightCoreOverloadStage::CoreExposed || Stage == EknightCoreOverloadStage::Down))
	{
		// 아직 받을 수 없는 때(4페이즈 헐떡임 초반 등): 튕기는 표시만.
		bCoreBreakPending = false;
		PlayDeflect();
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::SetCookRadius(float Radius, bool bIgnite)
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	CookRadius = Radius;
	if (!CookDecal)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		float MaxRadius = Radius;
		for (const float Each : CookRadiusByRound) MaxRadius = FMath::Max(MaxRadius, Each);
		CookDecal = SpawnRingDecal(*World, CookMaterial.LoadSynchronous(), Center, MaxRadius + 200.f, Material);
		CookMaterialInstance = Material;
		CookRadiusShown = 0.f;
		if (CookMaterialInstance)
		{
			CookMaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
			CookMaterialInstance->SetVectorParameterValue(TEXT("Color"), CookColor);
		}
		if (EffectsQuality >= 2 && CookOverlayOpacity > 0.f)
		{
			UMaterialInstanceDynamic* Overlay = nullptr;
			CookOverlayDecal = SpawnRingDecal(*World, CookOverlayMaterial.LoadSynchronous(), Center, MaxRadius + 200.f, Overlay);
			CookOverlayMaterialInstance = Overlay;
			if (CookOverlayDecal)
			{
				CookOverlayDecal->SetSortOrder(1);
			}
			if (CookOverlayMaterialInstance)
			{
				CookOverlayMaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
				CookOverlayMaterialInstance->SetVectorParameterValue(TEXT("Color"), CookOverlayColor);
				CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), CookOverlayOpacity);
			}
		}
	}
	if (!IsValid(CookEdge) && CookEdgeHeight > 0.f)
	{
		UMaterialInstanceDynamic* EdgeMaterial = nullptr;
		CookEdge = SpawnFireWall(*Boss, *this, WaveWallMesh.LoadSynchronous(), WaveWallMaterial.LoadSynchronous(), CookEdgeSegments, EdgeMaterial);
		CookEdgeRadiusShown = -1.f;
		CookEdgeHeightShown = -1.f;
		CookEdgeMaterialInstance = EdgeMaterial;
		if (CookEdgeMaterialInstance)
		{
			CookEdgeMaterialInstance->SetVectorParameterValue(TEXT("Color"), CookColor);
			CookEdgeMaterialInstance->SetScalarParameterValue(TEXT("Intensity"), CookEdgeIntensity);
			CookEdgeMaterialInstance->SetScalarParameterValue(TEXT("GapCount"), 0.f);
			if (EffectsQuality < 3)
			{
				const float BaseFlameOpacity = CookEdgeMaterialInstance->K2_GetScalarParameterValue(TEXT("FlameOpacity"));
				const float BaseSmokeOpacity = CookEdgeMaterialInstance->K2_GetScalarParameterValue(TEXT("SmokeOpacity"));
				CookEdgeMaterialInstance->SetScalarParameterValue(TEXT("FlameOpacity"), BaseFlameOpacity * (EffectsQuality == 0 ? 0.65f : (EffectsQuality == 1 ? 0.80f : 1.0f)));
				CookEdgeMaterialInstance->SetScalarParameterValue(TEXT("SmokeOpacity"), BaseSmokeOpacity * (EffectsQuality <= 1 ? 0.0f : 0.50f));
			}
		}
	}
	if (!IsValid(CookHeat) && EffectsQuality >= 2)
	{
		if (UNiagaraSystem* const Effect = CookHeatEffect.LoadSynchronous())
		{
			CookHeat = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Center, FRotator::ZeroRotator, FVector(1.5f), false, true, ENCPoolMethod::None);
		}
	}
	if (bIgnite && EffectsQuality >= 2)
	{
		SpawnBriefly(*World, CookIgniteEffect.LoadSynchronous(), Center, 1.2f, 1.6f);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::TickCookedGround(float Delta)
{
	UWorld* const World = GetWorld();
	CookTime += Delta;
	if (bCookFading)
	{
		// 쓰러질 때: 잔열 쪽으로 줄어들며 옅어진다(화상 없음).
		CookFadeAge += Delta;
		const float Alpha = FMath::Clamp(CookFadeAge / FMath::Max(CookFadeTime, 0.05f), 0.f, 1.f);
		const float Left = 1.f - FMath::SmoothStep(0.f, 1.f, Alpha);
		CookRadiusShown = CookFadeFrom * Left;
		if (CookMaterialInstance)
		{
			// 갈라진 땅이 식으며 굳는다(재질의 Cooling·Progress: 1 → 0).
			CookMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), CookRadiusShown);
			CookMaterialInstance->SetScalarParameterValue(TEXT("Cooling"), 1.f);
			CookMaterialInstance->SetScalarParameterValue(TEXT("Progress"), Left);
		}
		if (CookOverlayMaterialInstance)
		{
			CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), CookRadiusShown);
			CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), CookOverlayOpacity * Left);
		}
		if (IsValid(CookEdge))
		{
			SetFireWallShape(*CookEdge, CookEdgeMaterialInstance, Center, FMath::Max(CookRadiusShown, 1.f), FMath::Max(CookEdgeHeight * Left, 1.f));
			CookEdge->SetVisibility(CookRadiusShown > 50.f);
		}
		if (Alpha >= 1.f)
		{
			ClearCookedGround(true);
		}
		return;
	}
	// 화염지대가 넓어질 때는 1초 남짓에 걸쳐 바깥으로 번진다. 밀어내는 포효로 넓힐 때는 불 반구와 같은 빠르기·모양으로 함께 퍼진다.
	if (CookGrowAge >= 0.f)
	{
		CookGrowAge += Delta;
		const float Alpha = FMath::Clamp(CookGrowAge / FMath::Max(DomeDuration, 0.1f), 0.f, 1.f);
		CookRadiusShown = FMath::Lerp(CookGrowFrom, CookRadius, 1.f - FMath::Pow(1.f - Alpha, 3.f));
		if (Alpha >= 1.f) CookGrowAge = -1.f;
	}
	else
	{
		CookRadiusShown = FMath::FInterpTo(CookRadiusShown, CookRadius, Delta, 2.2f);
	}
	// 안쪽은 용암(검게 탄 땅 + 빛나는 금), 경계에는 낮은 불길 줄. 낮음(0)은 일정 밝기, 중간+(1~3)는 숨쉬듯 밝기 변화.
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	const float Breath = EffectsQuality == 0 ? 1.f : (0.85f + 0.15f * FMath::Sin(CookTime * 2.6f));
	if (CookMaterialInstance)
	{
		CookMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), CookRadiusShown);
		CookMaterialInstance->SetScalarParameterValue(TEXT("Intensity"), CookIntensity * Breath);
		CookMaterialInstance->SetScalarParameterValue(TEXT("Scorch"), CookCrackScorch);
		CookMaterialInstance->SetScalarParameterValue(TEXT("CharStrength"), CookCrackChar);
		CookMaterialInstance->SetVectorParameterValue(TEXT("BaseColor"), CookCrackBaseColor);
	}
	if (CookOverlayMaterialInstance)
	{
		CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), CookRadiusShown);
		CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("Intensity"), CookOverlayIntensity * Breath);
	}
	// 반지름이 바뀔 때만 고리를 다시 세운다(조각마다 바닥을 찾으므로).
	if (IsValid(CookEdge) && (FMath::Abs(CookRadiusShown - CookEdgeRadiusShown) > 2.f || CookEdgeHeightShown != CookEdgeHeight))
	{
		SetFireWallShape(*CookEdge, CookEdgeMaterialInstance, Center, CookRadiusShown, CookEdgeHeight);
		CookEdge->SetVisibility(CookRadiusShown > 50.f);
		CookEdgeRadiusShown = CookRadiusShown;
		CookEdgeHeightShown = CookEdgeHeight;
	}
	// 반경 안 플레이어에게 약한 화상(잔열 주변은 오래 머물 수 없는 시간 제한 구역).
	CookBurnAge += Delta;
	if (CookBurnAge >= CookBurnInterval)
	{
		CookBurnAge = 0.f;
		APawn* const Player = FirstPlayer(*World);
		if (Player && Boss->GetAbilitySystemComponent() && FVector::DistSquared2D(Player->GetActorLocation(), Center) <= FMath::Square(CookRadiusShown)
			&& FeetAboveGround(*World, *Player, Boss.Get()) <= 300.f)
		{
			ApplyEffectTo(*Boss->GetAbilitySystemComponent(), *Player, CookBurnEffect);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearCookedGround(bool bDestroy)
{
	if (CookDecal)
	{
		CookDecal->DestroyComponent();
		CookDecal = nullptr;
		CookMaterialInstance = nullptr;
	}
	if (CookOverlayDecal)
	{
		CookOverlayDecal->DestroyComponent();
		CookOverlayDecal = nullptr;
		CookOverlayMaterialInstance = nullptr;
	}
	if (IsValid(CookEdge))
	{
		CookEdge->DestroyComponent();
	}
	CookEdge = nullptr;
	CookEdgeMaterialInstance = nullptr;
	if (IsValid(CookHeat))
	{
		CookHeat->Deactivate();
	}
	CookHeat = nullptr;
	CookRadius = 0.f;
	CookRadiusShown = 0.f;
	bCookFading = false;
}

void UknightGameplayAbility_JanyeolCoreOverload::FadeOutCookedGround()
{
	if (CookRadius <= 0.f || bCookFading)
	{
		return;
	}
	bCookFading = true;
	CookFadeAge = 0.f;
	CookFadeFrom = CookRadiusShown;
	if (IsValid(CookHeat))
	{
		CookHeat->Deactivate();
	}
	CookHeat = nullptr;
}

void UknightGameplayAbility_JanyeolCoreOverload::GrowForRound(int32 ForRound)
{
	const float Previous = CookRadius;
	SetCookRadius(CookRadiusByRound.IsValidIndex(ForRound - 1) ? CookRadiusByRound[ForRound - 1] : CookRadius, true);
	PlaceVents(Previous, CookRadius, VentCountByRound.IsValidIndex(ForRound - 1) ? VentCountByRound[ForRound - 1] : 0);
}

void UknightGameplayAbility_JanyeolCoreOverload::PlaceVents(float PreviousRadius, float Radius, int32 Count)
{
	// 이번 회차 동안 차례로 놓는다(TickVents). 남은 것은 다음 회차가 시작되면 버린다.
	VentBandInner = PreviousRadius + VentRadius + 80.f;
	VentBandOuter = Radius - VentRadius - 80.f;
	VentsToPlace = VentBandOuter > VentBandInner ? FMath::Max(Count, 0) : 0;
	// 띠를 개수만큼 고르게 나눈 칸(시작 각은 무작위)에 하나씩, 나오는 순서는 섞는다.
	VentSectorYaws.Reset();
	VentSectorWidth = 360.f / float(FMath::Max(VentsToPlace, 1));
	const float StartYaw = FMath::FRandRange(0.f, 360.f);
	for (int32 Index = 0; Index < VentsToPlace; ++Index)
	{
		VentSectorYaws.Add(StartYaw + VentSectorWidth * float(Index));
	}
	for (int32 Index = VentSectorYaws.Num() - 1; Index > 0; --Index)
	{
		VentSectorYaws.Swap(Index, FMath::RandRange(0, Index));
	}
	NextVentTime = PatternTime + VentFirstDelay;
	UE_LOG(LogknightAI, Log, TEXT("Core overload round %d: %d fire vents between %.0f and %.0fcm, one every %.1fs"), Round, VentsToPlace,
		PreviousRadius, Radius, VentSpawnInterval);
}

bool UknightGameplayAbility_JanyeolCoreOverload::TryPlaceVent()
{
	UWorld* const World = GetWorld();
	APawn* const Player = World ? FirstPlayer(*World) : nullptr;
	if (!World || !Boss.IsValid() || VentBandOuter <= VentBandInner)
	{
		return false;
	}
	// 조건은 둘만: 플레이어 발밑(VentPlayerClearance)은 비우고, 길목에 불 자리가 모자라면 남은 마지막 것들을 길목에 놓는다.
	// 그 밖에는 고르게 나눈 칸(VentSectorYaws)에 흩뿌린다.
	const float PlayerYaw = Player ? float((Player->GetActorLocation() - Center).Rotation().Yaw) : 0.f;
	// 피할 플레이어 자리: 밀려 날아가는 중이면(무적) 지금 자리 대신 내려앉을 자리(잔열에서 같은 방향으로 최소 PushMinDistance).
	FVector2D Landing(Player ? FVector2D(Player->GetActorLocation()) : FVector2D::ZeroVector);
	if (Player && Push.IsActive())
	{
		const FVector Away = (Player->GetActorLocation() - Center).GetSafeNormal2D();
		Landing = FVector2D(Center + Away * FMath::Max(PushMinDistance, float(FVector::Dist2D(Player->GetActorLocation(), Center))));
	}
	// 길목: 잔열 중심 ~ 플레이어(내려앉을 자리) 선분에서 불 자리 반지름 + 1m 안.
	int32 OnPath = 0;
	if (Player)
	{
		const FVector2D From(Center);
		const FVector2D Line = Landing - From;
		const float LineLength = Line.Size();
		const FVector2D Dir = LineLength > 1.f ? Line / LineLength : FVector2D(1.f, 0.f);
		for (const FFireVent& Other : Vents)
		{
			const FVector2D Offset = FVector2D(Other.Location) - From;
			const float Along = FVector2D::DotProduct(Offset, Dir);
			OnPath += (Other.ShrinkTime < 0.f && Along > 0.f && Along < LineLength && FMath::Abs(FVector2D::CrossProduct(Dir, Offset)) < VentRadius + 100.f) ? 1 : 0;
		}
	}
	const bool bOnPath = Player && OnPath < VentPathCount && VentsToPlace <= VentPathCount - OnPath;
	const float SectorYaw = VentSectorYaws.Num() > 0 ? VentSectorYaws.Pop(EAllowShrinking::No) : FMath::FRandRange(0.f, 360.f);
	for (int32 Try = 0; Try < 60; ++Try)
	{
		// 길목 자리를 30번 못 찾으면 칸 자리로, 칸 안에서 20번 못 찾으면 아무 데나 놓는다.
		// 길목 자리는 새 띠 밖이어도 된다: 1회차 화염지대 바깥 ~ 플레이어(내려앉을 자리)보다 VentPlayerClearance 안쪽.
		const float PathInner = (CookRadiusByRound.IsValidIndex(0) ? CookRadiusByRound[0] : 0.f) + VentRadius + 80.f;
		const float PathOuter = FMath::Min(VentBandOuter, float(FVector2D::Distance(Landing, FVector2D(Center))) - VentPlayerClearance - VentRadius - 20.f);
		const bool bPathTry = bOnPath && Try < 30 && PathOuter > PathInner;
		const bool bSectorTry = !bPathTry && Try < (bOnPath ? 50 : 20);
		const float Inner = bPathTry ? PathInner : VentBandInner;
		const float Outer = bPathTry ? PathOuter : VentBandOuter;
		const float Distance = FMath::Sqrt(FMath::FRandRange(Inner * Inner, Outer * Outer));
		const float Yaw = bPathTry ? PlayerYaw + FMath::FRandRange(-VentPathSpread, VentPathSpread)
			: bSectorTry ? SectorYaw + FMath::FRandRange(-0.4f, 0.4f) * VentSectorWidth : FMath::FRandRange(0.f, 360.f);
		FVector Point = Center + FRotator(0.f, Yaw, 0.f).Vector() * Distance;
		const FVector2D Flat(Point);
		if (Player && FVector2D::Distance(Flat, Landing) < VentPlayerClearance + VentRadius)
		{
			continue;
		}
		bool bTooClose = false;
		for (const FFireVent& Other : Vents)
		{
			bTooClose |= FVector::DistSquared2D(Other.Location, Point) < FMath::Square(VentRadius * 3.f);
		}
		if (bTooClose)
		{
			continue;
		}
		// 턱 거르기: 가운데 + 둘레 8곳 높이로 평면 z = A + B·dx + C·dy를 맞춘다(고르게 둘러 잡아 최소제곱이 간단해진다).
		// 평면에서 VentFlatTolerance보다 벗어난 점이 있으면(턱·꺼진 곳) 버리고, 고른 경사는 통과시켜 그 기울기로 깐다.
		const float SampleRadius = VentStepHalfSize * 1.3f;
		const FCollisionQueryParams FloorParams(SCENE_QUERY_STAT(CoreOverloadVentFloor), false, Boss.Get());
		float Heights[9];
		FVector2D Offsets[9];
		bool bFloorFound = true;
		for (int32 Index = 0; Index < 9 && bFloorFound; ++Index)
		{
			const float Angle = float(Index - 1) * UE_TWO_PI / 8.f;
			Offsets[Index] = Index == 0 ? FVector2D::ZeroVector : FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * SampleRadius;
			const FVector At = Point + FVector(Offsets[Index], 0.f);
			bFloorFound = TraceFloorZ(*World, FVector(At.X, At.Y, Center.Z + 400.f), FVector(At.X, At.Y, Center.Z - 800.f), FloorParams, Heights[Index]);
		}
		if (!bFloorFound)
		{
			continue;
		}
		float A = 0.f, SumX = 0.f, SumY = 0.f, SumXX = 0.f, SumYY = 0.f;
		for (int32 Index = 0; Index < 9; ++Index)
		{
			A += Heights[Index] / 9.f;
			SumX += Heights[Index] * Offsets[Index].X;
			SumY += Heights[Index] * Offsets[Index].Y;
			SumXX += Offsets[Index].X * Offsets[Index].X;
			SumYY += Offsets[Index].Y * Offsets[Index].Y;
		}
		const float B = SumX / SumXX;
		const float C = SumY / SumYY;
		float Bump = 0.f;
		for (int32 Index = 0; Index < 9; ++Index)
		{
			Bump = FMath::Max(Bump, FMath::Abs(Heights[Index] - (A + B * Offsets[Index].X + C * Offsets[Index].Y)));
		}
		const FVector Normal = FVector(-B, -C, 1.f).GetSafeNormal();
		const UCharacterMovementComponent* const PlayerMovement = Player ? Player->FindComponentByClass<UCharacterMovementComponent>() : nullptr;
		const float WalkableZ = PlayerMovement ? PlayerMovement->GetWalkableFloorZ() : 0.71f;
		if (Bump > VentFlatTolerance || Normal.Z < WalkableZ)
		{
			continue;
		}
		// 잔열에서 그 자리까지 투명벽을 지나면(경기장 밖) 버린다.
		if (CrossesBlockingVolume(*World, Center, FVector(Point.X, Point.Y, A), Center.Z, FloorParams))
		{
			continue;
		}
		Point.Z = A;
		FFireVent Vent;
		Vent.Location = Point;
		Vent.Normal = Normal;
		Vent.ShowTime = PatternTime;
		Vent.FireTime = PatternTime + VentWarnTime;
		Vents.Add(Vent);
		return true;
	}
	return false;
}

void UknightGameplayAbility_JanyeolCoreOverload::TickVents(float Delta)
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	// 노심 노출 동안, 그리고 밀어내는 포효 뒤(날아가는 동안) 하나씩 빠르게 차례로 생긴다.
	const bool bCanPlace = (Stage == EknightCoreOverloadStage::CoreExposed && !bCoreBreakPending) || (Stage == EknightCoreOverloadStage::Push && bPushLaunched)
		|| Stage == EknightCoreOverloadStage::Roar;
	if (VentsToPlace > 0 && bCanPlace && PatternTime >= NextVentTime)
	{
		TryPlaceVent();
		--VentsToPlace;
		NextVentTime = PatternTime + VentSpawnInterval;
	}
	if (Vents.IsEmpty())
	{
		return;
	}
	// 불 재질이 카메라와 플레이어 사이의 불을 흐리게 할 수 있게 플레이어 위치를 넘긴다.
	UpdateViewFadePlayerLocation();
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	UMaterialInterface* const RingMat = RingMaterial.LoadSynchronous();
	UNiagaraSystem* const FireEffect = VentFireEffect.LoadSynchronous();
	for (FFireVent& Vent : Vents)
	{
		if (Vent.ShrinkTime >= 0.f)
		{
			// 쓰러질 때: 새 분출을 멈추고(남은 불길은 저절로 사그라든다) 예고 장판은 줄어들며 꺼진다(화상 없음).
			Vent.ShrinkTime += Delta;
			const float Left = 1.f - FMath::Clamp(Vent.ShrinkTime / FMath::Max(VentShrinkTime, 0.05f), 0.f, 1.f);
			if (UMaterialInstanceDynamic* const Material = Vent.Material.Get())
			{
				SetRingParams(*Material, Vent.Location, VentRadius * 0.5f * Left, VentRadius * 0.5f * Left + 10.f, VentWarnColor, 8.f * Left, 0.8f * Left);
			}
			// 바위판은 식으며 땅으로 가라앉는다(밟고 있던 플레이어가 끼지 않게 발판 충돌은 바로 없앤다).
			if (UMaterialInstanceDynamic* const CrackMaterial = Vent.CrackMaterial.Get()) CrackMaterial->SetScalarParameterValue(TEXT("Heat"), EffectsQuality == 0 ? 0.f : Left);
			if (UStaticMeshComponent* const Crack = Vent.Crack.Get()) Crack->SetWorldLocation(Vent.Location - Vent.Normal * (VentCrackSink + 60.f * (1.f - Left)));
			if (AActor* const Step = Vent.Step.Get()) Step->Destroy();
			Vent.Step.Reset();
			if (Left <= 0.f)
			{
				if (UDecalComponent* const Decal = Vent.Decal.Get()) Decal->DestroyComponent();
				if (UStaticMeshComponent* const Crack = Vent.Crack.Get()) Crack->DestroyComponent();
			}
			continue;
		}
		if (!Vent.bShown && PatternTime >= Vent.ShowTime)
		{
			// 장판 예고: 밝은 원이 차오르고 발밑에서 경고 불티.
			Vent.bShown = true;
			UMaterialInstanceDynamic* Material = nullptr;
			Vent.Decal = SpawnRingDecal(*World, RingMat, Vent.Location, VentRadius + 80.f, Material);
			Vent.Material = Material;
			// 용암·파동 데칼보다 위에 그린다(같은 순서면 용암에 덮여 안 보인다).
			if (UDecalComponent* const Decal = Vent.Decal.Get()) Decal->SetSortOrder(10);
			// 바닥이 깨져 들린 바위판(있으면 땅 밑 불티 대신). 방향은 자리마다 다르게.
			UStaticMesh* const CrackMesh = VentCrackMesh.LoadSynchronous();
			if (CrackMesh && Boss.IsValid())
			{
				UStaticMeshComponent* const Crack = NewObject<UStaticMeshComponent>(Boss.Get());
				Crack->SetStaticMesh(CrackMesh);
				// 보이기만 한다(밟는 건 불이 솟을 때 까는 사각형 발판 Step).
				Crack->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Crack->SetCastShadow(false);
				// 용암·예고 데칼이 바위 위에 찍히면 바위가 땅처럼 보인다.
				Crack->SetReceivesDecals(false);
				Crack->SetUsingAbsoluteLocation(true);
				Crack->SetUsingAbsoluteRotation(true);
				Crack->SetUsingAbsoluteScale(true);
				Crack->RegisterComponent();
				Vent.CrackYaw = FMath::FRandRange(0.f, 360.f);
				Crack->SetWorldTransform(FTransform(VentTilt(Vent.Normal, Vent.CrackYaw), Vent.Location - Vent.Normal * (VentCrackSink + 60.f),
					FVector(VentRadius * VentCrackScale / 100.f, VentRadius * VentCrackScale / 100.f, VentCrackHeightScale / 100.f)));
				if (UMaterialInterface* const CrackMat = VentCrackMaterial.LoadSynchronous())
				{
					UMaterialInstanceDynamic* const CrackMaterial = UMaterialInstanceDynamic::Create(CrackMat, this);
					CrackMaterial->SetScalarParameterValue(TEXT("Heat"), 0.f);
					Crack->SetMaterial(0, CrackMaterial);
					Vent.CrackMaterial = CrackMaterial;
				}
				Vent.Crack = Crack;
			}
			else if (UNiagaraSystem* const Effect = VentWarnEffect.LoadSynchronous())
			{
				Vent.Warning = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Vent.Location, FRotator::ZeroRotator,
					FVector(VentRadius / 300.f), true, true, ENCPoolMethod::None);
			}
		}
		if (Vent.bShown && !Vent.bFiring)
		{
			const float Alpha = FMath::Clamp((PatternTime - Vent.ShowTime) / FMath::Max(VentWarnTime, 0.05f), 0.f, 1.f);
			if (UMaterialInstanceDynamic* const Material = Vent.Material.Get())
			{
				// 가운데부터 차오르는 원(띠 두께로 채운다).
				SetRingParams(*Material, Vent.Location, VentRadius * 0.5f * Alpha, VentRadius * 0.5f * Alpha + 10.f, VentWarnColor, 6.f + 6.f * Alpha, 0.5f + 0.4f * Alpha);
			}
			// 전조: 처음엔 바닥 원(금)만 달아오르고, 30%부터 바위판이 땅 밑에서 들썩이며(떨림) 천천히 밀려 올라와 다 올라오면 불이 솟는다.
			// 바위 열기는 올라오는 동안 판 아래·구멍부터 달아오른다(낮음(0)은 바위 발판 실루엣을 위해 균열광 끔).
			const float Rise = FMath::SmoothStep(0.3f, 1.f, Alpha);
			if (UMaterialInstanceDynamic* const CrackMaterial = Vent.CrackMaterial.Get())
			{
				CrackMaterial->SetScalarParameterValue(TEXT("Heat"), EffectsQuality == 0 ? 0.f : FMath::SmoothStep(0.15f, 1.f, Alpha));
			}
			if (UStaticMeshComponent* const Crack = Vent.Crack.Get())
			{
				const float Shake = (1.f - Rise) * Rise * 4.f;
				const FVector Jitter(FMath::FRandRange(-6.f, 6.f) * Shake, FMath::FRandRange(-6.f, 6.f) * Shake, FMath::FRandRange(-4.f, 4.f) * Shake);
				// 땅 기울기에 눕힌 방향에서 조금씩 흔든다.
				const FQuat Wobble = VentTilt(Vent.Normal, Vent.CrackYaw) * FQuat(FRotator(FMath::FRandRange(-2.5f, 2.5f) * Shake, 0.f, FMath::FRandRange(-2.5f, 2.5f) * Shake));
				Crack->SetWorldLocationAndRotation(Vent.Location - Vent.Normal * (VentCrackSink + 60.f * (1.f - Rise)) + Jitter, Wobble);
			}
		}
		if (Vent.bShown && !Vent.bFiring && PatternTime >= Vent.FireTime)
		{
			Vent.bFiring = true;
			Vent.NextEruptTime = PatternTime;
			if (UNiagaraComponent* const Warning = Vent.Warning.Get()) Warning->Deactivate();
			if (UStaticMeshComponent* const Crack = Vent.Crack.Get())
			{
				Crack->SetWorldLocationAndRotation(Vent.Location - Vent.Normal * VentCrackSink, VentTilt(Vent.Normal, Vent.CrackYaw));
			}
			// 다 올라온 뒤(불이 솟을 때)부터 계단처럼 밟고 올라선다: 바위 방향에 맞춘 사각형 충돌 하나(플레이어만 막는다).
			// 잔열(폰)의 컴포넌트면 그 위에 선 플레이어가 튕겨 나가므로 땅처럼 따로 띄운 액터에 단다.
			if (Vent.Crack.IsValid())
			{
				// 땅 기울기에 맞춰 눕힌다(경사면에서 내리막 쪽이 떠 보이지 않게).
				const FTransform StepTransform(VentTilt(Vent.Normal, Vent.CrackYaw), Vent.Location + Vent.Normal * (VentStepHeight * 0.5f));
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (AActor* const StepActor = World->SpawnActor<AActor>(AActor::StaticClass(), StepTransform, Params))
				{
					UBoxComponent* const Step = NewObject<UBoxComponent>(StepActor);
					Step->SetBoxExtent(FVector(VentStepHalfSize, VentStepHalfSize, VentStepHeight * 0.5f), false);
					Step->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
					Step->SetCollisionResponseToAllChannels(ECR_Ignore);
					Step->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
					Step->CanCharacterStepUpOn = ECB_Yes;
					Step->SetGenerateOverlapEvents(false);
					StepActor->SetRootComponent(Step);
					Step->RegisterComponent();
					StepActor->SetActorTransform(StepTransform);
					// 플레이어가 밀려 날아가는 중이면 꺼진 채로 깐다(내려앉고 무적이 풀릴 때 켜짐).
					if (bVentStepsOff)
					{
						StepActor->SetActorEnableCollision(false);
					}
					Vent.Step = StepActor;
				}
			}
			if (USoundBase* const Sound = VentStartSound.LoadSynchronous())
			{
				UGameplayStatics::PlaySoundAtLocation(World, Sound, Vent.Location, VentStartVolume);
			}
			// 바위가 다 올라와 불이 솟는 순간: 땅 부서지는 소리 + 타는 동안 반복 불소리(쓰러질 때 줄여 끈다).
			PlayGroundBreak(Vent.Location);
			if (USoundBase* const Loop = VentFireLoopSound.LoadSynchronous())
			{
				Vent.FireLoop = UGameplayStatics::SpawnSoundAtLocation(World, Loop, Vent.Location, FRotator::ZeroRotator, VentFireLoopVolume);
			}
			// 불이 솟으면 장판 예고는 지운다(불길만 남는다).
			if (UDecalComponent* const Decal = Vent.Decal.Get())
			{
				Decal->DestroyComponent();
			}
			Vent.Decal.Reset();
			Vent.Material.Reset();
		}
		// 불을 뿜는 자리: 분출 이펙트를 VentEruptInterval마다 겹쳐 띄워(각각 VentEruptLife초 뒤 끔) 계속 쏟아져 보이게 한다.
		if (Vent.bFiring && FireEffect && PatternTime >= Vent.NextEruptTime)
		{
			Vent.NextEruptTime = PatternTime + VentEruptInterval;
			// 처음 세 번은 작게(40% → 70% → 100%) 띄워 불이 땅에서 솟아오르듯 커진다.
			const float Grow = FMath::Min(1.f, 0.4f + 0.3f * float(Vent.EruptCount));
			++Vent.EruptCount;
			SpawnBriefly(*World, FireEffect, Vent.Location, VentEruptLife, VentRadius / 300.f * Grow);
		}
	}
	Vents.RemoveAll([this](const FFireVent& Vent) { return Vent.ShrinkTime >= VentShrinkTime; });
	{
		constexpr float MaxStep = 1.f / 60.f;
		for (float Left = Delta; Left > 0.f && VentPush.IsActive(); Left -= MaxStep)
		{
			VentPush.Tick(FMath::Min(Left, MaxStep));
		}
	}
	// 불을 뿜는 자리에 닿으면: 한 번에 큰 피해 + 맞는 경직과 함께 바깥으로 살짝 밀리고 화상(화염지대의 약한 화상과 구분되게).
	// 구르기(무적)는 피하고, 막으면 밀리지 않고 그로기만 크다. 맞은 뒤 VentHitCooldown초 동안은 다시 맞지 않는다.
	APawn* const Player = FirstPlayer(*World);
	if (Player && Boss->GetAbilitySystemComponent() && PatternTime >= VentHitReadyTime)
	{
		for (const FFireVent& Vent : Vents)
		{
			if (!Vent.bFiring || Vent.ShrinkTime >= 0.f
				|| FVector::DistSquared2D(Player->GetActorLocation(), Vent.Location) > FMath::Square(VentRadius + Player->GetSimpleCollisionRadius())
				|| FMath::Abs(Player->GetActorLocation().Z - Vent.Location.Z) > 500.f)
			{
				continue;
			}
			VentHitReadyTime = PatternTime + VentHitCooldown;
			UAbilitySystemComponent* const PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
			const bool bGuarding = PlayerASC && PlayerASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding);
			const FVector Away = (Player->GetActorLocation() - Vent.Location).GetSafeNormal2D();
			FknightMeleeHitParams Hit;
			Hit.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
			Hit.BaseDamage = VentHitDamage;
			Hit.MotionValue = 0.f;
			Hit.PoiseDamage = bGuarding ? WavePoiseOnGuard : VentPoiseOnHit;
			Hit.bKnockdown = false;
			Hit.bCanBeParried = false;
			Hit.HitStopDuration = 0.f;
			FHitResult Contact(Player, Cast<UPrimitiveComponent>(Player->GetRootComponent()), Player->GetActorLocation(), -Away);
			const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Contact, Hit, this);
			if (Outcome == EknightHitOutcome::Hit)
			{
				ApplyEffectTo(*Boss->GetAbilitySystemComponent(), *Player, VentBurnEffect);
				// 바깥으로 살짝 밀어내기(포효 밀기와 같은 방식, 맞는 동작이 속도를 덮어써도 밀린다). 불기둥 한가운데면 잔열 반대쪽으로.
				const FVector Dir = Away.IsNearlyZero() ? (Player->GetActorLocation() - Center).GetSafeNormal2D() : Away;
				VentPush.StartDirection(*Boss, *Player, Dir, VentPushOut, VentPushTime);
			}
			UE_LOG(LogknightAI, Log, TEXT("Core overload round %d: fire vent hit player -> %s"), Round, *UEnum::GetValueAsString(Outcome));
			break;
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::PlayGroundBreak(const FVector& Location)
{
	UWorld* const World = GetWorld();
	USoundBase* const Sound = GroundBreakSound.LoadSynchronous();
	if (World && Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Location, GroundBreakVolume, 1.f, 0.f, GroundBreakAttenuation.LoadSynchronous());
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearVents()
{
	for (const FFireVent& Vent : Vents)
	{
		if (UDecalComponent* const Decal = Vent.Decal.Get()) Decal->DestroyComponent();
		if (UNiagaraComponent* const Warning = Vent.Warning.Get()) Warning->Deactivate();
		if (UStaticMeshComponent* const Crack = Vent.Crack.Get()) Crack->DestroyComponent();
		if (AActor* const Step = Vent.Step.Get()) Step->Destroy();
		if (UAudioComponent* const Loop = Vent.FireLoop.Get()) Loop->FadeOut(0.3f, 0.f);
	}
	Vents.Reset();
	VentsToPlace = 0;
}

void UknightGameplayAbility_JanyeolCoreOverload::FadeOutVents()
{
	for (int32 Index = Vents.Num() - 1; Index >= 0; --Index)
	{
		FFireVent& Vent = Vents[Index];
		if (!Vent.bShown)
		{
			Vents.RemoveAt(Index);
			continue;
		}
		if (Vent.ShrinkTime < 0.f)
		{
			Vent.ShrinkTime = 0.f;
			if (UNiagaraComponent* const Warning = Vent.Warning.Get()) Warning->Deactivate();
			if (UAudioComponent* const Loop = Vent.FireLoop.Get()) Loop->FadeOut(FMath::Max(VentShrinkTime, 0.05f), 0.f);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::UpdateViewFadePlayerLocation() const
{
	UWorld* const World = GetWorld();
	UMaterialParameterCollection* const ViewFade = World ? VentViewFadeCollection.LoadSynchronous() : nullptr;
	const APawn* const ViewPawn = ViewFade ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
	if (ViewPawn)
	{
		UKismetMaterialLibrary::SetVectorParameterValue(World, ViewFade, TEXT("PlayerLocation"), FLinearColor(ViewPawn->GetActorLocation()));
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::LaunchWave()
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	FFireWave Wave;
	Wave.Speed = WaveSpeedByRound.IsValidIndex(Round - 1) ? WaveSpeedByRound[Round - 1] : 1300.f;
	// 틈 개수: 비율대로 1~3개(최소 1개). 위치는 랜덤이되 서로 70° 이상 떨어지게.
	float Total = 0.f;
	for (const float Weight : WaveGapCountWeights) Total += FMath::Max(Weight, 0.f);
	int32 GapCount = 1;
	if (Total > 0.f)
	{
		float Pick = FMath::FRandRange(0.f, Total);
		for (int32 Index = 0; Index < WaveGapCountWeights.Num(); ++Index)
		{
			Pick -= FMath::Max(WaveGapCountWeights[Index], 0.f);
			if (Pick <= 0.f)
			{
				GapCount = Index + 1;
				break;
			}
		}
	}
	GapCount = FMath::Clamp(GapCount, 1, 3);
	// 첫 틈: 핵 가까이 붙어 있으면 거의 정확히 플레이어 쪽에, 그 파동의 틈을 넓혀서 낸다.
	// 멀리 있으면 플레이어 자리는 비키게(가만히 있으면 반드시 맞는다) 내되, 파동이 닿기 전에 걸어서 갈 수 있는 거리 안에 낸다:
	// 플레이어 자리에서 둘레를 따라 [틈 반폭 + 몸 + WaveGapStandMargin, 파동이 닿는 시간 x WaveGapReachSpeed x WaveGapReachRatio] 사이.
	// (그 둘이 뒤집히면 = 너무 가깝거나 파동이 빠르면 비킬 수 있는 가장 가까운 자리.) 다른 틈도 플레이어 자리는 비운다.
	float PlayerYaw = 0.f;
	float PlayerAvoidHalf = 0.f;
	const APawn* const Player = FirstPlayer(*World);
	if (Player)
	{
		const bool bNearCore = IsPlayerNearCore();
		const FVector Offset = Player->GetActorLocation() - Center;
		const float Distance = FMath::Max(float(Offset.Size2D()), 100.f);
		PlayerYaw = float(Offset.GetSafeNormal2D().Rotation().Yaw);
		Wave.GapScale = bNearCore ? WaveNearCoreGapScale : 1.f;
		if (bNearCore)
		{
			Wave.GapYaws.Add(FRotator::NormalizeAxis(PlayerYaw + FMath::FRandRange(-WaveNearCoreGapAngle, WaveNearCoreGapAngle)));
		}
		else
		{
			const float GapHalfDeg = FMath::Min(GapHalfAngleAt(Distance), 30.f);
			const float BodyDeg = FMath::RadiansToDegrees((Player->GetSimpleCollisionRadius() + WaveGapStandMargin) / Distance);
			PlayerAvoidHalf = GapHalfDeg + BodyDeg;
			// 파동이 플레이어 자리까지 오는 시간(퍼질수록 느려지므로 평균 속도로 어림).
			const float AvgSpeed = FMath::Max(Wave.Speed * FMath::Lerp(1.f, WaveEndSpeedRatio, 0.5f * FMath::Clamp(Distance / WaveReach, 0.f, 1.f)), 1.f);
			const float ReachDeg = FMath::RadiansToDegrees(Distance / AvgSpeed * WaveGapReachSpeed * WaveGapReachRatio / Distance) + GapHalfDeg;
			const float MaxDeg = FMath::Min(FMath::Max(ReachDeg, PlayerAvoidHalf + 1.f), WaveGapNearPlayerHalfAngle);
			const float MinDeg = FMath::Min(PlayerAvoidHalf, MaxDeg);
			const float Side = FMath::RandBool() ? 1.f : -1.f;
			Wave.GapYaws.Add(FRotator::NormalizeAxis(PlayerYaw + Side * FMath::FRandRange(MinDeg, MaxDeg)));
		}
	}
	for (int32 Try = 0; Try < 40 && Wave.GapYaws.Num() < GapCount; ++Try)
	{
		const float Yaw = FMath::FRandRange(-180.f, 180.f);
		bool bApart = !Player || PlayerAvoidHalf <= 0.f || FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, PlayerYaw)) >= PlayerAvoidHalf;
		for (const float Other : Wave.GapYaws)
		{
			bApart &= FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Other)) >= 70.f;
		}
		if (bApart) Wave.GapYaws.Add(Yaw);
	}
	UMaterialInstanceDynamic* Material = nullptr;
	Wave.Decal = SpawnRingDecal(*World, WaveMaterial.LoadSynchronous(), Center, WaveReach + WaveHalfWidth + 300.f, Material);
	Wave.Material = Material;
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (UDecalComponent* const Decal = Wave.Decal.Get()) Decal->SetSortOrder(5);
	if (Material)
	{
		const float TrailLengthScale = EffectsQuality == 0 ? 0.f : (EffectsQuality == 1 ? 0.45f : 1.f);
		const float TrailGlowScale = EffectsQuality == 0 ? 0.f : (EffectsQuality == 1 ? 0.75f : 1.f);
		Material->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
		Material->SetVectorParameterValue(TEXT("Color"), WaveColor);
		Material->SetScalarParameterValue(TEXT("Intensity"), WaveIntensity);
		Material->SetScalarParameterValue(TEXT("HalfWidth"), WaveHalfWidth);
		Material->SetScalarParameterValue(TEXT("GapHalfAngle"), GapHalfAngleAt(0.f));
		Material->SetScalarParameterValue(TEXT("GapCount"), float(Wave.GapYaws.Num()));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Material->SetScalarParameterValue(*FString::Printf(TEXT("GapYaw%d"), Index), Wave.GapYaws.IsValidIndex(Index) ? Wave.GapYaws[Index] : 0.f);
		}
		// 지나간 흔적(그을림)과 틈 길 표시(파동 앞 바닥의 어두운 줄).
		Material->SetScalarParameterValue(TEXT("TrailLength"), WaveTrailLength * TrailLengthScale);
		Material->SetScalarParameterValue(TEXT("TrailGlow"), WaveTrailGlow * TrailGlowScale);
		Material->SetScalarParameterValue(TEXT("LaneLength"), WaveGapLaneLength);
		Material->SetScalarParameterValue(TEXT("LaneOpacity"), WaveGapLaneOpacity);
	}
	// 불벽: 같은 틈을 비우고 위로 타오르는 원기둥 벽.
	UMaterialInstanceDynamic* WallMaterial = nullptr;
	Wave.Wall = SpawnFireWall(*Boss, *this, WaveWallMesh.LoadSynchronous(), WaveWallMaterial.LoadSynchronous(), WaveWallSegments, WallMaterial);
	Wave.WallMaterial = WallMaterial;
	// 반투명끼리는 중심 거리로 그리는 순서를 정하는데 파동 고리 중심은 잔열 한가운데라, 뒤에 있는 파동이 (카메라가 반투명하게 만든) 잔열·불기둥 위에
	// 덮일 때가 있다. 파동을 다른 반투명보다 먼저 그려 잔열·불기둥이 늘 위에 오게 한다.
	if (UInstancedStaticMeshComponent* const WallComponent = Wave.Wall.Get())
	{
		WallComponent->SetTranslucentSortPriority(-1);
	}
	if (WallMaterial)
	{
		const float WallIntensityScale = EffectsQuality == 0 ? 0.80f : (EffectsQuality == 1 ? 0.90f : 1.f);
		WallMaterial->SetVectorParameterValue(TEXT("Color"), WaveColor);
		WallMaterial->SetScalarParameterValue(TEXT("Intensity"), WaveWallIntensity * WallIntensityScale);
		if (EffectsQuality < 3)
		{
			const float BaseFlameOpacity = WallMaterial->K2_GetScalarParameterValue(TEXT("FlameOpacity"));
			const float BaseSmokeOpacity = WallMaterial->K2_GetScalarParameterValue(TEXT("SmokeOpacity"));
			WallMaterial->SetScalarParameterValue(TEXT("FlameOpacity"), BaseFlameOpacity * (EffectsQuality == 0 ? 0.65f : (EffectsQuality == 1 ? 0.80f : 1.f)));
			WallMaterial->SetScalarParameterValue(TEXT("SmokeOpacity"), BaseSmokeOpacity * (EffectsQuality <= 1 ? 0.f : 0.50f));
		}
		WallMaterial->SetScalarParameterValue(TEXT("GapHalfAngle"), GapHalfAngleAt(0.f));
		WallMaterial->SetScalarParameterValue(TEXT("GapCount"), float(Wave.GapYaws.Num()));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			WallMaterial->SetScalarParameterValue(*FString::Printf(TEXT("GapYaw%d"), Index), Wave.GapYaws.IsValidIndex(Index) ? Wave.GapYaws[Index] : 0.f);
		}
		// 파동 불벽은 위쪽이 바깥(진행 방향)으로 숙는다(재질 BendIn이 음수면 바깥으로 휜다).
		WallMaterial->SetScalarParameterValue(TEXT("BendIn"), -WaveWallLean);
		SetFireWallShape(*Wave.Wall, WallMaterial, Center, 1.f, WaveWallHeight * 0.3f);
	}
	if (USoundBase* const Sound = WaveSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Center, WaveSoundVolume);
	}
	PlayGroundBreak(Center);
	FireWaves.Add(MoveTemp(Wave));
	++Ring;
}

void UknightGameplayAbility_JanyeolCoreOverload::TickWaves(float Delta)
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	if (!FireWaves.IsEmpty())
	{
		UpdateViewFadePlayerLocation();
	}
	for (int32 WaveIndex = FireWaves.Num() - 1; WaveIndex >= 0; --WaveIndex)
	{
		FFireWave& Wave = FireWaves[WaveIndex];
		if (Wave.FadeTime >= 0.f)
		{
			// 노심이 맞거나 쓰러질 때: 그 자리에 멈춰 판정 없이 낮아지며 옅어진다.
			Wave.FadeTime += Delta;
			const float Left = 1.f - FMath::Clamp(Wave.FadeTime / FMath::Max(WaveFadeTime, 0.05f), 0.f, 1.f);
			const float Fade = WaveOpacityAt(Wave.Radius) * Left;
			if (UMaterialInstanceDynamic* const Material = Wave.Material.Get())
			{
				Material->SetScalarParameterValue(TEXT("Opacity"), Fade);
			}
			if (UInstancedStaticMeshComponent* const Wall = Wave.Wall.Get())
			{
				SetFireWallShape(*Wall, Wave.WallMaterial.Get(), Center, FMath::Max(Wave.Radius, 1.f), FMath::Max(WaveHeightAt(Wave.Radius) * Left, 1.f));
				if (UMaterialInstanceDynamic* const WallMaterial = Wave.WallMaterial.Get())
				{
					WallMaterial->SetScalarParameterValue(TEXT("Opacity"), Fade);
				}
			}
			if (Left <= 0.f)
			{
				if (UDecalComponent* const Decal = Wave.Decal.Get()) Decal->DestroyComponent();
				if (UInstancedStaticMeshComponent* const Wall = Wave.Wall.Get()) Wall->DestroyComponent();
				FireWaves.RemoveAt(WaveIndex);
			}
			continue;
		}
		const float OldRadius = Wave.Radius;
		// 멀리 퍼질수록 느려진다(WaveReach에서 처음의 WaveEndSpeedRatio배).
		const float Speed = Wave.Speed * FMath::Lerp(1.f, WaveEndSpeedRatio, FMath::Clamp(Wave.Radius / WaveReach, 0.f, 1.f));
		Wave.Radius = FMath::Min(WaveReach, Wave.Radius + Delta * Speed);
		// 틈 너비는 반지름과 상관없이 같게(멀리 갈수록 각이 작아진다).
		const float GapHalf = FMath::Min(GapHalfAngleAt(Wave.Radius) * Wave.GapScale, 30.f);
		const auto InGap = [&Wave, GapHalf](float Yaw)
		{
			for (const float GapYaw : Wave.GapYaws)
			{
				if (FMath::Abs(FMath::FindDeltaAngleDegrees(GapYaw, Yaw)) <= GapHalf) return true;
			}
			return false;
		};
		// 판정: 띠가 플레이어를 지나가는 순간(틈이 아니면) 한 번.
		for (auto It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APawn* const Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
			if (!Player || Wave.Contacts.Contains(Player)) continue;
			const FVector Offset = Player->GetActorLocation() - Center;
			const float Distance = Offset.Size2D();
			const float Before = Wave.PreviousDistances.FindRef(Player, Distance) - OldRadius;
			Wave.PreviousDistances.Add(Player, Distance);
			const float After = Distance - Wave.Radius;
			const float Width = WaveHalfWidth + Player->GetSimpleCollisionRadius();
			if (FMath::Min(Before, After) > Width || FMath::Max(Before, After) < -Width || InGap(float(Offset.Rotation().Yaw))
				|| FeetAboveGround(*World, *Player, Boss.Get()) > FMath::Max(WaveHeightAt(Wave.Radius), 60.f))
			{
				continue;
			}
			Wave.Contacts.Add(Player);
			// 구르기(무적)는 그대로 피하고, 막으면 화상이 없는 대신 그로기가 크다. 맞으면 약한 피해와 화상.
			UAbilitySystemComponent* const PlayerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player);
			const bool bGuarding = PlayerASC && PlayerASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding);
			FknightMeleeHitParams Hit;
			Hit.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
			Hit.BaseDamage = WaveDamage;
			Hit.MotionValue = 0.f;
			Hit.PoiseDamage = bGuarding ? WavePoiseOnGuard : WavePoiseOnHit;
			Hit.bCanBeParried = false;
			Hit.HitStopDuration = 0.f;
			FHitResult Contact(Player, Cast<UPrimitiveComponent>(Player->GetRootComponent()), Player->GetActorLocation(), -Offset.GetSafeNormal2D());
			const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Contact, Hit, this);
			if (Outcome == EknightHitOutcome::Hit && Boss->GetAbilitySystemComponent())
			{
				ApplyEffectTo(*Boss->GetAbilitySystemComponent(), *Player, WaveBurnEffect);
			}
			UE_LOG(LogknightAI, Log, TEXT("Core overload round %d: wave hit player -> %s"), Round, *UEnum::GetValueAsString(Outcome));
		}
		// 보이기: 바닥 띠와 불벽을 파동 반지름으로(틈은 비운다). 처음 2m 동안 솟아오르고, 퍼질수록 낮아지다 끝에서 사라진다.
		const float Fade = WaveOpacityAt(Wave.Radius);
		if (UMaterialInstanceDynamic* const Material = Wave.Material.Get())
		{
			Material->SetScalarParameterValue(TEXT("RingRadius"), Wave.Radius);
			Material->SetScalarParameterValue(TEXT("Opacity"), Fade);
			Material->SetScalarParameterValue(TEXT("GapHalfAngle"), GapHalf);
		}
		if (UInstancedStaticMeshComponent* const Wall = Wave.Wall.Get())
		{
			SetFireWallShape(*Wall, Wave.WallMaterial.Get(), Center, Wave.Radius, FMath::Max(WaveHeightAt(Wave.Radius), 1.f));
			if (UMaterialInstanceDynamic* const WallMaterial = Wave.WallMaterial.Get())
			{
				WallMaterial->SetScalarParameterValue(TEXT("Opacity"), Fade);
				WallMaterial->SetScalarParameterValue(TEXT("GapHalfAngle"), GapHalf);
			}
		}
		if (Wave.Radius >= WaveReach)
		{
			if (UDecalComponent* const Decal = Wave.Decal.Get()) Decal->DestroyComponent();
			if (UInstancedStaticMeshComponent* const Wall = Wave.Wall.Get()) Wall->DestroyComponent();
			FireWaves.RemoveAt(WaveIndex);
		}
	}
	if (Stage != EknightCoreOverloadStage::CoreExposed || bCoreBreakPending)
	{
		StopWaveWarning();
		return;
	}
	// 파동 전조: 나가기 WaveWarnTime초 전부터(회차 첫 파동은 남은 시간만큼 짧게).
	if (WaveWarnAge < 0.f && StageTime >= NextWaveTime - WaveWarnTime)
	{
		StartWaveWarning();
	}
	// 다음 파동: 회차 처음이 가장 빠르고 시간이 갈수록 간격이 늘어 최대 간격까지 느려진다. 불규칙하게 흔들리지만
	// 구르기 후딜이 끝날 여유(WaveMinGap)보다 짧아지지 않는다.
	if (StageTime >= NextWaveTime)
	{
		LaunchWave();
		StopWaveWarning();
		CoreFlashAge = 0.f;
		const float Start = WaveIntervalByRound.IsValidIndex(Round - 1) ? WaveIntervalByRound[Round - 1] : 1.6f;
		const float Longest = WaveIntervalMaxByRound.IsValidIndex(Round - 1) ? FMath::Max(WaveIntervalMaxByRound[Round - 1], Start) : Start;
		const float Base = FMath::Min(Start + WaveIntervalGrow * StageTime, Longest);
		// 핵에 붙어 공격하는 중이면 간격을 늦춘다.
		const float NearScale = IsPlayerNearCore() ? WaveNearCoreIntervalScale : 1.f;
		NextWaveTime = StageTime + FMath::Max(Base * NearScale * FMath::FRandRange(1.f - WaveIntervalJitter, 1.f + WaveIntervalJitter), WaveMinGap);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StartWaveWarning()
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	WaveWarnAge = 0.f;
	CoreFlashAge = -1.f;
	// 노심 박동 소리: 소리가 WaveWarnTime보다 길면 끝부분 WaveWarnTime초만 틀어 소리가 끝나는 순간 파동이 나가게 한다.
	if (USoundBase* const Sound = WaveWarnSound.LoadSynchronous())
	{
		const FVector At = IsValid(CoreLight) ? CoreLight->GetComponentLocation() : Boss->GetActorLocation();
		UGameplayStatics::PlaySoundAtLocation(World, Sound, At, WaveWarnVolume, 1.f, FMath::Max(Sound->GetDuration() - WaveWarnTime, 0.f));
	}
	// 땅이 우르릉 떨리듯 약한 흔들림.
	if (UClass* const Shake = WaveWarnShake.LoadSynchronous(); Shake && WaveWarnShakeScale > 0.f)
	{
		const APawn* const Player = FirstPlayer(*World);
		if (APlayerController* const Controller = Player ? Cast<APlayerController>(Player->GetController()) : nullptr)
		{
			Controller->ClientStartCameraShake(Shake, WaveWarnShakeScale);
		}
	}
	// 불티가 노심으로 빨려 드는 모으기 효과(매우 높음(3)에서만 추가). 파동이 나가면 끈다.
	if (UknightCombatLibrary::GetEffectsQualityLevel() >= 3)
	{
		if (UNiagaraSystem* const Effect = CoreGlowEffect.LoadSynchronous(); Effect && WaveWarnChargeScale > 0.f)
		{
			FName Socket;
			if (USceneComponent* const Parent = GetCoreAttachParent(Socket))
			{
				WaveWarnCharge = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
					FVector(WaveWarnChargeScale), EAttachLocation::SnapToTarget, true, ENCPoolMethod::None);
			}
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("Core overload round %d: wave warning"), Round);
}

void UknightGameplayAbility_JanyeolCoreOverload::StopWaveWarning()
{
	WaveWarnAge = -1.f;
	if (UNiagaraComponent* const Charge = WaveWarnCharge.Get())
	{
		Charge->Deactivate();
	}
	WaveWarnCharge.Reset();
	if (CookOverlayMaterialInstance)
	{
		CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("PulseRadius"), -1.f);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::TickWaveWarning(float Delta)
{
	// 충전 정도: 전조 동안 0 → 1(점점 빨라지게 제곱), 파동이 나간 뒤 CoreFlashTime초 동안 1 → 0(빨리 꺼지다 느려지게).
	float Charge = 0.f;
	if (WaveWarnAge >= 0.f)
	{
		WaveWarnAge += Delta;
		const float Alpha = FMath::Clamp(WaveWarnAge / FMath::Max(WaveWarnTime, 0.05f), 0.f, 1.f);
		Charge = FMath::Square(Alpha);
		// 용암 금이 바깥에서 잔열 발밑으로 달아오르며 빨려 든다(띠가 점점 빨라지고 밝아진다). 전조의 마지막 WaveWarnPulseTime초 동안만.
		// 화염지대가 넓을수록 멀리서(반지름의 WaveWarnPulseStartRatio배, 최소 WaveWarnRingRadius, 화염지대보다 멀지 않게) 굵게(+반지름 x WaveWarnPulseWidthPerRadius) 시작한다.
		const float PulseLead = FMath::Clamp(WaveWarnPulseTime, 0.05f, FMath::Max(WaveWarnTime, 0.05f));
		const float PulseAlpha = FMath::Clamp((WaveWarnAge - (WaveWarnTime - PulseLead)) / PulseLead, 0.f, 1.f);
		if (CookOverlayMaterialInstance)
		{
			const float Zone = CookRadiusShown > 1.f ? CookRadiusShown : WaveWarnRingRadius;
			const float Start = FMath::Min(Zone, FMath::Max(WaveWarnRingRadius, Zone * WaveWarnPulseStartRatio));
			const bool bPulse = WaveWarnAge >= WaveWarnTime - PulseLead;
			CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("PulseRadius"), bPulse ? FMath::Lerp(Start, 0.f, FMath::InterpEaseIn(0.f, 1.f, PulseAlpha, 2.f)) : -1.f);
			CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("PulseWidth"), WaveWarnPulseWidth + Zone * WaveWarnPulseWidthPerRadius);
			CookOverlayMaterialInstance->SetScalarParameterValue(TEXT("PulseGain"), WaveWarnPulseGain * FMath::Lerp(0.4f, 1.f, PulseAlpha));
		}
	}
	else if (CoreFlashAge >= 0.f)
	{
		CoreFlashAge += Delta;
		const float Alpha = FMath::Clamp(CoreFlashAge / FMath::Max(CoreFlashTime, 0.05f), 0.f, 1.f);
		Charge = FMath::Pow(1.f - Alpha, 3.f);
		if (Alpha >= 1.f) CoreFlashAge = -1.f;
	}
	if (IsValid(CoreLight) && CoreLight->IsVisible())
	{
		const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
		if (EffectsQuality == 0)
		{
			CoreLight->SetIntensity(CoreLightIntensity * 0.45f);
			CoreLight->SetLightColor(CoreLightColor);
		}
		else
		{
			CoreLight->SetIntensity(CoreLightIntensity * FMath::Lerp(0.35f, CoreChargeIntensity, Charge));
			CoreLight->SetLightColor(FMath::Lerp(CoreLightColor, CoreChargeColor, Charge));
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::ClearWaves()
{
	StopWaveWarning();
	CoreFlashAge = -1.f;
	for (const FFireWave& Wave : FireWaves)
	{
		if (UDecalComponent* const Decal = Wave.Decal.Get()) Decal->DestroyComponent();
		if (UInstancedStaticMeshComponent* const Wall = Wave.Wall.Get()) Wall->DestroyComponent();
	}
	FireWaves.Reset();
}

bool UknightGameplayAbility_JanyeolCoreOverload::IsPlayerNearCore() const
{
	const APawn* const Player = GetWorld() ? FirstPlayer(*GetWorld()) : nullptr;
	return Player && WaveNearCoreDistance > 0.f && FVector::DistSquared2D(Player->GetActorLocation(), GetCoreLocation()) <= FMath::Square(WaveNearCoreDistance);
}

float UknightGameplayAbility_JanyeolCoreOverload::WaveHeightAt(float Radius) const
{
	const float Rise = FMath::Clamp(Radius / 200.f, 0.f, 1.f);
	const float Travel = FMath::Clamp(Radius / FMath::Max(WaveReach, 1.f), 0.f, 1.f);
	return WaveWallHeight * (0.3f + 0.7f * Rise) * FMath::Pow(1.f - Travel, WaveShrinkExponent);
}

float UknightGameplayAbility_JanyeolCoreOverload::WaveOpacityAt(float Radius) const
{
	const float Travel = FMath::Clamp(Radius / FMath::Max(WaveReach, 1.f), 0.f, 1.f);
	return 1.f - FMath::SmoothStep(WaveFadeStart, 1.f, Travel);
}

float UknightGameplayAbility_JanyeolCoreOverload::GapHalfAngleAt(float Radius) const
{
	return FMath::Min(WaveGapHalfAngle, FMath::RadiansToDegrees(WaveGapHalfWidth / FMath::Max(Radius, 1.f)));
}

void UknightGameplayAbility_JanyeolCoreOverload::FadeOutWaves()
{
	for (FFireWave& Wave : FireWaves)
	{
		if (Wave.FadeTime < 0.f)
		{
			Wave.FadeTime = 0.f;
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StartPushInvulnerable(APawn& Player)
{
	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Player);
	if (!ASC)
	{
		return;
	}
	if (PushInvulnerableASC.Get() != ASC)
	{
		StopPushInvulnerable();
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Invulnerable);
		PushInvulnerableASC = ASC;
	}
	PushInvulnerableAge = 0.f;
	PushLandedAge = 0.f;
	// 날아가는 동안 불기둥 발판 옆면에 걸려 멈추지 않게 발판 충돌을 끈다(무적이 풀릴 때 다시 켬).
	SetVentStepsBlocking(false);
}

void UknightGameplayAbility_JanyeolCoreOverload::SetVentStepsBlocking(bool bBlock)
{
	bVentStepsOff = !bBlock;
	for (FFireVent& Vent : Vents)
	{
		if (AActor* const Step = Vent.Step.Get())
		{
			Step->SetActorEnableCollision(bBlock);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::TickPushInvulnerable(float Delta)
{
	UAbilitySystemComponent* const ASC = PushInvulnerableASC.Get();
	if (!ASC)
	{
		return;
	}
	PushInvulnerableAge += Delta;
	const ACharacter* const Character = Cast<ACharacter>(ASC->GetAvatarActor());
	const bool bAirborne = Push.IsActive() || (Character && Character->GetCharacterMovement() && Character->GetCharacterMovement()->IsFalling());
	PushLandedAge = bAirborne ? 0.f : PushLandedAge + Delta;
	if (PushLandedAge >= PushInvulnerableAfterLanding || PushInvulnerableAge >= PushInvulnerableMax)
	{
		StopPushInvulnerable();
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::TickPushSubstepped(float Delta)
{
	constexpr float MaxStep = 1.f / 60.f;
	while (Delta > 0.f && Push.IsActive())
	{
		const float Step = FMath::Min(Delta, MaxStep);
		if (ACharacter* const Character = Cast<ACharacter>(FirstPlayer(*GetWorld())))
		{
			ClimbPushLedge(*Character);
		}
		Push.Tick(Step);
		Delta -= Step;
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::ClimbPushLedge(ACharacter& Character)
{
	UCharacterMovementComponent* const Movement = Character.GetCharacterMovement();
	const UCapsuleComponent* const Capsule = Character.GetCapsuleComponent();
	UWorld* const World = GetWorld();
	if (!Movement || !Capsule || !World || !Boss.IsValid() || PushLedgeClimb <= 0.f)
	{
		return;
	}
	// 앞(잔열에서 바깥쪽)으로 몸통만큼 짧게 훑어 걸을 수 없는 면(턱 옆면)이 있는지 본다.
	const FVector Away = (Character.GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		return;
	}
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector From = Character.GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CoreOverloadPushLedge), false, &Character);
	Params.AddIgnoredActor(Boss.Get());
	FHitResult Front;
	if (!World->SweepSingleByChannel(Front, From, From + Away * (Radius + 40.f), FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeCapsule(Radius, HalfHeight), Params) || Movement->IsWalkable(Front))
	{
		return;
	}
	// 턱 윗면 높이: 막힌 곳 조금 안쪽 위에서 아래로 찾는다. 발 높이보다 PushLedgeClimb 안이면 그만큼 들어 올린다.
	const float FeetZ = From.Z - HalfHeight;
	const FVector Probe = FVector(Front.ImpactPoint.X, Front.ImpactPoint.Y, FeetZ) + Away * 30.f;
	FHitResult Top;
	if (!World->LineTraceSingleByChannel(Top, Probe + FVector(0.f, 0.f, PushLedgeClimb + 20.f), Probe, ECC_Pawn, Params)
		|| !Movement->IsWalkable(Top))
	{
		return;
	}
	const float Lift = Top.ImpactPoint.Z - FeetZ + 5.f;
	if (Lift <= 0.f || Lift > PushLedgeClimb + 5.f)
	{
		return;
	}
	FHitResult Up;
	Movement->SafeMoveUpdatedComponent(FVector(0.f, 0.f, Lift), Movement->UpdatedComponent->GetComponentQuat(), true, Up);
	// 막 올라선 자리에서 바로 떨어지지 않게 아래로 향하던 속도는 멈춘다.
	Movement->Velocity.Z = FMath::Max(Movement->Velocity.Z, 0.f);
	UE_LOG(LogknightAI, Verbose, TEXT("Core overload push: climbed a %.0fcm ledge (%s)."), Lift, *GetNameSafe(Front.GetActor()));
}

void UknightGameplayAbility_JanyeolCoreOverload::StopPushInvulnerable()
{
	if (UAbilitySystemComponent* const ASC = PushInvulnerableASC.Get())
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Invulnerable);
	}
	PushInvulnerableASC.Reset();
	SetVentStepsBlocking(true);
}

void UknightGameplayAbility_JanyeolCoreOverload::TrackPlayerJump()
{
	APawn* const Player = FirstPlayer(*GetWorld());
	if (!Player)
	{
		bHasLastPlayerLocation = false;
		return;
	}
	const FVector Location = Player->GetActorLocation();
	const float Moved = bHasLastPlayerLocation ? FVector::Dist(Location, LastPlayerLocation) : 0.f;
	if (Moved > PlayerJumpLogDistance)
	{
		// 한 번에 크게 옮겨졌다: 무엇 때문인지 알 수 있게 그때의 몽타주·켜진 능력을 남긴다.
		const ACharacter* const Character = Cast<ACharacter>(Player);
		const UAnimMontage* const Montage = Character ? Character->GetCurrentMontage() : nullptr;
		FString Active;
		if (UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Player))
		{
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (Spec.IsActive() && Spec.Ability)
				{
					Active += (Active.IsEmpty() ? TEXT("") : TEXT(", ")) + Spec.Ability->GetClass()->GetName();
				}
			}
		}
		UE_LOG(LogknightAI, Warning, TEXT("Core overload round %d stage %s: player moved %.0fcm in one step %s -> %s (boss %.0f -> %.0fcm), montage %s, abilities [%s]"),
			Round, *UEnum::GetValueAsString(Stage), Moved, *LastPlayerLocation.ToCompactString(), *Location.ToCompactString(),
			Boss.IsValid() ? FVector::Dist2D(LastPlayerLocation, Boss->GetActorLocation()) : -1.f,
			Boss.IsValid() ? FVector::Dist2D(Location, Boss->GetActorLocation()) : -1.f,
			*GetNameSafe(Montage), *Active);
	}
	LastPlayerLocation = Location;
	bHasLastPlayerLocation = true;
}

void UknightGameplayAbility_JanyeolCoreOverload::StartDome()
{
	if (!Boss.IsValid() || UknightCombatLibrary::GetEffectsQualityLevel() == 0)
	{
		return;
	}
	if (!IsValid(Dome))
	{
		UStaticMesh* const Mesh = DomeMesh.LoadSynchronous();
		UMaterialInterface* const Material = DomeMaterial.LoadSynchronous();
		if (!Mesh || !Material)
		{
			return;
		}
		Dome = NewObject<UStaticMeshComponent>(Boss.Get());
		Dome->SetStaticMesh(Mesh);
		Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Dome->SetCastShadow(false);
		Dome->SetUsingAbsoluteLocation(true);
		Dome->SetUsingAbsoluteRotation(true);
		Dome->SetUsingAbsoluteScale(true);
		Dome->RegisterComponent();
		DomeMaterialInstance = UMaterialInstanceDynamic::Create(Material, this);
		Dome->SetMaterial(0, DomeMaterialInstance);
	}
	// 구 가운데를 바닥에 두면 아래 반은 땅에 가려 반구로 보인다.
	Dome->SetWorldLocation(Center);
	Dome->SetWorldScale3D(FVector(0.01f));
	Dome->SetVisibility(true);
	DomeTime = 0.f;
	TickDome(0.f);
}

void UknightGameplayAbility_JanyeolCoreOverload::TickDome(float Delta)
{
	if (DomeTime < 0.f || !IsValid(Dome))
	{
		return;
	}
	DomeTime += Delta;
	const float Alpha = FMath::Clamp(DomeTime / FMath::Max(DomeDuration, 0.1f), 0.f, 1.f);
	// 빠르게 부풀다가 끝에서 느려지고, 부푼 만큼 옅어진다. 기본 구 메시는 반지름 50cm.
	const float Radius = DomeRadius * (1.f - FMath::Pow(1.f - Alpha, 3.f));
	Dome->SetWorldScale3D(FVector(FMath::Max(Radius, 1.f) / 50.f));
	if (DomeMaterialInstance)
	{
		const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
		const float OpacityQualityScale = EffectsQuality == 1 ? 0.55f : (EffectsQuality == 2 ? 0.85f : 1.f);
		DomeMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), (1.f - Alpha * Alpha) * OpacityQualityScale);
	}
	if (Alpha >= 1.f)
	{
		Dome->SetVisibility(false);
		DomeTime = -1.f;
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo)) return;
	GetWorld()->GetTimerManager().ClearTimer(Clock);
	ClearWaves();
	ClearVents();
	ClearCookedGround(true);
	StopCoreGlow(true);
	if (ShockwaveDecal)
	{
		ShockwaveDecal->DestroyComponent();
		ShockwaveDecal = nullptr;
		ShockwaveMaterialInstance = nullptr;
	}
	ShockwaveTime = -1.f;
	if (IsValid(Dome))
	{
		Dome->DestroyComponent();
	}
	Dome = nullptr;
	DomeMaterialInstance = nullptr;
	DomeTime = -1.f;
	Push.Reset();
	StopPushInvulnerable();
	if (ExhaustedAudio)
	{
		ExhaustedAudio->Stop();
		ExhaustedAudio = nullptr;
	}
	bExhausted = false;
	bExecutionOffered = false;
	// 처형으로 넘어갔으면 열기를 남겨 두고 식음(HandleFinalUltimateChanged)을 기다린다.
	if (!Boss.IsValid() || Boss->GetFinalUltimatePhase() != EknightFinalUltimatePhase::Executing)
	{
		RemoveHeat();
	}
	if (Boss.IsValid())
	{
		Boss->SetUltimateHitWindowOpen(false);
		Boss->SetUltimateLockOnPoint(NAME_None, FGameplayTag());
		if (IsValid(CorePoint))
		{
			CorePoint->DestroyComponent();
		}
		CorePoint = nullptr;
		SetCoreExposedTag(false);
		Boss->OnHitWhileInvulnerable.Remove(BlockedHitHandle);
		if (PlayingMontage) Boss->StopAnimMontage(PlayingMontage);
		if (bJumping) Boss->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}
	BlockedHitHandle.Reset();
	bJumping = false;
	bCoreBreakPending = false;
	PlayingMontage = nullptr;
	Boss.Reset();
	SetStage(EknightCoreOverloadStage::Inactive);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_JanyeolCoreOverload::StartCoreGlow()
{
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	if (!IsValid(CoreGlow))
	{
		if (UNiagaraSystem* const Effect = CoreGlowEffect.LoadSynchronous())
		{
			FName Socket;
			USceneComponent* const Parent = GetCoreAttachParent(Socket);
			CoreGlow = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::SnapToTarget, false, true, ENCPoolMethod::None);
		}
	}
	else if (!CoreGlow->IsActive())
	{
		CoreGlow->Activate(true);
	}
	if (!IsValid(CoreLight))
	{
		CoreLight = NewObject<UPointLightComponent>(Boss.Get());
		FName Socket;
		USceneComponent* const Parent = GetCoreAttachParent(Socket);
		CoreLight->SetupAttachment(Parent, Socket);
		CoreLight->SetIntensityUnits(ELightUnits::Candelas);
		CoreLight->SetLightColor(CoreLightColor);
		CoreLight->SetAttenuationRadius(CoreLightRadius);
		CoreLight->SetCastShadows(false);
		CoreLight->RegisterComponent();
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	const float RadiusScale = EffectsQuality == 0 ? 0.65f : 1.f;
	CoreLight->SetAttenuationRadius(CoreLightRadius * RadiusScale);
	CoreLight->SetVisibility(true);
}

void UknightGameplayAbility_JanyeolCoreOverload::StopCoreGlow(bool bDestroy)
{
	if (IsValid(CoreGlow))
	{
		if (bDestroy)
		{
			CoreGlow->DestroyComponent();
			CoreGlow = nullptr;
		}
		else if (CoreGlow->IsActive())
		{
			CoreGlow->Deactivate();
		}
	}
	if (IsValid(CoreLight))
	{
		if (bDestroy)
		{
			CoreLight->DestroyComponent();
			CoreLight = nullptr;
		}
		else
		{
			CoreLight->SetVisibility(false);
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::StartShockwave()
{
	UWorld* const World = GetWorld();
	if (!World || !Boss.IsValid())
	{
		return;
	}
	// 포효의 충격파가 바닥을 훑고 퍼진다(피해 없음). 노심 불티·비명은 PlayCoreHurt.
	if (USoundBase* const Sound = ShockwaveSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Center, ShockwaveVolume);
	}
	if (UClass* const Shake = ShockwaveShake.LoadSynchronous())
	{
		UGameplayStatics::PlayWorldCameraShake(World, Shake, Center, 0.f, ShockwaveRadius * 1.6f);
	}
	if (!ShockwaveDecal)
	{
		if (UMaterialInterface* const Material = RingMaterial.LoadSynchronous())
		{
			ShockwaveDecal = UGameplayStatics::SpawnDecalAtLocation(World, Material,
				FVector(800.f, ShockwaveRadius + ShockwaveHalfWidth + 200.f, ShockwaveRadius + ShockwaveHalfWidth + 200.f), Center,
				FRotator(-90.f, 0.f, 0.f), 0.f);
			ShockwaveMaterialInstance = ShockwaveDecal ? ShockwaveDecal->CreateDynamicMaterialInstance() : nullptr;
		}
	}
	if (ShockwaveMaterialInstance)
	{
		ShockwaveMaterialInstance->SetVectorParameterValue(TEXT("Center"), FLinearColor(Center));
		ShockwaveMaterialInstance->SetVectorParameterValue(TEXT("Color"), ShockwaveColor);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("HalfWidth"), ShockwaveHalfWidth);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("GapHalfAngle"), 0.f);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("Intensity"), ShockwaveIntensity);
	}
	ShockwaveTime = 0.f;
}

void UknightGameplayAbility_JanyeolCoreOverload::TickCorePresentation(float Delta)
{
	// 노심 불빛: 평소 은은하고 파동 전조 동안 충전, 파동이 나가면 번쩍였다 사그라든다(박동 = 파동 신호). 용암 띠도 여기서.
	TickWaveWarning(Delta);
	// 충격파: 빠르게 퍼지다 느려지며(제곱근) 흐려진다.
	if (ShockwaveTime >= 0.f && ShockwaveMaterialInstance)
	{
		ShockwaveTime += Delta;
		const float Alpha = FMath::Clamp(ShockwaveTime / FMath::Max(ShockwaveDuration, 0.05f), 0.f, 1.f);
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("RingRadius"), ShockwaveRadius * FMath::Sqrt(Alpha));
		ShockwaveMaterialInstance->SetScalarParameterValue(TEXT("Opacity"), 1.f - Alpha * Alpha);
		if (ShockwaveDecal)
		{
			ShockwaveDecal->SetVisibility(Alpha < 1.f);
		}
		if (Alpha >= 1.f)
		{
			ShockwaveTime = -1.f;
		}
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::SetRoundHeat(int32 InRound)
{
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	if (!HeatMaterialInstance || HeatMesh.Get() != Mesh)
	{
		UMaterialInterface* const Material = HeatOverlayMaterial.LoadSynchronous();
		if (!Material)
		{
			return;
		}
		PreviousOverlay = Mesh->GetOverlayMaterial();
		HeatMaterialInstance = UMaterialInstanceDynamic::Create(Material, this);
		HeatMesh = Mesh;
		HeatColorTo = HeatRoundColors.IsEmpty() ? FLinearColor::Red : HeatRoundColors[0];
		HeatIntensityTo = 0.f;
		HeatAmountTo = 0.f;
		HeatBlend = 1.f;
	}
	if (Mesh->GetOverlayMaterial() != HeatMaterialInstance)
	{
		Mesh->SetOverlayMaterial(HeatMaterialInstance);
	}
	// 지금 보이는 값에서 새 회차 값으로 HeatBlendTime초에 걸쳐 바꾼다.
	const float Shown = FMath::SmoothStep(0.f, 1.f, HeatBlend);
	HeatColorFrom = FMath::Lerp(HeatColorFrom, HeatColorTo, Shown);
	HeatIntensityFrom = FMath::Lerp(HeatIntensityFrom, HeatIntensityTo, Shown);
	HeatAmountFrom = FMath::Lerp(HeatAmountFrom, HeatAmountTo, Shown);
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	const float IntensityQualityScale = EffectsQuality == 0 ? 0.45f : (EffectsQuality == 1 ? 0.65f : (EffectsQuality == 2 ? 0.85f : 1.f));
	const float AmountQualityScale = EffectsQuality == 0 ? 0.55f : (EffectsQuality == 1 ? 0.70f : (EffectsQuality == 2 ? 0.85f : 1.f));
	const int32 Index = FMath::Max(InRound - 1, 0);
	if (HeatRoundColors.IsValidIndex(Index)) HeatColorTo = HeatRoundColors[Index];
	if (HeatRoundIntensities.IsValidIndex(Index)) HeatIntensityTo = HeatRoundIntensities[Index] * IntensityQualityScale;
	HeatAmountTo = AmountQualityScale;
	HeatBlend = 0.f;
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CharAmount"), 0.f);
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CoolRadius"), 100000.f);
	CoolTime = -1.f;
	TickHeat(0.f);
}

void UknightGameplayAbility_JanyeolCoreOverload::TickHeat(float Delta)
{
	if (!HeatMaterialInstance || (HeatBlend >= 1.f && Delta > 0.f))
	{
		return;
	}
	HeatBlend = FMath::Min(1.f, HeatBlend + Delta / FMath::Max(HeatBlendTime, 0.05f));
	const float Shown = FMath::SmoothStep(0.f, 1.f, HeatBlend);
	HeatMaterialInstance->SetVectorParameterValue(TEXT("HeatColor"), FMath::Lerp(HeatColorFrom, HeatColorTo, Shown));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("HeatIntensity"), FMath::Lerp(HeatIntensityFrom, HeatIntensityTo, Shown));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("HeatAmount"), FMath::Lerp(HeatAmountFrom, HeatAmountTo, Shown));
}

void UknightGameplayAbility_JanyeolCoreOverload::RemoveHeat()
{
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (Mesh && HeatMaterialInstance && Mesh->GetOverlayMaterial() == HeatMaterialInstance)
	{
		Mesh->SetOverlayMaterial(PreviousOverlay.Get());
	}
	if (AknightMonsterCharacterBase* const Monster = Mesh ? Cast<AknightMonsterCharacterBase>(Mesh->GetOwner()) : nullptr)
	{
		Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CoolClock);
	}
	if (IsValid(EmberLight))
	{
		EmberLight->DestroyComponent();
	}
	EmberLight = nullptr;
	HeatMaterialInstance = nullptr;
	HeatMesh.Reset();
	PreviousOverlay.Reset();
	HeatColorFrom = HeatColorTo = FLinearColor::Black;
	HeatIntensityFrom = HeatIntensityTo = HeatAmountFrom = HeatAmountTo = 0.f;
	HeatBlend = 1.f;
	CoolTime = -1.f;
}

void UknightGameplayAbility_JanyeolCoreOverload::ShedArmor()
{
	UWorld* const World = GetWorld();
	USkeletalMeshComponent* const Mesh = Boss.IsValid() ? Boss->GetMesh() : nullptr;
	if (!World || !Mesh)
	{
		return;
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (EffectsQuality >= 1)
	{
		const float ShedScale = EffectsQuality == 1 ? ArmorShedEffectScale * 0.55f : ArmorShedEffectScale;
		if (UNiagaraSystem* const Effect = ArmorShedEffect.LoadSynchronous())
		{
			for (const FName Bone : ArmorShedBones)
			{
				if (Mesh->GetBoneIndex(Bone) == INDEX_NONE)
				{
					continue;
				}
				if (UNiagaraComponent* const Shed = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Mesh->GetSocketLocation(Bone),
					Boss->GetActorRotation(), FVector(ShedScale), true, true, ENCPoolMethod::None))
				{
					// 반복 이펙트여도 한 번 터진 뒤 끈다.
					FTimerHandle Handle;
					World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Shed, [Shed]() { Shed->Deactivate(); }), 1.2f, false);
				}
			}
		}
	}
	if (USoundBase* const Sound = ArmorShedSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Mesh->GetSocketLocation(CoreBone), ArmorShedVolume);
	}
}

void UknightGameplayAbility_JanyeolCoreOverload::HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 InRound)
{
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (!Mesh || !HeatMaterialInstance || !Monster || Mesh->GetOwner() != Monster)
	{
		return;
	}
	if (Phase == EknightFinalUltimatePhase::Active || Phase == EknightFinalUltimatePhase::ExecutionReady || Phase == EknightFinalUltimatePhase::Executing)
	{
		return;
	}
	if (Phase != EknightFinalUltimatePhase::Finished)
	{
		// 처형 없이 궁극기가 끝났다(전투 초기화 등): 열기를 걷는다.
		RemoveHeat();
		return;
	}
	// 처형 끝: 몸 끝에서 노심 쪽으로 식어 검게 굳고, 노심 자리에 불씨 하나만 남았다가 꺼진다.
	Monster->OnFinalUltimateChanged.RemoveDynamic(this, &ThisClass::HandleFinalUltimateChanged);
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	HeatBlend = 1.f;
	TickHeat(0.f);
	if (USoundBase* const Sound = CoolSound.LoadSynchronous())
	{
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Mesh->GetSocketLocation(CoreBone));
	}
	if (!IsValid(EmberLight))
	{
		EmberLight = NewObject<UPointLightComponent>(Monster);
		EmberLight->SetupAttachment(Mesh, CoreBone);
		EmberLight->SetIntensityUnits(ELightUnits::Candelas);
		EmberLight->SetLightColor(HeatRoundColors.IsEmpty() ? FLinearColor::Red : HeatRoundColors[0]);
		EmberLight->SetAttenuationRadius(600.f);
		EmberLight->SetCastShadows(false);
		EmberLight->RegisterComponent();
	}
	EmberLight->SetIntensity(EmberIntensity);
	CoolTime = 0.f;
	CoolLastTick = World->GetTimeSeconds();
	World->GetTimerManager().SetTimer(CoolClock, this, &ThisClass::TickCooling, 1.f / 60.f, true);
	TickCooling();
}

void UknightGameplayAbility_JanyeolCoreOverload::TickCooling()
{
	UWorld* const World = GetWorld();
	USkeletalMeshComponent* const Mesh = HeatMesh.Get();
	if (!World || !Mesh || !HeatMaterialInstance || CoolTime < 0.f)
	{
		if (World) World->GetTimerManager().ClearTimer(CoolClock);
		return;
	}
	const double Now = World->GetTimeSeconds();
	CoolTime += float(Now - CoolLastTick);
	CoolLastTick = Now;
	const float Alpha = FMath::Clamp(CoolTime / FMath::Max(CoolDuration, 0.1f), 0.f, 1.f);
	HeatMaterialInstance->SetVectorParameterValue(TEXT("CorePosition"), FLinearColor(Mesh->GetSocketLocation(CoreBone)));
	// 처음엔 끝부분이 빠르게 식고 노심 가까이는 천천히 식는다.
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CoolRadius"), CoolStartRadius * FMath::Pow(1.f - Alpha, 1.5f));
	HeatMaterialInstance->SetScalarParameterValue(TEXT("CharAmount"), CoolCharAmount);
	if (IsValid(EmberLight))
	{
		// 불씨: 식는 동안은 깜빡이며 남아 있다가, 다 식으면 EmberFadeTime초에 걸쳐 꺼진다.
		const float Fade = Alpha < 1.f ? 1.f : 1.f - FMath::Clamp((CoolTime - CoolDuration) / FMath::Max(EmberFadeTime, 0.1f), 0.f, 1.f);
		const float Flicker = 0.8f + 0.2f * FMath::Sin(CoolTime * 9.f) * FMath::Sin(CoolTime * 5.3f);
		EmberLight->SetIntensity(EmberIntensity * Fade * Flicker);
		if (Fade <= 0.f)
		{
			EmberLight->DestroyComponent();
			EmberLight = nullptr;
		}
	}
	if (Alpha >= 1.f && !IsValid(EmberLight))
	{
		World->GetTimerManager().ClearTimer(CoolClock);
	}
}
