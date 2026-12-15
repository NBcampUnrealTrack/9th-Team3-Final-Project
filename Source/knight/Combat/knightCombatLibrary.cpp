#include "Combat/knightCombatLibrary.h"
#include "Combat/KnightHapticsBridge.h"
#include "KnightCombatHaptics.h"

#include "NiagaraComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimMontage.h"
#include "AnimNotifyState_MotionWarping.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "Combat/knightHitStopComponent.h"
#include "Components/MeshComponent.h"
#include "Combat/knightGroggyFeedbackComponent.h"
#include "Combat/knightTargetLockComponent.h"
#include "GameplayEffect.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GenericTeamAgentInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Interfaces/CombatInterface.h"
#include "Interfaces/TargetableInterface.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterPartComponent.h"
#include "Monster/knightMonsterPushOutComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "MotionWarpingComponent.h"
#include "Perception/AISense_Hearing.h"
#include "System/knightGameplayTags.h"
#include "AbilitySystem/Executions/knightDamageExecution.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "knight.h"
#include "knightCharacter.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDebug.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"
#include "Environment/knightWaterRippleSettings.h"
#include "Environment/knightWaterRippleSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "WaterBodyActor.h"

namespace knightCombat
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_KnockedDown, "Event.KnockedDown", "(2026-11-04) A bKnockdown attack hit the target cleanly (not guarded, parried or evaded). The player's hit react plays a knockdown.");
}

namespace knightParryRules
{
	// (2026-10-27 팀 투표: 퍼펙트 패링의 그로기 피해 삭제) 0 = 패링은 그로기를 깎지 않는다, 1 = 예전 규칙.
	static TAutoConsoleVariable<int32> CVarParryBuildsPoise(TEXT("knight.Combat.ParryBuildsPoise"), 0,
		TEXT("1 = a perfect guard (parry) damages the attacker's poise (knight guard + monster ParriedPoiseDamageRatio), 0 = no poise damage from parries (default, team decision 2026-10-27)."),
		ECVF_Cheat);
}

namespace knightAttackWarpRules
{
	// (#682) 1 = 공격 워프가 대상 표면(이동 캡슐·메시 바디)에서 StopDistance 앞에 멈춘다. 0 = 예전 규칙(단일 지점은 TargetRadius를 빼고,
	// 메시 바디에 닿으면 표면에 붙어 멈춤). 전후 비교용.
	static TAutoConsoleVariable<int32> CVarWarpToSurface(TEXT("knight.Combat.WarpToSurface"), 1,
		TEXT("1 = attack warps stop StopDistance in front of the first target surface (movement capsule or mesh body) on the way (default). 0 = old rule (subtract TargetRadius for single points, stop touching a mesh body)."),
		ECVF_Cheat);
}

bool UknightCombatLibrary::DoesParryBuildPoise()
{
	return knightParryRules::CVarParryBuildsPoise.GetValueOnGameThread() != 0;
}

namespace
{
	// 공격의 피해 이펙트가 쓰는 피해 실행(UknightDamageExecution)의 가드 범위로 판정한다. 퍼펙트 가드가 일반 가드와 같은 각도를 쓰게 하려는 것.
	// 피해 이펙트가 없거나 다른 실행을 쓰면 기본 피해 실행의 각도를 쓴다.
	// 방향은 타격 결과의 공격이 들어온 지점(TraceStart)에서 잰다. 피해 실행과 같은 기준이다.
	bool IsAttackerInGuardArc(const TSubclassOf<UGameplayEffect>& DamageEffect, const AActor* Target, const AActor* Attacker, const FHitResult& Hit)
	{
		if (const UGameplayEffect* const Effect = DamageEffect ? DamageEffect->GetDefaultObject<UGameplayEffect>() : nullptr)
		{
			for (const FGameplayEffectExecutionDefinition& Execution : Effect->Executions)
			{
				const UObject* const CalculationCDO = Execution.CalculationClass ? Execution.CalculationClass->GetDefaultObject() : nullptr;
				if (const UknightDamageExecution* const DamageExecution = Cast<UknightDamageExecution>(CalculationCDO))
				{
					return DamageExecution->IsAttackerInGuardArc(Target, Attacker, &Hit);
				}
			}
		}
		return GetDefault<UknightDamageExecution>()->IsAttackerInGuardArc(Target, Attacker, &Hit);
	}

