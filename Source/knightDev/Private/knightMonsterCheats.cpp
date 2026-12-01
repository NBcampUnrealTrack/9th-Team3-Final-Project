// 몬스터 테스트용 콘솔 명령 (개발 빌드 전용).
//
// 모든 명령은 실제 이벤트와 같은 코드 경로를 거치므로 게임플레이를 우회하지 않고 그대로 테스트한다.
// 타격은 스윕 히트 결과로 UknightCombatLibrary::ApplyMeleeHit를 거치고, 처치와 Poise 붕괴는
// Damage·PoiseDamage 메타 속성을, 분노와 탈진은 Rage와 Stamina가 한계에 도달하는 경로를
// 그대로 탄다.
//
// 타깃은 플레이어의 락온 타깃이고, 없으면 플레이어에게 가장 가까운 살아 있는 몬스터다.
//
//   knight.Monster.Hit [Damage=50] [Part] [Poise=10]  무기와 같은 방식의 타격 1회, 부위를 지정해 노릴 수 있다
//   knight.Monster.BreakPart <Part>                   일반 파괴 흐름으로 부위를 파괴한다
//   knight.Monster.SetHealth <Percent>                0-100 (또는 0-1). 낮출 때는 Damage, 올릴 때는 Healing을 거친다
//   knight.Monster.Kill [all]                         남은 Health만큼 피해를 넣는다
//   knight.Monster.Enrage / Exhaust / PoiseBreak      Rage를 채우고, Stamina를 비우고, Poise를 비운다
//   knight.Monster.Parried                            플레이어가 퍼펙트 가드에 성공한 것처럼 Event.Parried를 보낸다
//   knight.Monster.FreezeAI [0|1]                     모든 몬스터의 StateTree를 멈추거나 재개한다. 인자가 없으면 토글한다
//   knight.Monster.Status [all]                       속성, 상태 태그, 타깃, 부위를 로그로 출력한다
//   knight.Monster.Attack <Name>                      공격을 바로 쓴다(쿨다운 무시). 공중 공격이면 이륙, 지상 공격이면 착지한 뒤 쓴다.
//                                                     이름은 어빌리티 이름이나 끝 구간(Tornado, SonicBreath). 틀리면 공격 목록을 출력한다
//   knight.Player.Invulnerable [0|1]                  플레이어에 State.Invulnerable을 건다. 인자가 없으면 토글한다
//   knight.Player.Parrying [0|1]                      패링 판정 구간을 계속 켜 둔다(패링 연출 확인용). 인자가 없으면 토글한다
//   knight.Monster.Spawn <Name|/Game/Path> [Distance] 플레이어 앞 지면에 몬스터를 스폰한다 (Janyeol 또는 BP_Janyeol)
//   knight.Monster.Revive [all]                       죽은 몬스터를 지우고 그 자리에 같은 몬스터를 새로 스폰한다
//
// 스폰·부활한 몬스터는 레이드의 배치 몬스터 바인딩(클리어 판정)에 들어가지 않는다. 테스트 전용이다.
//
// 부위 인자는 전체 태그(Monster.Part.Test.Head)나 마지막 구간(Head)과 대소문자 구분 없이 비교한다.

#include "Components/SkeletalMeshComponent.h"
#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Blueprint.h"
#include "Misc/PackageName.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightMonsterAttributeSet.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "BrainComponent.h"
#include "Combat/knightCombatLibrary.h"
#include "Combat/knightTargetLockComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/CombatInterface.h"
#include "Interfaces/TargetableInterface.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "TimerManager.h"
#include "Monster/knightMonsterPartComponent.h"
#include "Monster/knightMonsterTargetingComponent.h"
#include "System/knightGameplayTags.h"
#include "knightDev.h"

namespace knightMonsterCheats
{
	// 근접 트레이스 기본값과 맞춰 치트 타격이 검과 같은 바디에 맞도록 한다.
	constexpr float HitSweepRadius = 30.f;
	constexpr float HitApproachDistance = 300.f;
	constexpr float HitFollowThroughDistance = 100.f;

	static APawn* GetPlayerPawn(UWorld* World)
	{
		const APlayerController* const PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? PC->GetPawn() : nullptr;
	}

	static bool IsAlive(const AknightMonsterCharacterBase* Monster)
	{
		return IsValid(Monster) && !Monster->IsDead();
	}

