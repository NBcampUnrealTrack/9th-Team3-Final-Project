#include "Monster/knightMonsterSpikeProjectile.h"

#include "Combat/KnightHapticsBridge.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "KnightCombatHaptics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/CameraShakeBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "knight.h"

void FknightSpikeImpact::ResolveLanding(const UWorld* World, const AActor* Ignore, const FVector& Location, float FallbackZ)
{
	// 캐릭터 캡슐 대신 지형을 찾는다. 절벽 밖에서도 가시 연출은 원래 높이까지 이어진다.
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterSpikeGround), false, Ignore);
	const FVector From(Location.X, Location.Y, Location.Z + 3000.f);
	const FVector To(Location.X, Location.Y, Location.Z - 5000.f);
	bHasLandingSurface = World && World->LineTraceSingleByObjectType(Hit, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	Landing = bHasLandingSurface ? FVector(Hit.ImpactPoint) : FVector(Location.X, Location.Y, FallbackZ);
}

namespace knightMonsterSpike
{
	UStaticMeshComponent* CreateHalf(AActor& Owner, USceneComponent* Parent, const TCHAR* Name)
	{
		UStaticMeshComponent* const Half = Owner.CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Half->SetupAttachment(Parent);
		Half->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Half;
	}
}

AknightMonsterSpikeProjectile::AknightMonsterSpikeProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	FrontHalf = knightMonsterSpike::CreateHalf(*this, Root, TEXT("FrontHalf"));
	BackHalf = knightMonsterSpike::CreateHalf(*this, Root, TEXT("BackHalf"));
	Trail = knightMonsterSpike::CreateHalf(*this, Root, TEXT("Trail"));
	Trail->SetCastShadow(false);
	Trail->SetVisibility(false);
	PawnBlocker = CreateDefaultSubobject<UCapsuleComponent>(TEXT("LandedPawnBlocker"));
	PawnBlocker->SetupAttachment(Root);
	PawnBlocker->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	PawnBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PawnBlocker->SetCollisionObjectType(ECC_WorldDynamic);
	PawnBlocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	PawnBlocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	PawnBlocker->SetGenerateOverlapEvents(false);
	PawnBlocker->SetCanEverAffectNavigation(false);
	PawnBlocker->CanCharacterStepUpOn = ECB_No;
	PawnBlocker->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable, 0.f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	TrailCone = Cone.Object;
	SetActorEnableCollision(false);
}

void AknightMonsterSpikeProjectile::SetLook(const FknightSpikeLook& Look)
{
	SpikeEffect = Look.Effect;
	StuckEffect = Look.StuckEffect;
	StuckEffectRefLength = FMath::Max(Look.StuckEffectRefLength, 1.f);
	StuckEffectOffHeat = Look.StuckEffectOffHeat;
	bCoolingHeatEnabled = Look.bEnableCoolingHeat;
	if (!Look.Mesh)
	{
		return;
	}
	// 가시 메시(밑면이 로컬 Z=0 근처, 끝이 +Z)의 밑면을 액터 원점에 두고, 앞쪽 절반은 끝이 +X, 뒤쪽 절반은 -X를 향하게 눕힌다.
	// 같은 가시 두 개를 밑동끼리 붙이므로 땅에 박히면 위쪽 절반이 가시처럼 솟는다.
	const FBox Bounds = Look.Mesh->GetBounds().GetBox();
	const float BaseOffset = -Bounds.Min.Z * Look.Scale.Z;
	// 액터 원점(밑면)에서 끝까지. 꽂힌 가시가 가라앉을 깊이로 쓴다.
	SpikeLength = (Bounds.Max.Z - Bounds.Min.Z) * Look.Scale.Z;
	const FVector ScaledExtent = Bounds.GetExtent() * Look.Scale.GetAbs();
	SpikeBlockRadius = FMath::Max(ScaledExtent.X, ScaledExtent.Y) * .75f;
	const TPair<UStaticMeshComponent*, float> Halves[] = { { FrontHalf, 1.f }, { BackHalf, -1.f } };
	for (const TPair<UStaticMeshComponent*, float>& Half : Halves)
	{
		Half.Key->SetStaticMesh(Look.Mesh);
		if (Look.Material)
		{
			Half.Key->SetMaterial(0, Look.Material);
		}
		Half.Key->SetRelativeScale3D(Look.Scale);
		Half.Key->SetRelativeRotation(FRotator(-90.f * Half.Value, 0.f, 0.f));
		Half.Key->SetRelativeLocation(FVector(BaseOffset * Half.Value, 0.f, 0.f));
		// 날아가는 동안에도 달아오른 채 보이게 처음부터 Heat를 1로 둔다(머티리얼에 Heat가 없으면 아무 일도 없다).
		if (UMaterialInstanceDynamic* const Material = Half.Key->CreateAndSetMaterialInstanceDynamic(0))
		{
			HeatMaterials.Add(Material);
		}
	}
	SetHeat(bCoolingHeatEnabled ? 1.f : 0.f);
	if (Look.TrailMaterial && Look.TrailTime > 0.f && TrailCone)
	{
		Trail->SetStaticMesh(TrailCone);
		Trail->SetMaterial(0, Look.TrailMaterial);
		TrailTime = Look.TrailTime;
		const FBox ConeBounds = TrailCone->GetBounds().GetBox();
		TrailMeshHeight = FMath::Max(ConeBounds.Max.Z - ConeBounds.Min.Z, 1.f);
		// 꼬리 밑면을 가시 밑동 굵기(메시 가로 반폭의 큰 쪽)에 맞춘다.
		const float SpikeRadius = FMath::Max(Bounds.GetExtent().X, Bounds.GetExtent().Y) * Look.Scale.X;
		const float ConeRadius = FMath::Max(ConeBounds.GetExtent().X, 1.f);
		TrailWidthScale = SpikeRadius / ConeRadius * Look.TrailWidth;
	}
}