	/**
	 * 락온 부위 보정. 공격자가 이 대상의 부위에 락온 중이고, 맞은 지점이 그 락온 지점에서
	 * 락온 컴포넌트의 LockOnPartAssistRadius 안이면 그 부위에 맞은 것으로 친다(히트의 뼈·컴포넌트를 락온 지점 것으로 바꿈).
	 * 큰 몬스터를 휘두르면 칼이 노린 부위보다 앞발·몸통에 먼저 닿아 원하지 않는 부위가 맞던 문제. 락온 컴포넌트가 없는 공격자(몬스터)는 그대로.
	 * 바꾼 뼈로 부위를 다시 판정해 락온 부위가 나오지 않으면(락온 지점이 부위 뼈가 아님) 원래 히트를 쓴다.
	 */
	FHitResult ApplyLockOnPartAssist(const AActor* Attacker, const FHitResult& Hit)
	{
		AActor* const Target = Hit.GetActor();
		const UknightTargetLockComponent* const TargetLock = Attacker ? Attacker->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
		if (!Target || !TargetLock || TargetLock->GetLockedTarget() != Target || TargetLock->GetLockOnPartAssistRadius() <= 0.f
			|| !Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
		{
			return Hit;
		}
		const FGameplayTag LockedPart = TargetLock->GetLockedPartTag();
		FVector PartLocation;
		if (!LockedPart.IsValid() || !TargetLock->GetLockedTargetLocation(PartLocation)
			|| FVector::DistSquared(Hit.ImpactPoint, PartLocation) > FMath::Square(TargetLock->GetLockOnPartAssistRadius()))
		{
			return Hit;
		}
		const FGameplayTag HitPart = ICombatInterface::Execute_ResolveHitPartBP(Target, Hit);
		if (HitPart == LockedPart)
		{
			return Hit;
		}
		FHitResult Assisted = Hit;
		Assisted.BoneName = TargetLock->GetLockedSocket();
		if (UPrimitiveComponent* const LockedPrimitive = Cast<UPrimitiveComponent>(TargetLock->GetLockedComponent()))
		{
			Assisted.Component = LockedPrimitive;
		}
		if (ICombatInterface::Execute_ResolveHitPartBP(Target, Assisted) != LockedPart)
		{
			return Hit;
		}
		// 맞은 지점도 락온 부위 표면(칼이 닿은 곳에서 가장 가까운 점)으로 옮긴다. 이펙트가 다른 부위에서 터지고 부위 반응만 락온 부위에서 나지 않게.
		const FVector OriginalPoint = Hit.ImpactPoint;
		if (const USkeletalMeshComponent* const LockedMesh = Cast<USkeletalMeshComponent>(Assisted.GetComponent()))
		{
			FName BodyBone = LockedMesh->GetSocketBoneName(Assisted.BoneName);
			const FBodyInstance* Body = nullptr;
			for (int32 Step = 0; Step < 4 && !BodyBone.IsNone() && !Body; ++Step)
			{
				Body = LockedMesh->GetBodyInstance(BodyBone);
				BodyBone = Body ? BodyBone : LockedMesh->GetParentBone(BodyBone);
			}
			float DistanceSquared = 0.f;
			FVector BodyPoint;
			if (Body && Body->GetSquaredDistanceToBody(OriginalPoint, DistanceSquared, BodyPoint) && DistanceSquared > 0.f)
			{
				Assisted.ImpactPoint = BodyPoint;
				Assisted.Location = BodyPoint;
				Assisted.ImpactNormal = (OriginalPoint - BodyPoint).GetSafeNormal();
			}
		}
		else if (UPrimitiveComponent* const LockedPrimitive = Assisted.GetComponent())
		{
			FVector ClosestPoint;
			if (LockedPrimitive->GetClosestPointOnCollision(OriginalPoint, ClosestPoint) > 0.f)
			{
				Assisted.ImpactPoint = ClosestPoint;
				Assisted.Location = ClosestPoint;
				Assisted.ImpactNormal = (OriginalPoint - ClosestPoint).GetSafeNormal();
			}
		}
		UE_LOG(LogknightCombat, Log, TEXT("%s: lock-on part assist on %s: %s -> %s (%.0f cm from the locked point)."), *GetNameSafe(Attacker),
			*GetNameSafe(Target), HitPart.IsValid() ? *HitPart.ToString() : TEXT("no part"), *LockedPart.ToString(),
			FVector::Dist(Hit.ImpactPoint, PartLocation));
		return Assisted;
	}

	/**
	 * 공격자 캡슐로 Direction 쪽 Length만큼 Target을 쓸어, 처음 닿을 때까지의 이동량. 안 닿으면 Length.
	 * 보는 것: 메시 바디(ClampTravelToBodySurface) + 공격자를 막는 다른 충돌체(이동 캡슐, 잔열 BodyBlocker 등).
	 * 막지 않는 충돌체는 건너뛴다(잔향 공중 턴처럼 Pawn을 통과시키는 동안의 이동 캡슐은 빈 캡슐이다).
	 */
	float FindTargetContactTravel(const AActor* Attacker, const AActor* Target, const FVector& Direction, float Length, bool bSkipShallowPushBones)
	{
		const ACharacter* const AttackerCharacter = Cast<ACharacter>(Attacker);
		const ACharacter* const TargetCharacter = Cast<ACharacter>(Target);
		const UCapsuleComponent* const AttackerCapsule = AttackerCharacter ? AttackerCharacter->GetCapsuleComponent() : nullptr;
		float Contact = UknightCombatLibrary::ClampTravelToBodySurface(Attacker, Target, Direction, Length, bSkipShallowPushBones);
		if (!AttackerCapsule || !TargetCharacter || Contact <= 0.f)
		{
			return Contact;
		}
		// ClampTravelToBodySurface와 같은 크기(조금 줄인 캡슐)로 쓴다.
		constexpr float Skin = 2.f;
		const FCollisionShape Shape = FCollisionShape::MakeCapsule(FMath::Max(AttackerCapsule->GetScaledCapsuleRadius() - Skin, 1.f),
			FMath::Max(AttackerCapsule->GetScaledCapsuleHalfHeight() - Skin, 1.f));
		const ECollisionChannel AttackerType = AttackerCapsule->GetCollisionObjectType();
		const FVector Start = Attacker->GetActorLocation();
		TInlineComponentArray<UPrimitiveComponent*> Primitives(TargetCharacter);
		for (UPrimitiveComponent* const Primitive : Primitives)
		{
			if (Primitive == TargetCharacter->GetMesh() || !Primitive->IsQueryCollisionEnabled()
				|| Primitive->GetCollisionResponseToChannel(AttackerType) != ECR_Block)
			{
				continue;
			}
			FHitResult Hit;
			if (Primitive->SweepComponent(Hit, Start, Start + Direction * Contact, AttackerCapsule->GetComponentQuat(), Shape, false))
			{
				Contact = Hit.bStartPenetrating ? 0.f : FMath::Clamp(Hit.Time * Contact, 0.f, Contact);
			}
		}
		return Contact;
	}

	/**
	 * 공격 워프 계산(ComputeAttackWarp·ComputeAttackWarpToActor 공용). TargetLocation 쪽으로 수평 이동해, 공격자 중심이 대상 표면에서
	 * StopDistance 떨어진 곳에서 멈춘다. 이동량은 MaxDistance까지. 대쉬공격(SetForwardLungeWarpTarget)과 같은 규칙이다.
	 * 표면 = 가는 길에 처음 닿는 대상의 이동 캡슐이나 메시 바디(FindTargetContactTravel). 닿는 곳이 없으면 지점 자체에서
	 * StopDistance 앞이고, bSubtractRadius(단일 지점 = 대상 중심)면 대상 반지름(ITargetableInterface)도 뺀다.
	 * 예전에는 단일 지점이면 항상 반지름을 뺐는데, 몬스터 TargetRadius(락온 카메라용, 잔열 800·잔향 933·흑관 1300)가 실제 몸보다
	 * 훨씬 커서 몸에서 수 m 떨어져 있어도 이동량이 0이 됐다(#682). 부위 지점은 몸에 닿으면 표면에 붙어(간격 0) 멈춰 대쉬공격과 달랐다.
	 */
	bool ComputeWarpToPoint(const AActor* Attacker, AActor* TargetActor, const FVector& TargetLocation, bool bSubtractRadius,
		float MaxDistance, float StopDistance, FVector& OutLocation, FRotator& OutRotation, float& OutTravel, bool bSkipShallowPushBones = false)
	{
		const FVector AttackerLocation = Attacker->GetActorLocation();
		FVector ToTarget = TargetLocation - AttackerLocation;
		ToTarget.Z = 0.f;
		const float Distance = ToTarget.Size();
		if (Distance < KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const FVector Direction = ToTarget / Distance;
		if (knightAttackWarpRules::CVarWarpToSurface.GetValueOnGameThread() == 0)
		{
			const float OldRadius = bSubtractRadius && TargetActor && TargetActor->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
				? ITargetableInterface::Execute_QueryTargetRadius(TargetActor) : 0.f;
			OutTravel = FMath::Clamp(Distance - OldRadius - StopDistance, 0.f, MaxDistance);
			OutTravel = UknightCombatLibrary::ClampTravelToBodySurface(Attacker, TargetActor, Direction, OutTravel, bSkipShallowPushBones);
			OutLocation = AttackerLocation + Direction * OutTravel;
			OutRotation = Direction.Rotation();
			return true;
		}
		const ACharacter* const AttackerCharacter = Cast<ACharacter>(Attacker);
		const float AttackerRadius = AttackerCharacter && AttackerCharacter->GetCapsuleComponent()
			? AttackerCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
		// 닿는 순간 공격자 중심은 표면에서 AttackerRadius 앞이다. 거기서 StopDistance가 되도록 더 물러난다.
		const float Gap = FMath::Max(StopDistance - AttackerRadius, 0.f);
		const float Contact = FindTargetContactTravel(Attacker, TargetActor, Direction, Distance, bSkipShallowPushBones);
		float Travel = Distance - StopDistance;
		float Radius = 0.f;
		if (Contact < Distance)
		{
			Travel = FMath::Min(Travel, Contact - Gap);
		}
		else if (bSubtractRadius && TargetActor && TargetActor->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass()))
		{
			Radius = ITargetableInterface::Execute_QueryTargetRadius(TargetActor);
			Travel -= Radius;
		}
		OutTravel = FMath::Clamp(Travel, 0.f, MaxDistance);
		OutLocation = AttackerLocation + Direction * OutTravel;
		OutRotation = Direction.Rotation();
		// Verbose: 락온 중 매 프레임 불려서(락온 컴포넌트의 '멀다' 판정) 로그가 한 판에 10만 줄 넘게 쌓이고 랙을 만들었다.
		// VeryVerbose: 밸런스 측정 때 LogknightCombat을 Verbose로 켜도 이 줄은 나오지 않게(타격 로그만 남게).
		UE_LOG(LogknightCombat, VeryVerbose, TEXT("Attack warp -> %s: distance %.0f, contact %.0f, radius %.0f, travel %.0f"),
			*GetNameSafe(TargetActor), Distance, Contact < Distance ? Contact : -1.f, Radius, OutTravel);
		return true;
	}

#if !UE_BUILD_SHIPPING
	bool ShouldDrawHitDebug()
	{
		if (knightMonsterDebug::ShouldDrawAttacks())
		{
			return true;
		}
		const IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("knight.Combat.DrawMeleeTraces"));
		return CVar && CVar->GetInt() != 0;
	}

	FString ShortPartTagName(const FGameplayTag& Tag)
	{
		if (!Tag.IsValid())
		{
			return TEXT("None");
		}
		const FString Full = Tag.ToString();
		int32 DotIndex = INDEX_NONE;
		return Full.FindLastChar(TEXT('.'), DotIndex) ? Full.Mid(DotIndex + 1) : Full;
	}

