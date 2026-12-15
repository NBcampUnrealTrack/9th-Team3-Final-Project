#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterWindLeap.h"

#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRockThrow.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/knightCameraModifier_RoarShockwave.h"
#include "Camera/knightPlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/DecalComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightHitStopComponent.h"
#include "System/knightGameplayTags.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "knight.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

namespace knightMonsterWindLeap
{
	constexpr float TickInterval = 1.f / 60.f;
	constexpr int32 MaxTicks = 100000;
	constexpr float RockSideOffset = 450.f;
	constexpr float KnockbackTickInterval = 1.f / 30.f;
}

UknightGameplayAbility_MonsterWindLeap::UknightGameplayAbility_MonsterWindLeap(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 역풍은 밀기만 한다. 맞아도 피해·강인도 피해는 없다(가드·패링·회피 판정은 다른 공격과 같게 피해 이펙트를 거친다).
	WindHitParams.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
	WindHitParams.BaseDamage = 0.f;
	WindHitParams.MotionValue = 0.f;
	WindHitParams.PoiseDamage = 0.f;
	// 날개가 내려치는 순간 맞은 쪽과 몬스터가 함께 멈춘다(가드면 절반).
	WindHitParams.HitStopDuration = 0.14f;
	// 바람은 쳐 낼 수 없다. 패링 자세면 가드로 버틴다(패링 경직으로 후퇴가 끊기지 않게).
	WindHitParams.bCanBeParried = false;
	// 몸이 보이는 채로 움직이므로 숨기지 않는다.
	HiddenTime = 0.f;
	// 가드한 플레이어는 따로 민다(가드 반응 단계 거리로는 공중 브레스 거리가 안 나온다).
	WindGuardReaction = EknightMonsterGuardReaction::Heavy;
}

float UknightGameplayAbility_MonsterWindLeap::GetSelectionWeight(const FknightMonsterAttackContext& Context) const
{
	return RockThrowTemplate && !bAllowRockVariantSelection ? 0.f : Super::GetSelectionWeight(Context);
}

bool UknightGameplayAbility_MonsterWindLeap::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	const UknightGameplayAbility_MonsterRockThrow* const RockThrow = RockThrowTemplate.GetDefaultObject();
	if (!RockThrow)
	{
		return true;
	}
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(ActorInfo->AvatarActor.Get());
	return Monster && RockThrow->CanFormRock(*Monster);
}

void UknightGameplayAbility_MonsterWindLeap::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	bBlasted = false;
	bRetreatStarted = false;
	bRetreatDone = false;
	LastTickElapsed = 0.f;
	NextGust = 0;
	bMeshLowered = false;
	bHoldStarted = false;
	bFrontActive = false;
	bRockFormationAttempted = false;
	bRockAimLocked = false;
	FrontHitActors.Reset();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (!Monster || !Target)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const float HalfHeight = Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	LeapStart = Monster->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
	LeapEnd = LeapStart;
	bRetreatDone = !bLeapBack;
	if (bLeapBack)
	{
		TArray<FVector> Candidates;
		if (!FindDestinations(*Target, Candidates, 1))
		{
			UE_LOG(LogknightAI, Verbose, TEXT("%s: %s finds no place to leap to."), *GetNameSafe(Monster), *GetName());
			EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
			return;
		}
		LeapEnd = Candidates[0];
		UE_LOG(LogknightAI, Log, TEXT("%s: %s leaps %.0f cm back (will be %.0f cm from target)."), *GetNameSafe(Monster), *GetName(),
			FVector::Dist2D(LeapStart, LeapEnd), FVector::Dist2D(LeapEnd, Target->GetActorLocation()));
	}
	if (USkeletalMeshComponent* const Mesh = Monster->GetMesh())
	{
		MeshBaseLocation = Mesh->GetRelativeLocation();
	}

	// 순간이동 브레스의 이동(순간이동·몸 숨기기)은 건너뛰고, 제자리에서 범위 공격(몽타주·예고·브레스 판정)을 시작한다.
	UknightGameplayAbility_MonsterAreaAttack::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive())
	{
		return;
	}
	// 첫 프레임부터 공중 자세가 섞여 들므로 같은 프레임에 메시를 내려 둔다.
	UpdateLift(0.f);
	// 범위 공격 시계(Elapsed, 몬스터 시간)에 맞춰 날갯짓·역풍·몸 돌리기를 진행한다.
	UAbilityTask_Repeat* const LeapTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterWindLeap::TickInterval, knightMonsterWindLeap::MaxTicks);
	LeapTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleLeapTick);
	LeapTask->ReadyForActivation();
}

