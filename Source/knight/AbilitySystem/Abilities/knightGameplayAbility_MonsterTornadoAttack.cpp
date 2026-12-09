#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterTornadoAttack.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_Repeat.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterMovementComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

namespace knightMonsterTornadoAttack
{
	constexpr float TickInterval = 1.f / 30.f;
	constexpr int32 MaxTicks = 100000;
}

UknightGameplayAbility_MonsterTornadoAttack::UknightGameplayAbility_MonsterTornadoAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Selection.MinRange = 0.f;
	Selection.MaxRange = 3000.f;
	Selection.MaxAngle = 180.f;
	HitParams.bCanBeParried = false;
}

void UknightGameplayAbility_MonsterTornadoAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	bEnraged = ASC && ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged);
	SpawnCount = FMath::Max(1, bEnraged ? EnragedTornadoCount : TornadoCount);
	Spawned = 0;
	Phase = EPhase::Summon;
	PhaseTime = 0.f;
	bLanded = false;
	bLandMontagePlayed = false;
	LastTornado.Reset();
	LastTornadoRadius = 0.f;
	AnimRate = 1.f;
	AnimRateTarget = 1.f;
	StrainAirAlpha = 1.f;
	StrainRecoverAt = -1.f;
	// 타깃이 바로 옆에 붙어 있으면 먼저 타깃 반대쪽으로 물러난다. 날갯짓(SummonMontage)·예고·회오리는 물러난 뒤에 시작한다.
	RetreatDelay = 0.f;
	AActor* const Avatar = GetAvatarActorFromActorInfo();
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Avatar);
	const UknightMonsterTargetingComponent* const Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
	const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
	if (RetreatTriggerDistance > 0.f && Avatar && Target)
	{
		const FVector Away = (Avatar->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		const float Distance = FVector::Dist2D(Avatar->GetActorLocation(), Target->GetActorLocation());
		if (Distance < RetreatTriggerDistance && !Away.IsNearlyZero() && RetreatDistance > Distance)
		{
			RetreatStart = Avatar->GetActorLocation();
			RetreatEnd = RetreatStart + Away * (RetreatDistance - Distance);
			// 벽·바위에 막히면 그 앞까지만 간다(몸 캡슐로 훑는다).
			if (const UCapsuleComponent* const Capsule = Monster->GetCapsuleComponent(); Capsule && GetWorld())
			{
				FHitResult Hit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(knightTornadoRetreat), false, Avatar);
				if (GetWorld()->SweepSingleByObjectType(Hit, RetreatStart, RetreatEnd, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
					FCollisionShape::MakeSphere(Capsule->GetScaledCapsuleRadius()), Params))
				{
					RetreatEnd = Hit.Location;
				}
			}
			if (FVector::Dist2D(RetreatStart, RetreatEnd) > 100.f)
			{
				RetreatDelay = RetreatTime;
				Phase = EPhase::Retreat;
				UE_LOG(LogknightAI, Log, TEXT("%s: target %.0f cm away, retreating %.0f cm before the tornado."), *GetNameSafe(Avatar),
					Distance, FVector::Dist2D(RetreatStart, RetreatEnd));
			}
		}
	}
	if (RetreatDelay <= 0.f)
	{
		StartSummon();
	}
	UAbilityTask_Repeat* const Task = UAbilityTask_Repeat::RepeatAction(this, knightMonsterTornadoAttack::TickInterval, knightMonsterTornadoAttack::MaxTicks);
	Task->OnPerformAction.AddDynamic(this, &ThisClass::HandleTick);
	TickTask = Task;
	Task->ReadyForActivation();
}