	void DrawMeleeHitDebug(const AActor* Attacker, const FHitResult& OriginalHit, const FHitResult& FinalHit,
		EknightHitOutcome Outcome, bool bWeakpointHit, float PartMultiplier)
	{
		if (!ShouldDrawHitDebug() || !Attacker)
		{
			return;
		}
		UWorld* const World = Attacker->GetWorld();
		AActor* const Target = FinalHit.GetActor();
		if (!World || !Target)
		{
			return;
		}

		FColor Color = FColor::White;
		const TCHAR* OutcomeLabel = TEXT("HIT");
		switch (Outcome)
		{
		case EknightHitOutcome::Evaded:
			Color = FColor(180, 180, 180);
			OutcomeLabel = TEXT("EVADE");
			break;
		case EknightHitOutcome::Parried:
			Color = FColor::Green;
			OutcomeLabel = TEXT("PARRY");
			break;
		case EknightHitOutcome::Guarded:
			Color = FColor::Cyan;
			OutcomeLabel = TEXT("GUARD");
			break;
		case EknightHitOutcome::Hit:
			if (bWeakpointHit)
			{
				Color = FColor::Yellow;
				OutcomeLabel = TEXT("WEAK");
			}
			else
			{
				Color = FColor::Red;
				OutcomeLabel = TEXT("HIT");
			}
			break;
		default:
			return;
		}

		constexpr float DebugDuration = 2.0f;
		const FVector ImpactPoint = FinalHit.ImpactPoint.IsZero() ? Target->GetActorLocation() : FVector(FinalHit.ImpactPoint);
		DrawDebugSphere(World, ImpactPoint, 12.f, 10, Color, false, DebugDuration, 0, 1.5f);

		FGameplayTag OriginalPart;
		FGameplayTag FinalPart;
		if (Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
		{
			OriginalPart = ICombatInterface::Execute_ResolveHitPartBP(Target, OriginalHit);
			FinalPart = ICombatInterface::Execute_ResolveHitPartBP(Target, FinalHit);
		}

		FString AssistNote;
		if (OriginalPart != FinalPart)
		{
			if (const UPrimitiveComponent* const FinalComp = FinalHit.Component.Get())
			{
				const FVector AssistedPoint = FinalHit.BoneName != NAME_None
					? FinalComp->GetSocketLocation(FinalHit.BoneName)
					: FinalComp->GetComponentLocation();
				const FVector OriginalPoint = OriginalHit.ImpactPoint.IsZero() ? ImpactPoint : FVector(OriginalHit.ImpactPoint);
				DrawDebugLine(World, OriginalPoint, AssistedPoint, FColor::Magenta, false, DebugDuration, 0, 2.f);
			}
			AssistNote = FString::Printf(TEXT(" [Assist:%s->%s]"), *ShortPartTagName(OriginalPart), *ShortPartTagName(FinalPart));
		}

		const FString PartName = FinalPart.IsValid() ? ShortPartTagName(FinalPart) : TEXT("-");
		const FString BoneText = FinalHit.BoneName != NAME_None ? FinalHit.BoneName.ToString() : TEXT("-");
		const FString MultText = Outcome == EknightHitOutcome::Hit
			? FString::Printf(TEXT(" x%.2f"), PartMultiplier)
			: FString();
		const FString Label = FString::Printf(TEXT("%s %s%s [%s]%s"),
			OutcomeLabel, *PartName, *MultText, *BoneText, *AssistNote);
		DrawDebugString(World, ImpactPoint + FVector(0.f, 0.f, 24.f), Label, nullptr, Color, DebugDuration, true, 1.0f);
	}
#else
	inline void DrawMeleeHitDebug(const AActor*, const FHitResult&, const FHitResult&, EknightHitOutcome, bool, float) {}
#endif
}

/**
 * 패링 연출이 나올 자리. 타격 지점(Hit.ImpactPoint)은 막는 쪽 몸(캡슐) 위라 이펙트가 몸에서 터지는 것처럼 보였다.
 * 손에 든 무기(Weapon 태그 메시, weapon_r 소켓)의 가운데를 쓰고, 없으면 몸에서 공격자 쪽으로 내민 자리를 쓴다.
 */
static FVector FindParryContactLocation(const AActor* Defender, const AActor* Attacker, const FVector& ImpactPoint)
{
	if (!Defender)
	{
		return ImpactPoint;
	}
	static const FName WeaponTag(TEXT("Weapon"));
	static const FName HandSocket(TEXT("weapon_r"));
	TInlineComponentArray<UMeshComponent*> Meshes(Defender);
	for (const UMeshComponent* const Mesh : Meshes)
	{
		if (Mesh && Mesh->ComponentHasTag(WeaponTag) && Mesh->IsVisible() && Mesh->GetAttachSocketName() == HandSocket)
		{
			return Mesh->Bounds.Origin;
		}
	}
	const FVector Toward = Attacker ? (Attacker->GetActorLocation() - Defender->GetActorLocation()).GetSafeNormal2D() : Defender->GetActorForwardVector();
	return Defender->GetActorLocation() + Toward * 90.f + FVector::UpVector * 30.f;
}

namespace
{
	/** 때린 쪽 ASC에 타격 결과를 알린다(HUD 데미지 계기). 듣는 곳이 없으면 아무것도 하지 않는다. */
	void ReportDealtHit(const UAbilitySystemComponent* SourceASC, AActor* Target, const FHitResult& Hit, float Damage,
		bool bCritical, bool bWeakpoint, bool bGuarded, bool bNullified)
	{
		const UknightAbilitySystemComponent* const KnightASC = Cast<UknightAbilitySystemComponent>(SourceASC);
		if (!KnightASC || !KnightASC->OnHitDealt.IsBound() || (Damage <= 0.f && !bNullified))
		{
			return;
		}
		FknightDealtHit Dealt;
		Dealt.Target = Target;
		Dealt.Part = ICombatInterface::Execute_ResolveHitPartBP(Target, Hit);
		Dealt.Damage = Damage;
		Dealt.bCritical = bCritical;
		Dealt.bWeakpoint = bWeakpoint;
		Dealt.bGuarded = bGuarded;
		Dealt.bNullified = bNullified;
		KnightASC->OnHitDealt.Broadcast(Dealt);
	}
}

EknightHitOutcome UknightCombatLibrary::ApplyMeleeHit(AActor* Attacker, const FHitResult& Hit, const FknightMeleeHitParams& Params)
{
	return ApplyMeleeHit(Attacker, Hit, Params, nullptr);
}

EknightHitOutcome UknightCombatLibrary::ApplyMeleeHit(AActor* Attacker, const FHitResult& InHit, const FknightMeleeHitParams& Params,
	const UGameplayAbility* SourceAbility)
{
	// 플레이어가 부위에 락온 중이면 그 부위 근처 타격을 락온 부위로 보정한다. 아래는 모두 보정된 히트를 쓴다.
	const FHitResult Hit = ApplyLockOnPartAssist(Attacker, InHit);
	AActor* const Target = Hit.GetActor();
	// 연출(히트 이펙트·소리) 위치. 몬스터 이동 캡슐에만 맞았으면 가까운 몸 표면으로 옮겨 이펙트가 몸 밖 허공에서 터지지 않게 한다.
	// 부위·피해 판정은 원래 히트(Hit)로 한다.
	FHitResult VisualHit = Hit;
	const UknightMonsterPartComponent* const TargetParts = Target ? Target->FindComponentByClass<UknightMonsterPartComponent>() : nullptr;
	if (TargetParts)
	{
		TargetParts->SnapCapsuleHitToBody(VisualHit);
	}
	AknightCharacter* const LocalPlayer = Cast<AknightCharacter>(Attacker);
	UknightGroggyFeedbackComponent* const Feedback = LocalPlayer
		? LocalPlayer->FindComponentByClass<UknightGroggyFeedbackComponent>() : nullptr;
	UAbilitySystemComponent* const SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Attacker);
	UAbilitySystemComponent* const TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	if (!SourceASC || !TargetASC || !Target || !Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass())
		|| !ICombatInterface::Execute_CanReceiveHitBP(Target, Attacker))
	{
		if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, false, SourceAbility);
		return EknightHitOutcome::Ignored;
	}

	FGameplayCueParameters CueParams;
	CueParams.Location = VisualHit.ImpactPoint;
	CueParams.Normal = VisualHit.ImpactNormal;
	CueParams.Instigator = Attacker;
	CueParams.EffectCauser = Attacker;
	CueParams.PhysicalMaterial = Hit.PhysMaterial;

	if (TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable))
	{
		if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, false, SourceAbility);
		DrawMeleeHitDebug(Attacker, InHit, Hit, EknightHitOutcome::Evaded, false, 0.f);
		// 무적 중에도 '어디에 무엇으로 맞았는지'는 알린다(잔열 노심 폭주의 노심 타격 판정).
		// 무적이 아니었다면 들어갔을 피해도 같이 넘긴다: 피해 실행(knightDamageExecution)과 같은 식에서 치명타만 뺀 값
		// (기본 피해 + 공격력 x 모션 값/100) x 부위 배수 x 방어 배수 x 받는 피해 배수. 에너지 핵 체력을 깎는 데 쓴다.
		if (AknightMonsterCharacterBase* const Monster = Cast<AknightMonsterCharacterBase>(Target))
		{
			const float AttackPower = SourceASC->GetNumericAttribute(UknightCoreAttributeSet::GetAttackPowerAttribute());
			const float Defense = FMath::Max(0.f, TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetDefenseAttribute()));
			const float TakenMultiplier = FMath::Max(0.f, TargetASC->GetNumericAttribute(UknightCoreAttributeSet::GetDamageTakenMultiplierAttribute()));
			const float PartMultiplier = FMath::Max(0.f, Monster->GetPartDamageMultiplier(Monster->ResolveHitPart(Hit)));
			const float EstimatedDamage = FMath::Max(0.f, Params.BaseDamage + AttackPower * Params.MotionValue / 100.f)
				* PartMultiplier * (100.f / (100.f + Defense)) * TakenMultiplier;
			Monster->OnHitWhileInvulnerable.Broadcast(Attacker, Hit, SourceAbility, EstimatedDamage);
		}
		ReportDealtHit(SourceASC, Target, Hit, 0.f, false, false, false, true);
		return EknightHitOutcome::Evaded;
	}

	// 패링할 수 없는 공격은 패링 판정을 건너뛴다. 패링 구간에도 State.Guarding이 붙어 있어 아래 가드로 처리된다.
	// 패링(퍼펙트 가드)도 일반 가드처럼 가드 범위(정면) 안에서 들어온 공격만 막는다. 범위 밖이면 아래에서 그냥 맞는다.
	const bool bInParryWindow = TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying);
	const bool bInGuardArc = bInParryWindow && IsAttackerInGuardArc(Params.DamageEffect, Target, Attacker, Hit);
	if (bInParryWindow && !(Params.bCanBeParried && bInGuardArc))
	{
		// 판정 시간 중인데 퍼펙트 가드가 안 된 이유. 플레이 테스트에서 '판정이 이상하다'를 가려내려고 남긴다.
		UE_LOG(LogknightCombat, Log, TEXT("%s: perfect guard missed against %s (%s)."), *GetNameSafe(Target), *GetNameSafe(Attacker),
			!Params.bCanBeParried ? TEXT("unparryable attack") : TEXT("outside guard arc"));
		// 패링할 수 없는 공격에 패링을 시도했다. 패링 성공과 다른 둔한 연출로 '안 통했다'를 알린다(이후 처리는 평소대로 가드·피격).
		if (!Params.bCanBeParried)
		{
			FGameplayCueParameters FailParams = CueParams;
			FailParams.Location = FindParryContactLocation(Target, Attacker, Hit.ImpactPoint);
			TargetASC->ExecuteGameplayCue(knightGameplayTags::GameplayCue_ParryFail, FailParams);
		}
	}
	if (Params.bCanBeParried && bInGuardArc)
	{
		FGameplayEventData Payload;
		Payload.EventTag = knightGameplayTags::Event_Parried;
		Payload.Instigator = Target;
		Payload.Target = Attacker;
		// 공격 설정으로 그로기를 깎지 않는 패링만 표시한다. 팀 규칙(DoesParryBuildPoise, 2026-10-27 패링은 그로기 없음)은
		// 몬스터가 직접 확인한다(분노 그로기처럼 규칙의 예외를 몬스터 정의로 둘 수 있게).
		if (!Params.bParryBuildsPoise || Params.bParryContinuesAttack)
		{
			Payload.InstigatorTags.AddTag(knightGameplayTags::Event_Parried_NoPoise);
		}
		// 연속 패링의 앞 타: 경직 반응(NoPoise로 건너뜀) 없이 공격이 이어진다.
		if (Params.bParryContinuesAttack)
		{
			Payload.InstigatorTags.AddTag(knightGameplayTags::Event_Parried_Continue);
		}
		// 연속 패링을 끝까지 해냈다: 패링 경직을 길게 준다(딜 타임 보상).
		else if (Params.bParryChainFinish)
		{
			Payload.InstigatorTags.AddTag(knightGameplayTags::Event_Parried_ChainFinish);
		}
		// 판정 결과(스윕 중 닿은 비율 Time)를 넘겨, 되감는 반응이 공격을 실제로 닿은 자세로 당겨 멈추게 한다.
		Payload.ContextHandle = SourceASC->MakeEffectContext();
		Payload.ContextHandle.AddHitResult(InHit, true);
		SourceASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		// The defender learns about its own parry too (the guard ability opens the parry counter window).
		static const FGameplayTag ParrySucceededTag = FGameplayTag::RequestGameplayTag(TEXT("Event.ParrySucceeded"), false);
		if (ParrySucceededTag.IsValid())
		{
			FGameplayEventData DefenderPayload;
			DefenderPayload.EventTag = ParrySucceededTag;
			DefenderPayload.Instigator = Attacker;
			DefenderPayload.Target = Target;
			if (!Params.bParryBuildsPoise || Params.bParryContinuesAttack)
			{
				DefenderPayload.InstigatorTags.AddTag(knightGameplayTags::Event_Parried_NoPoise);
			}
			if (Params.bParryContinuesAttack)
			{
				DefenderPayload.InstigatorTags.AddTag(knightGameplayTags::Event_Parried_Continue);
			}
			TargetASC->HandleGameplayEvent(DefenderPayload.EventTag, &DefenderPayload);
		}
		// 패링 연출은 막은 무기 자리에서 낸다(타격 지점은 몸 위라 몸에서 터지는 것처럼 보였다).
		FGameplayCueParameters ParryParams = CueParams;
		ParryParams.Location = FindParryContactLocation(Target, Attacker, Hit.ImpactPoint);
		TargetASC->ExecuteGameplayCue(knightGameplayTags::GameplayCue_Parry, ParryParams);
		UKnightHapticsBridge::PlayDefense(Target, Attacker, EKnightHapticEvent::Parried);
		if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, false, SourceAbility);
		ApplyHitStopPair(Attacker, Target, Params.ParryHitStopDuration);
		DrawMeleeHitDebug(Attacker, InHit, Hit, EknightHitOutcome::Parried, false, 0.f);
		UE_LOG(LogknightCombat, Log, TEXT("%s parried %s%s."), *GetNameSafe(Target), *GetNameSafe(Attacker),
			Params.bParryContinuesAttack ? TEXT(" (chain lead-in, the attack continues)") : Params.bParryChainFinish ? TEXT(" (chain finish)") : TEXT(""));
		return EknightHitOutcome::Parried;
	}

	if (!Params.DamageEffect)
	{
		if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, false, SourceAbility);
		UE_LOG(LogknightCombat, Error, TEXT("%s hit %s with no DamageEffect set."), *GetNameSafe(Attacker), *GetNameSafe(Target));
		return EknightHitOutcome::Ignored;
	}

	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddHitResult(Hit, true);
	// 어떤 공격의 피해인지 남긴다(피해 실행 로그의 [어빌리티], 밸런스 측정용).
	if (SourceAbility)
	{
		Context.SetAbility(SourceAbility);
	}
	const FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(Params.DamageEffect, 1.f, Context);
	if (!SpecHandle.IsValid())
	{
		if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, false, SourceAbility);
		return EknightHitOutcome::Ignored;
	}
	SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, Params.BaseDamage);
	SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_MotionValue, Params.MotionValue);
	SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, Params.PoiseDamage);
	// 치명타는 여기서 굴려 피해 실행에 넘긴다. 결과를 HUD 데미지 계기에도 알려야 해서다.
	const float CriticalChance = SourceASC->GetNumericAttribute(UknightCoreAttributeSet::GetCriticalChanceAttribute());
	const bool bCritical = CriticalChance > 0.f && FMath::FRand() < CriticalChance;
	SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Critical, bCritical ? 1.f : 0.f);
	if (Params.MaxFlinchDuration > 0.f)
	{
		SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_MaxFlinchDuration, Params.MaxFlinchDuration);
	}

	// 적용 전에 읽어 둔다. 타격으로 타깃이 죽으면서 태그가 바뀔 수 있다.
	// 가드 중이어도 가드 범위 밖(등 뒤 등)에서 들어온 공격은 아래 일반 피격으로 처리한다.
	// 피해 실행도 같은 범위로 가드 감소를 정하므로, 가드 이펙트·히트 스톱과 실제 피해가 어긋나지 않는다.
	// 가드 불가 상태의 공격자(State.Unguardable)는 가드를 무시하고 그냥 맞힌다. 패링은 위에서 이미 판정했다.
	const bool bRaisedGuard = TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding)
		&& IsAttackerInGuardArc(Params.DamageEffect, Target, Attacker, Hit);
	const bool bUnguardable = SourceASC->HasMatchingGameplayTag(knightGameplayTags::State_Unguardable);
	const bool bGuarding = bRaisedGuard && !bUnguardable;
	if (bRaisedGuard && bUnguardable)
	{
		UE_LOG(LogknightCombat, Log, TEXT("%s: guard ignored by unguardable %s."), *GetNameSafe(Target), *GetNameSafe(Attacker));
	}
	const UknightCoreAttributeSet* const TargetCore = TargetASC->GetSet<UknightCoreAttributeSet>();
	const float PoiseBeforeHit = TargetCore ? TargetCore->GetPoise() : 0.f;
	const float HealthBeforeHit = TargetCore ? TargetCore->GetHealth() : 0.f;
	const bool bWasKnockedDown = TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown);
	FKnightHapticKnockdownScope KnockdownHaptics(Target, !bGuarding && !bWasKnockedDown ? Context.Get() : nullptr);
	// End the pre-hit local slow before the effect can trigger poise-break hit stop.
	if (Feedback) Feedback->ResolvePredictedMeleeContact(Target, true, SourceAbility);
	// 예측 슬로가 걸린 타격은 맞은 부위가 예측과 달라도(앞다리 1.5배를 노렸는데 머리 1.0배) 그로기가 나게 그로기 피해를 채운다.
	// 예측 슬로가 아닌 타격은 그대로(Params.PoiseDamage).
	if (Feedback && !bGuarding)
	{
		SpecHandle.Data->SetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage,
			Feedback->GetGuaranteedPoiseDamage(Target, Hit, Params.PoiseDamage));
	}
	{
		FKnightHapticGuardScope GuardScope(bGuarding ? Context.Get() : nullptr);
		SourceASC->ApplyGameplayEffectSpecToTarget(*SpecHandle.Data, TargetASC);
	}
	const float HealthLost = TargetCore ? FMath::Max(0.f, HealthBeforeHit - TargetCore->GetHealth()) : 0.f;

	if (bGuarding)
	{
		if (Feedback) Feedback->CompletePredictedMeleeHit(Target, false);
		// 가드 범위 안에서 막은 타격이다. 어떻게 반응할지는 가드 어빌리티가 Event.Guarded를 받아 정한다.
		FGameplayEventData Payload;
		Payload.EventTag = knightGameplayTags::Event_Guarded;
		Payload.Instigator = Attacker;
		Payload.Target = Target;
		Payload.ContextHandle = Context;
		TargetASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		TargetASC->ExecuteGameplayCue(knightGameplayTags::GameplayCue_Guard, CueParams);
		UKnightHapticsBridge::PlayDefense(Target, Attacker, EKnightHapticEvent::Guarded);
		ApplyHitStopPair(Attacker, Target, Params.HitStopDuration * 0.5f);
		// (2026-10-20) 큰 공격은 막혀도 때린 쪽 화면이 조금 흔들린다.
		if (const UknightAbilitySystemComponent* const KnightSourceASC = Cast<UknightAbilitySystemComponent>(SourceASC))
		{
			KnightSourceASC->PlayAttackImpactShake(Params.PoiseDamage, true);
			KnightSourceASC->PlayAttackImpactEffects(VisualHit, true);
		}
		DrawMeleeHitDebug(Attacker, InHit, Hit, EknightHitOutcome::Guarded, false, 0.f);
		ReportDealtHit(SourceASC, Target, Hit, HealthLost, bCritical, false, true, false);
		return EknightHitOutcome::Guarded;
	}

	// Preserve the original post-effect verdict. Prediction only tops up poise damage (GetGuaranteedPoiseDamage above), never the reaction.
	const bool bNewKnockdown = TargetCore && PoiseBeforeHit > 0.f && TargetCore->GetPoise() <= 0.f
		&& !bWasKnockedDown && TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact_Knockdown)
		&& !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead);
	if (Feedback) Feedback->CompletePredictedMeleeHit(Target, bNewKnockdown);

	const float PartMultiplier = ICombatInterface::Execute_GetPartDamageMultiplierBP(
		Target, ICombatInterface::Execute_ResolveHitPartBP(Target, Hit));
	const FGameplayTag CueTag = PartMultiplier >= Params.WeakpointMultiplierThreshold
		? knightGameplayTags::GameplayCue_Hit_Weakpoint.GetTag()
		: knightGameplayTags::GameplayCue_Hit_Melee.GetTag();
	CueParams.RawMagnitude = PartMultiplier;
	// (2026-10-21) 나이트의 타격은 ShouldReplaceSharedHitCue가 켜져 있으면(전용 이펙트·소리가 지정됨) 공용 큐 대신
	// 나이트 전용 타격(PlayAttackImpactEffects)만 쓴다. 일반·약점 큐 모두 해당. 비어 있으면 공용 큐 그대로.
	const UknightAbilitySystemComponent* const KnightAttackerASC = Cast<UknightAbilitySystemComponent>(SourceASC);
	const bool bWeakpointHit = CueTag == knightGameplayTags::GameplayCue_Hit_Weakpoint.GetTag();
	ReportDealtHit(SourceASC, Target, Hit, HealthLost, bCritical, bWeakpointHit, false, false);
	// (2026-10-21) 약점 큐(번개)도 판타지 느낌이라 같이 대신한다. 약점은 나이트 타격을 더 크게(AttackImpactWeakpointScale).
	const bool bKnightReplacesCue = KnightAttackerASC && KnightAttackerASC->ShouldReplaceSharedHitCue();
	if (!bKnightReplacesCue)
	{
		TargetASC->ExecuteGameplayCue(CueTag, CueParams);
	}
	// 맞은 부위의 겉면에서 튀는 것(단단한 곳 불꽃, 몸 비늘 파편, 결정 조각). 타격 이펙트 위에 얹는다.
	if (TargetParts)
	{
		TargetParts->PlayHitSurfaceEffect(Hit, VisualHit, bWeakpointHit);
	}
	if (Params.HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(Target, Params.HitSound, VisualHit.ImpactPoint);
	}
	// 막타에는 일반 히트스톱을 걸지 않는다. 사망 연출(처치 슬로모션)이 시간을 맡는다.
	if (!TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
	{
		ApplyHitStopPair(Attacker, Target, Params.HitStopDuration);
	}
	// (2026-10-20) 공격 무게(그로기 피해)만큼 때린 쪽 화면을 더 흔든다. 양손·차지·내려찍기가 크게 흔들린다.
	if (const UknightAbilitySystemComponent* const KnightSourceASC = Cast<UknightAbilitySystemComponent>(SourceASC))
	{
		KnightSourceASC->PlayAttackImpactShake(Params.PoiseDamage, false);
		// (2026-10-21) 나이트 전용 타격 이펙트·소리(몬스터 ASC는 비어 있어 아무것도 안 한다).
		// (2026-10-29) 타격 종류별 소리(무거운 타격·장갑 부위)를 고르도록 그로기 피해와 부위 피해 배율도 넘긴다.
		KnightSourceASC->PlayAttackImpactEffects(VisualHit, false, bWeakpointHit, Params.PoiseDamage, PartMultiplier);
	}
	// (2026-11-04) 넘어뜨리는 공격: 피해·그로기 반응(위에서 피해를 적용할 때 이미 나감) 뒤에 다운을 보내 그 반응을 다운으로 바꾼다.
	if (Params.bKnockdown && !TargetASC->HasMatchingGameplayTag(knightGameplayTags::State_Dead))
	{
		FGameplayEventData KnockdownPayload;
		KnockdownPayload.EventTag = knightCombat::Event_KnockedDown;
		KnockdownPayload.Instigator = Attacker;
		KnockdownPayload.Target = Target;
		KnockdownPayload.EventMagnitude = Params.PoiseDamage;
		KnockdownPayload.ContextHandle = Context;
		TargetASC->HandleGameplayEvent(KnockdownPayload.EventTag, &KnockdownPayload);
		UE_LOG(LogknightCombat, Log, TEXT("%s knocked down %s."), *GetNameSafe(Attacker), *GetNameSafe(Target));
	}
	// 전투는 소리가 난다. 아직 전투를 알아채지 못한 몬스터도 이 소리를 들을 수 있다.
	UAISense_Hearing::ReportNoiseEvent(Attacker, Hit.ImpactPoint, 1.f, Attacker, 0.f, TEXT("Hit"));
	DrawMeleeHitDebug(Attacker, InHit, Hit, EknightHitOutcome::Hit, bWeakpointHit, PartMultiplier);
	UKnightHapticsBridge::PlayConfirmedAttack(Attacker, Target, SourceAbility);
	return EknightHitOutcome::Hit;
}