void AknightMonsterSpikeProjectile::SetHeat(float Heat)
{
	for (UMaterialInstanceDynamic* const Material : HeatMaterials)
	{
		if (Material)
		{
			Material->SetScalarParameterValue(TEXT("Heat"), Heat);
		}
	}
}

void AknightMonsterSpikeProjectile::UpdateTrail(float Speed)
{
	if (TrailTime <= 0.f || !Trail->GetStaticMesh())
	{
		return;
	}
	// 원뿔을 끝이 뒤(-X)로 가게 눕히고(뒤쪽 절반과 같은 회전) 밑면을 액터 원점에 둔다.
	// 가시 뒤쪽 절반을 감싸며 그 뒤로 속도만큼 더 늘어난다.
	const float Length = SpikeLength + Speed * TrailTime;
	const float ScaleZ = Length / TrailMeshHeight;
	const FBox Bounds = Trail->GetStaticMesh()->GetBounds().GetBox();
	Trail->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	Trail->SetRelativeScale3D(FVector(TrailWidthScale, TrailWidthScale, ScaleZ));
	Trail->SetRelativeLocation(FVector(Bounds.Min.Z * ScaleZ, 0.f, 0.f));
	Trail->SetVisibility(Speed > 1.f);
}

void AknightMonsterSpikeProjectile::LaunchUp(float Speed, float Duration)
{
	bFalling = false;
	Velocity = FVector::UpVector * Speed;
	Remaining = FMath::Max(Duration, 0.01f);
	SetActorRotation(Velocity.Rotation());
}

void AknightMonsterSpikeProjectile::LaunchDown(AActor* InAttacker, const FknightMeleeHitParams& InHitParams, const FknightSpikeImpact& InImpact,
	const FknightSpikeFall& InFall, const TSharedPtr<FknightSpikeVolleyHits>& InVolleyHits)
{
	Attacker = InAttacker;
	HitParams = InHitParams;
	Impact = InImpact;
	Fall = InFall;
	Fall.FallTime = FMath::Max(Fall.FallTime, 0.01f);
	Fall.EaseExponent = FMath::Max(Fall.EaseExponent, 0.1f);
	VolleyHits = InVolleyHits;
	bFalling = true;
	FallStart = GetActorLocation();
	FallControl = Impact.Landing + FVector::UpVector * Fall.ArcHeight;
	// 걸려 있을 때는 처음 날아갈 방향을 노린다(곡선이면 착탄점 위쪽을 향해 옆으로 누운 채 보인다).
	FallRotation = FallDirection(0.f).ToOrientationQuat();
	// 올라갈 때처럼 끝이 위를 향한 채 걸려 있다가 착탄 방향으로 돈다.
	HoldFrom = FVector::UpVector.ToOrientationQuat();
	Elapsed = 0.f;
	bHolding = Fall.HoldTime > 0.f;
	SetActorRotation(bHolding ? HoldFrom : FallRotation);
	// 가시는 비스듬히 돌 수 있어도 불길은 늘 위로 오른다. 걸려 있는 동안에도 달아오른 채 보이게 바로 붙인다.
	if (SpikeEffect)
	{
		if (UNiagaraComponent* const Fire = UNiagaraFunctionLibrary::SpawnSystemAttached(SpikeEffect, Root, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, true))
		{
			Fire->SetUsingAbsoluteRotation(true);
			Fire->SetWorldRotation(FRotator::ZeroRotator);
		}
	}
	if (!bHolding)
	{
		StartFalling();
	}
}