	/** 락온 타깃, 없으면 플레이어에게 가장 가까운 살아 있는 몬스터 (플레이어가 없으면 살아 있는 아무 몬스터). */
	static AknightMonsterCharacterBase* FindTargetMonster(UWorld* World)
	{
		APawn* const Player = GetPlayerPawn(World);
		if (const UknightTargetLockComponent* const Lock = Player ? Player->FindComponentByClass<UknightTargetLockComponent>() : nullptr)
		{
			AknightMonsterCharacterBase* const Locked = Cast<AknightMonsterCharacterBase>(Lock->GetLockedTarget());
			if (IsAlive(Locked))
			{
				return Locked;
			}
		}

		AknightMonsterCharacterBase* Best = nullptr;
		double BestDistanceSq = TNumericLimits<double>::Max();
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			if (!IsAlive(*It))
			{
				continue;
			}
			const double DistanceSq = Player ? FVector::DistSquared(Player->GetActorLocation(), It->GetActorLocation()) : 0.0;
			if (DistanceSq < BestDistanceSq)
			{
				BestDistanceSq = DistanceSq;
				Best = *It;
			}
		}
		if (!Best)
		{
			UE_LOG(LogknightDev, Warning, TEXT("No living monster in this world."));
		}
		return Best;
	}

	/** 타깃 하나, 또는 첫 인자가 "all"이면 살아 있는 모든 몬스터. */
	static void GatherTargets(UWorld* World, const TArray<FString>& Args, TArray<AknightMonsterCharacterBase*>& OutMonsters)
	{
		if (Args.IsValidIndex(0) && Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase))
		{
			for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
			{
				if (IsAlive(*It))
				{
					OutMonsters.Add(*It);
				}
			}
			return;
		}
		if (AknightMonsterCharacterBase* const Monster = FindTargetMonster(World))
		{
			OutMonsters.Add(Monster);
		}
	}

	static FGameplayTag FindPartTag(const AknightMonsterCharacterBase* Monster, const FString& Name)
	{
		const UknightMonsterPartComponent* const Parts = Monster ? Monster->GetPartComponent() : nullptr;
		if (!Parts || Name.IsEmpty())
		{
			return FGameplayTag();
		}
		for (const FknightMonsterPartState& State : Parts->GetPartStates())
		{
			const FString TagName = State.PartTag.ToString();
			if (TagName.Equals(Name, ESearchCase::IgnoreCase) || TagName.EndsWith(TEXT(".") + Name, ESearchCase::IgnoreCase))
			{
				return State.PartTag;
			}
		}
		FString Known;
		for (const FknightMonsterPartState& State : Parts->GetPartStates())
		{
			Known += TEXT(" ") + State.PartTag.ToString();
		}
		UE_LOG(LogknightDev, Warning, TEXT("%s has no part '%s'. Parts:%s"), *GetNameSafe(Monster), *Name, Known.IsEmpty() ? TEXT(" (none)") : *Known);
		return FGameplayTag();
	}

	/**
	 * 속성 하나에 SetByCaller 값을 더하는 즉시 효과로, 속성마다 한 번만 만든다. 메타 속성(Damage,
	 * PoiseDamage, Healing)이나 Rage/Stamina를 이렇게 바꿔야 PostGameplayEffectExecute가 실행되고,
	 * 사망·Poise 붕괴·분노·탈진은 거기서 감지된다. 값을 직접 설정하면 이 과정을 건너뛴다.
	 */
	static const FName AmountName(TEXT("KnightDevAmount"));

	static const UGameplayEffect* GetAttributeDeltaEffect(const FGameplayAttribute& Attribute)
	{
		// static 스마트 포인터로 들고 있으면 종료 시 UObject 정리 이후에 해제되므로 대신 루트에 등록한다.
		static TMap<FString, UGameplayEffect*> Effects;
		const FString Key = Attribute.GetName();
		if (UGameplayEffect* const* const Existing = Effects.Find(Key))
		{
			return *Existing;
		}
		UGameplayEffect* const Effect = NewObject<UGameplayEffect>(GetTransientPackage(), *FString::Printf(TEXT("GE_KnightDev_%s"), *Key));
		Effect->AddToRoot();
		Effect->DurationPolicy = EGameplayEffectDurationType::Instant;

		FSetByCallerFloat SetByCaller;
		SetByCaller.DataName = AmountName;
		FGameplayModifierInfo Modifier;
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Effect->Modifiers.Add(Modifier);

		Effects.Add(Key, Effect);
		return Effect;
	}

	static void ApplyAttributeDelta(UAbilitySystemComponent* ASC, const FGameplayAttribute& Attribute, float Amount, AActor* Instigator)
	{
		if (!ASC || Amount == 0.f)
		{
			return;
		}
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		if (Instigator)
		{
			Context.AddInstigator(Instigator, Instigator);
		}
		FGameplayEffectSpec Spec(GetAttributeDeltaEffect(Attribute), Context, 1.f);
		Spec.SetSetByCallerMagnitude(AmountName, Amount);
		ASC->ApplyGameplayEffectSpecToSelf(Spec);
	}

	static float GetAttribute(const UAbilitySystemComponent* ASC, const FGameplayAttribute& Attribute)
	{
		bool bFound = false;
		return ASC ? ASC->GetGameplayAttributeValue(Attribute, bFound) : 0.f;
	}

	static void LogHealth(const AknightMonsterCharacterBase* Monster, const TCHAR* Label)
	{
		const UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
		UE_LOG(LogknightDev, Display, TEXT("%s %s: Health %.1f / %.1f  Poise %.1f  Dead %d"), Label, *Monster->GetName(),
			GetAttribute(ASC, UknightCoreAttributeSet::GetHealthAttribute()), GetAttribute(ASC, UknightCoreAttributeSet::GetMaxHealthAttribute()),
			GetAttribute(ASC, UknightCoreAttributeSet::GetPoiseAttribute()), Monster->IsDead() ? 1 : 0);
	}

	// knight.Monster.Hit

	/** 검이 노릴 지점. 부위, 없으면 기본 락온 지점, 그것도 없으면 액터 원점. */
	static FVector GetAimPoint(AknightMonsterCharacterBase* Monster, const FGameplayTag& PartTag)
	{
		FVector Aim = Monster->GetActorLocation();
		if (PartTag.IsValid() && Monster->GetPartComponent()->GetPartLocation(PartTag, Aim))
		{
			return Aim;
		}
		const TArray<FknightTargetPoint> Points = ITargetableInterface::Execute_QueryTargetPoints(Monster);
		return Points.Num() > 0 && Points[0].Component ? Points[0].GetLocation() : Aim;
	}

	static void HitCommand(const TArray<FString>& Args, UWorld* World)
	{
		APawn* const Attacker = GetPlayerPawn(World);
		const UAbilitySystemComponent* const AttackerASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Attacker);
		if (!AttackerASC || !AttackerASC->GetSet<UknightCoreAttributeSet>())
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Hit: the player pawn needs an ability system with knightCoreAttributeSet (damage reads both sides)."));
			return;
		}
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		if (!Monster)
		{
			return;
		}

		const float Damage = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 50.f;
		const FGameplayTag AimPart = Args.IsValidIndex(1) ? FindPartTag(Monster, Args[1]) : FGameplayTag();
		if (Args.IsValidIndex(1) && !AimPart.IsValid())
		{
			return;
		}
		const float Poise = Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 10.f;

		// 무기와 같은 오브젝트 타입으로 플레이어 쪽에서 조준 지점을 향해 스윕한다.
		const FVector Aim = GetAimPoint(Monster, AimPart);
		const FVector Direction = (Aim - Attacker->GetActorLocation()).GetSafeNormal(UE_SMALL_NUMBER, Monster->GetActorForwardVector() * -1.f);
		const FVector Start = Aim - Direction * HitApproachDistance;
		const FVector End = Aim + Direction * HitFollowThroughDistance;

		FCollisionObjectQueryParams ObjectParams;
		ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
		ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
		ObjectParams.AddObjectTypesToQuery(ECC_Destructible);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(knightDevMonsterHit), false, Attacker);

		TArray<FHitResult> SweepHits;
		World->SweepMultiByObjectType(SweepHits, Start, End, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(HitSweepRadius), QueryParams);
		// 스윕이 지정한 부위에 닿았다면 그 부위를 우선해, 겹친 부위도 하나씩 테스트할 수 있다.
		// 그렇지 않으면 무기 트레이스와 같은 방식으로 액터별 히트를 고른다.
		const FHitResult* Hit = AimPart.IsValid()
			? SweepHits.FindByPredicate([Monster, &AimPart](const FHitResult& Candidate)
				{ return Candidate.GetActor() == Monster && ICombatInterface::Execute_ResolveHitPartBP(Monster, Candidate) == AimPart; })
			: nullptr;
		TArray<FHitResult> Hits;
		if (!Hit)
		{
			UknightCombatLibrary::SelectBestHitPerActor(SweepHits, Hits);
			Hit = Hits.FindByPredicate([Monster](const FHitResult& Candidate) { return Candidate.GetActor() == Monster; });
		}

#if ENABLE_DRAW_DEBUG
		DrawDebugLine(World, Start, End, Hit ? FColor::Red : FColor::White, false, 2.f, 0, 2.f);
		if (Hit)
		{
			DrawDebugSphere(World, Hit->ImpactPoint, HitSweepRadius, 12, FColor::Red, false, 2.f);
		}
