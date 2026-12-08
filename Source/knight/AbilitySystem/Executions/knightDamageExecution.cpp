#include "AbilitySystem/Executions/knightDamageExecution.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "Interfaces/CombatInterface.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterPartComponent.h"
#include "System/knightGameplayTags.h"
#include "knight.h"

// ---- 순수 계산 (테스트 대상) ----

namespace knightDamageMath
{
	bool IsInGuardArc(const FVector& TargetLocation, const FVector& TargetForward, const FVector& AttackOrigin, float ArcDegrees)
	{
		const FVector ToAttack = (AttackOrigin - TargetLocation).GetSafeNormal2D();
		if (ToAttack.IsNearlyZero())
		{
			return true;
		}
		const float CosHalfArc = FMath::Cos(FMath::DegreesToRadians(ArcDegrees * 0.5f));
		return FVector::DotProduct(TargetForward.GetSafeNormal2D(), ToAttack) >= CosHalfArc;
	}

	float GetGuardedMultiplier(float BaseGuardMultiplier, float GuardEfficiency)
	{
		// 기준 배율로 줄이던 양(1 - 기준)에 효율을 곱한다. 효율이 높을수록 더 많이 막는다.
		const float Reduction = (1.f - FMath::Clamp(BaseGuardMultiplier, 0.f, 1.f)) * FMath::Max(0.f, GuardEfficiency);
		return FMath::Clamp(1.f - Reduction, 0.f, 1.f);
	}

	float GetDefenseMultiplier(float Defense)
	{
		return 100.f / (100.f + FMath::Max(0.f, Defense));
	}

	FResult Compute(const FInputs& In)
	{
		FResult Out;
		Out.RawDamage = In.BaseDamage + In.AttackPower * In.MotionValue / 100.f;
		Out.CriticalMultiplier = In.bCritical ? FMath::Max(1.f, In.CriticalDamageMultiplier) : 1.f;
		Out.DefenseMultiplier = GetDefenseMultiplier(In.Defense);
		if (In.bGuarded)
		{
			Out.GuardMultiplier = GetGuardedMultiplier(In.GuardDamageMultiplier, In.GuardEfficiency);
			Out.GuardPoiseMultiplier = GetGuardedMultiplier(In.GuardPoiseDamageMultiplier, In.GuardEfficiency);
		}

		const float UnguardedDamage = FMath::Max(0.f, Out.RawDamage * FMath::Max(0.f, In.PartMultiplier) * Out.CriticalMultiplier
			* Out.DefenseMultiplier * FMath::Max(0.f, In.DamageTakenMultiplier));
		Out.Damage = UnguardedDamage * Out.GuardMultiplier;
		// 가드로 막아 줄어든 피해의 일부를 그로기로 더한다(GuardBlockedDamageToPoise).
		const float BlockedPoise = In.bGuarded ? (UnguardedDamage - Out.Damage) * FMath::Max(0.f, In.GuardBlockedDamageToPoise) : 0.f;
		Out.PoiseDamage = FMath::Max(0.f, (In.BasePoiseDamage * FMath::Max(0.f, In.StaggerPower) * Out.GuardPoiseMultiplier + BlockedPoise)
			* FMath::Max(0.f, In.PartPoiseMultiplier) * FMath::Max(0.f, In.PoiseDamageTakenMultiplier));
		return Out;
	}
}

// ---- GAS 실행 ----

namespace knightDamageStatics
{
	struct FCaptureDefs
	{
		FGameplayEffectAttributeCaptureDefinition AttackPower;
		FGameplayEffectAttributeCaptureDefinition StaggerPower;
		FGameplayEffectAttributeCaptureDefinition Defense;
		FGameplayEffectAttributeCaptureDefinition GuardEfficiency;
		FGameplayEffectAttributeCaptureDefinition DamageTakenMultiplier;
		FGameplayEffectAttributeCaptureDefinition PoiseDamageTakenMultiplier;
		FGameplayEffectAttributeCaptureDefinition CriticalChance;
		FGameplayEffectAttributeCaptureDefinition CriticalDamageMultiplier;