bool UknightGameplayAbility_MonsterWindLeap::AcceptDestination(const FVector& Direction, const FVector& Away, const FVector& FromCenter,
	const FVector& ToCenter) const
{
	// 타깃 너머로 넘어가는 자리는 뺀다(머리 위를 가로질러 카메라 뒤로 사라진다).
	if (FVector::DotProduct(Direction, Away) < FMath::Cos(FMath::DegreesToRadians(MaxEscapeAngle)))
	{
		return false;
	}
	// 날아가는 길(몸이 뜬 높이)이 벽·지형에 막히면 뺀다. 땅에 놓인 바위는 몸이 떠서 넘어간다.
	const AActor* const Avatar = GetAvatarActorFromActorInfo();
	const ACharacter* const Character = Cast<ACharacter>(Avatar);
	UWorld* const World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World || !Character)
	{
		return true;
	}
	const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Lift(0.f, 0.f, PathCheckHeight - HalfHeight);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterWindLeapPath), false, Avatar);
	return !World->LineTraceTestByObjectType(FromCenter + Lift, ToCenter + Lift, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}

void UknightGameplayAbility_MonsterWindLeap::HandleLeapTick(int32 ActionNumber)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const float Now = GetElapsed();
	const float Step = FMath::Max(0.f, Now - LastTickElapsed);
	LastTickElapsed = Now;

	UpdateLift(Now);
	while (GustTimes.IsValidIndex(NextGust) && Now >= GustTimes[NextGust])
	{
		Gust(1.f, GustShakeScale);
		++NextGust;
	}
	if (!bHoldStarted && HoldStartTime >= 0.f && Now >= HoldStartTime)
	{
		bHoldStarted = true;
		StartHold();
	}
	if (!bBlasted && Now >= WindBlastTime)
	{
		bBlasted = true;
		BlastWind();
	}
	UpdateFront(Now);
	UpdateRockFollowUp(*Monster, Now);

	const float HalfHeight = Monster->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (!bRetreatDone && Now >= RetreatStartTime)
	{
		if (!bRetreatStarted)
		{
			bRetreatStarted = true;
			SpawnTrail(LeapStart, LeapEnd);
		}
		const float Alpha = FMath::Clamp((Now - RetreatStartTime) / FMath::Max(RetreatEndTime - RetreatStartTime, 0.01f), 0.f, 1.f);
		const FVector Flat = FMath::Lerp(LeapStart, LeapEnd, FMath::SmoothStep(0.f, 1.f, Alpha));
		// 땅을 따라간다(몸이 뜨는 높이는 애니메이션). 출발·도착 높이 사이에서 바닥을 찾고, 못 찾으면 둘 사이 높이를 쓴다.
		const float BaseZ = FMath::Lerp(LeapStart.Z, LeapEnd.Z, Alpha);
		FVector Feet(Flat.X, Flat.Y, BaseZ);
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterWindLeapGround), false, Monster);
		if (World->LineTraceSingleByObjectType(Ground, FVector(Flat.X, Flat.Y, BaseZ + HalfHeight * 3.f), FVector(Flat.X, Flat.Y, BaseZ - HalfHeight * 3.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			Feet.Z = Ground.ImpactPoint.Z;
		}
		// 몸이 떠 있으므로 땅에 놓인 바위·플레이어에 걸리지 않고 지나간다(도착점은 비어 있는 자리로 골랐다).
		Monster->SetActorLocation(Feet + FVector(0.f, 0.f, HalfHeight), false, nullptr, ETeleportType::None);
		if (Alpha >= 1.f)
		{
			bRetreatDone = true;
			UE_LOG(LogknightAI, Verbose, TEXT("%s: %s landed the leap at %s."), *GetNameSafe(Monster), *GetName(), *Feet.ToCompactString());
		}
	}

	// 후속 공격이 나갈 때까지 타깃 쪽으로 돈다.
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (Target && Now < WindupTime && FaceTargetRate > 0.f)
	{
		const FVector ToTarget = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			const FRotator Current = Monster->GetActorRotation();
			const float Delta = FMath::FindDeltaAngleDegrees(Current.Yaw, ToTarget.Rotation().Yaw);
			const float Turn = FMath::Clamp(Delta, -FaceTargetRate * Step, FaceTargetRate * Step);
			Monster->SetActorRotation(FRotator(0.f, Current.Yaw + Turn, 0.f));
		}
	}
}

