#include "Monster/knightMonsterChargeGather.h"

#include "Camera/PlayerCameraManager.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/DecalComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Monster/knightFxQuads.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"

namespace knightChargeGather
{
	const FName ChargeOrigin(TEXT("ChargeOrigin"));
	const FName ChargeRadius(TEXT("ChargeRadius"));
	const FName ChargeGlow(TEXT("ChargeGlow"));
	const FName CrackProgress(TEXT("Progress"));
	const FName CrackFade(TEXT("Fade"));

	float RandIn(const FVector2D& Range)
	{
		return FMath::FRandRange(static_cast<float>(Range.X), static_cast<float>(Range.Y));
	}

	float Smooth(float A, float B, float X)
	{
		return static_cast<float>(FMath::SmoothStep(A, B, X));
	}

	/** 화면에서 움직이는 방향(Velocity)으로 늘인 카메라를 보는 사각형의 두 축. */
	void FacingAxes(const FVector& Velocity, const FVector& ToCamera, FVector& Along, FVector& Across)
	{
		Along = Velocity - ToCamera * FVector::DotProduct(Velocity, ToCamera);
		Along = Along.IsNearlyZero() ? FVector::CrossProduct(ToCamera, FVector::UpVector).GetSafeNormal() : Along.GetSafeNormal();
		Across = FVector::CrossProduct(ToCamera, Along).GetSafeNormal();
	}

	/** 띠(점 Points개 x 줄 Count개, 점마다 꼭짓점 2개) 섹션을 만든다. UV.x = 머리(0) → 꼬리(1), UV.y = 단면. */
	void CreateStripSection(UProceduralMeshComponent& Mesh, int32 Section, const FVector& At, int32 Count, int32 Points, UMaterialInterface* Material)
	{
		const int32 NumVerts = Count * Points * 2;
		TArray<FVector> Vertices;
		Vertices.Init(At, NumVerts);
		TArray<FVector2D> UV0;
		UV0.SetNumUninitialized(NumVerts);
		TArray<int32> Triangles;
		Triangles.Reserve(Count * (Points - 1) * 6);
		for (int32 Strip = 0; Strip < Count; ++Strip)
		{
			for (int32 Point = 0; Point < Points; ++Point)
			{
				const int32 V = (Strip * Points + Point) * 2;
				const float U = static_cast<float>(Point) / (Points - 1);
				UV0[V] = FVector2D(U, 0.f);
				UV0[V + 1] = FVector2D(U, 1.f);
				if (Point + 1 < Points)
				{
					Triangles.Append({ V, V + 2, V + 1, V + 1, V + 2, V + 3 });
				}
			}
		}
		TArray<FVector> Normals;
		Normals.Init(FVector::UpVector, NumVerts);
		TArray<FProcMeshTangent> Tangents;
		Tangents.Init(FProcMeshTangent(FVector::ForwardVector, false), NumVerts);
		TArray<FLinearColor> Colors;
		Colors.Init(FLinearColor::Transparent, NumVerts);
		Mesh.CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UV0, Colors, Tangents, false);
		Mesh.SetMaterial(Section, Material);
	}
}

AknightMonsterChargeGather::AknightMonsterChargeGather()
{
	PrimaryActorTick.bCanEverTick = true;
	// 애니메이션이 끝난 뒤의 소켓 위치를 쓴다.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(false);
}

void AknightMonsterChargeGather::Initialize(USkeletalMeshComponent* InMesh, FName InSocket, const FknightChargeGatherSettings& InSettings)
{
	Mesh = InMesh;
	Socket = InSocket;
	Settings = InSettings;
}

void AknightMonsterChargeGather::SetProgress(float InProgress)
{
	Progress = FMath::Clamp(InProgress, 0.f, 1.f);
	SinceProgress = 0.f;
}

void AknightMonsterChargeGather::SetRocks(const TArray<AActor*>& InRocks)
{
	Rocks.Reset();
	for (AActor* const Rock : InRocks)
	{
		if (Rock)
		{
			Rocks.Add(Rock);
		}
	}
}

void AknightMonsterChargeGather::SetFocusRock(AActor* InRock, float InStrength)
{
	if (FocusRock.Get() != InRock)
	{
		FocusWispAccum = 0.f;
	}
	FocusRock = InRock;
	FocusStrength = FMath::Clamp(InStrength, 0.f, 1.f);
}

void AknightMonsterChargeGather::Release()
{
	if (!bReleased)
	{
		bReleased = true;
		ReleaseAge = 0.f;
	}
}

FVector FknightChargeGatherSettings::ResolveCoreAnchor(const USkeletalMeshComponent& Mesh, FName GatherSocket) const
{
	const FName Anchor = !CoreAnchorSocket.IsNone() && Mesh.DoesSocketExist(CoreAnchorSocket) ? CoreAnchorSocket : GatherSocket;
	const FVector Location = Mesh.DoesSocketExist(Anchor) ? Mesh.GetSocketLocation(Anchor) : Mesh.GetComponentLocation();
	return Location + FVector(0.f, 0.f, CoreAnchorSocket.IsNone() ? 0.f : CoreAnchorHeight);
}

FVector AknightMonsterChargeGather::GetCore() const
{
	if (const USkeletalMeshComponent* const Body = Mesh.Get())
	{
		return Body->DoesSocketExist(Socket) ? Body->GetSocketLocation(Socket) : Body->GetComponentLocation();
	}
	return GetActorLocation();
}

float AknightMonsterChargeGather::GetRamp() const
{
	return 0.25f + 0.75f * knightChargeGather::Smooth(0.f, 0.7f, Progress);
}

float AknightMonsterChargeGather::GetTempo() const
{
	if (bReleased)
	{
		return static_cast<float>(Settings.Tempo.Y) * 2.2f;
	}
	return FMath::Lerp(static_cast<float>(Settings.Tempo.X), static_cast<float>(Settings.Tempo.Y), FMath::Pow(Progress, 1.3f));
}