void AknightMonsterSpikeProjectile::StartFalling()
{
	bHolding = false;
	Elapsed = 0.f;
	SetActorRotation(FallRotation);
	// 바람 가르는 소리는 실제로 떨어지기 시작할 때 낸다.
	if (Impact.FallSound)
	{
		FallAudio = UGameplayStatics::SpawnSoundAttached(Impact.FallSound, Root, NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
			false, 1.f, Impact.FallPitch.X);
	}
}

void AknightMonsterSpikeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bLanded)
	{
		TickStuck(DeltaSeconds);
		return;
	}
	if (bFalling)
	{
		TickFalling(DeltaSeconds);
		return;
	}
	const float Step = FMath::Min(DeltaSeconds, Remaining);
	SetActorLocation(GetActorLocation() + Velocity * Step);
	// 솟아오르는 가시도 꼬리를 끌어 하늘로 올라가는 게 보이게 한다.
	UpdateTrail(Velocity.Size());
	Remaining -= Step;
	if (Remaining <= 0.f)
	{
		Destroy();
	}
}

void AknightMonsterSpikeProjectile::TickFalling(float DeltaSeconds)
{
	Elapsed += DeltaSeconds;
	if (bHolding)
	{
		// 하늘에 걸림: 처음엔 빠르게, 끝에 천천히 돌아 노린 곳에 멈칫한다.
		const float Alpha = FMath::Clamp(Elapsed / Fall.HoldTime, 0.f, 1.f);
		SetActorRotation(FQuat::Slerp(HoldFrom, FallRotation, FMath::InterpEaseOut(0.f, 1.f, Alpha, 2.f)));
		if (Elapsed >= Fall.HoldTime)
		{
			StartFalling();
		}
		return;
	}
	const float Alpha = FMath::Clamp(Elapsed / Fall.FallTime, 0.f, 1.f);
	const float U = FMath::Pow(Alpha, Fall.EaseExponent);
	const FVector Previous = GetActorLocation();
	SetActorLocation(FallPoint(U));
	UpdateTrail(DeltaSeconds > 0.f ? FVector::Dist(Previous, GetActorLocation()) / DeltaSeconds : 0.f);
	if (Fall.ArcHeight > 0.f)
	{
		SetActorRotation(FallDirection(U).ToOrientationQuat());
	}
	if (UAudioComponent* const Audio = FallAudio.Get())
	{
		Audio->SetPitchMultiplier(FMath::Lerp(Impact.FallPitch.X, Impact.FallPitch.Y, U));
	}
	if (Alpha >= 1.f)
	{
		Land();
	}
}

FVector AknightMonsterSpikeProjectile::FallPoint(float U) const
{
	if (Fall.ArcHeight <= 0.f)
	{
		return FMath::Lerp(FallStart, Impact.Landing, U);
	}
	const float V = 1.f - U;
	return FallStart * (V * V) + FallControl * (2.f * V * U) + Impact.Landing * (U * U);
}

FVector AknightMonsterSpikeProjectile::FallDirection(float U) const
{
	const FVector Tangent = Fall.ArcHeight > 0.f
		? (FallControl - FallStart) * (1.f - U) + (Impact.Landing - FallControl) * U
		: Impact.Landing - FallStart;
	const FVector Direction = Tangent.GetSafeNormal();
	return Direction.IsNearlyZero() ? FVector::DownVector : Direction;
}