void UknightGameplayAbility_MonsterWindLeap::UpdateRockFollowUp(AknightMonsterCharacterBase& Monster, float Now)
{
	const UknightGameplayAbility_MonsterRockThrow* const RockThrow = RockThrowTemplate.GetDefaultObject();
	if (!RockThrow || !bBlasted || bFrontActive || Now >= WindupTime)
	{
		return;
	}
	if (!bRockFormationAttempted)
	{
		bRockFormationAttempted = true;
		const USkeletalMeshComponent* const Mesh = Monster.GetMesh();
		const FVector Origin = Mesh && !AreaSocket.IsNone() && Mesh->DoesSocketExist(AreaSocket)
			? Mesh->GetSocketLocation(AreaSocket) : Monster.GetActorLocation() + FVector::UpVector * 1000.f;
		const FVector Center = Origin + Monster.GetActorRightVector() * knightMonsterWindLeap::RockSideOffset;
		AknightMonsterCrystal* const Rock = RockThrow->FormRock(Monster, Center);
		FormingRock = Rock;
		if (Rock)
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: %s forms %s at %s."), *Monster.GetName(), *GetName(), *Rock->GetName(), *Center.ToCompactString());
		}
	}
	if (AknightMonsterCrystal* const Rock = FormingRock.Get();
		Rock && !bRockAimLocked && Rock->IsReadyToLaunch() && Now >= WindupTime - RockThrow->GetFlashTime())
	{
		RockAimPoint = RockThrow->FlashRock(Monster, *Rock, RockWarningId);
		bRockAimLocked = true;
		UE_LOG(LogknightAI, Verbose, TEXT("%s: %s locks %s aim at %s."), *Monster.GetName(), *GetName(), *Rock->GetName(), *RockAimPoint.ToCompactString());
	}
}

void UknightGameplayAbility_MonsterWindLeap::OnImpact()
{
	const UknightGameplayAbility_MonsterRockThrow* const RockThrow = RockThrowTemplate.GetDefaultObject();
	if (!RockThrow)
	{
		Super::OnImpact();
		return;
	}
	AknightMonsterCrystal* const Rock = FormingRock.Get();
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (Rock && Monster && bRockAimLocked)
	{
		UknightGameplayAbility_MonsterRockThrow::StopRockWarning(GetWorld(), RockWarningId);
		FormingRock.Reset();
		if (RockThrow->LaunchRock(*Monster, *Rock, RockAimPoint, *this))
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: %s launches %s at %s."), *Monster->GetName(), *GetName(), *Rock->GetName(), *RockAimPoint.ToCompactString());
		}
	}
}