void AknightMonsterChargeGather::BeginPlay()
{
	using namespace knightChargeGather;
	Super::BeginPlay();
	UWorld* const World = GetWorld();
	USkeletalMeshComponent* const Body = Mesh.Get();
	if (!World || !Body)
	{
		Destroy();
		return;
	}
	AddTickPrerequisiteComponent(Body);
	const FVector Core = GetCore();
	SwirlDirection = FMath::RandBool() ? 1.f : -1.f;
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (EffectsQuality < 3)
	{
		const float RateScale = EffectsQuality == 2 ? 0.72f : (EffectsQuality == 1 ? 0.45f : 0.22f);
		const float FogRateScale = EffectsQuality == 2 ? 0.85f : (EffectsQuality == 1 ? 0.70f : 0.50f);
		Settings.FloorPebbleRate *= RateScale;
		Settings.FloorPuffRate *= RateScale;
		Settings.CeilingPebbleRate *= RateScale;
		Settings.CeilingPuffRate *= RateScale;
		Settings.WallPebbleRate *= RateScale;
		Settings.RockPuffRate *= RateScale;
		Settings.RockChipRate *= RateScale;
		Settings.ThreadRate *= RateScale;
		Settings.EmberRate *= RateScale;
		Settings.FogPuffRate *= FogRateScale;
		if (EffectsQuality <= 1)
		{
			Settings.AirMaterial = nullptr;
		}
		if (EffectsQuality == 0)
		{
			Settings.WallLiftEffect = nullptr;
		}
	}
	Pebbles.SetNum(PebbleCapacity);
	Puffs.SetNum(PuffCapacity);
	Embers.SetNum(EmberCapacity);
	AirRings.SetNum(AirCapacity);
	Threads.SetNum(ThreadCapacity);
	Wisps.SetNum(WispCapacity);
	Rings.SetNum(RingCapacity);
	RefreshSurfaces(Core);
	FogCenter = FVector(Core.X, Core.Y, bHasFloor ? FloorZ : Core.Z);

	// 끌려올 주변 바위(숨겨지지 않은 것만).
	for (TActorIterator<AknightMonsterCrystal> It(World); It; ++It)
	{
		if (!It->IsHidden() && FVector::Dist2D(It->GetActorLocation(), Core) <= Settings.RockRadius)
		{
			Rocks.Add(*It);
		}
	}
	// 불씨가 피어오를 뼈(바닥에 붙은 IK·루트 뼈는 뺀다).
	for (int32 Bone = 0; Bone < Body->GetNumBones(); ++Bone)
	{
		const FName Name = Body->GetBoneName(Bone);
		const FString Lower = Name.ToString().ToLower();
		if (!Lower.Contains(TEXT("ik")) && !Lower.Contains(TEXT("root")) && !Lower.Contains(TEXT("camera")))
		{
			EmberBones.Add(Name);
		}
	}

	// 잔돌: 메시마다 인스턴스 묶음(처음에는 크기 0). 이전 프레임 변환을 넘겨 모션 블러를 받는다.
	TArray<UStaticMesh*> Meshes;
	for (UStaticMesh* const Debris : Settings.DebrisMeshes)
	{
		if (Debris && Meshes.Num() < 4)
		{
			Meshes.Add(Debris);
		}
	}
	const FTransform Hidden(FQuat::Identity, Core, FVector::ZeroVector);
	for (UStaticMesh* const Debris : Meshes)
	{
		UInstancedStaticMeshComponent* const Instances = NewObject<UInstancedStaticMeshComponent>(this);
		Instances->SetMobility(EComponentMobility::Movable);
		Instances->SetStaticMesh(Debris);
		Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Instances->SetCanEverAffectNavigation(false);
		Instances->SetGenerateOverlapEvents(false);
		Instances->SetCastShadow(EffectsQuality >= 2);
		Instances->SetReceivesDecals(false);
		Instances->SetHasPerInstancePrevTransforms(true);
		Instances->RegisterComponent();
		Instances->SetWorldTransform(FTransform::Identity);
		if (Settings.DebrisMaterial)
		{
			for (int32 Slot = 0; Slot < Instances->GetNumMaterials(); ++Slot)
			{
				Instances->SetMaterial(Slot, Settings.DebrisMaterial);
			}
		}
		TArray<FTransform> Initial;
		Initial.Init(Hidden, FMath::DivideAndRoundUp(PebbleCapacity, Meshes.Num()));
		Instances->AddInstances(Initial, false, true);
		PebbleMeshes.Add(Instances);
		PrevTransforms.Add(Initial);
	}

	// 그리는 것들: 흙먼지 덩이 / 불씨 / 공기 파문.
	if (Settings.DustMaterial || Settings.EmberMaterial || Settings.AirMaterial || Settings.CoreMaterial || Settings.RingMaterial || Settings.ThreadMaterial
		|| Settings.WispMaterial)
	{
		Quads = NewObject<UProceduralMeshComponent>(this);
		Quads->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Quads->SetCanEverAffectNavigation(false);
		Quads->SetCastShadow(false);
		Quads->RegisterComponent();
		Quads->SetWorldTransform(FTransform::Identity);
		int32 Section = 0;
		if (Settings.DustMaterial)
		{
			TArray<FVector4f> UVs;
			for (int32 Index = 0; Index < PuffCapacity; ++Index)
			{
				const bool bFlipU = FMath::RandBool();
				const bool bFlipV = FMath::RandBool();
				UVs.Add(FVector4f(bFlipU ? 1.f : 0.f, bFlipV ? 1.f : 0.f, bFlipU ? 0.f : 1.f, bFlipV ? 0.f : 1.f));
			}
			knightFxQuads::CreateQuadSection(*Quads, Section, Core, UVs, Settings.DustMaterial);
			PuffSection = Section++;
		}
		if (Settings.EmberMaterial)
		{
			TArray<FVector4f> UVs;
			UVs.Init(FVector4f(0.f, 0.f, 1.f, 1.f), EmberCapacity);
			knightFxQuads::CreateQuadSection(*Quads, Section, Core, UVs, Settings.EmberMaterial);
			EmberSection = Section++;
		}
		if (Settings.AirMaterial)
		{
			TArray<FVector4f> UVs;
			UVs.Init(FVector4f(0.f, 0.f, 1.f, 1.f), AirCapacity);
			knightFxQuads::CreateQuadSection(*Quads, Section, Core, UVs, Settings.AirMaterial);
			AirSection = Section++;
		}
		if (Settings.CoreMaterial)
		{
			TArray<FVector4f> UVs;
			UVs.Init(FVector4f(0.f, 0.f, 1.f, 1.f), 1);
			knightFxQuads::CreateQuadSection(*Quads, Section, Core, UVs, Settings.CoreMaterial);
			CoreSection = Section++;
		}
		if (Settings.RingMaterial)
		{
			TArray<FVector4f> UVs;
			UVs.Init(FVector4f(0.f, 0.f, 1.f, 1.f), RingCapacity);
			knightFxQuads::CreateQuadSection(*Quads, Section, Core, UVs, Settings.RingMaterial);
			RingSection = Section++;
		}
		if (Settings.ThreadMaterial)
		{
			CreateStripSection(*Quads, Section, Core, ThreadCapacity, ThreadPoints, Settings.ThreadMaterial);
			ThreadSection = Section++;
		}
		if (UMaterialInterface* const WispMaterial = Settings.WispMaterial ? Settings.WispMaterial.Get() : Settings.ThreadMaterial.Get())
		{
			CreateStripSection(*Quads, Section, Core, WispCapacity, WispPoints, WispMaterial);
			WispSection = Section++;
		}
	}

	// 바닥 균열: 발밑(가슴 아래 바닥)에 위에서 내려 비춘다.
	if (Settings.CrackMaterial && bHasFloor)
	{
		CrackMaterial = UMaterialInstanceDynamic::Create(Settings.CrackMaterial, this);
		CrackMaterial->SetScalarParameterValue(CrackProgress, 0.f);
		CrackMaterial->SetScalarParameterValue(CrackFade, 1.f);
		Crack = NewObject<UDecalComponent>(this);
		Crack->SetDecalMaterial(CrackMaterial);
		Crack->DecalSize = FVector(900.f, Settings.CrackRadius, Settings.CrackRadius);
		Crack->RegisterComponent();
		Crack->SetWorldLocationAndRotation(FVector(Core.X, Core.Y, FloorZ), FRotator(-90.f, FMath::FRandRange(0.f, 360.f), 0.f));
	}

	// 가슴 빛: 그림자를 드리운다.
	if (Settings.CoreLightIntensity.Y > 0.0)
	{
		CoreLight = NewObject<UPointLightComponent>(this);
		CoreLight->SetMobility(EComponentMobility::Movable);
		CoreLight->bUseInverseSquaredFalloff = true;
		CoreLight->IntensityUnits = ELightUnits::Candelas;
		CoreLight->SetIntensity(0.f);
		CoreLight->SetLightColor(Settings.CoreLightColor);
		CoreLight->SetAttenuationRadius(Settings.CoreLightRadius);
		CoreLight->SetCastShadows(EffectsQuality >= 2);
		CoreLight->RegisterComponent();
		CoreLight->SetWorldLocation(Core);
	}

	// 몸 혈관: ChargeGlow가 있는 재질 칸만. 분노 재질 컴포넌트가 만든 동적 재질이면 그대로 쓴다.
	for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* const Material = Body->GetMaterial(Slot);
		float Unused = 0.f;
		if (Material && Material->GetScalarParameterValue(FHashedMaterialParameterInfo(ChargeGlow), Unused))
		{
			UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material);
			if (!Dynamic)
			{
				Dynamic = Body->CreateDynamicMaterialInstance(Slot, Material);
			}
			if (Dynamic)
			{
				BodyMaterials.Add(Dynamic);
			}
		}
	}

	// 앞 차지 연출이 아직 남아 조명을 되돌리는 중이면 그 기록(원래 세기)을 넘겨받는다. 지금 세기는 이미 어두워진 값일 수 있다.
	TMap<TWeakObjectPtr<ULightComponent>, float> InheritedLights;
	TMap<TWeakObjectPtr<USkyLightComponent>, float> InheritedSkies;
	for (TActorIterator<AknightMonsterChargeGather> It(World); It; ++It)
	{
		if (*It != this)
		{
			It->HandOverWorld(InheritedLights, InheritedSkies);
		}
	}

	// 빛 흡수: 주변의 움직이는 라이트·스카이 라이트(몬스터·플레이어가 들고 있는 것은 뺀다).
	const AActor* const Monster = Body->GetOwner();
	for (TObjectIterator<ULightComponent> It; It; ++It)
	{
		ULightComponent* const Light = *It;
		if (!Light || Light->GetWorld() != World || !Light->IsRegistered() || Light->Mobility != EComponentMobility::Movable || Light->IsA<UDirectionalLightComponent>()
			|| Light->Intensity <= 0.f || Light == CoreLight)
		{
			continue;
		}
		const AActor* const LightOwner = Light->GetOwner();
		if (LightOwner == this || LightOwner == Monster || (LightOwner && LightOwner->IsA<APawn>()) || FVector::Dist(Light->GetComponentLocation(), Core) > Settings.AbsorbRadius)
		{
			continue;
		}
		float Original = Light->Intensity;
		InheritedLights.RemoveAndCopyValue(Light, Original);
		AbsorbedLights.Add({ Light, Original });
	}
	if (Settings.SkyAbsorbAmount > 0.f)
	{
		for (TObjectIterator<USkyLightComponent> It; It; ++It)
		{
			USkyLightComponent* const Sky = *It;
			if (Sky && Sky->GetWorld() == World && Sky->IsRegistered() && Sky->Mobility != EComponentMobility::Static)
			{
				float Original = Sky->Intensity;
				InheritedSkies.RemoveAndCopyValue(Sky, Original);
				AbsorbedSkies.Emplace(Sky, Original);
			}
		}
	}
	// 넘겨받았지만 이번에는 흡수 범위 밖인 것은 바로 원래대로 돌린다.
	for (const TPair<TWeakObjectPtr<ULightComponent>, float>& Left : InheritedLights)
	{
		if (ULightComponent* const Light = Left.Key.Get())
		{
			Light->SetIntensity(Left.Value);
		}
	}
	for (const TPair<TWeakObjectPtr<USkyLightComponent>, float>& Left : InheritedSkies)
	{
		if (USkyLightComponent* const Sky = Left.Key.Get())
		{
			Sky->SetIntensity(Left.Value);
		}
	}
}