namespace knightCombatLibraryPrivate
{
	/**
	 * 날아오른 몬스터는 캡슐을 땅에 두고 메시만 띄운다(Hover). 오브젝트 타입 쿼리는 채널 응답을 보지 않아서
	 * 공중 턴에 캡슐의 Pawn 응답을 꺼도 땅에 남은 캡슐이 맞는다. 떠오르기 시작한 순간(공중 비율 > 0)부터, 또는
	 * 메시가 캡슐 반높이의 절반 넘게 떠 있으면 캡슐에는 몸이 없다고 보고 그 타격을 버린다.
	 * 이륙 애니메이션이 몸을 먼저 들어 올려서, 메시가 50 cm만 떠도 캡슐 높이에는 이미 몸이 없다(L_Raid02 측정).
	 * 몸에 맞은 타격은 메시 바디로 따로 잡힌다.
	 */
	bool IsVacatedCapsule(const AActor* Actor, const UPrimitiveComponent* Component)
	{
		const ACharacter* const Character = Cast<ACharacter>(Actor);
		const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		const USkeletalMeshComponent* const Mesh = Character ? Character->GetMesh() : nullptr;
		if (!Capsule || !Mesh || Component != Capsule)
		{
			return false;
		}
		const UknightMonsterHoverComponent* const Hover = Character->FindComponentByClass<UknightMonsterHoverComponent>();
		const float Lift = Mesh->GetRelativeLocation().Z - Character->GetBaseTranslationOffset().Z;
		const bool bVacated = (Hover && Hover->GetAirAlpha() > 0.f) || Lift > 0.5f * Capsule->GetUnscaledCapsuleHalfHeight();
		UE_CLOG(bVacated, LogknightCombat, Verbose, TEXT("%s: ignored a hit on the grounded capsule (mesh lifted %.0f cm)."), *GetNameSafe(Actor), Lift);
		return bVacated;
	}
}