void UknightGameplayAbility_MonsterWindLeap::BlastWind()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	// 바람 전선은 몸 아래 바닥에서 퍼진다(판정 구체 가운데는 플레이어 몸통 높이쯤).
	const FVector Ground = GetGroundBelow(Monster->GetActorLocation());
	FrontOrigin = Ground + FVector(0.f, 0.f, 120.f);
	FrontStartTime = GetElapsed();
	FrontHitActors.Reset();
	bFrontActive = true;
	const FRotator Facing(0.f, Monster->GetActorRotation().Yaw, 0.f);
	if (DepartureEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, DepartureEffect, Ground, Facing);
	}
	if (WindBlastEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, WindBlastEffect, Ground, Facing, FVector(WindBlastEffectScale));
	}
	// 흙먼지 벽은 크게, 흔들림은 몬스터 둘레만 약하게. 센 연출은 전선이 닿을 때 낸다.
	Gust(GustBlastScale, BlastShakeScale);
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s wind front starts (%.0f cm/s up to %.0f cm)."), *GetNameSafe(Monster), *GetName(), WindFrontSpeed, WindBlastRadius);
}

void UknightGameplayAbility_MonsterWindLeap::UpdateFront(float Now)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!bFrontActive || !Monster)
	{
		return;
	}
	float Radius = WindFrontStartRadius + WindFrontSpeed * FMath::Max(0.f, Now - FrontStartTime);
	if (Radius >= WindBlastRadius)
	{
		Radius = WindBlastRadius;
		bFrontActive = false;
		StopHoldSound(0.8f);
	}
	// 전선 안에 새로 들어온 플레이어만 맞는다(FrontHitActors). 가드·회피는 닿는 순간의 자세로 판정한다.
	UWorld* const World = Monster->GetWorld();
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* const PC = It->Get();
		ACharacter* const Character = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
		if (!Character || FrontHitActors.Contains(Character))
		{
			continue;
		}
		const FVector Location = Character->GetActorLocation();
		if (FVector::Dist2D(Location, FrontOrigin) > Radius || FMath::Abs(Location.Z - FrontOrigin.Z) > WindFrontMaxHeight)
		{
			continue;
		}
		FrontHitActors.Add(Character);
		HandleWindContact(*Character, ResolveWindOutcome(*Character));
	}
}

EknightHitOutcome UknightGameplayAbility_MonsterWindLeap::ResolveWindOutcome(const ACharacter& Character) const
{
	const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(&Character);
	if (!ASC)
	{
		return EknightHitOutcome::Hit;
	}
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
	{
		return EknightHitOutcome::Ignored;
	}
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable))
	{
		return EknightHitOutcome::Evaded;
	}
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding))
	{
		// 가드 범위는 피해 실행과 같은 기준: 바람이 온 자리(몬스터 발밑)에서 잰다.
		FHitResult Hit;
		Hit.TraceStart = FrontOrigin;
		Hit.TraceEnd = Character.GetActorLocation();
		Hit.Location = Hit.ImpactPoint = Character.GetActorLocation();
		Hit.ImpactNormal = Hit.Normal = (FrontOrigin - Character.GetActorLocation()).GetSafeNormal2D();
		if (GetDefault<UknightDamageExecution>()->IsAttackerInGuardArc(&Character, GetAvatarActorFromActorInfo(), &Hit))
		{
			return EknightHitOutcome::Guarded;
		}
	}
	return EknightHitOutcome::Hit;
}