void AknightMonsterSpikeProjectile::TickStuck(float DeltaSeconds)
{
	Elapsed += DeltaSeconds;
	const float Stuck = FMath::Max(Impact.StuckTime, 0.01f);
	const float Heat = 1.f - FMath::Clamp(Elapsed / Stuck, 0.f, 1.f);
	if (bCoolingHeatEnabled)
	{
		SetHeat(Heat);
	}
	// 식으면 표면 불길이 꺼진다(남은 불티는 스스로 사라진다).
	if (StuckFire && StuckFire->IsActive() && Heat < StuckEffectOffHeat)
	{
		StuckFire->Deactivate();
	}
	const float FadeTime = FMath::Min(Impact.FadeTime, Stuck);
	if (FadeTime > 0.f && Elapsed > Stuck - FadeTime)
	{
		const float Fade = FMath::SmoothStep(0.f, 1.f, (Elapsed - (Stuck - FadeTime)) / FadeTime);
		for (UMaterialInstanceDynamic* const Material : HeatMaterials)
		{
			Material->SetScalarParameterValue(TEXT("Fade"), Fade);
		}
		if (PawnBlocker->IsCollisionEnabled())
		{
			if (Fade < .95f)
			{
				SetPawnBlockerSize(1.f - Fade);
			}
			else
			{
				PawnBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				ClearPawnPassThrough();
			}
		}
	}
	else if (Impact.SinkTime > 0.f)
	{
		const float SinkStart = Stuck - Impact.SinkTime;
		const float Sink = FMath::Clamp((Elapsed - SinkStart) / Impact.SinkTime, 0.f, 1.f);
		// 박힌 방향 그대로 땅속으로 밀어 넣는다.
		SetActorLocation(StuckLocation + FallRotation.GetForwardVector() * SpikeLength * FMath::InterpEaseIn(0.f, 1.f, Sink, 2.f));
	}
	if (!PassThroughCapsules.IsEmpty())
	{
		RefreshPawnPassThrough();
	}
}

void AknightMonsterSpikeProjectile::EnablePawnBlocker()
{
	if (!Impact.bBlockPawnsWhenLanded || !Impact.bHasLandingSurface || SpikeLength <= 0.f || SpikeBlockRadius <= 0.f)
	{
		return;
	}
	SetPawnBlockerSize(1.f);
	TArray<FOverlapResult> Overlaps;
	FindOverlappingPawns(Overlaps);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const ACharacter* const Character = Cast<ACharacter>(Overlap.GetActor());
		UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		if (Capsule && Overlap.GetComponent() == Capsule)
		{
			Capsule->IgnoreActorWhenMoving(this, true);
			PassThroughCapsules.AddUnique(Capsule);
		}
	}
	PawnBlocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	SetActorEnableCollision(true);
}

void AknightMonsterSpikeProjectile::SetPawnBlockerSize(float VisibleFraction)
{
	const float HalfLength = SpikeLength * VisibleFraction * .5f;
	const float Radius = FMath::Min(SpikeBlockRadius * VisibleFraction, HalfLength);
	PawnBlocker->SetCapsuleSize(Radius, HalfLength, false);
	PawnBlocker->SetRelativeLocation(FVector(-HalfLength, 0.f, 0.f));
}

void AknightMonsterSpikeProjectile::FindOverlappingPawns(TArray<FOverlapResult>& Overlaps) const
{
	float Radius, HalfHeight;
	PawnBlocker->GetScaledCapsuleSize(Radius, HalfHeight);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightSpikePawnExit), false, this);
	GetWorld()->OverlapMultiByObjectType(Overlaps, PawnBlocker->GetComponentLocation(), PawnBlocker->GetComponentQuat(),
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeCapsule(Radius, HalfHeight), Params);
}

void AknightMonsterSpikeProjectile::RefreshPawnPassThrough()
{
	TArray<FOverlapResult> Overlaps;
	FindOverlappingPawns(Overlaps);
	PassThroughCapsules.RemoveAll([this, &Overlaps](const TWeakObjectPtr<UCapsuleComponent>& Entry)
	{
		UCapsuleComponent* const Capsule = Entry.Get();
		if (!Capsule)
		{
			return true;
		}
		if (Overlaps.ContainsByPredicate([Capsule](const FOverlapResult& Overlap) { return Overlap.GetComponent() == Capsule; }))
		{
			return false;
		}
		Capsule->IgnoreActorWhenMoving(this, false);
		return true;
	});
}