int32 UknightCombatLibrary::ApplyAreaMeleeHits(AActor* Attacker, const FVector& Center, const FCollisionShape& Shape, const FknightMeleeHitParams& Params,
	TSet<TWeakObjectPtr<AActor>>& HitActors, TFunctionRef<bool(const AActor&)> Filter, TFunctionRef<void(AActor&, EknightHitOutcome)> OnHit,
	const FVector& FixedNormal)
{
	UWorld* const World = Attacker ? Attacker->GetWorld() : nullptr;
	if (!World)
	{
		return 0;
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightAreaMeleeHits), false, Attacker);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, ObjectParams, Shape, QueryParams);

	int32 NewHits = 0;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const Target = Overlap.GetActor();
		UPrimitiveComponent* const Component = Overlap.GetComponent();
		if (!Target || !Component || HitActors.Contains(Target)
			|| knightCombatLibraryPrivate::IsVacatedCapsule(Target, Component)
			|| !Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass())
			|| !ICombatInterface::Execute_CanReceiveHitBP(Target, Attacker)
			|| FGenericTeamId::GetAttitude(Attacker, Target) != ETeamAttitude::Hostile
			|| !Filter(*Target))
		{
			continue;
		}
		HitActors.Add(Target);
		++NewHits;

		// 피해 컨텍스트, 큐, 부위 조회는 히트 결과를 필요로 하므로 가장 가까운 표면 지점으로 하나 만든다.
		FVector ImpactPoint = Component->GetComponentLocation();
		FVector ClosestPoint;
		const float ClosestDistance = Component->GetClosestPointOnCollision(Center, ClosestPoint);
		if (ClosestDistance >= 0.f)
		{
			ImpactPoint = ClosestPoint;
		}
		// 메시 충돌 바디가 몸 일부에만 있으면 위에서 내리꽂는 공격도 허리 아래에 닿은 것으로 나온다(패링 불꽃, 맞은 부위가 엉뚱해진다).
		// 루트 캡슐 표면이 판정 중심에 더 가까우면 그 점을 쓴다.
		const UPrimitiveComponent* const Root = Cast<UPrimitiveComponent>(Target->GetRootComponent());
		FVector RootPoint = FVector::ZeroVector;
		const float RootDistance = Root && Root != Component ? Root->GetClosestPointOnCollision(Center, RootPoint) : -1.f;
		if (RootDistance >= 0.f && (ClosestDistance < 0.f || RootDistance < ClosestDistance))
		{
			ImpactPoint = RootPoint;
		}
		FHitResult Hit(Target, Component, ImpactPoint, FixedNormal.IsZero() ? (Center - ImpactPoint).GetSafeNormal() : FixedNormal);
		Hit.bBlockingHit = true;
		Hit.TraceStart = Center;
		Hit.TraceEnd = ImpactPoint;
		UE_LOG(LogknightCombat, Verbose, TEXT("%s area hit on %s via %s at %s (center %s, target %s)."), *GetNameSafe(Attacker), *GetNameSafe(Target),
			*GetNameSafe(Component), *ImpactPoint.ToCompactString(), *Center.ToCompactString(), *Target->GetActorLocation().ToCompactString());
		const EknightHitOutcome Outcome = ApplyMeleeHit(Attacker, Hit, Params);
		UE_LOG(LogknightAI, Verbose, TEXT("%s: area hit %s (outcome %d)."), *GetNameSafe(Attacker), *GetNameSafe(Target), static_cast<int32>(Outcome));
		OnHit(*Target, Outcome);
	}
	return NewHits;
}