void UknightGameplayAbility_MonsterWindLeap::HandleWindContact(ACharacter& Character, EknightHitOutcome Outcome)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const bool bGuarded = Outcome == EknightHitOutcome::Guarded || Outcome == EknightHitOutcome::Parried;
	if (!bGuarded && Outcome != EknightHitOutcome::Hit)
	{
		return;
	}
	FVector Away = (Character.GetActorLocation() - FrontOrigin).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = Monster->GetActorForwardVector().GetSafeNormal2D();
	}
	// 닿는 순간 플레이어와 몬스터를 함께 잠깐 멈춘다(가드면 절반).
	const float HitStop = WindHitParams.HitStopDuration * (bGuarded ? 0.5f : 1.f);
	if (HitStop > 0.f)
	{
		for (AActor* const Actor : { static_cast<AActor*>(Monster), static_cast<AActor*>(&Character) })
		{
			if (UknightHitStopComponent* const Stop = Actor->FindComponentByClass<UknightHitStopComponent>())
			{
				Stop->ApplyHitStop(HitStop);
			}
		}
	}
	if (bGuarded)
	{
		// 가드로 버틴다: 가드 반응(밀림 애니메이션)을 받으며 바람에 바깥으로 밀려나고(가드 반응의 단계 밀림은 끈다),
		// 밀린 자리에 발 끌린 자국이 남는다.
		UknightMonsterGuardPushComponent::HandleHit(Monster, Character, Outcome, WindGuardReaction, TNumericLimits<float>::Max());
		if (WindGuardPushSpeed > 0.f)
		{
			Character.LaunchCharacter(Away * WindGuardPushSpeed, true, false);
		}
		SpawnGuardSkid(Character, Away);
	}
	else if (WindPushSpeed > 0.f)
	{
		// 위로 띄우는 것만 LaunchCharacter로 한다. 수평 속도는 공격·부스트 중이면 그 루트 모션에 덮여 거의 밀리지 않는다.
		Character.LaunchCharacter(FVector::UpVector * WindPushSpeed * 0.25f, false, true);
		WindKnockback.StartDirection(*Monster, Character, Away, WindPushSpeed, WindPushTime);
		const int32 Ticks = FMath::CeilToInt(WindPushTime / knightMonsterWindLeap::KnockbackTickInterval);
		UAbilityTask_Repeat* const KnockbackTask = UAbilityTask_Repeat::RepeatAction(this, knightMonsterWindLeap::KnockbackTickInterval, Ticks);
		KnockbackTask->OnPerformAction.AddDynamic(this, &ThisClass::HandleWindKnockbackTick);
		KnockbackTask->ReadyForActivation();
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: wind front %s %s (%.0f cm)."), *GetNameSafe(Monster), bGuarded ? TEXT("guarded by") : TEXT("pushed"),
		*Character.GetName(), FVector::Dist2D(Character.GetActorLocation(), FrontOrigin));

	// 맞은 쪽: 몸에서 밀리는 방향으로 흙먼지가 터지고 바람 소리가 난다.
	const FVector Body = Character.GetActorLocation();
	if (WindHitEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, WindHitEffect, Body, Away.Rotation(), FVector(WindHitEffectScale));
	}
	if (WindHitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, WindHitSound, Body);
	}

	// 화면: 그 플레이어 카메라만. 흔들림, 카메라 반응(시야 넓어짐·뒤로 밀림), 바람 파동, 일렁임.
	const APlayerController* const PC = Cast<APlayerController>(Character.GetController());
	AknightPlayerCameraManager* const Camera = PC && PC->IsLocalController() ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr;
	if (!Camera)
	{
		return;
	}
	const float Distance = FVector::Dist2D(Body, FrontOrigin);
	const float Strength = WindCameraRadius > 0.f ? FMath::Clamp(1.f - Distance / WindCameraRadius, 0.3f, 1.f) : 0.f;
	if (WindBlastShake)
	{
		Camera->StartCameraShake(WindBlastShake, 1.f);
	}
	if (Strength > 0.f)
	{
		Camera->PlayMonsterWindBlast(Strength, Away);
	}
	// 바람 파동은 바람이 퍼져 나온 몬스터 발밑 바닥에서 시작한다. 화면 밖(머리 위)에서 시작하면 왜곡이 화면 가장자리를 끌어당겨
	// 테두리처럼 보인다.
	if (WindWaveStrength > 0.f)
	{
		if (UknightCameraModifier_RoarShockwave* const Wave = UknightCameraModifier_RoarShockwave::FindOrAdd(*Camera))
		{
			Wave->AddBurst(FrontOrigin, WindWaveStrength);
		}
	}
	if (!WindRippleSocket.IsNone() && WindRippleWiggle > 0.f)
	{
		Camera->StartRoarShockwave(Monster->GetMesh(), WindRippleSocket);
		if (UknightCameraModifier_RoarShockwave* const Ripple =
			Cast<UknightCameraModifier_RoarShockwave>(Camera->FindCameraModifierByClass(UknightCameraModifier_RoarShockwave::StaticClass())))
		{
			Ripple->SetRoarStyle(Monster->GetMesh(), false, WindRippleWiggle);
		}
		World->GetTimerManager().SetTimer(WindRippleTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { StopWindRipple(); }), WindRippleTime, false);
	}
}