		FCaptureDefs()
		{
			// 공격하는 쪽 스탯은 스펙을 만들 때 고정(스냅샷)한다. 그래서 투사체는 발사할 때의 스탯을 유지한다.
			AttackPower = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetAttackPowerAttribute(), EGameplayEffectAttributeCaptureSource::Source, true);
			StaggerPower = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetStaggerPowerAttribute(), EGameplayEffectAttributeCaptureSource::Source, true);
			CriticalChance = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetCriticalChanceAttribute(), EGameplayEffectAttributeCaptureSource::Source, true);
			CriticalDamageMultiplier = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetCriticalDamageMultiplierAttribute(), EGameplayEffectAttributeCaptureSource::Source, true);

			// 맞는 쪽 스탯은 맞는 순간의 값을 읽는다.
			Defense = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetDefenseAttribute(), EGameplayEffectAttributeCaptureSource::Target, false);
			GuardEfficiency = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetGuardEfficiencyAttribute(), EGameplayEffectAttributeCaptureSource::Target, false);
			DamageTakenMultiplier = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetDamageTakenMultiplierAttribute(), EGameplayEffectAttributeCaptureSource::Target, false);
			PoiseDamageTakenMultiplier = FGameplayEffectAttributeCaptureDefinition(UknightCoreAttributeSet::GetPoiseDamageTakenMultiplierAttribute(), EGameplayEffectAttributeCaptureSource::Target, false);
		}
	};

	static const FCaptureDefs& Get()
	{
		static FCaptureDefs Defs;
		return Defs;
	}
}

UknightDamageExecution::UknightDamageExecution()
{
	const knightDamageStatics::FCaptureDefs& Defs = knightDamageStatics::Get();
	RelevantAttributesToCapture.Add(Defs.AttackPower);
	RelevantAttributesToCapture.Add(Defs.StaggerPower);
	RelevantAttributesToCapture.Add(Defs.Defense);
	RelevantAttributesToCapture.Add(Defs.GuardEfficiency);
	RelevantAttributesToCapture.Add(Defs.DamageTakenMultiplier);
	RelevantAttributesToCapture.Add(Defs.PoiseDamageTakenMultiplier);
	RelevantAttributesToCapture.Add(Defs.CriticalChance);
	RelevantAttributesToCapture.Add(Defs.CriticalDamageMultiplier);
}