void UknightCombatLibrary::SelectBestHitPerActor(TArrayView<const FHitResult> Hits, TArray<FHitResult>& OutHits)
{
	OutHits.Reset();
	// 0 = 부위 없음, 1 = 본 없는 히트(이동 캡슐)를 가까운 바디로 판정한 부위, 2 = 맞은 바디(본)의 부위. 높은 쪽을 남긴다.
	// 캡슐 히트도 부위가 나올 수 있어서, 같은 스윕에 실제 바디 히트가 있으면 그쪽이 이겨야 한다.
	constexpr uint8 BonePartRank = 2;
	TArray<uint8, TInlineAllocator<8>> PartRank;
	for (const FHitResult& Hit : Hits)
	{
		AActor* const Actor = Hit.GetActor();
		if (!Actor || knightCombatLibraryPrivate::IsVacatedCapsule(Actor, Hit.GetComponent()))
		{
			continue;
		}
		const int32 Existing = OutHits.IndexOfByPredicate([Actor](const FHitResult& Kept) { return Kept.GetActor() == Actor; });
		if (Existing != INDEX_NONE && PartRank[Existing] == BonePartRank)
		{
			continue;
		}
		const bool bResolvesPart = Actor->GetClass()->ImplementsInterface(UCombatInterface::StaticClass())
			&& ICombatInterface::Execute_ResolveHitPartBP(Actor, Hit).IsValid();
		const uint8 Rank = !bResolvesPart ? 0 : Hit.BoneName.IsNone() ? 1 : BonePartRank;
		if (Existing == INDEX_NONE)
		{
			OutHits.Add(Hit);
			PartRank.Add(Rank);
		}
		else if (Rank > PartRank[Existing])
		{
			OutHits[Existing] = Hit;
			PartRank[Existing] = Rank;
		}
	}
}

float UknightCombatLibrary::ClampTravelToBodySurface(const AActor* Attacker, const AActor* Target, const FVector& Direction, float Travel,
	bool bSkipShallowPushBones)
{
	const ACharacter* const AttackerCharacter = Cast<ACharacter>(Attacker);
	const ACharacter* const TargetCharacter = Cast<ACharacter>(Target);
	const UCapsuleComponent* const Capsule = AttackerCharacter ? AttackerCharacter->GetCapsuleComponent() : nullptr;
	USkeletalMeshComponent* const Mesh = TargetCharacter ? TargetCharacter->GetMesh() : nullptr;
	if (Travel <= 0.f || !Capsule || !Mesh || !Mesh->IsQueryCollisionEnabled())
	{
		return Travel;
	}
	// 밀어내기(UknightMonsterPushOutComponent)와 같이 캡슐을 조금 줄여, 스치기만 한 바디에 막히지 않게 한다.
	constexpr float Skin = 2.f;
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(FMath::Max(Capsule->GetScaledCapsuleRadius() - Skin, 1.f),
		FMath::Max(Capsule->GetScaledCapsuleHalfHeight() - Skin, 1.f));
	const FVector Start = Attacker->GetActorLocation();
	FHitResult Hit;
	const UknightMonsterPushOutComponent* const PushOut = bSkipShallowPushBones ? Target->FindComponentByClass<UknightMonsterPushOutComponent>() : nullptr;
	if (PushOut && PushOut->HasShallowPushBodies())
	{
		// 얕게 미는 뼈(머리)를 빼고 바디마다 쓸어 가장 먼저 닿는 곳을 찾는다.
		// 패링당한 잔열은 고개를 내리며 젖혀져 반격 돌진이 턱 앞에서 멈췄고, 그 자리의 내려찍기는 머리 아래 빈 곳에 떨어졌다.
		bool bHit = false;
		for (int32 BodyIndex = 0; BodyIndex < Mesh->Bodies.Num(); ++BodyIndex)
		{
			const FBodyInstance* const Body = Mesh->Bodies[BodyIndex];
			FHitResult BodyHit;
			if (!Body || !Body->IsValidBodyInstance() || PushOut->IsShallowPushBody(BodyIndex)
				|| !Body->Sweep(BodyHit, Start, Start + Direction * Travel, Capsule->GetComponentQuat(), Shape, false))
			{
				continue;
			}
			if (!bHit || BodyHit.bStartPenetrating || (!Hit.bStartPenetrating && BodyHit.Time < Hit.Time))
			{
				Hit = BodyHit;
				if (Hit.BoneName.IsNone() && Body->GetBodySetup())
				{
					Hit.BoneName = Body->GetBodySetup()->BoneName;
				}
				bHit = true;
			}
		}
		if (!bHit)
		{
			return Travel;
		}
	}
	else if (!Mesh->SweepComponent(Hit, Start, Start + Direction * Travel, Capsule->GetComponentQuat(), Shape, false))
	{
		return Travel;
	}
	const float Clamped = Hit.bStartPenetrating ? 0.f : FMath::Clamp(Hit.Time * Travel, 0.f, Travel);
	UE_LOG(LogknightCombat, VeryVerbose, TEXT("Attack warp -> %s: body %s in the way, travel %.0f -> %.0f"),
		*GetNameSafe(Target), *Hit.BoneName.ToString(), Travel, Clamped);
	return Clamped;
}

bool UknightCombatLibrary::TraceGroundBelowWater(const UWorld* World, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params,
	FVector& OutGround, bool& bOutUnderWater, float& OutSurfaceZ)
{
	bOutUnderWater = false;
	OutSurfaceZ = 0.f;
	if (!World)
	{
		return false;
	}
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	for (const FHitResult& Hit : Hits)
	{
		const AActor* const HitActor = Hit.GetActor();
		if (HitActor && HitActor->IsA<AWaterBody>())
		{
			continue;
		}
		OutGround = Hit.ImpactPoint;
		float SurfaceZ = 0.f;
		if (UknightWaterRippleSubsystem::FindWaterSurface(World, OutGround, SurfaceZ) && SurfaceZ > OutGround.Z + 1.f)
		{
			bOutUnderWater = true;
			OutSurfaceZ = SurfaceZ;
		}
		return true;
	}
	return false;
}

bool UknightCombatLibrary::IsInvisibleBlocker(const FHitResult& Hit)
{
	const AActor* const Actor = Hit.GetActor();
	const UPrimitiveComponent* const Component = Hit.GetComponent();
	return (Actor && Actor->IsHidden()) || (Component && (Component->bHiddenInGame || !Component->IsVisible()));
}