void UknightGameplayAbility_MonsterWindLeap::HandleWindKnockbackTick(int32 ActionNumber)
{
	WindKnockback.Tick(knightMonsterWindLeap::KnockbackTickInterval);
}

void UknightGameplayAbility_MonsterWindLeap::StartHold()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const FVector Ground = GetGroundBelow(Monster->GetActorLocation());
	if (HoldEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, HoldEffect, Ground, FRotator(0.f, Monster->GetActorRotation().Yaw, 0.f), FVector(HoldEffectScale));
	}
	if (HoldSound)
	{
		if (UAudioComponent* const Audio = UGameplayStatics::SpawnSoundAtLocation(World, HoldSound, Monster->GetActorLocation()))
		{
			Audio->FadeIn(HoldSoundFadeIn, HoldSoundVolume);
			HoldAudio = Audio;
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s holds the wings up before the blast."), *GetNameSafe(Monster), *GetName());
}

void UknightGameplayAbility_MonsterWindLeap::StopHoldSound(float FadeTime)
{
	if (UAudioComponent* const Audio = HoldAudio.Get())
	{
		Audio->bAutoDestroy = true;
		Audio->FadeOut(FadeTime, 0.f);
	}
	HoldAudio.Reset();
}

void UknightGameplayAbility_MonsterWindLeap::StopWindRipple()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(WindRippleTimer);
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* const PC = It->Get();
		if (AknightPlayerCameraManager* const Camera = PC && PC->IsLocalController() ? Cast<AknightPlayerCameraManager>(PC->PlayerCameraManager) : nullptr)
		{
			Camera->StopRoarShockwave(Monster->GetMesh());
		}
	}
}

void UknightGameplayAbility_MonsterWindLeap::SpawnGuardSkid(const ACharacter& Character, const FVector& Away) const
{
	UWorld* const World = Character.GetWorld();
	if (!GuardSkidDecal || !World || GuardSkidLength <= 0.f)
	{
		return;
	}
	const int32 EffectsQuality = UknightCombatLibrary::GetEffectsQualityLevel();
	if (EffectsQuality == 0)
	{
		return;
	}
	const float LifetimeScale = EffectsQuality >= 3 ? 1.f : (EffectsQuality == 2 ? 0.85f : 0.65f);
	const float EffectiveSkidTime = GuardSkidTime * LifetimeScale;
	// 지금 발 자리에서 밀려 갈 쪽으로 길게 깐다. 데칼은 아래를 보게 눕히고(Pitch -90), 세 번째 크기(로컬 Z)가 Yaw 방향(밀린 방향)을 따른다.
	const FVector Feet = Character.GetActorLocation() - FVector(0.f, 0.f, Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Center = Feet + Away * GuardSkidLength * 0.5f;
	if (UDecalComponent* const Decal = UGameplayStatics::SpawnDecalAtLocation(World, GuardSkidDecal,
		FVector(150.f, GuardSkidWidth * 0.5f, GuardSkidLength * 0.5f), Center, FRotator(-90.f, Away.Rotation().Yaw, 0.f), EffectiveSkidTime))
	{
		Decal->SetFadeOut(EffectiveSkidTime * 0.5f, EffectiveSkidTime * 0.5f, false);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: guard skid mark under %s from %s to %s."), *GetName(), *Character.GetName(),
			*Feet.ToCompactString(), *(Feet + Away * GuardSkidLength).ToCompactString());
	}
}