#endif
		if (!Hit)
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Hit: the sweep did not reach %s (no query-enabled Pawn/PhysicsBody collision there?)."), *Monster->GetName());
			return;
		}

		const FGameplayTag HitPart = ICombatInterface::Execute_ResolveHitPartBP(Monster, *Hit);
		FknightMeleeHitParams Params;
		Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
		Params.BaseDamage = Damage;
		Params.MotionValue = 0.f;
		Params.PoiseDamage = Poise;

		LogHealth(Monster, TEXT("before"));
		const EknightHitOutcome Outcome = UknightCombatLibrary::ApplyMeleeHit(Attacker, *Hit, Params);
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Hit %.1f -> %s: outcome %s, component %s, bone %s, part %s (aimed at %s)"),
			Damage, *Monster->GetName(), *UEnum::GetValueAsString(Outcome), *GetNameSafe(Hit->GetComponent()), *Hit->BoneName.ToString(),
			HitPart.IsValid() ? *HitPart.ToString() : TEXT("NONE"), AimPart.IsValid() ? *AimPart.ToString() : TEXT("default point"));
		LogHealth(Monster, TEXT("after "));
	}

	// knight.Monster.BreakPart <Part>

	static void BreakPartCommand(const TArray<FString>& Args, UWorld* World)
	{
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		if (!Monster || !Args.IsValidIndex(0))
		{
			if (Monster)
			{
				UE_LOG(LogknightDev, Warning, TEXT("Usage: knight.Monster.BreakPart <Part>"));
			}
			return;
		}
		const FGameplayTag PartTag = FindPartTag(Monster, Args[0]);
		UknightMonsterPartComponent* const Parts = Monster->GetPartComponent();
		if (!PartTag.IsValid())
		{
			return;
		}
		if (Parts->IsPartBroken(PartTag))
		{
			UE_LOG(LogknightDev, Display, TEXT("%s: %s is already broken."), *Monster->GetName(), *PartTag.ToString());
			return;
		}
		// 어떤 파괴 임계값도 넘는 부위 피해를 넣는다. 파괴할 수 없는 부위는 누적만 된다.
		Parts->ApplyPartDamage(PartTag, 1.e9f, GetPlayerPawn(World));
		UE_LOG(LogknightDev, Display, TEXT("%s: %s %s."), *Monster->GetName(), *PartTag.ToString(),
			Parts->IsPartBroken(PartTag) ? TEXT("broken") : TEXT("is not breakable"));
	}

	// knight.Monster.SetHealth <Percent>

	static void SetHealthCommand(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsValidIndex(0))
		{
			UE_LOG(LogknightDev, Warning, TEXT("Usage: knight.Monster.SetHealth <Percent 0-100>"));
			return;
		}
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!ASC)
		{
			return;
		}
		float Fraction = FCString::Atof(*Args[0]);
		Fraction = FMath::Clamp(Fraction > 1.f ? Fraction / 100.f : Fraction, 0.f, 1.f);
		const float Health = GetAttribute(ASC, UknightCoreAttributeSet::GetHealthAttribute());
		const float Desired = GetAttribute(ASC, UknightCoreAttributeSet::GetMaxHealthAttribute()) * Fraction;

		LogHealth(Monster, TEXT("before"));
		if (Desired < Health)
		{
			ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetDamageAttribute(), Health - Desired, GetPlayerPawn(World));
		}
		else
		{
			ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetHealingAttribute(), Desired - Health, GetPlayerPawn(World));
		}
		LogHealth(Monster, TEXT("after "));
	}

	// knight.Monster.Kill [all]

	static void KillCommand(const TArray<FString>& Args, UWorld* World)
	{
		TArray<AknightMonsterCharacterBase*> Monsters;
		GatherTargets(World, Args, Monsters);
		for (AknightMonsterCharacterBase* const Monster : Monsters)
		{
			UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
			ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetDamageAttribute(),
				GetAttribute(ASC, UknightCoreAttributeSet::GetHealthAttribute()) + 1.f, GetPlayerPawn(World));
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Kill: %s dead %d"), *Monster->GetName(), Monster->IsDead() ? 1 : 0);
		}
	}

	// knight.Monster.FinalUltimate

	/** 보스 에셋에 아직 등록하지 않은 최후 궁극기를 종류 이름으로 고른다. */
	static TSubclassOf<UGameplayAbility> FindFinalUltimateClass(const AknightMonsterCharacterBase& Monster)
	{
		const FString Name = Monster.GetClass()->GetName();
		if (Name.Contains(TEXT("Janyeol"))) return UknightGameplayAbility_JanyeolCoreOverload::StaticClass();
		if (Name.Contains(TEXT("Janhyang"))) return UknightGameplayAbility_JanhyangResonance::StaticClass();
		if (Name.Contains(TEXT("Heukgwan"))) return UknightGameplayAbility_HeukgwanCrystalCollapse::StaticClass();
		return nullptr;
	}

	static void FinalUltimateCommand(const TArray<FString>& Args, UWorld* World)
{
	TArray<AknightMonsterCharacterBase*> Monsters;
	const bool bNamed = Args.IsValidIndex(0) && !Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase);
	if (bNamed)
	{
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			if (IsAlive(*It) && It->GetName().Equals(Args[0], ESearchCase::IgnoreCase))
			{
				Monsters.Add(*It);
			}
		}
	}
	else
	{
		GatherTargets(World, Args, Monsters);
	}

	if (Monsters.IsEmpty())
	{
		UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimate: no live target%s"),
			bNamed ? *FString::Printf(TEXT(" named %s"), *Args[0]) : TEXT(""));
		return;
	}

	for (AknightMonsterCharacterBase* const Monster : Monsters)
	{
		UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
		if (!ASC || !Monster->HasAuthority() || !Monster->IsTargetable())
		{
			continue;
		}

		const EknightFinalUltimatePhase Before = Monster->GetFinalUltimatePhase();
		if (Before != EknightFinalUltimatePhase::Disabled)
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimate: %s is already %s"),
				*Monster->GetName(), *UEnum::GetValueAsString(Before));
			continue;
		}

		const TSubclassOf<UGameplayAbility> Class = FindFinalUltimateClass(*Monster);
		if (!Class)
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimate: %s has no final ultimate"),
				*Monster->GetName());
			continue;
		}

		if (!ASC->FindAbilitySpecFromClass(Class))
		{
			ASC->GiveAbility(FGameplayAbilitySpec(Class, 1));
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FinalUltimate: gave %s to %s"),
				*Class->GetName(), *Monster->GetName());
		}

		// Apply lethal damage once. The raid and its camera handle the ultimate intro.
		ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetDamageAttribute(),
			GetAttribute(ASC, UknightCoreAttributeSet::GetHealthAttribute()) + 1.f, GetPlayerPawn(World));

		const EknightFinalUltimatePhase After = Monster->GetFinalUltimatePhase();
		if (After == EknightFinalUltimatePhase::Disabled)
		{
			UE_LOG(LogknightDev, Warning,
				TEXT("knight.Monster.FinalUltimate: %s did not enter the final ultimate (requires an active Hard quest boss)."),
				*Monster->GetName());
		}
		else
		{
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FinalUltimate: %s %s"),
				*Monster->GetName(), *UEnum::GetValueAsString(After));
		}
	}
}

	// knight.Monster.FinalUltimatePreview: 어려움 퀘스트 없이 최후 궁극기를 바로 시작해 연출을 본다(개발용).
	// 몬스터의 미리보기 진입점(ArmFinalUltimateForPreview → 체력 0 → StartFinalUltimatePreview)을 쓴다.
	// 발동 카메라·정산은 어려움 퀘스트 흐름이 아니라 빠질 수 있다. 궁극기 패턴(고리·바닥 불·예고 등) 확인용.
	static void FinalUltimatePreviewCommand(const TArray<FString>& Args, UWorld* World)
	{
		TArray<AknightMonsterCharacterBase*> Monsters;
		GatherTargets(World, Args, Monsters);
		if (Monsters.IsEmpty())
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimatePreview: no live target"));
			return;
		}
		for (AknightMonsterCharacterBase* const Monster : Monsters)
		{
			UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
			const TSubclassOf<UGameplayAbility> Class = ASC ? FindFinalUltimateClass(*Monster) : nullptr;
			if (!Class || !Monster->HasAuthority())
			{
				UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimatePreview: %s has no final ultimate"), *Monster->GetName());
				continue;
			}
			if (!ASC->FindAbilitySpecFromClass(Class))
			{
				ASC->GiveAbility(FGameplayAbilitySpec(Class, 1));
			}
			if (!Monster->ArmFinalUltimateForPreview())
			{
				UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.FinalUltimatePreview: %s is already %s"),
					*Monster->GetName(), *UEnum::GetValueAsString(Monster->GetFinalUltimatePhase()));
				continue;
			}
			// 체력 0 → 준비(Preparing), 그다음 바로 궁극기 시작(Active).
			ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetDamageAttribute(),
				GetAttribute(ASC, UknightCoreAttributeSet::GetHealthAttribute()) + 1.f, GetPlayerPawn(World));
			const bool bStarted = Monster->StartFinalUltimatePreview();
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FinalUltimatePreview: %s started=%d phase=%s"), *Monster->GetName(),
				bStarted ? 1 : 0, *UEnum::GetValueAsString(Monster->GetFinalUltimatePhase()));
		}
	}

	// knight.Monster.FinalUltimateStab: 잔열 노심 폭주에 '가슴에 강한 공격(약공격 4타)이 맞음'을 흉내 낸다(개발용).
	// 실제 타격과 같은 판정(HandleBlockedHit)을 타서 레이드(stateult 01)면 찌르기 컷·처형 요청, 미리보기면 바로 적용된다.
	// 단계(노심 노출)·거리(CoreReach) 조건은 그대로라 플레이어가 잔열 가까이 있어야 한다. 1·2회차는 밀어내기, 3회차는 처형 시작.
	// 처형이 시작된 뒤 한 번 더 부르면 식음 연출만 미리 본다. 처형 끝내기(CompleteFinalExecution)는 게임 모드만 부를 수 있어서,
	// 능력이 처형 끝(Finished) 알림을 받은 것처럼 식음 연출 함수를 직접 부른다. 보스는 죽지 않고 처형 중 상태로 남는다.
	static void FinalUltimateStabCommand(const TArray<FString>& Args, UWorld* World)
	{
		APawn* const Player = Cast<APawn>(GetPlayerPawn(World));
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			const bool bExecuting = It->GetFinalUltimatePhase() == EknightFinalUltimatePhase::Executing;
			UAbilitySystemComponent* const ASC = It->GetAbilitySystemComponent();
			if (!ASC)
			{
				continue;
			}
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				for (UGameplayAbility* const Instance : Spec.GetAbilityInstances())
				{
					if (UknightGameplayAbility_JanyeolCoreOverload* const Core = Cast<UknightGameplayAbility_JanyeolCoreOverload>(Instance))
					{
						UFunction* const CoolPreview = bExecuting ? Core->FindFunction(TEXT("HandleFinalUltimateChanged")) : nullptr;
						if (CoolPreview)
						{
							struct FParams
							{
								AknightMonsterCharacterBase* Monster;
								EknightFinalUltimatePhase Phase;
								int32 Round;
							} Params{ *It, EknightFinalUltimatePhase::Finished, Core->RoundCount };
							Core->ProcessEvent(CoolPreview, &Params);
							UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FinalUltimateStab: %s cooling preview"), *It->GetName());
						}
						else if (Core->IsActive() && Player)
						{
							// 가슴(몸통)에 약공격 4타가 맞은 것처럼 노심 타격 판정에 넘긴다. 레이드면 찌르기 컷·처형 요청, 미리보기면 바로 적용.
							const UClass* const Strong = LoadClass<UGameplayAbility>(nullptr, TEXT("/Game/Knight/Abilities/GA_Knight_Attack_4.GA_Knight_Attack_4_C"));
							USkeletalMeshComponent* const Mesh = It->GetMesh();
							const FVector At = Mesh->GetSocketLocation(TEXT("chest"));
							FHitResult Hit(*It, Mesh, At, (Player->GetActorLocation() - At).GetSafeNormal());
							Hit.ImpactPoint = At;
							Hit.BoneName = TEXT("chest");
							const int32 Before = Core->Round;
							Core->HandleBlockedHit(Player, Hit, Strong ? Strong->GetDefaultObject<UGameplayAbility>() : nullptr);
							UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FinalUltimateStab: %s round %d strong chest hit sent"), *It->GetName(), Before);
						}
					}
				}
			}
		}
	}

	// knight.Monster.Enrage / Exhaust / PoiseBreak

	static void EnrageCommand(const TArray<FString>& Args, UWorld* World)
	{
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!ASC)
		{
			return;
		}
		const UknightMonsterDefinition* const Definition = Monster->GetMonsterDefinition();
		if (!Definition || !Definition->EnrageEffect)
		{
			UE_LOG(LogknightDev, Warning, TEXT("%s has no EnrageEffect; Rage fills but nothing applies State.Monster.Enraged."), *Monster->GetName());
		}
		ApplyAttributeDelta(ASC, UknightMonsterAttributeSet::GetRageAttribute(), GetAttribute(ASC, UknightMonsterAttributeSet::GetMaxRageAttribute()), GetPlayerPawn(World));
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Enrage: %s enraged %d"), *Monster->GetName(),
			ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Enraged) ? 1 : 0);
	}

	static void ExhaustCommand(const TArray<FString>& Args, UWorld* World)
	{
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!ASC)
		{
			return;
		}
		const UknightMonsterDefinition* const Definition = Monster->GetMonsterDefinition();
		if (!Definition || !Definition->ExhaustEffect)
		{
			UE_LOG(LogknightDev, Warning, TEXT("%s has no ExhaustEffect; Stamina empties but nothing applies State.Monster.Exhausted."), *Monster->GetName());
		}
		ApplyAttributeDelta(ASC, UknightMonsterAttributeSet::GetStaminaAttribute(), -GetAttribute(ASC, UknightMonsterAttributeSet::GetStaminaAttribute()) - 1.f, GetPlayerPawn(World));
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Exhaust: %s exhausted %d"), *Monster->GetName(),
			ASC->HasMatchingGameplayTag(knightGameplayTags::State_Monster_Exhausted) ? 1 : 0);
	}

	static void PoiseBreakCommand(const TArray<FString>& Args, UWorld* World)
	{
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!ASC)
		{
			return;
		}
		ApplyAttributeDelta(ASC, UknightCoreAttributeSet::GetPoiseDamageAttribute(), GetAttribute(ASC, UknightCoreAttributeSet::GetPoiseAttribute()) + 1.f, GetPlayerPawn(World));
		LogHealth(Monster, TEXT("knight.Monster.PoiseBreak"));
	}

	// knight.Monster.Parried
	static void ParriedCommand(const TArray<FString>& Args, UWorld* World)
	{
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		if (!ASC)
		{
			return;
		}
		FGameplayEventData Payload;
		Payload.EventTag = knightGameplayTags::Event_Parried;
		Payload.Instigator = GetPlayerPawn(World);
		Payload.Target = Monster;
		ASC->HandleGameplayEvent(Payload.EventTag, &Payload);
		LogHealth(Monster, TEXT("knight.Monster.Parried"));
	}

	// knight.Monster.FreezeAI [0|1]

	static void FreezeAICommand(const TArray<FString>& Args, UWorld* World)
	{
		static bool bFrozen = false;
		bFrozen = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) != 0 : !bFrozen;
		int32 Count = 0;
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			AAIController* const Controller = Cast<AAIController>(It->GetController());
			UBrainComponent* const Brain = Controller ? Controller->GetBrainComponent() : nullptr;
			if (!Brain || It->IsDead())
			{
				continue;
			}
			if (bFrozen)
			{
				Controller->StopMovement();
				Brain->PauseLogic(TEXT("knight.Monster.FreezeAI"));
			}
			else
			{
				Brain->ResumeLogic(TEXT("knight.Monster.FreezeAI"));
			}
			++Count;
		}
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.FreezeAI: %s %d monster(s)."), bFrozen ? TEXT("froze") : TEXT("resumed"), Count);
	}

	// knight.Monster.Status [all]

	static void StatusCommand(const TArray<FString>& Args, UWorld* World)
	{
		TArray<AknightMonsterCharacterBase*> Monsters;
		GatherTargets(World, Args, Monsters);
		for (const AknightMonsterCharacterBase* const Monster : Monsters)
		{
			const UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
			LogHealth(Monster, TEXT("status"));
			UE_LOG(LogknightDev, Display, TEXT("  Rage %.1f / %.1f  Stamina %.1f / %.1f  Target %s"),
				GetAttribute(ASC, UknightMonsterAttributeSet::GetRageAttribute()), GetAttribute(ASC, UknightMonsterAttributeSet::GetMaxRageAttribute()),
				GetAttribute(ASC, UknightMonsterAttributeSet::GetStaminaAttribute()), GetAttribute(ASC, UknightMonsterAttributeSet::GetMaxStaminaAttribute()),
				*GetNameSafe(Monster->GetTargetingComponent()->GetCurrentTarget()));

			FGameplayTagContainer Tags;
			ASC->GetOwnedGameplayTags(Tags);
			UE_LOG(LogknightDev, Display, TEXT("  Tags %s"), *Tags.ToStringSimple());

			for (const FknightMonsterPartState& Part : Monster->GetPartComponent()->GetPartStates())
			{
				const UknightMonsterPartComponent* const PartComponent = Monster->GetPartComponent();
				UE_LOG(LogknightDev, Display, TEXT("  Part %s  damage %.1f  ratio %.2f  %s  multiplier %.2f"), *Part.PartTag.ToString(),
					Part.DamageTaken, PartComponent->GetPartHealthRatio(Part.PartTag),
					*UEnum::GetDisplayValueAsText(PartComponent->GetPartCondition(Part.PartTag)).ToString(),
					PartComponent->GetDamageMultiplier(Part.PartTag));
			}
		}
	}

	// knight.Player.Invulnerable [0|1]

	static void PlayerInvulnerableCommand(const TArray<FString>& Args, UWorld* World)
	{
		UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPlayerPawn(World));
		if (!ASC)
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Player.Invulnerable: no player pawn with an ability system."));
			return;
		}
		const FGameplayTag Tag = knightGameplayTags::State_Invulnerable;
		const bool bHas = ASC->GetTagCount(Tag) > 0;
		const bool bWant = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) != 0 : !bHas;
		// 루즈 태그는 카운트가 쌓이므로 정확히 1 또는 0으로 설정해 명령을 반복해도 중첩되지 않게 한다.
		ASC->SetLooseGameplayTagCount(Tag, bWant ? 1 : 0);
		UE_LOG(LogknightDev, Display, TEXT("knight.Player.Invulnerable: %d (hits on the player now resolve as Evaded)."), bWant ? 1 : 0);
	}

	// knight.Player.Parrying [0|1]
	// 패링 판정 구간(State.Parrying + State.Guarding)을 계속 켜 둔다. 패링 연출을 몬스터 공격별로 확인할 때 쓴다. 정면에서 오는 공격만 패링된다.
	static void PlayerParryingCommand(const TArray<FString>& Args, UWorld* World)
	{
		UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPlayerPawn(World));
		if (!ASC)
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Player.Parrying: no player pawn with an ability system."));
			return;
		}
		const bool bHas = ASC->GetTagCount(knightGameplayTags::State_Parrying) > 0;
		const bool bWant = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) != 0 : !bHas;
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Parrying, bWant ? 1 : 0);
		ASC->SetLooseGameplayTagCount(knightGameplayTags::State_Guarding, bWant ? 1 : 0);
		UE_LOG(LogknightDev, Display, TEXT("knight.Player.Parrying: %d (parryable hits from the front now resolve as Parried)."), bWant ? 1 : 0);
	}

	// knight.Player.Tag <Tag> [0|1]: 플레이어에게 느슨한 태그를 붙이거나 뗀다(패링 반격 중 같은 상태를 흉내 내는 테스트용).
	static void PlayerTagCommand(const TArray<FString>& Args, UWorld* World)
	{
		UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPlayerPawn(World));
		const FGameplayTag Tag = Args.IsValidIndex(0) ? FGameplayTag::RequestGameplayTag(FName(*Args[0]), false) : FGameplayTag();
		if (!ASC || !Tag.IsValid())
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Player.Tag <Tag> [0|1]: needs a player pawn with an ability system and a registered tag."));
			return;
		}
		const bool bWant = Args.IsValidIndex(1) ? FCString::Atoi(*Args[1]) != 0 : ASC->GetTagCount(Tag) <= 0;
		ASC->SetLooseGameplayTagCount(Tag, bWant ? 1 : 0);
		UE_LOG(LogknightDev, Display, TEXT("knight.Player.Tag: %s %d."), *Tag.ToString(), bWant ? 1 : 0);
	}

	// knight.Player.Input <InputTag>: 그 입력에 묶인 어빌리티를 바로 발동한다(구르기 InputTag.Dodge 등 입력 타이밍을 스크립트로 재는 테스트용).
	static void PlayerInputCommand(const TArray<FString>& Args, UWorld* World)
	{
		UknightAbilitySystemComponent* const ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetPlayerPawn(World)));
		const FGameplayTag Tag = Args.IsValidIndex(0) ? FGameplayTag::RequestGameplayTag(FName(*Args[0]), false) : FGameplayTag();
		if (!ASC || !Tag.IsValid())
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Player.Input <InputTag>: needs a player pawn with a knight ability system and a registered tag."));
			return;
		}
		const bool bActivated = ASC->TryActivateAbilityByInputTag(Tag);
		UE_LOG(LogknightDev, Display, TEXT("knight.Player.Input: %s %s."), *Tag.ToString(), bActivated ? TEXT("activated") : TEXT("blocked"));
	}

	// knight.Monster.Spawn <Name|/Game/Path> [Distance]

	/** BP 경로, 또는 /Game 아래 몬스터 Blueprint 이름(BP_ 생략 가능, 대소문자 무시). */
	static UClass* FindMonsterClass(const FString& Name)
	{
		if (Name.StartsWith(TEXT("/")))
		{
			const FString ClassPath = Name.EndsWith(TEXT("_C")) ? Name : Name + TEXT(".") + FPackageName::GetShortName(Name) + TEXT("_C");
			UClass* const Class = LoadClass<AknightMonsterCharacterBase>(nullptr, *ClassPath);
			if (!Class)
			{
				UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Spawn: %s is not a monster Blueprint."), *Name);
			}
			return Class;
		}

		const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		FARFilter Filter;
		Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
		Filter.PackagePaths.Add(TEXT("/Game"));
		Filter.bRecursivePaths = true;
		TArray<FAssetData> Assets;
		Registry.GetAssets(Filter, Assets);

		TArray<FString> Known;
		for (const FAssetData& Asset : Assets)
		{
			const FString AssetName = Asset.AssetName.ToString();
			if (AssetName.Equals(Name, ESearchCase::IgnoreCase) || AssetName.Equals(TEXT("BP_") + Name, ESearchCase::IgnoreCase))
			{
				// 쿡 빌드에는 UBlueprint가 없으므로 생성 클래스를 경로로 로드한다.
				const FSoftClassPath ClassPath(Asset.PackageName.ToString() + TEXT(".") + AssetName + TEXT("_C"));
				UClass* const Class = ClassPath.TryLoadClass<AknightMonsterCharacterBase>();
				if (Class && !Class->HasAnyClassFlags(CLASS_Abstract))
				{
					return Class;
				}
			}
			// 안내 목록에는 몬스터 Blueprint만 넣는다(부모 클래스 태그로 판별, 로드하지 않음).
			if (Asset.GetTagValueRef<FString>(FBlueprintTags::NativeParentClassPath).Contains(TEXT("knightMonsterCharacterBase")))
			{
				Known.Add(AssetName);
			}
		}
		UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Spawn: no monster Blueprint named '%s'. Monsters: %s"), *Name,
			Known.IsEmpty() ? TEXT("(none)") : *FString::Join(Known, TEXT(" ")));
		return nullptr;
	}

	/** Location 아래(위로 넉넉히 올려서) 지면을 찾아 캡슐이 바닥에 서는 높이를 돌려준다. 못 찾으면 Location 그대로. */
	static FVector PlaceOnGround(UWorld* World, const FVector& Location, float CapsuleHalfHeight)
	{
		// 폰이 아니라 지형·정적 메시에만 맞춘다.
		const FCollisionObjectQueryParams ObjectParams(ECC_WorldStatic);
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(knightDevMonsterSpawn), false);
		FHitResult Hit;
		const FVector Start = Location + FVector(0.f, 0.f, CapsuleHalfHeight * 2.f + 500.f);
		const FVector End = Location - FVector(0.f, 0.f, 5000.f);
		if (World->LineTraceSingleByObjectType(Hit, Start, End, ObjectParams, Params))
		{
			return Hit.ImpactPoint + FVector(0.f, 0.f, CapsuleHalfHeight + 5.f);
		}
		return Location;
	}

	static AknightMonsterCharacterBase* SpawnMonster(UWorld* World, UClass* Class, const FVector& GroundLocation, const FRotator& Rotation)
	{
		const AknightMonsterCharacterBase* const Defaults = Class->GetDefaultObject<AknightMonsterCharacterBase>();
		const float HalfHeight = Defaults->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		// AutoPossessAI(PlacedInWorldOrSpawned)가 AI 컨트롤러를 붙인다.
		return World->SpawnActor<AknightMonsterCharacterBase>(Class, PlaceOnGround(World, GroundLocation, HalfHeight), Rotation, Params);
	}

	static void SpawnCommand(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsValidIndex(0))
		{
			UE_LOG(LogknightDev, Warning, TEXT("Usage: knight.Monster.Spawn <Name|/Game/Path> [Distance]"));
			return;
		}
		UClass* const Class = FindMonsterClass(Args[0]);
		const APawn* const Player = GetPlayerPawn(World);
		if (!Class || !Player)
		{
			if (Class)
			{
				UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Spawn: no player pawn to spawn in front of."));
			}
			return;
		}
		// 기본 거리: 몬스터 캡슐 반지름 두 배 + 여유. 큰 몬스터가 플레이어와 겹쳐 생기지 않게 한다.
		const float Radius = Class->GetDefaultObject<AknightMonsterCharacterBase>()->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const float Distance = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : Radius * 2.f + 600.f;
		const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector Location = Player->GetActorLocation() + Forward * Distance;
		AknightMonsterCharacterBase* const Monster = SpawnMonster(World, Class, Location, (-Forward).Rotation());
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Spawn: %s at %s (%.0f cm in front)."),
			Monster ? *Monster->GetName() : TEXT("FAILED"), Monster ? *Monster->GetActorLocation().ToCompactString() : TEXT("-"), Distance);
	}

	// knight.Monster.Revive [all]

	static void ReviveCommand(const TArray<FString>& Args, UWorld* World)
	{
		const bool bAll = Args.IsValidIndex(0) && Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase);
		const APawn* const Player = GetPlayerPawn(World);

		TArray<AknightMonsterCharacterBase*> Dead;
		for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
		{
			if (IsValid(*It) && It->IsDead())
			{
				Dead.Add(*It);
			}
		}
		if (Dead.IsEmpty())
		{
			UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Revive: no dead monster in this world."));
			return;
		}
		if (!bAll && Player)
		{
			// 기본은 플레이어에게 가장 가까운 시체 하나.
			const FVector From = Player->GetActorLocation();
			Dead.Sort([&From](const AknightMonsterCharacterBase& A, const AknightMonsterCharacterBase& B)
				{ return FVector::DistSquared(From, A.GetActorLocation()) < FVector::DistSquared(From, B.GetActorLocation()); });
			Dead.SetNum(1);
		}

		for (AknightMonsterCharacterBase* const Corpse : Dead)
		{
			// 부위 파괴·죽음 어빌리티·꺼진 감지를 하나씩 되돌리는 대신 새 몬스터로 바꾼다. 시체를 먼저 지워 스폰 위치가 막히지 않게 한다.
			UClass* const Class = Corpse->GetClass();
			const FVector Location = Corpse->GetActorLocation();
			const FRotator Rotation(0.f, Corpse->GetActorRotation().Yaw, 0.f);
			const FString OldName = Corpse->GetName();
			if (AController* const Controller = Corpse->GetController())
			{
				Controller->Destroy();
			}
			Corpse->Destroy();
			AknightMonsterCharacterBase* const Monster = SpawnMonster(World, Class, Location, Rotation);
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Revive: %s -> %s (not bound to the raid clear check)."),
				*OldName, Monster ? *Monster->GetName() : TEXT("FAILED"));
		}
	}

	// knight.Monster.Attack <Name>

	/** 어빌리티 클래스 이름(GA_Janhyang_Tornado). 블루프린트 클래스의 _C는 뗀다. */
	static FString GetAbilityName(const FGameplayAbilitySpec& Spec)
	{
		FString Name = Spec.Ability ? Spec.Ability->GetClass()->GetName() : FString();
		Name.RemoveFromEnd(TEXT("_C"));
		return Name;
	}

	/** 이름이 같거나 "_<Name>"으로 끝나는 공격, 없으면 이름에 Name이 들어간 첫 공격. 못 찾으면 공격 목록을 로그로 남긴다. */
	static FGameplayAbilitySpecHandle FindAttack(UAbilitySystemComponent* ASC, const FString& Name)
	{
		const FGameplayAbilitySpec* Partial = nullptr;
		TArray<FString> Known;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (!Spec.Ability || !Spec.Ability->IsA<UknightGameplayAbility_MonsterAttack>())
			{
				continue;
			}
			const FString AbilityName = GetAbilityName(Spec);
			if (AbilityName.Equals(Name, ESearchCase::IgnoreCase) || AbilityName.EndsWith(TEXT("_") + Name, ESearchCase::IgnoreCase))
			{
				return Spec.Handle;
			}
			if (!Partial && AbilityName.Contains(Name, ESearchCase::IgnoreCase))
			{
				Partial = &Spec;
			}
			Known.Add(AbilityName);
		}
		if (Partial)
		{
			return Partial->Handle;
		}
		UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Attack: no attack named '%s'. Attacks: %s"), *Name,
			Known.IsEmpty() ? TEXT("(none)") : *FString::Join(Known, TEXT(" ")));
		return FGameplayAbilitySpecHandle();
	}

	/** 공격을 지금 쓴다. 쿨다운은 AI 선택에만 걸리므로 바로 다시 쓸 수 있다. bLogBlocked가 아니면 성공만 로그로 남긴다. */
	static bool TryAttack(AknightMonsterCharacterBase* Monster, FGameplayAbilitySpecHandle Handle, const TCHAR* When, bool bLogBlocked = true)
	{
		UAbilitySystemComponent* const ASC = Monster->GetAbilitySystemComponent();
		const bool bActivated = ASC->TryActivateAbility(Handle);
		if (!bActivated && !bLogBlocked)
		{
			return false;
		}
		const FGameplayAbilitySpec* const Spec = ASC->FindAbilitySpecFromHandle(Handle);
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Attack: %s %s %s%s."), *Monster->GetName(), Spec ? *GetAbilityName(*Spec) : TEXT("?"),
			bActivated ? TEXT("activated") : TEXT("blocked"), When);
		return bActivated;
	}

	static void AttackCommand(const TArray<FString>& Args, UWorld* World)
	{
		if (!Args.IsValidIndex(0))
		{
			UE_LOG(LogknightDev, Warning, TEXT("Usage: knight.Monster.Attack <Name> (e.g. Tornado, SonicBreath)"));
			return;
		}
		AknightMonsterCharacterBase* const Monster = FindTargetMonster(World);
		UAbilitySystemComponent* const ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		const FGameplayAbilitySpecHandle Handle = ASC ? FindAttack(ASC, Args[0]) : FGameplayAbilitySpecHandle();
		const FGameplayAbilitySpec* const Spec = Handle.IsValid() ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
		const UknightGameplayAbility_MonsterAttack* const Attack = Spec ? Cast<UknightGameplayAbility_MonsterAttack>(Spec->Ability) : nullptr;
		if (!Attack)
		{
			return;
		}

		// 공중·지상 공격은 AI 선택 조건(State.Monster.Airborne 필요·차단)으로만 나뉘고 발동 자체는 막히지 않는다.
		// 맞는 자리에서 쓰도록 먼저 이륙하거나 착지한다. 다른 선택 조건(공명해방 전용 등)은 알리기만 하고 그대로 쓴다.
		const FknightMonsterAttackSelection& Selection = Attack->GetSelection();
		const FGameplayTag Airborne = knightGameplayTags::State_Monster_Airborne;
		FGameplayTagContainer Missing = Selection.RequiredOwnerTags;
		Missing.RemoveTag(Airborne);
		FGameplayTagContainer Owned;
		ASC->GetOwnedGameplayTags(Owned);
		if (!Owned.HasAll(Missing))
		{
			UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Attack: the AI only picks it with %s; using it anyway."), *Missing.ToStringSimple());
		}
		UknightMonsterAirTurnComponent* const AirTurn = Monster->FindComponentByClass<UknightMonsterAirTurnComponent>();
		const bool bAirAttack = Selection.RequiredOwnerTags.HasTagExact(Airborne);
		const bool bGroundAttack = Selection.BlockedOwnerTags.HasTagExact(Airborne);
		if (!AirTurn || (!bAirAttack && !bGroundAttack) || AirTurn->IsAirborne() == bAirAttack)
		{
			if (!TryAttack(Monster, Handle, TEXT("")))
			{
				UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Attack: blocked by the monster's state (another attack or reaction running?). Tags %s"),
					*Owned.ToStringSimple());
			}
			return;
		}
		if (bAirAttack)
		{
			AirTurn->TakeOff();
		}
		else
		{
			AirTurn->Land();
		}
		UE_LOG(LogknightDev, Display, TEXT("knight.Monster.Attack: %s first."), bAirAttack ? TEXT("taking off") : TEXT("landing"));

		// 이륙·착지 반응이 끝나 공격을 쓸 수 있게 될 때까지 짧게 다시 시도한다.
		static FTimerHandle RetryTimer;
		World->GetTimerManager().ClearTimer(RetryTimer);
		const TWeakObjectPtr<AknightMonsterCharacterBase> WeakMonster(Monster);
		const double GiveUpTime = World->GetTimeSeconds() + 10.0;
		World->GetTimerManager().SetTimer(RetryTimer, FTimerDelegate::CreateLambda([WeakMonster, Handle, bAirAttack, GiveUpTime]()
		{
			AknightMonsterCharacterBase* const Target = WeakMonster.Get();
			UWorld* const TimerWorld = Target ? Target->GetWorld() : nullptr;
			const UknightMonsterAirTurnComponent* const Turn = Target ? Target->FindComponentByClass<UknightMonsterAirTurnComponent>() : nullptr;
			if (!TimerWorld || !Turn || Target->IsDead())
			{
				if (TimerWorld)
				{
					TimerWorld->GetTimerManager().ClearTimer(RetryTimer);
				}
				return;
			}
			const bool bDone = Turn->IsAirborne() == bAirAttack && TryAttack(Target, Handle, bAirAttack ? TEXT(" after taking off") : TEXT(" after landing"), false);
			if (bDone || TimerWorld->GetTimeSeconds() > GiveUpTime)
			{
				if (!bDone)
				{
					UE_LOG(LogknightDev, Warning, TEXT("knight.Monster.Attack: gave up after 10 s (still blocked)."));
				}
				TimerWorld->GetTimerManager().ClearTimer(RetryTimer);
			}
		}), 0.25f, true);
	}

	static FAutoConsoleCommandWithWorldAndArgs SpawnCmd(TEXT("knight.Monster.Spawn"),
		TEXT("knight.Monster.Spawn <Name|/Game/Path> [Distance]. Spawns a monster Blueprint (e.g. Janyeol) on the ground in front of the player."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SpawnCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs ReviveCmd(TEXT("knight.Monster.Revive"),
		TEXT("knight.Monster.Revive [all]. Replaces the nearest dead monster (or all) with a fresh one at the same spot."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ReviveCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs HitCmd(TEXT("knight.Monster.Hit"),
		TEXT("knight.Monster.Hit [Damage=50] [Part] [Poise=10]. One weapon-style hit on the target monster through ApplyMeleeHit."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HitCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs BreakPartCmd(TEXT("knight.Monster.BreakPart"),
		TEXT("knight.Monster.BreakPart <Part>. Breaks a part through the normal break flow."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&BreakPartCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs SetHealthCmd(TEXT("knight.Monster.SetHealth"),
		TEXT("knight.Monster.SetHealth <Percent>. 0-100 or 0-1, through Damage/Healing."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetHealthCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs KillCmd(TEXT("knight.Monster.Kill"),
		TEXT("knight.Monster.Kill [all]. Remaining Health as damage."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&KillCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs FinalUltimateCmd(TEXT("knight.Monster.FinalUltimate"),
		TEXT("knight.Monster.FinalUltimate [all|ActorName]. Gives the boss its final ultimate if missing, arms it and drops Health to 0, as on Hard."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FinalUltimateCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs FinalUltimatePreviewCmd(TEXT("knight.Monster.FinalUltimatePreview"),
		TEXT("knight.Monster.FinalUltimatePreview [all]. Starts the boss final ultimate right away without a Hard quest, for checking its patterns."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FinalUltimatePreviewCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs FinalUltimateStabCmd(TEXT("knight.Monster.FinalUltimateStab"),
		TEXT("knight.Monster.FinalUltimateStab. Confirms the player's core stab on an active Janyeol core overload started by FinalUltimatePreview (range and stage are still checked)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FinalUltimateStabCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs EnrageCmd(TEXT("knight.Monster.Enrage"),
		TEXT("Fills the target monster's Rage, which applies its EnrageEffect."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&EnrageCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs ExhaustCmd(TEXT("knight.Monster.Exhaust"),
		TEXT("Empties the target monster's Stamina, which applies its ExhaustEffect."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ExhaustCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs PoiseBreakCmd(TEXT("knight.Monster.PoiseBreak"),
		TEXT("Empties the target monster's Poise through PoiseDamage."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PoiseBreakCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs ParriedCmd(TEXT("knight.Monster.Parried"),
		TEXT("Sends Event.Parried to the target monster as if the player had just perfect-guarded its attack (parry reaction + poise damage)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ParriedCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs FreezeAICmd(TEXT("knight.Monster.FreezeAI"),
		TEXT("knight.Monster.FreezeAI [0|1]. Pauses or resumes every monster's StateTree; no argument toggles."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FreezeAICommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs AttackCmd(TEXT("knight.Monster.Attack"),
		TEXT("knight.Monster.Attack <Name>. The target monster uses this attack now (ignores cooldown; takes off or lands first if needed). Name: GA name or its last part, e.g. Tornado."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AttackCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs StatusCmd(TEXT("knight.Monster.Status"),
		TEXT("knight.Monster.Status [all]. Logs attributes, tags, target and parts."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StatusCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs PlayerInvulnerableCmd(TEXT("knight.Player.Invulnerable"),
		TEXT("knight.Player.Invulnerable [0|1]. Toggles State.Invulnerable on the player."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayerInvulnerableCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs PlayerParryingCmd(TEXT("knight.Player.Parrying"),
		TEXT("knight.Player.Parrying [0|1]. Keeps the player in the parry window (State.Parrying + State.Guarding)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayerParryingCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs PlayerInputCmd(TEXT("knight.Player.Input"),
		TEXT("knight.Player.Input <InputTag>. Activates the ability bound to this input now, e.g. InputTag.Dodge (test helper)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayerInputCommand), ECVF_Cheat);
	static FAutoConsoleCommandWithWorldAndArgs PlayerTagCmd(TEXT("knight.Player.Tag"),
		TEXT("knight.Player.Tag <Tag> [0|1]. Adds or removes a loose gameplay tag on the player (test helper)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayerTagCommand), ECVF_Cheat);
}