void AknightMonsterSpikeProjectile::ClearPawnPassThrough()
{
	for (const TWeakObjectPtr<UCapsuleComponent>& Entry : PassThroughCapsules)
	{
		if (UCapsuleComponent* const Capsule = Entry.Get())
		{
			Capsule->IgnoreActorWhenMoving(this, false);
		}
	}
	PassThroughCapsules.Reset();
}

void AknightMonsterSpikeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearPawnPassThrough();
	Super::EndPlay(EndPlayReason);
}

bool AknightMonsterSpikeProjectile::BlocksCharacter(const ACharacter& Character) const
{
	return PawnBlocker->IsCollisionEnabled() && !PassThroughCapsules.ContainsByPredicate([&Character](const TWeakObjectPtr<UCapsuleComponent>& Entry)
	{
		return Entry.Get() == Character.GetCapsuleComponent();
	});
}

void AknightMonsterSpikeProjectile::Land()
{
	bLanded = true;
	Elapsed = 0.f;
	Trail->SetVisibility(false);
	SetActorLocation(Impact.Landing);
	if (Impact.bPlayBackSpikeHaptic && Impact.bHasLandingSurface)
	{
		UKnightHapticsBridge::PlayWorldEvent(Attacker.Get(), EKnightHapticEvent::JanyeolBackSpike);
	}
	// 박힌 방향(곡선이면 수직). 가라앉기도 이 방향으로 한다.
	FallRotation = FallDirection(1.f).ToOrientationQuat();
	SetActorRotation(FallRotation);
	StuckLocation = Impact.Landing;
	SetLifeSpan(FMath::Max(Impact.StuckTime, 0.01f));
	EnablePawnBlocker();
	// 표면 불길: 땅 위로 솟은 뒤쪽 절반(-X)의 가운데에, 위가 +Z인 채로 붙인다.
	if (StuckEffect)
	{
		const FVector Center = Impact.Landing - FallRotation.GetForwardVector() * SpikeLength * 0.4f;
		StuckFire = UNiagaraFunctionLibrary::SpawnSystemAttached(StuckEffect, Root, NAME_None, Center, FRotator::ZeroRotator,
			FVector(SpikeLength / StuckEffectRefLength), EAttachLocation::KeepWorldPosition, true, ENCPoolMethod::None);
		if (StuckFire)
		{
			StuckFire->SetUsingAbsoluteRotation(true);
			StuckFire->SetWorldRotation(FRotator::ZeroRotator);
		}
	}
	for (UNiagaraSystem* const Effect : Impact.Effects)
	{
		if (Effect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, Impact.Landing, FRotator::ZeroRotator, FVector(FMath::Max(Impact.EffectScale, 0.01f)), true, true,
				ENCPoolMethod::AutoRelease);
		}
	}
	if (Impact.ImpactSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Impact.ImpactSound, Impact.Landing, Impact.ImpactVolume, Impact.ImpactPitch);
	}
	if (Impact.ImpactLayerSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Impact.ImpactLayerSound, Impact.Landing, Impact.ImpactLayerVolume, Impact.ImpactLayerPitch);
	}
	if (Impact.ImpactSound || Impact.ImpactLayerSound)
	{
		UE_LOG(LogknightAI, Verbose, TEXT("%s: spike impact sound %s x%.2f + %s x%.2f."), *GetName(), *GetNameSafe(Impact.ImpactSound), Impact.ImpactPitch,
			*GetNameSafe(Impact.ImpactLayerSound), Impact.ImpactLayerPitch);
	}
	if (Impact.Shake)
	{
		UGameplayStatics::PlayWorldCameraShake(this, Impact.Shake, Impact.Landing, Impact.ShakeInnerRadius, Impact.ShakeOuterRadius);
	}
	UWorld* const World = GetWorld();
	AActor* const AttackerActor = Attacker.Get();
	// 쏜 몬스터가 이미 죽었으면(처치 연출) 가시는 그대로 꽂히되 맞히지 않는다.
	if (!World || !AttackerActor || AknightMonsterCharacterBase::IsDefeatedMonster(AttackerActor))
	{
		return;
	}

	// 가시는 대상을 통과해 땅에 박히므로, 착탄점 위 낙하 경로(기둥) 안에 있던 대상이 맞는다. 맞은 기록은 볼리 전체가 같이 쓴다.
	const float HalfHeight = FMath::Max(Impact.PathHeight * 0.5f, Impact.HitRadius);
	const FVector PathCenter = Impact.Landing + FVector::UpVector * HalfHeight;
	FknightSpikeVolleyHits LocalVolley;
	FknightSpikeVolleyHits& Volley = VolleyHits ? *VolleyHits : LocalVolley;
	const double Now = World->GetTimeSeconds();
	// 아직 다시 맞을 수 없는 대상은 이미 맞은 것으로 넘겨 건너뛰게 한다.
	TSet<TWeakObjectPtr<AActor>> Skip;
	for (const TPair<TWeakObjectPtr<AActor>, double>& Entry : Volley.LastHitTime)
	{
		if (Volley.RehitInterval < 0.f || Now - Entry.Value < Volley.RehitInterval)
		{
			Skip.Add(Entry.Key);
		}
	}
	TSet<TWeakObjectPtr<AActor>> Hit = Skip;
	const int32 NewHits = UknightCombatLibrary::ApplyAreaMeleeHits(AttackerActor, PathCenter, FCollisionShape::MakeCapsule(Impact.HitRadius, HalfHeight),
		HitParams, Hit, [](const AActor&) { return true; },
		[this, AttackerActor](AActor& Target, EknightHitOutcome Outcome) { UknightMonsterGuardPushComponent::HandleHit(AttackerActor, Target, Outcome, GuardReaction); },
		FVector::UpVector);
	if (Impact.ShockwaveRadius > 0.f)
	{
		ApplyShockwave(*World, *AttackerActor, Hit);
	}
	for (const TWeakObjectPtr<AActor>& Actor : Hit)
	{
		if (!Skip.Contains(Actor))
		{
			Volley.LastHitTime.Add(Actor, Now);
		}
	}