void UknightGameplayAbility_MonsterWindLeap::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// 끊겨도(그로기 등) 내려 둔 메시·차오르던 바람 소리가 남지 않게 정리한다.
	RestoreMesh();
	StopHoldSound(0.3f);
	bFrontActive = false;
	UknightGameplayAbility_MonsterRockThrow::StopRockWarning(GetWorld(), RockWarningId);
	if (AknightMonsterCrystal* const Rock = FormingRock.Get())
	{
		Rock->Crumble();
	}
	FormingRock.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UknightGameplayAbility_MonsterWindLeap::UpdateLift(float Now)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr;
	if (!Mesh || LiftDrop <= 0.f)
	{
		return;
	}
	if (Now >= LiftEndTime)
	{
		RestoreMesh();
		return;
	}
	// 몽타주가 섞여 드는 동안은 공중 자세가 그만큼만 들어오므로 내리는 양도 그 비율로(지상 자세가 땅에 묻히지 않게).
	float Weight = 1.f;
	const UAnimInstance* const AnimInstance = Mesh->GetAnimInstance();
	if (const FAnimMontageInstance* const Instance = AnimInstance && Montage ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr)
	{
		Weight = Instance->GetWeight();
	}
	else if (Now > 0.f)
	{
		RestoreMesh();
		return;
	}
	const float Rise = FMath::SmoothStep(LiftStartTime, FMath::Max(LiftEndTime, LiftStartTime + 0.01f), Now);
	Mesh->SetRelativeLocation(MeshBaseLocation - FVector(0.f, 0.f, LiftDrop * Weight * (1.f - Rise)));
	bMeshLowered = true;
}

void UknightGameplayAbility_MonsterWindLeap::RestoreMesh()
{
	if (!bMeshLowered)
	{
		return;
	}
	bMeshLowered = false;
	if (const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo()))
	{
		if (USkeletalMeshComponent* const Mesh = Monster->GetMesh())
		{
			Mesh->SetRelativeLocation(MeshBaseLocation);
		}
	}
}

FVector UknightGameplayAbility_MonsterWindLeap::GetGroundBelow(const FVector& Location) const
{
	const ACharacter* const Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* const World = Character ? Character->GetWorld() : nullptr;
	const float HalfHeight = Character ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	const FVector Feet = Location - FVector(0.f, 0.f, HalfHeight);
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(knightMonsterWindLeapGust), false, Character);
	if (World && World->LineTraceSingleByObjectType(Ground, Feet + FVector(0.f, 0.f, 300.f), Feet - FVector(0.f, 0.f, 1500.f),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return Ground.ImpactPoint;
	}
	return Feet;
}

void UknightGameplayAbility_MonsterWindLeap::Gust(float DustScale, float ShakeScale) const
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = Monster ? Monster->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	const FVector Origin = Monster->GetActorLocation();
	const FVector Ground = GetGroundBelow(Origin);
	const FRotator Facing(0.f, Monster->GetActorRotation().Yaw, 0.f);
	// 아래로 내려친 바람이 땅에 부딪혀 바닥을 따라 바깥으로 쓸려 나가는 흙먼지.
	if (GustEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, GustEffect, Ground, Facing, FVector(GustEffectScale * DustScale));
	}
	// 흔들림: 가까운(InnerRadius 안) 플레이어는 ShakeScale 그대로, 그 밖은 OuterRadius까지 줄어든다.
	// (월드 셰이크는 InnerRadius 안에서 늘 최대 세기라 세기를 낮출 수 없어 카메라마다 건다.)
	if (WindBlastShake && ShakeScale > 0.f)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* const PC = It->Get();
			APlayerCameraManager* const Camera = PC && PC->IsLocalController() ? PC->PlayerCameraManager.Get() : nullptr;
			const APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
			if (!Camera || !Pawn)
			{
				continue;
			}
			const float Distance = FVector::Dist(Pawn->GetActorLocation(), Origin);
			const float Falloff = 1.f - FMath::Clamp((Distance - WindBlastShakeInnerRadius) / FMath::Max(WindBlastShakeRadius - WindBlastShakeInnerRadius, 1.f), 0.f, 1.f);
			if (Falloff > 0.f)
			{
				Camera->StartCameraShake(WindBlastShake, ShakeScale * Falloff);
			}
		}
	}
	UE_LOG(LogknightAI, Verbose, TEXT("%s: %s gust (dust x%.2f, shake x%.2f)."), *GetNameSafe(Monster), *GetName(), DustScale, ShakeScale);
}