void UknightGameplayAbility_MonsterTornadoAttack::StartSummon()
{
	Phase = EPhase::Summon;
	PhaseTime = 0.f;
	// 첫 회오리가 솟을 때까지.
	StartAttackWarning(SpawnTime);
	if (SummonMontage)
	{
		UAbilityTask_PlayMontageAndWait* const MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, SummonMontage);
		MontageTask->ReadyForActivation();
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::HandleTick(int32 ActionNumber)
{
	const float DeltaTime = GetMonsterTimeStep(knightMonsterTornadoAttack::TickInterval);
	PhaseTime += DeltaTime;
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (!Monster)
	{
		return;
	}
	if (bFallOnLastLaunch)
	{
		UpdateAnimRate(DeltaTime);
	}
	switch (Phase)
	{
	case EPhase::Retreat:
	{
		// 타깃을 바라본 채 뒤로 물러난다. 높이는 떠 있는 높이(호버) 그대로 두고 수평으로만 옮긴다.
		const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		if (UknightMonsterMovementComponent* const Movement = Monster->GetMonsterMovementComponent(); Movement && Target)
		{
			Movement->TurnTowards(Target->GetActorLocation(), DeltaTime, TurnRate, 2.f);
		}
		const float Alpha = FMath::Clamp(PhaseTime / FMath::Max(RetreatDelay, 0.01f), 0.f, 1.f);
		const FVector Flat = FMath::Lerp(RetreatStart, RetreatEnd, FMath::SmoothStep(0.f, 1.f, Alpha));
		if (AActor* const Avatar = GetAvatarActorFromActorInfo())
		{
			Avatar->SetActorLocation(FVector(Flat.X, Flat.Y, Avatar->GetActorLocation().Z), true);
		}
		if (Alpha >= 1.f)
		{
			StartSummon();
		}
		break;
	}
	case EPhase::Summon:
	{
		const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
		const AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;
		UknightMonsterMovementComponent* const Movement = Monster->GetMonsterMovementComponent();
		if (Movement && Target)
		{
			Movement->TurnTowards(Target->GetActorLocation(), GetMonsterTimeStep(knightMonsterTornadoAttack::TickInterval), TurnRate, 2.f);
		}
		while (Spawned < SpawnCount && PhaseTime >= SpawnTime + Spawned * SpawnInterval)
		{
			SpawnTornado(Spawned, SpawnCount);
			++Spawned;
			if (bFallOnLastLaunch)
			{
				StartSpawnStrain();
			}
		}
		if (StrainRecoverAt >= 0.f && PhaseTime >= StrainRecoverAt)
		{
			StrainRecoverAt = -1.f;
			if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
			{
				Hover->SetAirAlpha(StrainAirAlpha, SpawnRecoverTime);
			}
		}
		// 마지막 회오리는 생긴 뒤 GrowTime 동안 자란 다음 출발한다.
		const float FallTime = bFallOnLastLaunch ? SpawnTime + (SpawnCount - 1) * SpawnInterval + Tornado.GrowTime : ExhaustTime;
		if (Spawned >= SpawnCount && PhaseTime >= FallTime)
		{
			const UknightMonsterAirTurnComponent* const AirTurn = Monster->FindComponentByClass<UknightMonsterAirTurnComponent>();
			if (!AirTurn || !AirTurn->IsAirborne())
			{
				HandleGetUpFinished();
			}
			else if (bFallOnLastLaunch)
			{
				UE_LOG(LogknightAI, Log, TEXT("%s: last tornado launched at %.2f s, out of strength."), *GetNameSafe(Monster), PhaseTime);
				if (ThrowHoldTime > 0.f)
				{
					Phase = EPhase::Throw;
					PhaseTime = 0.f;
					AnimRate = AnimRateTarget = ThrowHoldAnimRate;
					SetAnimRate(AnimRate);
				}
				else
				{
					StartLand();
				}
			}
			else if (TiredTime > 0.f)
			{
				Phase = EPhase::Tired;
				PhaseTime = 0.f;
				if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
				{
					Hover->SetAirAlpha(TiredAirAlpha, TiredTime);
				}
				UE_LOG(LogknightAI, Log, TEXT("%s: tornado summoned, tiring for %.1f s."), *GetNameSafe(Monster), TiredTime);
			}
			else
			{
				StartLand();
			}
		}
		break;
	}
	case EPhase::Tired:
		// 처음엔 천천히, 떨어지기 직전에 크게 느려진다.
		SetAnimRate(FMath::Lerp(1.f, TiredAnimRate, FMath::Square(FMath::Clamp(PhaseTime / TiredTime, 0.f, 1.f))));
		if (PhaseTime >= TiredTime)
		{
			StartLand();
		}
		break;
	case EPhase::Throw:
		// 마지막 회오리가 아직 몸 밑에 있으면 떨어지는 몸이 기둥 속에 가린다. 멀어질 때까지 공중에서 버틴다.
		if (PhaseTime >= ThrowHoldMaxTime || (PhaseTime >= ThrowHoldTime && IsLastTornadoClear()))
		{
			UE_LOG(LogknightAI, Log, TEXT("%s: held in air %.2f s after last launch."), *GetNameSafe(Monster), PhaseTime);
			StartLand();
		}
		break;
	case EPhase::Land:
		if (!bLandMontagePlayed && PhaseTime >= LandDescendTime)
		{
			// 떨어지는 동안은 멈칫한 자세 그대로, 바닥에 닿는 순간 원래 속도로 털썩 주저앉는다.
			AnimRate = AnimRateTarget = 1.f;
			SetAnimRate(1.f);
			PlayLandMontage();
			if (!IsActive())
			{
				return;
			}
		}
		if (PhaseTime >= LandHoldTime)
		{
			Phase = EPhase::GetUp;
			SetGettingUp(true);
			if (!GetUpMontage)
			{
				HandleGetUpFinished();
				return;
			}
			UAbilityTask_PlayMontageAndWait* const GetUpTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, GetUpMontage, GetUpPlayRate);
			GetUpTask->OnCompleted.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnBlendOut.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnInterrupted.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->OnCancelled.AddDynamic(this, &ThisClass::HandleGetUpFinished);
			GetUpTask->ReadyForActivation();
		}
		break;
	case EPhase::GetUp:
		break;
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::SpawnTornado(int32 Index, int32 Count)
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UWorld* const World = GetWorld();
	if (!Monster || !World)
	{
		return;
	}
	const UknightMonsterTargetingComponent* const Targeting = Monster->GetTargetingComponent();
	AActor* const Target = Targeting ? Targeting->GetCurrentTarget() : nullptr;

	// 몸 아래 바닥(캡슐 바닥)에서 생긴다. 여러 개면 가운데를 기준으로 좌우로 벌린다. 연사는 모두 가운데에서 나간다.
	const bool bVolley = bEnraged && bEnragedVolley;
	const float Side = bVolley ? 0.f : Index - (Count - 1) * 0.5f;
	const UCapsuleComponent* const Capsule = Monster->GetCapsuleComponent();
	const FVector Ground = Monster->GetActorLocation() - FVector(0.f, 0.f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
	const FVector Location = Ground + Monster->GetActorRightVector().GetSafeNormal2D() * Side * SpawnSpread;
	const FVector ToTarget = Target ? (Target->GetActorLocation() - Location).GetSafeNormal2D() : FVector::ZeroVector;
	const FVector Forward = ToTarget.IsNearlyZero() ? Monster->GetActorForwardVector() : ToTarget;
	const FVector Direction = Forward.RotateAngleAxis(Side * SpreadAngle, FVector::UpVector);

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Monster;
	SpawnParams.Instigator = Monster;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AknightMonsterTornado* const Spawn = World->SpawnActor<AknightMonsterTornado>(Location, Direction.Rotation(), SpawnParams))
	{
		FknightMonsterTornadoParams Params = Tornado;
		if (bVolley)
		{
			Params.bReaimOnLaunch |= bVolleyReaimOnLaunch;
			Params.TurnRate = !bVolleyHoming ? 0.f : VolleyTurnRate > 0.f ? VolleyTurnRate : Params.TurnRate;
		}
		if (bEnraged && Index == Count - 1 && !FMath::IsNearlyEqual(EnragedLastScale, 1.f))
		{
			const float Scale = EnragedLastScale;
			Params.Radius *= Scale;
			Params.Height *= Scale;
			Params.EffectScale *= Scale;
			Params.BurstRippleRadius *= Scale;
			Params.WaterRippleRadius *= Scale;
			Params.WaterSplashScale *= Scale;
		}
		Spawn->SetGuardReaction(GuardReaction);
		Spawn->Launch(Monster, Target, HitParams, Params, Direction);
		LastTornado = Spawn;
		LastTornadoRadius = Params.Radius;
	}
	UE_LOG(LogknightAI, Log, TEXT("%s: tornado %d/%d spawned."), *GetNameSafe(Monster), Index + 1, Count);
}

void UknightGameplayAbility_MonsterTornadoAttack::SetAnimRate(float Rate)
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (USkeletalMeshComponent* const Mesh = Monster ? Monster->GetMesh() : nullptr)
	{
		Mesh->GlobalAnimRateScale = Rate;
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::StartSpawnStrain()
{
	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	const UknightMonsterAirTurnComponent* const AirTurn = Monster ? Monster->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr;
	if (!AirTurn || !AirTurn->IsAirborne())
	{
		return;
	}
	// 만든 수만큼 지친다. 마지막 회오리를 만들면 TiredAnimRate·TiredAirAlpha에 닿는다.
	const float Level = static_cast<float>(Spawned) / static_cast<float>(SpawnCount);
	AnimRateTarget = FMath::Lerp(1.f, TiredAnimRate, Level);
	StrainAirAlpha = FMath::Lerp(1.f, TiredAirAlpha, Level);
	if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
	{
		if (SpawnDip > 0.f)
		{
			// 힘을 쏟는 순간 툭 꺼졌다가 날갯짓으로 이 단계의 높이까지만 돌아온다.
			Hover->SetAirAlpha(FMath::Max(0.f, StrainAirAlpha - SpawnDip), SpawnDipTime);
			StrainRecoverAt = PhaseTime + SpawnDipTime;
		}
		else
		{
			// 다음 회오리를 만들 때까지(마지막이면 출발해 떨어지기 시작할 때까지) 이 단계의 높이로 이어서 내려온다.
			// 구간마다 같은 높이를 같은 시간에 내려와서, 연달아 만들어도 멈췄다 내려가지 않고 한 번에 미끄러지듯 내려온다.
			const float GlideTime = Spawned < SpawnCount ? SpawnInterval : Tornado.GrowTime;
			Hover->SetAirAlpha(StrainAirAlpha, FMath::Max(GlideTime, knightMonsterTornadoAttack::TickInterval));
			StrainRecoverAt = -1.f;
		}
	}
	// 공격 중에는 호버 날갯짓 소리가 꺼져 있으니, 버티는 무거운 날갯짓을 따로 낸다. 지칠수록 낮게.
	if (!StrainSounds.IsEmpty())
	{
		if (USoundBase* const Sound = StrainSounds[(Spawned - 1 + StrainSounds.Num()) % StrainSounds.Num()])
		{
			UGameplayStatics::SpawnSoundAttached(Sound, Monster->GetMesh(), NAME_None, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
				false, 1.f, 1.f - Level * StrainPitchDrop);
		}
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::UpdateAnimRate(float DeltaTime)
{
	if (FMath::IsNearlyEqual(AnimRate, AnimRateTarget))
	{
		return;
	}
	AnimRate = AnimRateBlendTime > 0.f ? FMath::FInterpConstantTo(AnimRate, AnimRateTarget, DeltaTime, 1.f / AnimRateBlendTime) : AnimRateTarget;
	SetAnimRate(AnimRate);
}

void UknightGameplayAbility_MonsterTornadoAttack::StartLand()
{
	AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	if (bFallOnLastLaunch)
	{
		// 애니메이션 속도는 바닥에 닿을 때까지 멈칫한 그대로 둔다(PlayLandMontage 직전에 되돌린다).
		if (FallSound && Monster)
		{
			UGameplayStatics::SpawnSoundAttached(FallSound, Monster->GetMesh());
		}
	}
	else
	{
		SetAnimRate(1.f);
	}
	if (UknightMonsterAirTurnComponent* const AirTurn = Monster ? Monster->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr)
	{
		AirTurn->EndAirTurnNow(LandDescendTime);
	}
	// 지침 중 내려온 높이에서 바닥까지 LandDescendTime이 걸리게 한다(EndAirTurnNow는 공중 높이 전체 기준).
	if (UknightMonsterHoverComponent* const Hover = Monster ? Monster->FindComponentByClass<UknightMonsterHoverComponent>() : nullptr)
	{
		Hover->SetAirAlpha(0.f, LandDescendTime, bFallOnLastLaunch);
	}
	bLanded = true;
	if (UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_Collapsed);
		// 분노 마무리로 StateTree 밖에서 발동했으면, 지쳐 떨어진 뒤 일어날 때까지 그 자리에 있게 한다(누운 채 플레이어 쪽으로 걸어가지 않게).
		// StateTree가 발동한 회오리는 공격 상태가 이미 붙잡아 둔다. 여기에 HoldPosition을 붙이면 StateTree가 반응으로 보고
		// 공격 상태를 나가며 이 어빌리티를 취소해, 쓰러지지 않고 다음 패턴으로 넘어갔다.
		if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_EnrageFinale))
		{
			BeginHoldPosition();
		}
	}
	Phase = EPhase::Land;
	PhaseTime = 0.f;
	if (!bFallOnLastLaunch)
	{
		PlayLandMontage();
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::PlayLandMontage()
{
	bLandMontagePlayed = true;
	if (!LandMontage)
	{
		HandleGetUpFinished();
		return;
	}
	UAbilityTask_PlayMontageAndWait* const LandTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, LandMontage);
	LandTask->ReadyForActivation();
	UE_LOG(LogknightAI, Log, TEXT("%s: tornado summoned, exhausted landing."), *GetNameSafe(GetAvatarActorFromActorInfo()));
}

bool UknightGameplayAbility_MonsterTornadoAttack::IsLastTornadoClear() const
{
	const AActor* const Monster = GetAvatarActorFromActorInfo();
	const AknightMonsterTornado* const Last = LastTornado.Get();
	if (!Monster || !Last)
	{
		return true;
	}
	return FVector::Dist2D(Monster->GetActorLocation(), Last->GetActorLocation()) >= LastTornadoRadius + ThrowClearMargin;
}

void UknightGameplayAbility_MonsterTornadoAttack::SetGettingUp(bool bOn)
{
	UAbilitySystemComponent* const ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || bOn == bGettingUpApplied)
	{
		return;
	}
	if (bOn)
	{
		ASC->AddLooseGameplayTag(knightGameplayTags::State_Monster_GettingUp);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_GettingUp);
	}
	bGettingUpApplied = bOn;
}