void UknightDamageExecution::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	const knightDamageStatics::FCaptureDefs& Defs = knightDamageStatics::Get();
	const FGameplayEffectSpec& Spec = ExecutionParams.GetOwningSpec();
	const FGameplayEffectContextHandle& Context = Spec.GetContext();

	FAggregatorEvaluateParameters EvaluateParams;
	EvaluateParams.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
	EvaluateParams.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();

	const FGameplayTagContainer* const TargetTags = EvaluateParams.TargetTags;
	// 퍼펙트 가드(State.Parrying)는 여기서 보지 않는다. ApplyMeleeHit이 이펙트 적용 전에 판정한다(헤더 주석 참고).
	if (TargetTags && TargetTags->HasTag(knightGameplayTags::State_Invulnerable))
	{
		return;
	}

	knightDamageMath::FInputs In;
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.AttackPower, EvaluateParams, In.AttackPower);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.StaggerPower, EvaluateParams, In.StaggerPower);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.Defense, EvaluateParams, In.Defense);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.GuardEfficiency, EvaluateParams, In.GuardEfficiency);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.DamageTakenMultiplier, EvaluateParams, In.DamageTakenMultiplier);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.PoiseDamageTakenMultiplier, EvaluateParams, In.PoiseDamageTakenMultiplier);
	float CriticalChance = 0.f;
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.CriticalChance, EvaluateParams, CriticalChance);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(Defs.CriticalDamageMultiplier, EvaluateParams, In.CriticalDamageMultiplier);

	In.BaseDamage = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage, false, 0.f);
	// Boss attacks also use authored fixed damage (some bosses have AttackPower == 0).
	// Scale this term only: captured AttackPower was already scaled once at boss initialization.
	const UAbilitySystemComponent* const SourceASC = ExecutionParams.GetSourceAbilitySystemComponent();
	if (const auto* Boss = Cast<AknightMonsterCharacterBase>(SourceASC ? SourceASC->GetAvatarActor_Direct() : nullptr))
	{
		In.BaseDamage *= Boss->GetQuestDifficultyMultiplier();
	}
	In.MotionValue = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_MotionValue, false, 0.f);
	In.BasePoiseDamage = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_PoiseDamage, false, 0.f);

	const UAbilitySystemComponent* const TargetASC = ExecutionParams.GetTargetAbilitySystemComponent();
	const AActor* const TargetActor = TargetASC ? TargetASC->GetAvatarActor_Direct() : nullptr;
	const AActor* const AttackerActor = Context.GetInstigator();

	const FHitResult* const Hit = Context.GetHitResult();
	if (Hit)
	{
		if (TargetActor && TargetActor->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
		{
			AActor* const MutableTarget = const_cast<AActor*>(TargetActor);
			const FGameplayTag HitPart = ICombatInterface::Execute_ResolveHitPartBP(MutableTarget, *Hit);
			In.PartMultiplier = ICombatInterface::Execute_GetPartDamageMultiplierBP(MutableTarget, HitPart);
			// 몬스터는 부위마다 그로기 배율도 따로 있다(잔열 앞다리처럼 그로기를 쌓기 좋은 부위).
			if (const auto* const Monster = Cast<AknightMonsterCharacterBase>(TargetActor))
			{
				if (const UknightMonsterPartComponent* const Parts = Monster->GetPartComponent())
				{
					In.PartPoiseMultiplier = Parts->GetPoiseMultiplier(HitPart);
				}
			}
		}
	}

	// 근접 타격은 ApplyMeleeHit이 치명타를 먼저 굴려 넘긴다(HUD 데미지 계기가 결과를 알아야 해서). 없으면 여기서 굴린다.
	const float CallerCritical = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Critical, false, -1.f);
	In.bCritical = CallerCritical >= 0.f ? CallerCritical > 0.f : (CriticalChance > 0.f && FMath::FRand() < CriticalChance);
	// 가드 불가 상태의 공격자(흑관 분노 등)는 가드로 줄지 않는다. ApplyMeleeHit도 같은 태그로 가드 이펙트를 건너뛴다.
	const FGameplayTagContainer* const SourceTags = EvaluateParams.SourceTags;
	const bool bUnguardable = SourceTags && SourceTags->HasTag(knightGameplayTags::State_Unguardable);
	In.bGuarded = !bUnguardable && TargetTags && TargetTags->HasTag(knightGameplayTags::State_Guarding) && IsAttackerInGuardArc(TargetActor, AttackerActor, Hit);
	In.GuardDamageMultiplier = GuardDamageMultiplier;
	In.GuardPoiseDamageMultiplier = GuardPoiseDamageMultiplier;
	In.GuardBlockedDamageToPoise = GuardBlockedDamageToPoise;

	const knightDamageMath::FResult Out = knightDamageMath::Compute(In);

	// 끝의 [ ]는 피해를 낸 어빌리티. 밸런스 측정 때 공격별로 나누려고 붙였다(모션값이 같은 공격끼리도 구분).
	UE_LOG(LogknightCombat, Verbose, TEXT("Damage %s -> %s: raw %.1f part x%.2f crit x%.2f def x%.2f guard x%.2f (eff %.2f) taken x%.2f = %.1f, poise %.1f x stagger %.2f x guard %.2f x taken %.2f = %.1f [%s]"),
		*GetNameSafe(AttackerActor), *GetNameSafe(TargetActor), Out.RawDamage, In.PartMultiplier, Out.CriticalMultiplier,
		Out.DefenseMultiplier, Out.GuardMultiplier, In.GuardEfficiency, In.DamageTakenMultiplier, Out.Damage,
		In.BasePoiseDamage, In.StaggerPower, Out.GuardPoiseMultiplier, In.PoiseDamageTakenMultiplier, Out.PoiseDamage,
		*GetNameSafe(Context.GetAbility()));

	if (Out.Damage > 0.f)
	{
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(UknightCoreAttributeSet::GetDamageAttribute(), EGameplayModOp::AddBase, Out.Damage));
	}
	if (Out.PoiseDamage > 0.f)
	{
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(UknightCoreAttributeSet::GetPoiseDamageAttribute(), EGameplayModOp::AddBase, Out.PoiseDamage));
	}
}

bool UknightDamageExecution::IsAttackerInGuardArc(const AActor* Target, const AActor* Attacker, const FHitResult* Hit) const
{
	if (!Target || !Attacker || GuardArcDegrees <= 0.f)
	{
		return false;
	}
	// 공격이 들어온 지점 (2026-10-12). 대형 몬스터의 큰 궤적(휘두르기 등)으로 타격 시작점이 몸 옆으로 돌아오더라도,
	// 공격자 본체를 바라보고 있거나 타격 지점을 바라보고 있으면 가드/패링 정면 범위 안으로 인정한다.
	const FVector TargetLocation = Target->GetActorLocation();
	const FVector TargetForward = Target->GetActorForwardVector();
	if (knightDamageMath::IsInGuardArc(TargetLocation, TargetForward, Attacker->GetActorLocation(), GuardArcDegrees))
	{
		return true;
	}
	const FVector AttackOrigin = Hit && !Hit->TraceStart.IsZero() ? FVector(Hit->TraceStart) : Attacker->GetActorLocation();
	return knightDamageMath::IsInGuardArc(TargetLocation, TargetForward, AttackOrigin, GuardArcDegrees);
}
