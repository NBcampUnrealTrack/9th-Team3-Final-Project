#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterBlinkBack.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterCrystal.h"
#include "Monster/knightMonsterCrystalSubsystem.h"
#include "Monster/knightMonsterDebug.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "TimerManager.h"
#include "knight.h"

namespace
{
constexpr int32 PillarCount = 5;
constexpr float HalfSweep = 100.f;
constexpr float SweepSeconds = 1.6f;
constexpr float SpearRadius = 45.f;
} // namespace

UknightGameplayAbility_HeukgwanCrystalCollapse::UknightGameplayAbility_HeukgwanCrystalCollapse(const FObjectInitializer& Initializer)
    : Super(Initializer)
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	ActivationGroup = EknightAbilityActivationGroup::Independent;
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = knightMonsterTags::Event_FinalUltimate;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
	PillarClass = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Crystal/BP_Heukgwan_Crystal.BP_Heukgwan_Crystal_C"));
	AbsorbMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_CrystalAbsorb.AM_Heukgwan_CrystalAbsorb"));
	BlinkMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_BlinkBack.AM_Heukgwan_BlinkBack"));
	StaggerMontage = FSoftObjectPath(TEXT("/Game/Knight/Creatures/Heukgwan/Montages/AM_Heukgwan_Hit.AM_Heukgwan_Hit"));
}