void UknightGameplayAbility_MonsterTornadoAttack::HandleGetUpFinished()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true, false);
	}
}

void UknightGameplayAbility_MonsterTornadoAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (TickTask.IsValid())
	{
		TickTask->EndTask();
	}
	TickTask.Reset();
	SetAnimRate(1.f);

	const AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(GetAvatarActorFromActorInfo());
	UknightMonsterAirTurnComponent* const AirTurn = Monster ? Monster->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr;
	if (AirTurn && bLanded)
	{
		// 탈진 착지(딜 타임)가 끝난 뒤부터 지상 턴을 센다.
		AirTurn->RestartGroundTurn();
	}
	else if (AirTurn && AirTurn->IsAirborne() && (Phase == EPhase::Tired || bFallOnLastLaunch))
	{
		// 지치다가 끊겼는데 아직 공중이면 내려온 높이를 공중 높이로 되돌린다.
		if (UknightMonsterHoverComponent* const Hover = Monster->FindComponentByClass<UknightMonsterHoverComponent>())
		{
			Hover->SetAirborne(true, 1.f);
		}
	}
	if (UAbilitySystemComponent* const ASC = bLanded ? GetAbilitySystemComponentFromActorInfo() : nullptr)
	{
		ASC->RemoveLooseGameplayTag(knightGameplayTags::State_Monster_Collapsed);
	}
	SetGettingUp(false);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