#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugCapsule(World, PathCenter, HalfHeight, Impact.HitRadius, FQuat::Identity, NewHits == 0 ? FColor::Red : FColor::Magenta, false, 1.f, 0, 3.f);
	}
#endif
}

void AknightMonsterSpikeProjectile::ApplyShockwave(UWorld& World, AActor& AttackerActor, TSet<TWeakObjectPtr<AActor>>& Hit)
{
	// 땅을 따라 퍼지는 충격파: 착탄점 둘레 원기둥(높이는 사람 키 정도). Hit에 이미 있는(직격으로 맞은) 대상은 건너뛴다.
	constexpr float ShockwaveHalfHeight = 150.f;
	const FVector Center = Impact.Landing + FVector::UpVector * ShockwaveHalfHeight;
	const int32 NewHits = UknightCombatLibrary::ApplyAreaMeleeHits(&AttackerActor, Center,
		FCollisionShape::MakeCapsule(Impact.ShockwaveRadius, FMath::Max(ShockwaveHalfHeight, Impact.ShockwaveRadius)), Impact.ShockwaveHitParams, Hit,
		[Center = Impact.Landing, Radius = Impact.ShockwaveRadius](const AActor& Target)
		{
			// 캡슐은 반경만큼 위아래로도 둥글게 커지므로, 수평 거리로 다시 거른다(공중 높이 있는 대상은 넘어간다).
			const FVector Delta = Target.GetActorLocation() - Center;
			return FVector2D(Delta).SizeSquared() <= FMath::Square(Radius) && Delta.Z <= ShockwaveHalfHeight * 2.f + 200.f;
		},
		[this, &AttackerActor](AActor& Target, EknightHitOutcome Outcome) { UknightMonsterGuardPushComponent::HandleHit(&AttackerActor, Target, Outcome, GuardReaction); },
		FVector::UpVector);

#if ENABLE_DRAW_DEBUG
	if (knightMonsterDebug::ShouldDrawAttacks())
	{
		DrawDebugCylinder(&World, Impact.Landing, Impact.Landing + FVector::UpVector * ShockwaveHalfHeight * 2.f, Impact.ShockwaveRadius, 32,
			NewHits == 0 ? FColor::Orange : FColor::Magenta, false, 1.f, 0, 3.f);
	}
#endif
}