APawn* UknightGameplayAbility_HeukgwanCrystalCollapse::Target() const
{
	const auto* PC = GetWorld()->GetFirstPlayerController();
	return PC ? PC->GetPawn() : nullptr;
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::GroundAt(const FVector& At, FVector& Ground) const
{
	FVector Nav;
	if (!UNavigationSystemV1::K2_ProjectPointToNavigation(Boss.Get(), At, Nav, nullptr, {}, FVector(180, 180, 1600)))
	{
		return false;
	}
	FHitResult HitResult;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseGround), false, Boss.Get());
	Query.AddIgnoredActor(Target());
	if (!GetWorld()->LineTraceSingleByObjectType(
	        HitResult, Nav + FVector(0, 0, 90), Nav - FVector(0, 0, 250), FCollisionObjectQueryParams(ECC_WorldStatic), Query) ||
	    !Boss->GetCharacterMovement()->IsWalkable(HitResult))
	{
		return false;
	}
	Ground = HitResult.ImpactPoint;
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event)
{
	Super::ActivateAbility(Handle, Info, Activation, Event);
	Boss = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Event || Event->EventTag != knightMonsterTags::Event_FinalUltimate || !Boss.IsValid() ||
	    !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		EndAbility(Handle, Info, Activation, true, true);
		return;
	}
	FBox Arena(ForceInit);
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		const FBox Bounds = It->GetComponentsBoundingBox(true);
		if (Bounds.IsValid && Bounds.IsInsideXY(Boss->GetActorLocation()))
		{
			Arena = Bounds;
			break;
		}
	}
	const FVector ArenaMid = Arena.IsValid ? Arena.GetCenter() : Boss->GetActorLocation();
	const FVector SurfaceSeed(ArenaMid.X, ArenaMid.Y, Boss->GetActorLocation().Z - Boss->GetSimpleCollisionHalfHeight());
	if (!Arena.IsValid || !GroundAt(SurfaceSeed, Center) || !Target() || !PillarClass.LoadSynchronous())
	{
		UE_LOG(LogknightAI, Error, TEXT("Crystal collapse could not initialize the arena, player or pillar class."));
		FinishPattern();
		return;
	}
	SweepNumber = SpearNumber = BlinkRetries = 0;
	Boss->GetCharacterMovement()->StopMovementImmediately();
	Playing = AbsorbMontage.LoadSynchronous();
	Boss->PlayAnimMontage(Playing);
	const auto Crystals = GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->GetCrystals();
	for (const auto& Weak : Crystals)
	{
		auto* Rock = Weak.Get();
		if (!Rock || !Arena.IsInsideXY(Rock->GetActorLocation()) || (Rock->IsThrown() && Rock->GetOwner() != Boss.Get()))
		{
			continue;
		}
		Rock->SetCollapseAbsorbed(true);
		Absorbed.Add(Rock);
	}
	LastTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(Clock, this, &ThisClass::Step, 1.f / 60.f, true);
	SetStage(EknightCrystalCollapseStage::Absorb);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::SetStage(EknightCrystalCollapseStage Next)
{
	Age = 0.f;
	Stage = Next;
	OnStageChanged.Broadcast(Stage);
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::PlanPillars()
{
	APawn* Hero = Target();
	if (!Hero)
	{
		return false;
	}
	const FVector At = Hero->GetActorLocation();
	const FVector TowardCenter = (Center - At).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	Layout = At + TowardCenter * FMath::Min(1100., FVector::Dist2D(At, Center));
	PillarLocations.Reset();
	for (int32 I = 0; I < PillarCount; ++I)
	{
		for (float Offset : {0.f, 18.f, -18.f, 36.f, -36.f, 72.f, 144.f, 216.f})
		{
			// Put the first pillar within walking distance even when the player starts against the arena wall.
			const FVector Dir = TowardCenter.RotateAngleAxis(I * 72.f + Offset, FVector::UpVector);
			const FVector Desired = I == 0 ? At + Dir * 850.f : Layout + Dir * 1050.f;
			FVector Ground;
			if (!GroundAt(Desired, Ground) || FVector::Dist2D(Ground, Center) < 670. ||
			    FVector::Dist2D(Ground, Boss->GetActorLocation()) < 620. ||
			    PillarLocations.ContainsByPredicate([&](const FVector& P) { return FVector::Dist2D(P, Ground) < 550.; }))
			{
				continue;
			}
			PillarLocations.Add(Ground);
			break;
		}
		if (PillarLocations.Num() != I + 1)
		{
			return false;
		}
	}
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::RaisePillars()
{
	FActorSpawnParameters Params;
	Params.Owner = Boss.Get();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const FVector& At : PillarLocations)
	{
		auto* Rock = GetWorld()->SpawnActor<AknightMonsterCrystal>(PillarClass.Get(), At, FRotator::ZeroRotator, Params);
		if (!Rock)
		{
			FinishPattern();
			return;
		}
		Pillars.Add(Rock);
		Rock->RaiseCollapsePillar();
	}
	SetStage(EknightCrystalCollapseStage::Rise);
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::BlinkGroundAt(const FVector& Desired, FVector& Out) const
{
	FVector Ground;
	if (!GroundAt(Desired, Ground))
	{
		return false;
	}
	const FVector Offset(0.f, 0.f, Boss->GetSimpleCollisionHalfHeight() + 20.f);
	FVector Mid = Ground + Offset;
	const FRotator Facing = (Layout - Ground).GetSafeNormal2D().Rotation();
	if (!GetWorld()->FindTeleportSpot(Boss.Get(), Mid, Facing) || FVector::DistSquared2D(Mid, Ground) > FMath::Square(120.f))
	{
		return false;
	}
	Out = Mid - Offset;
	return true;
}

bool UknightGameplayAbility_HeukgwanCrystalCollapse::WarnBlink(bool bToCenter)
{
	bCenterBlink = bToCenter;
	APawn* Hero = Target();
	if (!Hero)
	{
		return false;
	}
	if (bToCenter)
	{
		// The player or arena collision may occupy the exact center. Announce the closest fitting point.
		bool bFound = BlinkGroundAt(Center, BlinkDestination);
		for (float Radius : {180.f, 360.f, 540.f, 720.f})
		{
			if (bFound)
			{
				break;
			}
			for (int32 I = 0; I < 8; ++I)
			{
				const FVector Direction = FRotator(0, I * 45.f, 0).Vector();
				if (BlinkGroundAt(Center + Direction * Radius, BlinkDestination))
				{
					bFound = true;
					break;
				}
			}
		}
		if (!bFound)
		{
			BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
		}
	}
	else
	{
		const FVector At = Hero->GetActorLocation();
		const FVector Previous = (Boss->GetActorLocation() - Layout).GetSafeNormal2D();
		float Best = -MAX_flt;
		for (const auto& Weak : Pillars)
		{
			const auto* Rock = Weak.Get();
			if (!Rock || !Rock->IsCover())
			{
				continue;
			}
			const FVector Anchor = Rock->GetActorLocation();
			const FVector Axis = (Anchor - At).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
			for (float Angle : {0.f, 30.f, -30.f, 60.f, -60.f})
			{
				const FVector Dir = Axis.RotateAngleAxis(Angle, FVector::UpVector);
				FVector Ground;
				if (!BlinkGroundAt(Anchor + Dir * 2000.f, Ground))
				{
					continue;
				}
				const float Alignment = FVector::DotProduct((Ground - Layout).GetSafeNormal2D(), Previous);
				if (SweepNumber > 1 && Alignment > .4f)
				{
					continue;
				}
				const float Score = -FVector::Dist2D(Anchor, At) - FMath::Abs(Angle) * 5.f - (SweepNumber > 1 ? Alignment * 800.f : 0.f);
				if (Score > Best)
				{
					Best = Score;
					BlinkDestination = Ground;
				}
			}
		}
		if (Best == -MAX_flt)
		{
			// Without a standing pillar the player can still play out the sweep and roll the blast.
			bool bFound = false;
			for (float Angle : {180.f, 150.f, -150.f, 120.f, -120.f, 90.f, -90.f})
			{
				const FVector Direction =
				    Previous.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector).RotateAngleAxis(Angle, FVector::UpVector);
				if (BlinkGroundAt(Layout + Direction * 2600.f, BlinkDestination))
				{
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
			}
		}
	}
	SetStage(EknightCrystalCollapseStage::BlinkWarning);
	return true;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Blink()
{
	const FRotator Facing = ((bCenterBlink && Target() ? Target()->GetActorLocation() : Layout) - BlinkDestination).GetSafeNormal2D().Rotation();
	if (FVector::DistSquared2D(Boss->GetActorLocation(), BlinkDestination) > 4.f &&
	    !UknightGameplayAbility_MonsterBlinkBack::BlinkToGround(*Boss, BlinkDestination, Facing))
	{
		if (++BlinkRetries <= 2 && WarnBlink(bCenterBlink))
		{
			return;
		}
		UE_LOG(LogknightAI, Warning, TEXT("Crystal collapse: repeated obstruction; telegraphing the attack from the current position."));
		BlinkDestination = Boss->GetActorLocation() - FVector::UpVector * Boss->GetSimpleCollisionHalfHeight();
		SetStage(EknightCrystalCollapseStage::BlinkWarning);
		return;
	}
	BlinkRetries = 0;
	if (bCenterBlink)
	{
		for (auto& Rock : Pillars)
		{
			if (Rock.IsValid() && Rock->IsCover())
			{
				Rock->SetDrain(1.f);
			}
		}
		SetStage(EknightCrystalCollapseStage::BlastWarning);
		return;
	}
	// The BlinkBack montage contains three normal-attack damage notifies. Reuse its flight
	// motion and slot; only this ability owns hit windows and cover consumption during the finale.
	UAnimMontage* Montage = BlinkMontage.LoadSynchronous();
	UAnimInstance* Anim = Boss->GetMesh()->GetAnimInstance();
	if (Anim && Montage && !Montage->SlotAnimTracks.IsEmpty())
	{
		const FSlotAnimationTrack& Slot = Montage->SlotAnimTracks[0];
		if (const FAnimSegment* Segment = Slot.AnimTrack.GetSegmentAtTime(3.f))
		{
			Playing = Anim->PlaySlotAnimationAsDynamicMontage(Segment->GetAnimReference(), Slot.SlotName, .15f, .2f, 1.f, 1, -1.f,
			    FMath::Max(0.f, Segment->ConvertTrackPosToAnimPos(3.f) - 1.4f));
		}
	}
	AimYaw = Facing.Yaw;
	BreathYaw = AimYaw - HalfSweep;
	Contacts.Reset();
	Blocked.Reset();
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	SetStage(EknightCrystalCollapseStage::BreathReady);
}

AknightMonsterCrystal* UknightGameplayAbility_HeukgwanCrystalCollapse::CoverFor(const APawn& Player) const
{
	TArray<AknightMonsterCrystal*> Between;
	const FVector From = Boss->GetActorLocation();
	GetWorld()->GetSubsystem<UknightMonsterCrystalSubsystem>()->FindCoveringCrystals(From, Player.GetActorLocation(), Between);
	AknightMonsterCrystal* First = nullptr;
	for (auto* Rock : Between)
	{
		if (Rock->GetOwner() == Boss.Get() && Rock->GetCollapseBlocksLeft() > 0 &&
		    (!First || FVector::DistSquared2D(From, Rock->GetActorLocation()) < FVector::DistSquared2D(From, First->GetActorLocation())))
		{
			First = Rock;
		}
	}
	return First;
}

EknightHitOutcome UknightGameplayAbility_HeukgwanCrystalCollapse::Hit(APawn& Player, float Damage, bool bParry, const FVector& From) const
{
	FknightMeleeHitParams Params;
	Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	Params.BaseDamage = Damage;
	Params.MotionValue = 0.f;
	Params.PoiseDamage = 0.f;
	Params.bCanBeParried = bParry;
	Params.bParryBuildsPoise = false;
	Params.HitStopDuration = Params.ParryHitStopDuration = 0.f;
	const FVector At = Player.GetActorLocation();
	FHitResult Contact(&Player, Cast<UPrimitiveComponent>(Player.GetRootComponent()), At, (From - At).GetSafeNormal());
	Contact.TraceStart = From;
	Contact.TraceEnd = At;
	const auto Result = UknightCombatLibrary::ApplyMeleeHit(Boss.Get(), Contact, Params, this);
	UE_LOG(LogknightAI, Verbose, TEXT("Crystal collapse %s: %s"), *UEnum::GetValueAsString(Stage), *UEnum::GetValueAsString(Result));
	return Result;
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Sweep(float Before)
{
	const float OldAngle = FMath::Lerp(-HalfSweep, HalfSweep, FMath::Clamp(Before / SweepSeconds, 0.f, 1.f));
	const float Angle = FMath::Lerp(-HalfSweep, HalfSweep, FMath::Clamp(Age / SweepSeconds, 0.f, 1.f));
	BreathYaw = AimYaw + Angle;
	Boss->SetActorRotation(FRotator(0, BreathYaw, 0));
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (!Hero || Contacts.Contains(Hero))
		{
			continue;
		}
		const float Yaw = FMath::FindDeltaAngleDegrees(AimYaw, (Hero->GetActorLocation() - Boss->GetActorLocation()).Rotation().Yaw);
		if (Yaw < OldAngle - 6.f || Yaw > Angle + 6.f)
		{
			continue;
		}
		Contacts.Add(Hero);
		if (auto* Rock = CoverFor(*Hero))
		{
			Blocked.Add(Rock);
		}
		else
		{
			Hit(*Hero, 18.f, false, Boss->GetActorLocation());
		}
	}
	if (Age < SweepSeconds)
	{
		return;
	}
	// Keep the second block solid for every player until this sweep has finished.
	for (auto& Rock : Blocked)
	{
		if (Rock.IsValid())
		{
			Rock->BlockCollapseSweep();
		}
	}
	if (SweepNumber == 1)
	{
		PrepareSpear();
	}
	else if (!WarnBlink(true))
	{
		FinishPattern();
	}
}

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::Chest() const
{
	const auto* Mesh = Boss->GetMesh();
	static const FName Socket(TEXT("chest"));
	return Mesh->DoesSocketExist(Socket) ? Mesh->GetSocketLocation(Socket) : Boss->GetActorLocation();
}

FVector UknightGameplayAbility_HeukgwanCrystalCollapse::SpearPoint(float Alpha) const
{
	return FMath::Lerp(FMath::Lerp(SpearStart, SpearBend, Alpha), FMath::Lerp(SpearBend, SpearEnd, Alpha), Alpha);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::PrepareSpear()
{
	APawn* Hero = Target();
	if (!Hero)
	{
		FinishPattern();
		return;
	}
	++SpearNumber;
	Boss->SetActorRotation((Hero->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D().Rotation());
	SpearStart = Chest();
	SpearPosition = SpearStart;
	SpearEnd = Hero->GetActorLocation();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, (SpearEnd - SpearStart).GetSafeNormal2D());
	const float Sign = SpearNumber == 1 ? 1.f : -1.f;
	// Select an arc with clearance around the standing pillars. The endpoint stays fixed after the warning.
	bool bClear = false;
	for (float Offset : {350.f, -350.f, 800.f, -800.f, 1600.f, -1600.f, 3200.f, -3200.f, 5200.f, -5200.f})
	{
		SpearBend = (SpearStart + SpearEnd) * .5f + Side * Sign * Offset;
		bClear = true;
		FVector From = SpearStart;
		for (int32 I = 1; I <= 20 && bClear; ++I)
		{
			const FVector To = SpearPoint(I / 20.f);
			for (auto& Weak : Pillars)
			{
				const auto* Rock = Weak.Get();
				if (!Rock || !Rock->IsCover())
				{
					continue;
				}
				FVector P = Rock->GetActorLocation();
				P.Z = 0;
				if (FMath::PointDistToSegmentSquared(P, FVector(From.X, From.Y, 0), FVector(To.X, To.Y, 0)) <
				    FMath::Square(Rock->GetCoverRadius() + SpearRadius))
				{
					bClear = false;
					break;
				}
			}
			From = To;
		}
		if (bClear)
		{
			break;
		}
	}
	// Even in a tight corner an obstructed spear stops on contact instead of damaging through a pillar.
	SpearTime = FMath::Max(.65f, float(FVector::Dist(SpearStart, SpearBend) + FVector::Dist(SpearBend, SpearEnd)) / 1850.f);
	SetStage(EknightCrystalCollapseStage::SpearWarning);
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AdvanceSpear()
{
	const FVector Previous = SpearPosition;
	const float Alpha = FMath::Min(Age / SpearTime, 1.f);
	SpearPosition = SpearPoint(Alpha);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(CollapseSpear), false, Boss.Get());
	FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, Previous, SpearPosition, FQuat::Identity, Objects, FCollisionShape::MakeSphere(SpearRadius), Query);
	for (const FHitResult& Contact : Hits)
	{
		if (auto* Player = Cast<APawn>(Contact.GetActor()); Player && Player->IsPlayerControlled())
		{
			if (Hit(*Player, 14.f, true, Previous) == EknightHitOutcome::Parried)
			{
				SpearPosition = Contact.Location;
				ReturnStart = SpearPosition;
				SetStage(EknightCrystalCollapseStage::Reflected);
			}
			else
			{
				AfterSpear();
			}
			return;
		}
		const auto* Component = Contact.GetComponent();
		if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)
		{
			AfterSpear();
			return;
		}
	}
	if (Age >= SpearTime)
	{
		AfterSpear();
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::AfterSpear()
{
	if (SpearNumber < 2)
	{
		PrepareSpear();
	}
	else
	{
		++SweepNumber;
		if (!WarnBlink(false))
		{
			FinishPattern();
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::BeginBlast()
{
	SetStage(EknightCrystalCollapseStage::Blast);
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Player = It->IsValid() ? It->Get()->GetPawn() : nullptr;
		if (Player && !CoverFor(*Player))
		{
			Hit(*Player, 24.f, false, Boss->GetActorLocation());
		}
	}
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::FinishPattern()
{
	if (Boss.IsValid() && Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		SetStage(EknightCrystalCollapseStage::Collapse);
		Boss->FinishFinalUltimate();
	}
	K2_EndAbility();
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::Step()
{
	if (!Boss.IsValid() || !Boss->CanAdvanceFinalUltimate(EknightFinalUltimatePhase::Active))
	{
		K2_EndAbility();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const float Delta = float(Now - LastTime) * Boss->CustomTimeDilation;
	LastTime = Now;
	if (Delta <= 0.f)
	{
		return;
	}
	const float Before = Age;
	Age += Delta;
	switch (Stage)
	{
	case EknightCrystalCollapseStage::Absorb:
		if (Age >= 1.4f)
		{
			if (PlanPillars())
			{
				SetStage(EknightCrystalCollapseStage::PillarWarning);
			}
			else
			{
				UE_LOG(LogknightAI, Warning, TEXT("Crystal collapse: no complete walkable pillar layout."));
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::PillarWarning:
		if (Age >= .95f)
		{
			for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			{
				APawn* Hero = It->IsValid() ? It->Get()->GetPawn() : nullptr;
				if (!Hero)
				{
					continue;
				}
				for (const FVector& At : PillarLocations)
				{
					if (FVector::DistSquared2D(At, Hero->GetActorLocation()) <= FMath::Square(150.f + Hero->GetSimpleCollisionRadius()))
					{
						Hit(*Hero, 12.f, false, At);
						break;
					}
				}
			}
			RaisePillars();
		}
		break;
	case EknightCrystalCollapseStage::Rise:
		if (Age >= 1.65f)
		{
			SweepNumber = 1;
			if (!WarnBlink(false))
			{
				FinishPattern();
			}
		}
		break;
	case EknightCrystalCollapseStage::BlinkWarning:
		if (Age >= 1.f)
		{
			Blink();
		}
		break;
	case EknightCrystalCollapseStage::BreathReady:
		if (Age >= 1.4f)
		{
			SetStage(EknightCrystalCollapseStage::Sweep);
		}
		break;
	case EknightCrystalCollapseStage::Sweep:
		Sweep(Before);
		break;
	case EknightCrystalCollapseStage::SpearWarning:
		if (Age >= .8f)
		{
			SetStage(EknightCrystalCollapseStage::Spear);
		}
		break;
	case EknightCrystalCollapseStage::Spear:
		AdvanceSpear();
		break;
	case EknightCrystalCollapseStage::Reflected:
		SpearPosition = FMath::Lerp(ReturnStart, Chest(), FMath::Min(Age / .4f, 1.f));
		if (Age >= .4f)
		{
			Playing = StaggerMontage.LoadSynchronous();
			Boss->PlayAnimMontage(Playing);
			SetStage(EknightCrystalCollapseStage::Stagger);
		}
		break;
	case EknightCrystalCollapseStage::Stagger:
		if (Age >= .85f)
		{
			AfterSpear();
		}
		break;
	case EknightCrystalCollapseStage::BlastWarning:
		if (Age >= 1.2f)
		{
			BeginBlast();
		}
		break;
	case EknightCrystalCollapseStage::Blast:
		if (Age >= .35f)
		{
			FinishPattern();
		}
		break;
	default:
		break;
	}
#if ENABLE_DRAW_DEBUG
	if (Boss.IsValid() && knightMonsterDebug::ShouldDrawAttacks())
	{
		if (Stage == EknightCrystalCollapseStage::BlinkWarning)
		{
			DrawDebugSphere(GetWorld(), BlinkDestination, 140.f, 20, FColor::Purple, false, 0.f);
		}
		if (Stage == EknightCrystalCollapseStage::PillarWarning)
		{
			for (const FVector& Point : PillarLocations)
			{
				DrawDebugSphere(GetWorld(), Point, 150.f, 16, FColor::Cyan, false, 0.f);
			}
		}
		if (Stage == EknightCrystalCollapseStage::Sweep)
		{
			DrawDebugLine(GetWorld(), Chest(), Chest() + FRotator(0, BreathYaw, 0).Vector() * 6000.f, FColor::Purple, false, 0.f, 0, 8.f);
		}
		if (Stage == EknightCrystalCollapseStage::Spear || Stage == EknightCrystalCollapseStage::Reflected)
		{
			DrawDebugSphere(GetWorld(), SpearPosition, SpearRadius, 12, FColor::Purple, false, 0.f);
		}
	}
#endif
}

void UknightGameplayAbility_HeukgwanCrystalCollapse::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
    FGameplayAbilityActivationInfo Activation, bool bReplicateEnd, bool bCancelled)
{
	if (!IsEndAbilityValid(Handle, Info))
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(Clock);
	}
	if (Boss.IsValid() && Playing)
	{
		Boss->StopAnimMontage(Playing);
	}
	for (auto& Rock : Pillars)
	{
		if (Rock.IsValid())
		{
			Rock->Destroy();
		}
	}
	for (auto& Rock : Absorbed)
	{
		if (Rock.IsValid())
		{
			Rock->SetCollapseAbsorbed(false);
		}
	}
	Pillars.Reset();
	Absorbed.Reset();
	Blocked.Reset();
	Contacts.Reset();
	Playing = nullptr;
	Boss.Reset();
	SetStage(EknightCrystalCollapseStage::Inactive);
	Super::EndAbility(Handle, Info, Activation, bReplicateEnd, bCancelled);
}