void AknightMonsterChargeGather::HandOverWorld(TMap<TWeakObjectPtr<ULightComponent>, float>& OutLights, TMap<TWeakObjectPtr<USkyLightComponent>, float>& OutSkies)
{
	for (const FAbsorbedLight& Absorbed : AbsorbedLights)
	{
		if (Absorbed.Light.IsValid())
		{
			float& Original = OutLights.FindOrAdd(Absorbed.Light, Absorbed.Intensity);
			Original = FMath::Max(Original, Absorbed.Intensity);
		}
	}
	for (const TPair<TWeakObjectPtr<USkyLightComponent>, float>& Sky : AbsorbedSkies)
	{
		if (Sky.Key.IsValid())
		{
			float& Original = OutSkies.FindOrAdd(Sky.Key, Sky.Value);
			Original = FMath::Max(Original, Sky.Value);
		}
	}
	AbsorbedLights.Reset();
	AbsorbedSkies.Reset();
	// 몸 재질도 새 연출이 맡는다(둘이 매 틱 번갈아 쓰면 혈관이 깜빡인다).
	BodyMaterials.Reset();
}

void AknightMonsterChargeGather::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RestoreWorld();
	Super::EndPlay(EndPlayReason);
}

void AknightMonsterChargeGather::RestoreWorld()
{
	for (const FAbsorbedLight& Absorbed : AbsorbedLights)
	{
		if (ULightComponent* const Light = Absorbed.Light.Get())
		{
			Light->SetIntensity(Absorbed.Intensity);
		}
	}
	AbsorbedLights.Reset();
	for (const TPair<TWeakObjectPtr<USkyLightComponent>, float>& Sky : AbsorbedSkies)
	{
		if (USkyLightComponent* const Light = Sky.Key.Get())
		{
			Light->SetIntensity(Sky.Value);
		}
	}
	AbsorbedSkies.Reset();
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : BodyMaterials)
	{
		if (Material.IsValid())
		{
			Material->SetScalarParameterValue(knightChargeGather::ChargeGlow, 0.f);
		}
	}
	BodyMaterials.Reset();
}

void AknightMonsterChargeGather::RefreshSurfaces(const FVector& Core)
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightChargeGatherSurface), false, this);
	if (const USkeletalMeshComponent* const Body = Mesh.Get())
	{
		Query.AddIgnoredActor(Body->GetOwner());
	}
	FHitResult Hit;
	bHasFloor = World->LineTraceSingleByObjectType(Hit, Core, Core - FVector::UpVector * 8000.f, FCollisionObjectQueryParams(ECC_WorldStatic), Query);
	if (bHasFloor)
	{
		FloorZ = Hit.ImpactPoint.Z;
	}
	// 천장을 못 찾거나 너무 높으면 가슴 위 CeilingHeight(어둠 속에서 나타난다).
	CeilingZ = Core.Z + Settings.CeilingHeight;
	if (World->LineTraceSingleByObjectType(Hit, Core, Core + FVector::UpVector * Settings.CeilingHeight * 1.5f, FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		CeilingZ = Hit.ImpactPoint.Z - 80.f;
	}
}

AknightMonsterChargeGather::FMote* AknightMonsterChargeGather::SpawnMote(EKind Kind, EPath Path, const FVector& Offset, const FVector2D& TravelTime, const FVector2D& Turns)
{
	using namespace knightChargeGather;
	TArray<FMote>& Pool = Kind == EKind::Pebble ? Pebbles : Puffs;
	int32& Next = Kind == EKind::Pebble ? NextPebble : NextPuff;
	if (Kind == EKind::Pebble && PebbleMeshes.IsEmpty())
	{
		return nullptr;
	}
	int32 Index = INDEX_NONE;
	for (int32 Step = 0; Step < Pool.Num(); ++Step)
	{
		const int32 Candidate = (Next + Step) % Pool.Num();
		if (!Pool[Candidate].bActive)
		{
			Index = Candidate;
			break;
		}
	}
	// 다 쓰고 있으면 건너뛴다(쓰던 것을 덮으면 툭 사라져 보인다).
	if (Index == INDEX_NONE)
	{
		return nullptr;
	}
	Next = (Index + 1) % Pool.Num();
	FMote& Mote = Pool[Index];
	Mote = FMote();
	Mote.Kind = Kind;
	Mote.Path = Path;
	Mote.bActive = true;
	Mote.Offset = Offset;
	Mote.Duration = RandIn(TravelTime);
	Mote.Turns = RandIn(Turns);
	Mote.Wobble = Settings.Turbulence * FMath::FRandRange(0.6f, 1.4f);
	Mote.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
	if (Kind == EKind::Pebble)
	{
		Mote.bBig = FMath::FRand() < Settings.BigShare;
		Mote.Scale = Mote.bBig ? RandIn(Settings.BigScale) : RandIn(Settings.DebrisScale);
		Mote.SpinRate = Mote.bBig ? FMath::FRandRange(90.f, 260.f) : FMath::FRandRange(380.f, 1000.f);
		Mote.SpinAxis = FMath::VRand();
		if (Mote.bBig)
		{
			// 큰 돌은 덜 돌고 더 오래, 더 크게 흔들리며 온다.
			Mote.Duration *= 1.25f;
			Mote.Wobble *= 1.5f;
			Mote.Turns *= 0.75f;
		}
	}
	else
	{
		Mote.Opacity = Settings.DustOpacity;
		Mote.Scale = RandIn(Settings.DustSize);
		const float Shade = FMath::FRandRange(0.75f, 1.15f);
		Mote.Tint = FLinearColor(Settings.DustColor.R * Shade, Settings.DustColor.G * Shade, Settings.DustColor.B * Shade, 1.f);
	}
	return &Mote;
}