bool UknightCombatLibrary::TraceVisibleWorldStatic(const UWorld* World, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params,
	FHitResult& OutHit)
{
	if (!World)
	{
		return false;
	}
	// 오브젝트 타입 멀티 트레이스는 길 위의 모든 WorldStatic을 가까운 순으로 돌려준다.
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	for (const FHitResult& Hit : Hits)
	{
		if (!IsInvisibleBlocker(Hit))
		{
			OutHit = Hit;
			return true;
		}
	}
	return false;
}

void UknightCombatLibrary::SpawnWaterImpact(UWorld* World, const FVector& Location, float Strength)
{
	if (!World)
	{
		return;
	}
	const float Alpha = FMath::Clamp(Strength, 0.f, 1.f);
	const UknightWaterRippleSettings* const Settings = GetDefault<UknightWaterRippleSettings>();
	// 가운데 무거운 물보라 하나 + 둘레 가벼운 물보라 고리(바깥으로 기울여 튀게). 숫자는 플레이 테스트로 맞춘 값(바뀔 수 있음).
	if (UNiagaraSystem* const Heavy = Settings->SplashHeavySystem.LoadSynchronous())
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Heavy, Location, FRotator::ZeroRotator, FVector(FMath::Lerp(1.f, 1.8f, Alpha)),
			true, true, ENCPoolMethod::AutoRelease);
	}
	if (UNiagaraSystem* const Light = Settings->SplashSystem.LoadSynchronous())
	{
		constexpr int32 Count = 10;
		const float Radius = FMath::Lerp(120.f, 220.f, Alpha);
		const float Scale = FMath::Lerp(1.f, 1.5f, Alpha);
		const float Tilt = FMath::DegreesToRadians(40.f);
		const float StartAngle = FMath::FRand() * UE_TWO_PI;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Angle = StartAngle + UE_TWO_PI * Index / Count;
			const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector Up = FVector::UpVector * FMath::Cos(Tilt) + Direction * FMath::Sin(Tilt);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Light, Location + Direction * Radius, FRotationMatrix::MakeFromZX(Up, Direction).Rotator(),
				FVector(Scale), true, true, ENCPoolMethod::AutoRelease);
		}
	}
	if (UknightWaterRippleSubsystem* const Ripples = World->GetSubsystem<UknightWaterRippleSubsystem>())
	{
		Ripples->AddImpulse(Location, FMath::Lerp(400.f, 650.f, Alpha), FMath::Lerp(30.f, 45.f, Alpha));
	}
}

float UknightCombatLibrary::ClampTravelToNearbyBodies(const AActor* Attacker, const FVector& Direction, float Travel)
{
	UWorld* const World = Attacker ? Attacker->GetWorld() : nullptr;
	if (!World || Travel <= 0.f)
	{
		return Travel;
	}
	// 메시 경계 구가 가는 길(선분)에 닿는 캐릭터만 쓸어 본다. 레이드에는 캐릭터가 몇 없어 전부 훑어도 가볍다.
	const FVector Start = Attacker->GetActorLocation();
	const FVector End = Start + Direction * Travel;
	const ACharacter* const AttackerCharacter = Cast<ACharacter>(Attacker);
	const float AttackerRadius = AttackerCharacter && AttackerCharacter->GetCapsuleComponent()
		? AttackerCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		const ACharacter* const Other = *It;
		const USkeletalMeshComponent* const Mesh = Other != Attacker ? Other->GetMesh() : nullptr;
		if (!Mesh || !Mesh->IsQueryCollisionEnabled())
		{
			continue;
		}
		const FBoxSphereBounds& Bounds = Mesh->Bounds;
		if (FMath::PointDistToSegment(Bounds.Origin, Start, End) <= Bounds.SphereRadius + AttackerRadius)
		{
			Travel = ClampTravelToBodySurface(Attacker, Other, Direction, Travel);
		}
	}
	return Travel;
}

bool UknightCombatLibrary::ComputeAttackWarp(AActor* Attacker, float MaxDistance, float StopDistance, bool bUseSoftTarget,
	float SoftTargetRange, float SoftTargetAngle, FVector& OutLocation, FRotator& OutRotation, float& OutTravel)
{
	const UknightTargetLockComponent* const TargetLock = Attacker ? Attacker->FindComponentByClass<UknightTargetLockComponent>() : nullptr;
	if (!TargetLock)
	{
		return false;
	}

	FVector TargetLocation = FVector::ZeroVector;
	if (!TargetLock->GetLockedTargetLocation(TargetLocation))
	{
		// 락온 상태가 아닐 때는 주변 적(소프트 타깃)이나 이동 키 방향으로 공격이 휘지 않고, 화면 중앙 방향으로 곧장 공격한다.
		return false;
	}
	AActor* const TargetActor = TargetLock->GetLockedTarget();
	const FGameplayTag PartTag = TargetLock->GetLockedPartTag();
	// 부위 지점은 몸 표면 근처라 반지름을 빼지 않는다. 단일 지점(몬스터 중심)은 반지름만큼 표면까지.
	return ComputeWarpToPoint(Attacker, TargetActor, TargetLocation, !PartTag.IsValid(), MaxDistance, StopDistance,
		OutLocation, OutRotation, OutTravel);
}

bool UknightCombatLibrary::ComputeAttackWarpToActor(AActor* Attacker, AActor* Target, float MaxDistance, float StopDistance,
	FVector& OutLocation, FRotator& OutRotation, float& OutTravel)
{
	if (!Attacker || !Target)
	{
		return false;
	}
	// 대상 중심에서 반지름만큼 표면까지. 락온한 몬스터(부위 없음)와 같은 계산이다.
	// 패링 반격 전용: 머리처럼 얕게 미는 뼈에서는 멈추지 않는다(ClampTravelToBodySurface 참고).
	return ComputeWarpToPoint(Attacker, Target, Target->GetActorLocation(), true, MaxDistance, StopDistance, OutLocation, OutRotation, OutTravel, true);
}

bool UknightCombatLibrary::SetAttackWarpTargetToActor(AActor* Attacker, FName WarpTargetName, AActor* Target, float MaxDistance,
	float StopDistance, FVector& OutLocation, FRotator& OutRotation, float& OutTravel)
{
	UMotionWarpingComponent* const MotionWarping = Attacker ? Attacker->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	if (!MotionWarping)
	{
		return false;
	}
	if (!ComputeAttackWarpToActor(Attacker, Target, MaxDistance, StopDistance, OutLocation, OutRotation, OutTravel))
	{
		MotionWarping->RemoveWarpTarget(WarpTargetName);
		return false;
	}
	MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, OutLocation, OutRotation);
	return true;
}

bool UknightCombatLibrary::SetAttackWarpTarget(AActor* Attacker, FName WarpTargetName, float MaxDistance, float StopDistance,
	bool bUseSoftTarget, float SoftTargetRange, float SoftTargetAngle)
{
	UMotionWarpingComponent* const MotionWarping = Attacker ? Attacker->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	if (!MotionWarping)
	{
		return false;
	}
	// 공격 시작 순간 플레이어와 가장 가까운 부위로 한 번 더 즉시 갱신해, 대시 직후 공격해도 눈앞의 부위로 정확히 워프·보정되게 한다.
	if (UknightTargetLockComponent* const TargetLock = Attacker->FindComponentByClass<UknightTargetLockComponent>())
	{
		TargetLock->RefreshAutoNearestPart(true);
	}
	FVector Location;
	FRotator Rotation;
	float Travel = 0.f;
	if (!ComputeAttackWarp(Attacker, MaxDistance, StopDistance, bUseSoftTarget, SoftTargetRange, SoftTargetAngle, Location, Rotation, Travel))
	{
		MotionWarping->RemoveWarpTarget(WarpTargetName);
		return false;
	}
	MotionWarping->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, Location, Rotation);
	return true;
}

float UknightCombatLibrary::GetWarpWindowEnd(const UAnimMontage* Montage)
{
	float End = -1.f;
	if (Montage)
	{
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			if (Cast<UAnimNotifyState_MotionWarping>(Event.NotifyStateClass) && (End < 0.f || Event.GetEndTriggerTime() < End))
			{
				End = Event.GetEndTriggerTime();
			}
		}
	}
	return End;
}