void AknightMonsterChargeGather::SpawnMotes(float DeltaSeconds, const FVector& Core)
{
	using namespace knightChargeGather;
	UWorld* const World = GetWorld();
	if (bReleased || !World)
	{
		return;
	}
	const float Ramp = GetRamp();
	auto Count = [DeltaSeconds, Ramp](float& Accum, float Rate)
	{
		Accum += Rate * Ramp * DeltaSeconds;
		const int32 Num = FMath::FloorToInt(Accum);
		Accum -= Num;
		return Num;
	};
	auto Around = [&Core](float Distance, float Z)
	{
		const float Yaw = FMath::FRandRange(0.f, UE_TWO_PI);
		return FVector(FMath::Cos(Yaw) * Distance, FMath::Sin(Yaw) * Distance, Z - Core.Z);
	};

	// 발밑 바닥: 바닥을 쓸며 모였다가 감아 오른다.
	if (bHasFloor)
	{
		for (int32 Index = Count(FloorPebbleAccum, Settings.FloorPebbleRate); Index > 0; --Index)
		{
			SpawnMote(EKind::Pebble, EPath::Floor, Around(RandIn(Settings.FloorRadius), FloorZ + 20.f), Settings.FloorTravelTime, Settings.FloorTurns);
		}
		for (int32 Index = Count(FloorPuffAccum, Settings.FloorPuffRate); Index > 0; --Index)
		{
			SpawnMote(EKind::Puff, EPath::Floor, Around(RandIn(Settings.FloorRadius) * 1.1f, FloorZ + 120.f), Settings.FloorTravelTime, Settings.FloorTurns);
		}
	}
	// 바닥 안개: 궁극기 테두리에서 생겨 바닥을 기어 든다(처음부터 짙게).
	if (bHasFloor && Settings.FogPuffRate > 0.f)
	{
		FogAccum += Settings.FogPuffRate * (0.5f + 0.5f * Ramp) * DeltaSeconds;
		const UknightMonsterCrystalSubsystem* const Covers = World->GetSubsystem<UknightMonsterCrystalSubsystem>();
		TArray<AknightMonsterCrystal*> Covering;
		for (; FogAccum >= 1.f; FogAccum -= 1.f)
		{
			const float Yaw = FMath::FRandRange(0.f, UE_TWO_PI);
			const float Distance = Settings.FogRadius * FMath::FRandRange(0.88f, 1.f);
			const FVector Ground(FogCenter.X + FMath::Cos(Yaw) * Distance, FogCenter.Y + FMath::Sin(Yaw) * Distance, FloorZ + 60.f);
			if (FMote* const Mote = SpawnMote(EKind::Puff, EPath::Fog, Ground - Core, Settings.FogTravelTime, Settings.FogTurns))
			{
				Mote->Scale = RandIn(Settings.FogSize);
				const float Shade = FMath::FRandRange(0.8f, 1.2f);
				Mote->Tint = FLinearColor(Settings.FogColor.R * Shade, Settings.FogColor.G * Shade, Settings.FogColor.B * Shade, 1.f);
				Mote->Opacity = Settings.FogOpacity;
				Mote->Wobble *= 0.6f;
				Mote->Covered = Covers && Covers->FindCoveringCrystals(FogCenter, Ground, Covering) ? 1.f : 0.f;
			}
		}
	}
	// 천장: 떨어지다 멈추고 거꾸로 빨려 간다. 먼지는 가늘게.
	for (int32 Index = Count(CeilingPebbleAccum, Settings.CeilingPebbleRate); Index > 0; --Index)
	{
		if (FMote* const Mote = SpawnMote(EKind::Pebble, EPath::Ceiling, Around(RandIn(Settings.CeilingSpread), CeilingZ), Settings.CeilingTravelTime, Settings.CeilingTurns))
		{
			Mote->Drop = RandIn(Settings.CeilingDrop);
		}
	}
	for (int32 Index = Count(CeilingPuffAccum, Settings.CeilingPuffRate); Index > 0; --Index)
	{
		if (FMote* const Mote = SpawnMote(EKind::Puff, EPath::Ceiling, Around(RandIn(Settings.CeilingSpread), CeilingZ), Settings.CeilingTravelTime, Settings.CeilingTurns))
		{
			Mote->Drop = RandIn(Settings.CeilingDrop) * 0.7f;
			Mote->Scale *= 0.6f;
		}
	}
	// 사방 벽: 벽에서 뜯겨 수평으로 날아온다(벽을 못 찾은 방향은 건너뛴다).
	FCollisionQueryParams Query(SCENE_QUERY_STAT(knightChargeGatherWall), false, this);
	if (const USkeletalMeshComponent* const Body = Mesh.Get())
	{
		Query.AddIgnoredActor(Body->GetOwner());
	}
	for (int32 Index = Count(WallAccum, Settings.WallPebbleRate); Index > 0; --Index)
	{
		const FVector Direction = FRotator(FMath::FRandRange(-20.f, 12.f), FMath::FRandRange(0.f, 360.f), 0.f).Vector();
		FHitResult Wall;
		if (!World->LineTraceSingleByObjectType(Wall, Core + Direction * 500.f, Core + Direction * Settings.WallSearchDistance, FCollisionObjectQueryParams(ECC_WorldStatic), Query)
			|| Wall.ImpactNormal.Z > 0.7f)
		{
			continue;
		}
		if (const FMote* const Mote = SpawnMote(EKind::Pebble, EPath::Wall, Wall.ImpactPoint + Wall.ImpactNormal * 40.f - Core, Settings.WallTravelTime, Settings.WallTurns))
		{
			if (Settings.WallLiftEffect)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Settings.WallLiftEffect, Wall.ImpactPoint, FRotationMatrix::MakeFromX(Wall.ImpactNormal).Rotator(),
					FVector(Settings.WallLiftScale * (Mote->bBig ? 1.5f : 1.f)));
			}
		}
	}
	// 주변 바위: 겉이 부스러지며 흙먼지·잔돌이 줄지어 끌려온다.
	Rocks.RemoveAll([](const TWeakObjectPtr<AActor>& Rock) { return !Rock.IsValid() || Rock->IsHidden(); });
	if (!Rocks.IsEmpty())
	{
		auto RockPoint = [this, &Core]()
		{
			const AActor* const Rock = Rocks[FMath::RandRange(0, Rocks.Num() - 1)].Get();
			FVector Origin, Extent;
			Rock->GetActorBounds(true, Origin, Extent);
			const FVector Point = Origin + Extent * FVector(FMath::FRandRange(-0.8f, 0.8f), FMath::FRandRange(-0.8f, 0.8f), FMath::FRandRange(0.f, 0.9f));
			return Point - Core;
		};
		const FVector2D Bow(0.04, 0.16);
		for (int32 Index = Count(RockPuffAccum, Settings.RockPuffRate * Rocks.Num()); Index > 0; --Index)
		{
			if (FMote* const Mote = SpawnMote(EKind::Puff, EPath::Stream, RockPoint(), Settings.RockTravelTime, Bow))
			{
				Mote->Scale *= 0.55f;
			}
		}
		for (int32 Index = Count(RockChipAccum, Settings.RockChipRate * Rocks.Num()); Index > 0; --Index)
		{
			if (FMote* const Mote = SpawnMote(EKind::Pebble, EPath::Stream, RockPoint(), Settings.RockTravelTime, Bow))
			{
				Mote->bBig = false;
				Mote->Scale = RandIn(Settings.DebrisScale) * 0.7f;
			}
		}
	}
}

FVector AknightMonsterChargeGather::GetOffset(const FMote& Mote, float S) const
{
	using namespace knightChargeGather;
	const float T = FMath::Clamp(S, 0.f, 1.f);
	FVector Start = Mote.Offset;
	float Along = T;
	float Lift = 0.f;
	if (Mote.Path == EPath::Wisp)
	{
		// 균열에서 피어오르는 동안(처음 WispRiseShare) 거의 제자리에서 오르고, 그 뒤 점점 빨리 회오리로 끌려간다.
		// 오름과 끌림을 겹쳐 꺾이는 데 없이 이어지게 한다. 오른 높이는 가슴에 가까워질수록 회오리 높이에 녹아든다.
		const float Rise = FMath::Clamp(Settings.WispRiseShare, 0.05f, 0.8f);
		Along = FMath::Pow(T, 1.f + 2.f * Rise);
		Lift = Mote.Drop * FMath::Sin(FMath::Min(T / Rise, 1.f) * UE_HALF_PI);
	}
	else if (Mote.Path == EPath::Ceiling)
	{
		// 떨어지다(가속) 공중에서 멈춘다(감속). 그 뒤 거꾸로 빨려 간다.
		const float Hang = FMath::Clamp(Settings.CeilingHangShare, 0.05f, 0.8f);
		if (T < Hang)
		{
			return Mote.Offset - FVector(0.f, 0.f, Mote.Drop * Smooth(0.f, 1.f, T / Hang));
		}
		Start = Mote.Offset - FVector(0.f, 0.f, Mote.Drop);
		Along = (T - Hang) / (1.f - Hang);
	}
	const float Left = 1.f - Along;
	FVector Local;
	float Reach = 0.f;
	if (Mote.Path == EPath::Stream)
	{
		// 거의 곧게, 끝으로 갈수록 빨리 끌려온다. 옆으로 살짝 휜다.
		Local = Start * (1.f - FMath::Pow(Along, 1.4f));
		const FVector Side = FVector::CrossProduct(Start.GetSafeNormal(), FVector::UpVector).GetSafeNormal();
		Local += Side * FMath::Sin(Along * UE_PI) * Start.Size() * Mote.Turns * SwirlDirection;
		Reach = Start.Size();
	}
	else
	{
		// 반지름이 줄수록 빨리 돈다(각운동량을 지키듯).
		constexpr float Eps = 0.1f;
		constexpr float Power = 0.7f;
		const float From = FMath::Pow(1.f + Eps, -Power);
		const float To = FMath::Pow(Eps, -Power);
		const float Spin = (FMath::Pow(Left + Eps, -Power) - From) / (To - From);
		const float R0 = FVector2D(Start.X, Start.Y).Size();
		const float R = R0 * FMath::Pow(Left, Mote.Path == EPath::Wall ? 0.9f : (Mote.Path == EPath::Fog ? 1.7f : (Mote.Path == EPath::Wisp ? 1.1f : 1.25f)));
		const float A = FMath::Atan2(Start.Y, Start.X) + SwirlDirection * UE_TWO_PI * Mote.Turns * Spin;
		float H = Start.Z * FMath::Pow(Left, 1.3f);
		if (Mote.Path == EPath::Floor)
		{
			// 처음에는 바닥을 쓸며 모이고, 그 뒤 감아 오른다(거꾸로 선 회오리).
			H = Start.Z * (1.f - Smooth(0.15f, 1.f, Along));
		}
		else if (Mote.Path == EPath::Wall)
		{
			H = Start.Z * Left;
		}
		else if (Mote.Path == EPath::Fog)
		{
			// 안개는 가운데 가까이까지 바닥을 기다가 감아 오른다.
			H = Start.Z * (1.f - Smooth(Settings.FogRiseStart, 1.f, Along));
		}
		Local = FVector(R * FMath::Cos(A), R * FMath::Sin(A), H);
		Reach = R0 * (Mote.Path == EPath::Wall ? 0.5f : 1.f);
	}
	Local.Z += Lift * FMath::Pow(Left, 1.2f);
	// 난류: 출발 거리에 비례해 흔들리고 가슴으로 갈수록 잦아든다.
	if (Mote.Wobble > 0.f)
	{
		const float Amount = Reach * Mote.Wobble * FMath::Sqrt(Left);
		const float P = Mote.Phase;
		Local += FVector(FMath::Sin(Along * 11.f + P) + 0.35f * FMath::Sin(Along * 31.f + P * 3.1f),
			FMath::Sin(Along * 8.3f + P * 1.7f) + 0.35f * FMath::Sin(Along * 27.f + P * 2.3f),
			0.6f * FMath::Sin(Along * 13.7f + P * 2.9f)) * Amount;
	}
	return Local;
}

void AknightMonsterChargeGather::UpdateMotes(float DeltaSeconds, const FVector& Core, const FVector& Camera)
{
	using namespace knightChargeGather;
	const float Step = DeltaSeconds * GetTempo();
	const int32 MeshCount = PebbleMeshes.Num();
	TArray<TArray<FTransform>> Transforms;
	Transforms.SetNum(MeshCount);
	for (int32 MeshIndex = 0; MeshIndex < MeshCount; ++MeshIndex)
	{
		Transforms[MeshIndex].Init(FTransform(FQuat::Identity, Core, FVector::ZeroVector), PrevTransforms[MeshIndex].Num());
	}
	for (int32 Index = 0; Index < Pebbles.Num(); ++Index)
	{
		FMote& Mote = Pebbles[Index];
		if (!Mote.bActive || MeshCount == 0)
		{
			continue;
		}
		Mote.Age += Step;
		const float S = Mote.Age / FMath::Max(Mote.Duration, 0.01f);
		if (S >= 1.f)
		{
			Mote.bActive = false;
			Mote.bShown = false;
			continue;
		}
		const int32 MeshIndex = Index % MeshCount;
		const int32 Instance = Index / MeshCount;
		if (!Transforms[MeshIndex].IsValidIndex(Instance))
		{
			continue;
		}
		// 나타날 때 커지고, 가슴에 닿기 직전 빨려 들어 줄어든다.
		const float Size = Mote.Scale * Smooth(0.f, 0.05f, S) * (1.f - Smooth(0.88f, 1.f, S));
		FTransform& Transform = Transforms[MeshIndex][Instance];
		Transform = FTransform(FQuat(Mote.SpinAxis, FMath::DegreesToRadians(Mote.SpinRate * Mote.Age)), Core + GetOffset(Mote, S), FVector(Size));
		// 막 나타난 것은 이전 변환을 지금과 같게 둬서 늘어나는 블러가 생기지 않게 한다.
		if (!Mote.bShown)
		{
			PrevTransforms[MeshIndex][Instance] = Transform;
		}
		Mote.bShown = true;
	}
	for (int32 MeshIndex = 0; MeshIndex < MeshCount; ++MeshIndex)
	{
		if (PebbleMeshes[MeshIndex])
		{
			PebbleMeshes[MeshIndex]->BatchUpdateInstancesTransforms(0, Transforms[MeshIndex], PrevTransforms[MeshIndex], true, true, false);
			PrevTransforms[MeshIndex] = Transforms[MeshIndex];
		}
	}

	// 흙먼지 덩이: 움직이는 방향으로 늘인 사각형. 커지며 짙어졌다가 가슴에 닿기 전 옅어진다.
	TArray<FVector> Vertices, Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FLinearColor> Colors;
	if (!knightFxQuads::ResetSectionArrays(Quads, PuffSection, Core, Vertices, Normals, Tangents, Colors))
	{
		for (FMote& Mote : Puffs)
		{
			Mote.bActive = false;
		}
		return;
	}
	const UknightMonsterCrystalSubsystem* const Covers = GetWorld() ? GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>() : nullptr;
	TArray<AknightMonsterCrystal*> Covering;
	for (int32 Index = 0; Index < Puffs.Num(); ++Index)
	{
		FMote& Mote = Puffs[Index];
		if (!Mote.bActive)
		{
			continue;
		}
		Mote.Age += Step;
		const float Duration = FMath::Max(Mote.Duration, 0.01f);
		const float S = Mote.Age / Duration;
		if (S >= 1.f)
		{
			Mote.bActive = false;
			continue;
		}
		const FVector Offset = GetOffset(Mote, S);
		const FVector Head = Core + Offset;
		const FVector Velocity = Offset - GetOffset(Mote, FMath::Max(S - 0.02f, 0.f));
		const FVector ToCamera = (Camera - Head).GetSafeNormal();
		FVector Along, Across;
		FacingAxes(Velocity, ToCamera, Along, Across);
		const float Speed = Velocity.Size() / (0.02f * Duration);
		const bool bFog = Mote.Path == EPath::Fog;
		// 안개는 엄폐물 뒤 안전지대에 들어가면 옅어진다(오르기 시작하면 판정하지 않는다).
		if (bFog && S < Settings.FogRiseStart)
		{
			const float Target = Covers && Covers->FindCoveringCrystals(FogCenter, Head, Covering) ? 1.f : 0.f;
			Mote.Covered = FMath::FInterpTo(Mote.Covered, Target, DeltaSeconds, 5.f);
		}
		else if (bFog)
		{
			Mote.Covered = FMath::FInterpTo(Mote.Covered, 0.f, DeltaSeconds, 2.f);
		}
		const float Size = Mote.Scale * FMath::Lerp(1.f, bFog ? 0.4f : 0.55f, S);
		const float Stretch = 1.f + FMath::Min(Speed / 2500.f, bFog ? 0.8f : 1.5f);
		const float Alpha = bFog ? Mote.Opacity * Smooth(0.f, 0.12f, S) * (1.f - Smooth(0.85f, 1.f, S)) * (1.f - Mote.Covered)
			: Mote.Opacity * Smooth(0.f, 0.1f, S) * (1.f - Smooth(0.65f, 1.f, S));
		knightFxQuads::WriteQuad(Vertices, Normals, Tangents, Colors, Index, Head, Along * Size * Stretch * 0.5f, Across * Size * 0.5f, ToCamera,
			FLinearColor(Mote.Tint.R, Mote.Tint.G, Mote.Tint.B, Alpha));
	}
	Quads->UpdateMeshSection_LinearColor(PuffSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
}

void AknightMonsterChargeGather::UpdateEmbers(float DeltaSeconds, const FVector& Core, const FVector& Camera)
{
	using namespace knightChargeGather;
	TArray<FVector> Vertices, Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FLinearColor> Colors;
	if (!knightFxQuads::ResetSectionArrays(Quads, EmberSection, Core, Vertices, Normals, Tangents, Colors))
	{
		return;
	}
	// 몸 여러 뼈 위치에서 피어오른다.
	const USkeletalMeshComponent* const Body = Mesh.Get();
	if (!bReleased && Body && !EmberBones.IsEmpty())
	{
		EmberAccum += FMath::Lerp(static_cast<float>(Settings.EmberRate.X), static_cast<float>(Settings.EmberRate.Y), Progress) * DeltaSeconds;
		while (EmberAccum >= 1.f)
		{
			EmberAccum -= 1.f;
			int32 Index = INDEX_NONE;
			for (int32 Step = 0; Step < Embers.Num(); ++Step)
			{
				const int32 Candidate = (NextEmber + Step) % Embers.Num();
				if (!Embers[Candidate].bActive)
				{
					Index = Candidate;
					break;
				}
			}
			if (Index == INDEX_NONE)
			{
				EmberAccum = 0.f;
				break;
			}
			NextEmber = (Index + 1) % Embers.Num();
			FEmber& Ember = Embers[Index];
			Ember.bActive = true;
			Ember.Age = 0.f;
			Ember.Life = RandIn(Settings.EmberLife);
			Ember.Size = RandIn(Settings.EmberSize);
			Ember.Location = Body->GetBoneLocation(EmberBones[FMath::RandRange(0, EmberBones.Num() - 1)]) + FMath::VRand() * FMath::FRandRange(0.f, 50.f);
			Ember.Velocity = FVector::UpVector * Settings.EmberRise * FMath::FRandRange(0.5f, 1.2f) + FMath::VRand() * 60.f;
		}
	}
	// 처음엔 떠오르다가 점점 세게 가슴으로 끌려간다.
	const float Pull = Settings.EmberPull * (1.f + 2.f * Progress) * (bReleased ? 3.f : 1.f);
	const float Drag = FMath::Exp(-1.5f * DeltaSeconds);
	for (int32 Index = 0; Index < Embers.Num(); ++Index)
	{
		FEmber& Ember = Embers[Index];
		if (!Ember.bActive)
		{
			continue;
		}
		Ember.Age += DeltaSeconds;
		const float Life = Ember.Age / FMath::Max(Ember.Life, 0.01f);
		const FVector ToCore = Core - Ember.Location;
		const float Distance = ToCore.Size();
		if (Life >= 1.f || Distance < 60.f)
		{
			Ember.bActive = false;
			continue;
		}
		Ember.Velocity = Ember.Velocity * Drag + ToCore / Distance * Pull * Life * DeltaSeconds;
		Ember.Location += Ember.Velocity * DeltaSeconds;
		const FVector ToCamera = (Camera - Ember.Location).GetSafeNormal();
		FVector Along, Across;
		FacingAxes(Ember.Velocity, ToCamera, Along, Across);
		const float Length = Ember.Size * (1.f + FMath::Min(Ember.Velocity.Size() / 500.f, 4.f));
		const float Alpha = Smooth(0.f, 0.12f, Life) * (1.f - Smooth(0.75f, 1.f, Life)) * Smooth(60.f, 250.f, Distance);
		knightFxQuads::WriteQuad(Vertices, Normals, Tangents, Colors, Index, Ember.Location, Along * Length * 0.5f, Across * Ember.Size * 0.5f, ToCamera,
			FLinearColor(Settings.EmberColor.R, Settings.EmberColor.G, Settings.EmberColor.B, Alpha));
	}
	Quads->UpdateMeshSection_LinearColor(EmberSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
}

void AknightMonsterChargeGather::UpdateAir(float DeltaSeconds, const FVector& Core, const FVector& Camera)
{
	using namespace knightChargeGather;
	TArray<FVector> Vertices, Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FLinearColor> Colors;
	if (!knightFxQuads::ResetSectionArrays(Quads, AirSection, Core, Vertices, Normals, Tangents, Colors))
	{
		return;
	}
	// 파문이 점점 잦아진다.
	if (!bReleased)
	{
		AirAccum += DeltaSeconds;
		if (AirAccum >= FMath::Lerp(static_cast<float>(Settings.AirInterval.X), static_cast<float>(Settings.AirInterval.Y), Progress))
		{
			for (FAirRing& Ring : AirRings)
			{
				if (!Ring.bActive)
				{
					Ring.bActive = true;
					Ring.Age = 0.f;
					AirAccum = 0.f;
					break;
				}
			}
		}
	}
	const FVector ToCamera = (Camera - Core).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(ToCamera, FVector::UpVector).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Right, ToCamera);
	const float Strength = FMath::Lerp(0.4f, 1.f, Progress);
	for (int32 Index = 0; Index < AirRings.Num(); ++Index)
	{
		FAirRing& Ring = AirRings[Index];
		if (!Ring.bActive)
		{
			continue;
		}
		Ring.Age += DeltaSeconds;
		const float X = Ring.Age / FMath::Max(Settings.AirLife, 0.05f);
		if (X >= 1.f)
		{
			Ring.bActive = false;
			continue;
		}
		// 바깥에서 가슴 쪽으로 좁혀 든다(재질의 고리는 사각형 반 크기의 0.8 자리).
		const float Radius = Settings.AirRadius * FMath::Pow(1.f - X, 1.4f);
		const float Half = FMath::Max(Radius * 1.25f, 40.f);
		const float Alpha = FMath::Pow(FMath::Sin(UE_PI * X), 0.8f) * Strength;
		knightFxQuads::WriteQuad(Vertices, Normals, Tangents, Colors, Index, Core, Right * Half, Up * Half, ToCamera, FLinearColor(1.f, 1.f, 1.f, Alpha));
	}
	Quads->UpdateMeshSection_LinearColor(AirSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
}

void AknightMonsterChargeGather::UpdateBody(float DeltaSeconds, const FVector& Core)
{
	using namespace knightChargeGather;
	// 심장 박동(쿵-쿵, 쉼): 점점 빨라진다.
	const float Rate = FMath::Lerp(static_cast<float>(Settings.HeartRate.X), static_cast<float>(Settings.HeartRate.Y), FMath::Pow(Progress, 1.3f));
	const float PreviousPhase = HeartPhase;
	HeartPhase = FMath::Frac(HeartPhase + DeltaSeconds * Rate);
	bBeat = HeartPhase < PreviousPhase;
	const float Beat = FMath::Exp(-FMath::Square(HeartPhase / 0.07f)) + 0.55f * FMath::Exp(-FMath::Square((HeartPhase - 0.2f) / 0.06f));
	Pulse = 0.5f + 0.5f * Beat;
	const float Fade = bReleased ? 1.f - Smooth(0.f, Settings.ReleaseTime, ReleaseAge) : 1.f;
	const USkeletalMeshComponent* const Body = Mesh.Get();
	const bool bLocalizedVeins = !Settings.VeinSocket.IsNone();
	const FVector VeinOrigin = bLocalizedVeins && Body && Body->DoesSocketExist(Settings.VeinSocket)
		? Body->GetSocketLocation(Settings.VeinSocket) : Core;
	const float Glow = bLocalizedVeins
		? (bVeinCueActive && !bReleased ? Settings.VeinGlow * FMath::Lerp(0.45f, 1.f, Progress * Pulse) : 0.f)
		: Settings.VeinGlow * Smooth(0.f, 0.2f, Progress) * (0.35f + 0.65f * Progress) * Pulse * Fade;
	const float Radius = FMath::Max(Settings.VeinRadius * (bLocalizedVeins || bReleased ? 1.f : Smooth(0.f, 0.9f, Progress)), 30.f);
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : BodyMaterials)
	{
		if (UMaterialInstanceDynamic* const Dynamic = Material.Get())
		{
			Dynamic->SetVectorParameterValue(ChargeOrigin, FLinearColor(VeinOrigin));
			Dynamic->SetScalarParameterValue(ChargeRadius, Radius);
			Dynamic->SetScalarParameterValue(ChargeGlow, Glow);
		}
	}
	if (CrackMaterial)
	{
		CrackMaterial->SetScalarParameterValue(CrackProgress, Progress);
		CrackMaterial->SetScalarParameterValue(CrackFade, Fade);
	}
	if (CoreLight)
	{
		// 방출 순간에는 폭발 빛이 이어받으니 빠르게 꺼진다.
		const float Off = bReleased ? 1.f - Smooth(0.f, 0.2f, ReleaseAge) : 1.f;
		const float Intensity = FMath::Lerp(static_cast<float>(Settings.CoreLightIntensity.X), static_cast<float>(Settings.CoreLightIntensity.Y), FMath::Pow(Progress, 1.5f));
		CoreLight->SetIntensity(Intensity * (0.8f + 0.25f * Beat) * Off);
		CoreLight->SetWorldLocation(bHasFloor ? FVector(Core.X, Core.Y, FMath::Lerp(Core.Z, FloorZ + 100.f, Settings.CoreLightDrop)) : Core);
	}
}

void AknightMonsterChargeGather::UpdateCore(float DeltaSeconds, const FVector& CorePoint, const FVector& Camera)
{
	using namespace knightChargeGather;
	const FVector ToCamera = (Camera - CorePoint).GetSafeNormal();
	const FVector Right = FVector::CrossProduct(ToCamera, FVector::UpVector).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Right, ToCamera);
	// 방출 순간 코어는 한 점으로 꺼진다(폭발이 이어받는다).
	const float Collapse = bReleased ? 1.f - Smooth(0.f, 0.15f, ReleaseAge) : 1.f;
	const float CoreRadius = FMath::Lerp(static_cast<float>(Settings.CoreSize.X), static_cast<float>(Settings.CoreSize.Y), Smooth(0.f, 1.f, Progress)) * Collapse;
	TArray<FVector> Vertices, Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FLinearColor> Colors;

	// 검은 코어: 재질의 검은 원은 사각형 반 크기의 0.6 자리까지.
	if (knightFxQuads::ResetSectionArrays(Quads, CoreSection, CorePoint, Vertices, Normals, Tangents, Colors))
	{
		const float Half = FMath::Max(CoreRadius / 0.6f, 1.f);
		const float Alpha = Smooth(0.f, 0.08f, Progress) * Collapse;
		knightFxQuads::WriteQuad(Vertices, Normals, Tangents, Colors, 0, CorePoint, Right * Half, Up * Half, ToCamera, FLinearColor(Pulse, Progress, 0.f, Alpha));
		Quads->UpdateMeshSection_LinearColor(CoreSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
	}

	// 박동 고리: 박동마다 바깥에서 코어로 조여 든다(재질의 고리는 사각형 반 크기의 0.8 자리).
	if (knightFxQuads::ResetSectionArrays(Quads, RingSection, CorePoint, Vertices, Normals, Tangents, Colors))
	{
		if (bBeat && !bReleased && Progress > 0.05f)
		{
			if (FRing* const Free = Rings.FindByPredicate([](const FRing& Ring) { return !Ring.bActive; }))
			{
				Free->bActive = true;
				Free->Age = 0.f;
			}
		}
		const float RingTime = FMath::Max(Settings.RingTime, 0.05f);
		for (int32 Index = 0; Index < Rings.Num(); ++Index)
		{
			FRing& Ring = Rings[Index];
			if (!Ring.bActive)
			{
				continue;
			}
			Ring.Age += DeltaSeconds;
			const float X = Ring.Age / RingTime;
			if (X >= 1.f)
			{
				Ring.bActive = false;
				continue;
			}
			const float Radius = FMath::Lerp(Settings.RingRadius * (0.6f + 0.4f * Progress), CoreRadius, FMath::Pow(X, 0.7f));
			const float Alpha = Smooth(0.f, 0.25f, X) * (1.f - Smooth(0.85f, 1.f, X)) * FMath::Lerp(0.4f, 1.f, Progress) * Collapse;
			const float Half = FMath::Max(Radius * 1.25f, 1.f);
			// R = 조여 든 정도(재질은 이 값만큼 끊긴 호 조각을 모아 닫는다).
			knightFxQuads::WriteQuad(Vertices, Normals, Tangents, Colors, Index, CorePoint, Right * Half, Up * Half, ToCamera, FLinearColor(X, 1.f, 1.f, Alpha));
		}
		Quads->UpdateMeshSection_LinearColor(RingSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
	}

	// 에너지 실: 사방에서 가는 실이 감겨 흘러 든다(머리 → 꼬리로 옅어진다).
	if (knightFxQuads::ResetSectionArrays(Quads, ThreadSection, CorePoint, Vertices, Normals, Tangents, Colors))
	{
		if (!bReleased)
		{
			ThreadAccum += FMath::Lerp(static_cast<float>(Settings.ThreadRate.X), static_cast<float>(Settings.ThreadRate.Y), Progress) * DeltaSeconds;
			for (; ThreadAccum >= 1.f; ThreadAccum -= 1.f)
			{
				FMote* const Free = Threads.FindByPredicate([](const FMote& Mote) { return !Mote.bActive; });
				if (!Free)
				{
					ThreadAccum = 0.f;
					break;
				}
				FVector Direction = FMath::VRand();
				Direction.Z = FMath::Clamp(Direction.Z, -0.6f, 0.8f);
				*Free = FMote();
				Free->Kind = EKind::Puff;
				Free->Path = EPath::Thread;
				Free->bActive = true;
				Free->Offset = Direction.GetSafeNormal() * RandIn(Settings.ThreadRadius);
				Free->Duration = RandIn(Settings.ThreadTravelTime);
				Free->Turns = FMath::FRandRange(0.25f, 0.6f);
				Free->Wobble = 0.03f;
				Free->Phase = FMath::FRandRange(0.f, UE_TWO_PI);
			}
		}
		const float Step = DeltaSeconds * GetTempo();
		const float PixelPerCm = GetPixelPerCm();
		FVector Points[ThreadPoints];
		for (int32 Index = 0; Index < Threads.Num(); ++Index)
		{
			FMote& Mote = Threads[Index];
			if (!Mote.bActive)
			{
				continue;
			}
			Mote.Age += Step;
			const float S = Mote.Age / FMath::Max(Mote.Duration, 0.01f);
			if (S >= 1.f)
			{
				Mote.bActive = false;
				continue;
			}
			for (int32 Point = 0; Point < ThreadPoints; ++Point)
			{
				const float T = static_cast<float>(Point) / (ThreadPoints - 1);
				Points[Point] = CorePoint + GetOffset(Mote, FMath::Max(S - Settings.ThreadLength * T, 0.f));
			}
			const float Head = Smooth(0.f, 0.15f, S) * (1.f - Smooth(0.9f, 1.f, S)) * Collapse;
			for (int32 Point = 0; Point < ThreadPoints; ++Point)
			{
				const float T = static_cast<float>(Point) / (ThreadPoints - 1);
				const FVector Along = Points[FMath::Max(Point - 1, 0)] - Points[FMath::Min(Point + 1, ThreadPoints - 1)];
				const FVector ToEye = Camera - Points[Point];
				const FVector Facing = ToEye.GetSafeNormal();
				const float Width = Settings.ThreadPixels * ToEye.Size() * PixelPerCm * (1.f - 0.4f * T);
				const FVector Side = FVector::CrossProduct(Along, Facing).GetSafeNormal() * Width * 0.5f;
				const int32 V = (Index * ThreadPoints + Point) * 2;
				Vertices[V] = Points[Point] - Side;
				Vertices[V + 1] = Points[Point] + Side;
				Normals[V] = Normals[V + 1] = Facing;
				Tangents[V] = Tangents[V + 1] = FProcMeshTangent(-Along.GetSafeNormal(), false);
				const float Alpha = S - Settings.ThreadLength * T >= 0.f ? Head * FMath::Pow(1.f - T, 1.3f) : 0.f;
				Colors[V] = Colors[V + 1] = FLinearColor(1.f, 1.f, 1.f, Alpha);
			}
		}
		Quads->UpdateMeshSection_LinearColor(ThreadSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
	}
}

float AknightMonsterChargeGather::GetPixelPerCm() const
{
	float PixelPerCm = 0.0015f;
	if (const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		FVector2D ViewportSize(1920.f, 1080.f);
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->GetViewportSize(ViewportSize);
		}
		PixelPerCm = 2.f * FMath::Tan(FMath::DegreesToRadians(CameraManager->GetFOVAngle()) * 0.5f) / FMath::Max(static_cast<float>(ViewportSize.X), 1.f);
	}
	return PixelPerCm;
}

void AknightMonsterChargeGather::UpdateWisps(float DeltaSeconds, const FVector& Core, const FVector& Camera)
{
	using namespace knightChargeGather;
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FLinearColor> Colors;
	if (!knightFxQuads::ResetSectionArrays(Quads, WispSection, Core, Vertices, Normals, Tangents, Colors))
	{
		return;
	}
	auto Spawn = [this, &Core](const AActor* Rock, bool bFocus)
	{
		FMote* const Free = Wisps.FindByPredicate([](const FMote& Mote) { return !Mote.bActive; });
		if (!Free)
		{
			return false;
		}
		FVector Point;
		if (const AknightMonsterCrystal* const Crystal = Cast<AknightMonsterCrystal>(Rock))
		{
			Point = Crystal->GetCrackPoint(Settings.WispSpread);
		}
		else
		{
			FVector Origin, Extent;
			Rock->GetActorBounds(true, Origin, Extent);
			Point = Origin + Extent * FVector(FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(0.f, 0.6f));
		}
		*Free = FMote();
		Free->Kind = EKind::Puff;
		Free->Path = EPath::Wisp;
		Free->bActive = true;
		Free->bBig = bFocus;
		Free->Offset = Point - Core;
		Free->Drop = RandIn(Settings.WispRise) * (bFocus ? 1.f : 0.7f);
		Free->Duration = RandIn(Settings.WispTravelTime);
		Free->Turns = RandIn(Settings.WispTurns);
		Free->Wobble = Settings.WispWobble;
		Free->Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		Free->Scale = bFocus ? static_cast<float>(Settings.WispPixels.X) : static_cast<float>(Settings.WispPixels.Y);
		Free->Opacity = (bFocus ? static_cast<float>(Settings.WispOpacity.X) : static_cast<float>(Settings.WispOpacity.Y)) * FMath::FRandRange(0.7f, 1.f);
		return true;
	};
	if (!bReleased)
	{
		Rocks.RemoveAll([](const TWeakObjectPtr<AActor>& Rock) { return !Rock.IsValid() || Rock->IsHidden(); });
		const AActor* const Focus = FocusRock.Get();
		const bool bHasFocus = Focus && !Focus->IsHidden();
		if (bHasFocus)
		{
			FocusWispAccum += FMath::Lerp(static_cast<float>(Settings.WispRate.X), static_cast<float>(Settings.WispRate.Y), FocusStrength) * DeltaSeconds;
			for (; FocusWispAccum >= 1.f; FocusWispAccum -= 1.f)
			{
				if (!Spawn(Focus, true))
				{
					FocusWispAccum = 0.f;
					break;
				}
			}
		}
		// 초점이 아닌 바위들: 바위 하나당 WispIdleRate.
		TArray<const AActor*, TInlineAllocator<16>> Idle;
		for (const TWeakObjectPtr<AActor>& Rock : Rocks)
		{
			if (Rock.Get() != Focus)
			{
				Idle.Add(Rock.Get());
			}
		}
		IdleWispAccum += Settings.WispIdleRate * Idle.Num() * DeltaSeconds;
		for (; IdleWispAccum >= 1.f && !Idle.IsEmpty(); IdleWispAccum -= 1.f)
		{
			if (!Spawn(Idle[FMath::RandRange(0, Idle.Num() - 1)], false))
			{
				IdleWispAccum = 0.f;
				break;
			}
		}
		if (Idle.IsEmpty())
		{
			IdleWispAccum = 0.f;
		}
	}
	// 방출 뒤에는 남은 아지랑이가 빨리 빨려 든다.
	const float Step = DeltaSeconds * (bReleased ? 2.5f : 1.f);
	const float PixelPerCm = GetPixelPerCm();
	const float Length = FMath::Clamp(Settings.WispLength, 0.02f, 1.f);
	FVector Points[WispPoints];
	for (int32 Index = 0; Index < Wisps.Num(); ++Index)
	{
		FMote& Mote = Wisps[Index];
		if (!Mote.bActive)
		{
			continue;
		}
		Mote.Age += Step;
		const float S = Mote.Age / FMath::Max(Mote.Duration, 0.01f);
		if (S >= 1.f + Length)
		{
			Mote.bActive = false;
			continue;
		}
		for (int32 Point = 0; Point < WispPoints; ++Point)
		{
			const float T = static_cast<float>(Point) / (WispPoints - 1);
			Points[Point] = Core + GetOffset(Mote, FMath::Clamp(S - Length * T, 0.f, 1.f));
		}
		// 머리는 처음엔 옅게 피어나고, 코어에 닿으면 꼬리가 마저 빨려 들며 사라진다.
		const float Head = Smooth(0.f, 0.2f, S) * Mote.Opacity;
		for (int32 Point = 0; Point < WispPoints; ++Point)
		{
			const float T = static_cast<float>(Point) / (WispPoints - 1);
			const float At = S - Length * T;
			const FVector Along = Points[FMath::Max(Point - 1, 0)] - Points[FMath::Min(Point + 1, WispPoints - 1)];
			const FVector ToEye = Camera - Points[Point];
			const FVector Facing = ToEye.GetSafeNormal();
			// 피어오르는 동안 조금 넓게 번졌다가 회오리로 들어가며 가늘어진다.
			const float Spread = 1.f + 0.6f * (1.f - Smooth(0.f, 0.5f, At));
			const float Width = Mote.Scale * Spread * ToEye.Size() * PixelPerCm * (1.f - 0.5f * T);
			const FVector Side = FVector::CrossProduct(Along, Facing).GetSafeNormal() * Width * 0.5f;
			const int32 V = (Index * WispPoints + Point) * 2;
			Vertices[V] = Points[Point] - Side;
			Vertices[V + 1] = Points[Point] + Side;
			Normals[V] = Normals[V + 1] = Facing;
			Tangents[V] = Tangents[V + 1] = FProcMeshTangent(-Along.GetSafeNormal(), false);
			const float Alive = At >= 0.f && At <= 1.f ? 1.f - Smooth(0.92f, 1.f, At) : 0.f;
			const float Alpha = Head * Alive * FMath::Pow(1.f - T, 1.2f);
			Colors[V] = Colors[V + 1] = FLinearColor(Settings.WispColor.R, Settings.WispColor.G, Settings.WispColor.B, Alpha);
		}
	}
	Quads->UpdateMeshSection_LinearColor(WispSection, Vertices, Normals, TArray<FVector2D>(), Colors, Tangents);
}

void AknightMonsterChargeGather::UpdateLights(const FVector& Core)
{
	using namespace knightChargeGather;
	const float Dim = bReleased ? 1.f - Smooth(0.f, Settings.ReleaseTime, ReleaseAge) : Smooth(0.f, 0.8f, Progress);
	for (const FAbsorbedLight& Absorbed : AbsorbedLights)
	{
		if (ULightComponent* const Light = Absorbed.Light.Get())
		{
			Light->SetIntensity(Absorbed.Intensity * (1.f - Settings.AbsorbAmount * Dim));
		}
	}
	for (const TPair<TWeakObjectPtr<USkyLightComponent>, float>& Sky : AbsorbedSkies)
	{
		if (USkyLightComponent* const Light = Sky.Key.Get())
		{
			Light->SetIntensity(Sky.Value * (1.f - Settings.SkyAbsorbAmount * Dim));
		}
	}
}

void AknightMonsterChargeGather::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Mesh.IsValid())
	{
		Release();
	}
	if (bReleased)
	{
		ReleaseAge += DeltaSeconds;
	}
	else
	{
		// 노티파이가 끊겨 진행률이 더 오지 않으면 스스로 마친다.
		SinceProgress += DeltaSeconds;
		if (SinceProgress > 1.f)
		{
			Release();
		}
	}
	const FVector Core = GetCore();
	SurfaceAge += DeltaSeconds;
	if (SurfaceAge > 1.f)
	{
		SurfaceAge = 0.f;
		RefreshSurfaces(Core);
	}
	FVector Camera = Core + FVector(0.f, -3000.f, 0.f);
	if (const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		Camera = CameraManager->GetCameraLocation();
	}
	SpawnMotes(DeltaSeconds, Core);
	UpdateMotes(DeltaSeconds, Core, Camera);
	UpdateEmbers(DeltaSeconds, Core, Camera);
	UpdateAir(DeltaSeconds, Core, Camera);
	UpdateBody(DeltaSeconds, Core);
	const USkeletalMeshComponent* const Body = Mesh.Get();
	const bool bFixedCore = !Settings.CoreAnchorSocket.IsNone();
	const FVector GatherPoint = bFixedCore && Body ? Settings.ResolveCoreAnchor(*Body, Socket) : Core;
	const FVector DisplayCore = bFixedCore ? GatherPoint : Core + (Camera - Core).GetSafeNormal() * Settings.CoreForward;
	UpdateCore(DeltaSeconds, DisplayCore, Camera);
	UpdateWisps(DeltaSeconds, GatherPoint, Camera);
	UpdateLights(Core);

	if (bReleased && ReleaseAge >= Settings.ReleaseTime)
	{
		const bool bAnyLeft = Pebbles.ContainsByPredicate([](const FMote& Mote) { return Mote.bActive; })
			|| Puffs.ContainsByPredicate([](const FMote& Mote) { return Mote.bActive; })
			|| Embers.ContainsByPredicate([](const FEmber& Ember) { return Ember.bActive; })
			|| Threads.ContainsByPredicate([](const FMote& Mote) { return Mote.bActive; })
			|| Wisps.ContainsByPredicate([](const FMote& Mote) { return Mote.bActive; });
		if (!bAnyLeft || ReleaseAge > Settings.ReleaseTime + 3.f)
		{
			Destroy();
		}
	}
}