void UknightCombatLibrary::StartAttackLunge(UGameplayAbility* Ability, const UAnimMontage* Montage, float PlayRate, const FVector& Location,
	float Travel, float MaxLungeTime, float MinTravel, TFunction<bool(FVector&)> TrackTarget, float BodyStopDistance)
{
	UWorld* const World = Ability ? Ability->GetWorld() : nullptr;
	const float WindowEnd = GetWarpWindowEnd(Montage);
	if (!World || Travel < MinTravel || WindowEnd <= 0.f)
	{
		return;
	}
	const float WindowSeconds = WindowEnd / FMath::Max(PlayRate, 0.01f);
	const float Duration = FMath::Clamp(WindowSeconds, 0.05f, MaxLungeTime);
	const float Delay = WindowSeconds - Duration;
	ACharacter* const Character = Cast<ACharacter>(Ability->GetAvatarActorFromActorInfo());
	if (!Character || !Character->GetCharacterMovement())
	{
		return;
	}

	// 루트 모션 힘 대신 매 프레임 스윕 이동으로 Location까지 미끄러진다. 벽·몬스터에 막히면 그 자리에서 멈춘다.
	struct FLunge
	{
		TWeakObjectPtr<UGameplayAbility> WeakAbility;
		TWeakObjectPtr<ACharacter> WeakCharacter;
		const UAnimMontage* LungeMontage = nullptr;
		FVector TargetLocation = FVector::ZeroVector;
		FVector StartLocation = FVector::ZeroVector;
		float LungeDuration = 0.f;
		double StartTime = -1.0;
		FTimerHandle Timer;
		// 대상 따라가기(TrackTarget이 있을 때만): 처음 돌진 방향과 지난 프레임까지 간 비율.
		TFunction<bool(FVector&)> TrackTarget;
		FVector Direction = FVector::ZeroVector;
		float PrevEased = 0.f;
		// 0 이상이면 매 프레임 가는 길의 메시 바디 표면에서 이만큼 앞에 닿을 때 멈춘다.
		float BodyStopDistance = -1.f;
	};
	TSharedRef<FLunge> Lunge = MakeShared<FLunge>();
	Lunge->WeakAbility = Ability;
	Lunge->WeakCharacter = Character;
	Lunge->LungeMontage = Montage;
	Lunge->TargetLocation = Location;
	Lunge->LungeDuration = Duration;
	Lunge->TrackTarget = MoveTemp(TrackTarget);
	Lunge->BodyStopDistance = BodyStopDistance;
	const double BeginTime = World->GetTimeSeconds() + FMath::Max(0.f, Delay);

	World->GetTimerManager().SetTimer(Lunge->Timer, FTimerDelegate::CreateLambda([Lunge, BeginTime]()
	{
		UGameplayAbility* const A = Lunge->WeakAbility.Get();
		ACharacter* const C = Lunge->WeakCharacter.Get();
		UWorld* const W = C ? C->GetWorld() : nullptr;
		if (!W)
		{
			return;
		}
		const double Now = W->GetTimeSeconds();
		if (!A || !A->IsActive() || A->GetCurrentMontage() != Lunge->LungeMontage)
		{
			W->GetTimerManager().ClearTimer(Lunge->Timer);
			return;
		}
		if (Now < BeginTime)
		{
			return;
		}
		if (Lunge->StartTime < 0.0)
		{
			Lunge->StartTime = Now;
			Lunge->StartLocation = C->GetActorLocation();
			Lunge->Direction = (Lunge->TargetLocation - Lunge->StartLocation).GetSafeNormal2D();
		}
		const float Alpha = FMath::Clamp(static_cast<float>((Now - Lunge->StartTime) / Lunge->LungeDuration), 0.f, 1.f);
		// 빠르게 출발해서 타격 직전에 감속한다.
		const float Eased = 1.f - FMath::Square(1.f - Alpha);
		FVector Delta;
		if (Lunge->TrackTarget)
		{
			// 대상 따라가기: 목표를 대상의 지금 위치로 바꾸고, 남은 거리 중 이번 프레임 몫만큼 간다.
			// 시작점 보간을 그대로 쓰면 대상이 다가올 때 목표가 당겨져 뒤로 끌리므로, 처음 돌진 방향의 반대로는 가지 않는다.
			FVector Tracked;
			if (Lunge->TrackTarget(Tracked))
			{
				Lunge->TargetLocation = Tracked;
			}
			const float Step = Lunge->PrevEased >= 1.f ? 1.f : (Eased - Lunge->PrevEased) / (1.f - Lunge->PrevEased);
			Delta = (Lunge->TargetLocation - C->GetActorLocation()) * Step;
			Delta.Z = 0.f;
			if ((Delta | Lunge->Direction) < 0.f)
			{
				Delta = FVector::ZeroVector;
			}
			Lunge->PrevEased = Eased;
		}
		else
		{
			const FVector Desired = FMath::Lerp(Lunge->StartLocation, Lunge->TargetLocation, Eased);
			Delta = Desired - C->GetActorLocation();
			Delta.Z = 0.f;
		}
		bool bReachedBody = false;
		if (Lunge->BodyStopDistance >= 0.f && !Delta.IsNearlyZero())
		{
			// 몬스터 메시 바디(꼬리 등)는 캡슐 이동을 막지 않으므로, 이번 프레임 이동 + 멈출 간격만큼 쓸어 보고 그 앞까지만 간다.
			// 해방 순간에 정한 지점까지 가는 사이 꼬리가 다가오면 그대로 뚫고 지나가 꼬리 너머에서 휘둘렀다.
			const FVector Dir = Delta.GetSafeNormal2D();
			const float Len = Delta.Size2D();
			const float Contact = ClampTravelToNearbyBodies(C, Dir, Len + Lunge->BodyStopDistance);
			const float Allowed = FMath::Max(0.f, Contact - Lunge->BodyStopDistance);
			if (Allowed < Len)
			{
				Delta = Dir * Allowed;
				bReachedBody = true;
			}
		}
		if (!Delta.IsNearlyZero())
		{
			FHitResult Hit;
			C->GetCharacterMovement()->SafeMoveUpdatedComponent(Delta, C->GetActorQuat(), true, Hit);
			if (Hit.IsValidBlockingHit())
			{
				// 막힌 면을 따라 남은 이동만큼 미끄러진다.
				FVector Slide = FVector::VectorPlaneProject(Delta * (1.f - Hit.Time), Hit.Normal);
				Slide.Z = 0.f;
				if (!Slide.IsNearlyZero())
				{
					FHitResult SlideHit;
					C->GetCharacterMovement()->SafeMoveUpdatedComponent(Slide, C->GetActorQuat(), true, SlideHit);
				}
			}
		}
		if (Alpha >= 1.f || bReachedBody)
		{
			if (bReachedBody)
			{
				UE_LOG(LogknightCombat, Verbose, TEXT("Attack lunge stopped in front of a body (%.0f cm from start)."),
					FVector::Dist2D(Lunge->StartLocation, C->GetActorLocation()));
			}
			W->GetTimerManager().ClearTimer(Lunge->Timer);
		}
	}), 1.f / 120.f, true);
}

bool UknightCombatLibrary::SetWarpTargetToLockedTarget(AActor* Attacker, FName WarpTargetName, float MaxDistance)
{
	return SetAttackWarpTarget(Attacker, WarpTargetName, MaxDistance, 0.f, false, 0.f, 0.f);
}

const FName UknightCombatLibrary::ShowcaseTag(TEXT("Showcase"));
const FName UknightCombatLibrary::ShowcaseMutedTag(TEXT("ShowcaseMuted"));

namespace
{
	/** 표시를 볼 액터: 액터는 그대로, 컴포넌트는 주인, 어빌리티는 아바타, 그 밖에는 바깥 액터. */
	const AActor* ResolveShowcaseActor(const UObject* Source)
	{
		if (const AActor* const Actor = Cast<AActor>(Source))
		{
			return Actor;
		}
		if (const UActorComponent* const Component = Cast<UActorComponent>(Source))
		{
			return Component->GetOwner();
		}
		if (const UGameplayAbility* const Ability = Cast<UGameplayAbility>(Source))
		{
			return Ability->GetAvatarActorFromActorInfo();
		}
		return Source ? Source->GetTypedOuter<AActor>() : nullptr;
	}
}

bool UknightCombatLibrary::IsShowcaseActor(const UObject* Source)
{
	const AActor* const Actor = ResolveShowcaseActor(Source);
	return Actor && Actor->ActorHasTag(ShowcaseTag);
}

bool UknightCombatLibrary::IsShowcaseMuted(const UObject* Source)
{
	const AActor* const Actor = ResolveShowcaseActor(Source);
	return Actor && Actor->ActorHasTag(ShowcaseMutedTag);
}

void UknightCombatLibrary::MuteShowcaseEffectAudio(const UObject* Source, UFXSystemComponent* Effect)
{
	if (UNiagaraComponent* const Niagara = Cast<UNiagaraComponent>(Effect); Niagara && IsShowcaseMuted(Source))
	{
		static const FName AudioOnName(TEXT("AudioOn"));
		Niagara->SetVariableBool(AudioOnName, false);
	}
}

int32 UknightCombatLibrary::GetEffectsQualityLevel()
{
	static const auto* CVar = IConsoleManager::Get().FindTConsoleVariableDataInt(TEXT("sg.EffectsQuality"));
	return CVar ? FMath::Clamp(CVar->GetValueOnGameThread(), 0, 3) : 3;
}

void UknightCombatLibrary::ApplyHitStopPair(AActor* Attacker, AActor* Target, float Duration)
{
	if (Duration <= 0.f)
	{
		return;
	}
	for (AActor* const Actor : { Attacker, Target })
	{
		if (UknightHitStopComponent* const HitStop = Actor ? Actor->FindComponentByClass<UknightHitStopComponent>() : nullptr)
		{
			HitStop->ApplyHitStop(Duration);
		}
	}
}
