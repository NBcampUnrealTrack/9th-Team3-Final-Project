#include "Debug/knightHitLogSubsystem.h"

#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Combat/knightMeleeTraceComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/CombatInterface.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "System/knightGameplayTags.h"

DEFINE_LOG_CATEGORY_STATIC(LogknightHitLog, Log, All);

namespace knightHitLog
{
	static int32 Mode = 0;
	static FAutoConsoleVariableRef CVarHitLog(
		TEXT("knight.Combat.HitLog"), Mode,
		TEXT("타격·피격 판정 기록(#739). 0: 끔, 1: 출력 로그 + CSV(PIE 종료 때 Saved/HitLogs), 2: 1 + 화면에 최근 판정 표시"),
		ECVF_Cheat);

	/** 접촉 뒤 결과 신호(패링·가드·피해)를 기다리는 프레임 수. 신호는 보통 같은 프레임에 온다. */
	constexpr uint64 ResolveFrames = 3;
	/** 새로 생긴 캐릭터(소환된 몬스터 등)를 찾아 연결하는 간격(초). */
	constexpr double BindInterval = 0.5;
	constexpr float ScreenDuration = 6.f;

	UknightHitLogSubsystem* FindSubsystem(UWorld* World)
	{
		if (World && World->IsGameWorld())
		{
			return World->GetSubsystem<UknightHitLogSubsystem>();
		}
		// 콘솔이 에디터 월드를 넘긴 경우: 실행 중인 게임(PIE) 월드를 찾는다.
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* const GameWorld = Context.World();
				if (GameWorld && GameWorld->IsGameWorld())
				{
					return GameWorld->GetSubsystem<UknightHitLogSubsystem>();
				}
			}
		}
		return nullptr;
	}

	static FAutoConsoleCommandWithWorld SaveCommand(
		TEXT("knight.Combat.HitLog.Save"),
		TEXT("지금까지 쌓인 타격·피격 판정 기록을 Saved/HitLogs에 CSV로 저장한다."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UknightHitLogSubsystem* const Subsystem = FindSubsystem(World))
			{
				Subsystem->SaveCsv();
			}
		}));

	static FAutoConsoleCommandWithWorld ClearCommand(
		TEXT("knight.Combat.HitLog.Clear"),
		TEXT("쌓인 타격·피격 판정 기록을 비운다(저장하지 않음)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UknightHitLogSubsystem* const Subsystem = FindSubsystem(World))
			{
				Subsystem->ClearRecords();
			}
		}));

	FString ShortTag(const FGameplayTag& Tag)
	{
		if (!Tag.IsValid())
		{
			return TEXT("-");
		}
		const FString Full = Tag.ToString();
		int32 DotIndex = INDEX_NONE;
		return Full.FindLastChar(TEXT('.'), DotIndex) ? Full.Mid(DotIndex + 1) : Full;
	}

	FString CsvText(const FString& Text)
	{
		return FString::Printf(TEXT("\"%s\""), *Text.Replace(TEXT("\""), TEXT("\"\"")));
	}

	FColor OutcomeColor(const FString& Outcome)
	{
		if (Outcome == TEXT("HIT")) return FColor::Red;
		if (Outcome == TEXT("GUARD")) return FColor::Cyan;
		if (Outcome == TEXT("PARRY")) return FColor::Green;
		if (Outcome == TEXT("EVADE")) return FColor(180, 180, 180);
		if (Outcome == TEXT("EFFECT")) return FColor::Orange;
		return FColor::Yellow;
	}

	void ReadVitals(const AActor* Actor, float& OutHealth, float& OutPoise)
	{
		OutHealth = -1.f;
		OutPoise = -1.f;
		const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
		if (const UknightCoreAttributeSet* const Core = ASC ? ASC->GetSet<UknightCoreAttributeSet>() : nullptr)
		{
			OutHealth = Core->GetHealth();
			OutPoise = Core->GetPoise();
		}
	}
}

bool UknightHitLogSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
#endif
}

bool UknightHitLogSubsystem::IsTickable() const
{
	return knightHitLog::Mode != 0 || !Pending.IsEmpty();
}

TStatId UknightHitLogSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UknightHitLogSubsystem, STATGROUP_Tickables);
}

void UknightHitLogSubsystem::Deinitialize()
{
	if (!Records.IsEmpty())
	{
		SaveCsv();
	}
	for (const TPair<TWeakObjectPtr<UknightMeleeTraceComponent>, FDelegateHandle>& Pair : BoundTraces)
	{
		if (UknightMeleeTraceComponent* const Trace = Pair.Key.Get())
		{
			Trace->OnMeleeHit.Remove(Pair.Value);
		}
	}
	for (const TPair<TWeakObjectPtr<UAbilitySystemComponent>, FBoundAbilitySystem>& Pair : BoundAbilitySystems)
	{
		if (UAbilitySystemComponent* const ASC = Pair.Key.Get())
		{
			if (FGameplayEventMulticastDelegate* const Parried = ASC->GenericGameplayEventCallbacks.Find(knightGameplayTags::Event_Parried.GetTag()))
			{
				Parried->Remove(Pair.Value.Parried);
			}
			if (FGameplayEventMulticastDelegate* const Guarded = ASC->GenericGameplayEventCallbacks.Find(knightGameplayTags::Event_Guarded.GetTag()))
			{
				Guarded->Remove(Pair.Value.Guarded);
			}
			ASC->OnGameplayEffectAppliedDelegateToTarget.Remove(Pair.Value.EffectApplied);
		}
	}
	BoundTraces.Reset();
	BoundAbilitySystems.Reset();
	Pending.Reset();
	Records.Reset();
	Super::Deinitialize();
}

void UknightHitLogSubsystem::Tick(float DeltaTime)
{
	if (knightHitLog::Mode == 0)
	{
		Pending.Reset();
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now >= NextBindTime)
	{
		NextBindTime = Now + knightHitLog::BindInterval;
		BindNewSources();
	}

	// 접촉 뒤 몇 프레임이 지난 기록은 들어온 신호로 결과를 정하고 남긴다.
	for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
	{
		if (GFrameCounter >= Pending[Index].Frame + knightHitLog::ResolveFrames)
		{
			FHitRecord Record = MoveTemp(Pending[Index]);
			Pending.RemoveAt(Index);
			FinishRecord(Record);
		}
	}
}

void UknightHitLogSubsystem::BindNewSources()
{
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* const Pawn = *It;
		TArray<UknightMeleeTraceComponent*> Traces;
		Pawn->GetComponents(Traces);
		for (UknightMeleeTraceComponent* const Trace : Traces)
		{
			if (!BoundTraces.Contains(Trace))
			{
				BoundTraces.Add(Trace, Trace->OnMeleeHit.AddUObject(this, &UknightHitLogSubsystem::HandleMeleeHit,
					TWeakObjectPtr<UknightMeleeTraceComponent>(Trace)));
			}
		}

		UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		if (ASC && !BoundAbilitySystems.Contains(ASC))
		{
			FBoundAbilitySystem Bound;
			Bound.Parried = ASC->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Parried.GetTag())
				.AddUObject(this, &UknightHitLogSubsystem::HandleParried);
			Bound.Guarded = ASC->GenericGameplayEventCallbacks.FindOrAdd(knightGameplayTags::Event_Guarded.GetTag())
				.AddUObject(this, &UknightHitLogSubsystem::HandleGuarded);
			Bound.EffectApplied = ASC->OnGameplayEffectAppliedDelegateToTarget.AddUObject(this,
				&UknightHitLogSubsystem::HandleEffectApplied, TWeakObjectPtr<UAbilitySystemComponent>(ASC));
			BoundAbilitySystems.Add(ASC, Bound);
		}
	}
}

void UknightHitLogSubsystem::HandleMeleeHit(const FHitResult& Hit, TWeakObjectPtr<UknightMeleeTraceComponent> Trace)
{
	AActor* const Attacker = Trace.IsValid() ? Trace->GetOwner() : nullptr;
	AActor* const Target = Hit.GetActor();
	const UWorld* const World = GetWorld();
	if (knightHitLog::Mode == 0 || !Attacker || !Target || !World)
	{
		return;
	}

	FHitRecord Record;
	Record.GameTime = World->GetTimeSeconds();
	Record.Frame = GFrameCounter;
	Record.Attacker = Attacker;
	Record.Target = Target;
	Record.AttackerName = Attacker->GetName();
	Record.TargetName = Target->GetName();
	Record.Source = TEXT("Melee");
	Record.HitComponent = GetNameSafe(Hit.GetComponent());
	Record.RawBone = Hit.BoneName;
	Record.FinalBone = Hit.BoneName;
	Record.ImpactPoint = Hit.ImpactPoint;
	if (Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
	{
		Record.RawPart = ICombatInterface::Execute_ResolveHitPartBP(Target, Hit);
		Record.FinalPart = Record.RawPart;
	}
	Record.ReachDistance = FVector::Dist(Attacker->GetActorLocation(), Hit.ImpactPoint);
	FillAttackerState(Record, Attacker);
	FillTargetState(Record, Target);
	knightHitLog::ReadVitals(Target, Record.HealthBefore, Record.PoiseBefore);
	Pending.Add(MoveTemp(Record));
}

UknightHitLogSubsystem::FHitRecord* UknightHitLogSubsystem::FindPending(const AActor* Attacker, const AActor* Target)
{
	for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
	{
		FHitRecord& Record = Pending[Index];
		if (Record.Attacker.Get() == Attacker && Record.Target.Get() == Target)
		{
			return &Record;
		}
	}
	return nullptr;
}

void UknightHitLogSubsystem::HandleParried(const FGameplayEventData* Payload)
{
	// Event.Parried는 공격자 ASC로 온다: Instigator = 막은 쪽, Target = 공격자.
	if (knightHitLog::Mode == 0 || !Payload)
	{
		return;
	}
	if (FHitRecord* const Record = FindPending(Payload->Target.Get(), Payload->Instigator.Get()))
	{
		Record->bParried = true;
	}
}

void UknightHitLogSubsystem::HandleGuarded(const FGameplayEventData* Payload)
{
	// Event.Guarded는 막은 쪽 ASC로 온다: Instigator = 공격자, Target = 막은 쪽.
	if (knightHitLog::Mode == 0 || !Payload)
	{
		return;
	}
	if (FHitRecord* const Record = FindPending(Payload->Instigator.Get(), Payload->Target.Get()))
	{
		Record->bGuarded = true;
	}
}

void UknightHitLogSubsystem::HandleEffectApplied(UAbilitySystemComponent* TargetASC, const FGameplayEffectSpec& Spec,
	FActiveGameplayEffectHandle Handle, TWeakObjectPtr<UAbilitySystemComponent> SourceASC)
{
	const UWorld* const World = GetWorld();
	if (knightHitLog::Mode == 0 || !TargetASC || !SourceASC.IsValid() || !World)
	{
		return;
	}
	// 피해 효과만(SetByCaller.Damage가 들어 있는 것). 버프·상태 효과는 건너뛴다.
	const float BaseDamage = Spec.GetSetByCallerMagnitude(knightGameplayTags::SetByCaller_Damage.GetTag(), false, -1.f);
	if (BaseDamage < 0.f)
	{
		return;
	}
	AActor* const Attacker = SourceASC->GetAvatarActor();
	AActor* const Target = TargetASC->GetAvatarActor();
	if (!Attacker || !Target)
	{
		return;
	}

	const FHitResult* const ContextHit = Spec.GetContext().GetHitResult();
	const UGameplayAbility* const ContextAbility = Spec.GetContext().GetAbility();
	if (FHitRecord* const Record = FindPending(Attacker, Target))
	{
		Record->bEffectApplied = true;
		Record->BaseDamage = BaseDamage;
		if (ContextAbility)
		{
			Record->Ability = ContextAbility->GetClass()->GetName();
		}
		// 피해에 실린 타격은 락온 부위 보정까지 끝난 최종 타격이다.
		if (ContextHit)
		{
			Record->FinalBone = ContextHit->BoneName;
			if (Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
			{
				Record->FinalPart = ICombatInterface::Execute_ResolveHitPartBP(Target, *ContextHit);
			}
		}
		return;
	}

	// 무기 접촉 없이 들어온 피해(브레스·투척·장판 등). 적용 뒤라 체력 변화량은 알 수 없고 기본 피해만 남긴다.
	FHitRecord Record;
	Record.GameTime = World->GetTimeSeconds();
	Record.Frame = GFrameCounter;
	Record.Attacker = Attacker;
	Record.Target = Target;
	Record.AttackerName = Attacker->GetName();
	Record.TargetName = Target->GetName();
	Record.Source = TEXT("Effect");
	Record.BaseDamage = BaseDamage;
	Record.bEffectApplied = true;
	FillAttackerState(Record, Attacker);
	FillTargetState(Record, Target);
	if (ContextAbility)
	{
		Record.Ability = ContextAbility->GetClass()->GetName();
	}
	if (ContextHit)
	{
		Record.HitComponent = GetNameSafe(ContextHit->GetComponent());
		Record.RawBone = ContextHit->BoneName;
		Record.FinalBone = ContextHit->BoneName;
		Record.ImpactPoint = ContextHit->ImpactPoint;
		Record.ReachDistance = FVector::Dist(Attacker->GetActorLocation(), ContextHit->ImpactPoint);
		if (Target->GetClass()->ImplementsInterface(UCombatInterface::StaticClass()))
		{
			Record.RawPart = ICombatInterface::Execute_ResolveHitPartBP(Target, *ContextHit);
			Record.FinalPart = Record.RawPart;
		}
	}
	Record.Outcome = TEXT("EFFECT");
	FinishRecord(Record);
}

void UknightHitLogSubsystem::FillAttackerState(FHitRecord& Record, AActor* Attacker) const
{
	UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Attacker);
	if (!ASC)
	{
		return;
	}
	if (const UGameplayAbility* const Ability = ASC->GetAnimatingAbility())
	{
		Record.Ability = Ability->GetClass()->GetName();
	}
	UAnimInstance* const AnimInstance = ASC->AbilityActorInfo.IsValid() ? ASC->AbilityActorInfo->GetAnimInstance() : nullptr;
	const UAnimMontage* Montage = ASC->GetCurrentMontage();
	if (!Montage && AnimInstance)
	{
		Montage = AnimInstance->GetCurrentActiveMontage();
	}
	if (Montage)
	{
		Record.Montage = Montage->GetName();
		if (AnimInstance)
		{
			Record.MontagePosition = AnimInstance->Montage_GetPosition(Montage);
		}
	}
}

void UknightHitLogSubsystem::FillTargetState(FHitRecord& Record, AActor* Target) const
{
	const AActor* const Attacker = Record.Attacker.Get();
	if (Attacker)
	{
		Record.Distance2D = FVector::Dist2D(Attacker->GetActorLocation(), Target->GetActorLocation());
		const FVector ToAttacker = (Attacker->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		const FVector Forward = Target->GetActorForwardVector().GetSafeNormal2D();
		if (!ToAttacker.IsNearlyZero() && !Forward.IsNearlyZero())
		{
			Record.AttackAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, ToAttacker), -1.f, 1.f)));
		}
	}
	if (const UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target))
	{
		Record.bTargetInvulnerable = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Invulnerable);
		Record.bTargetGuarding = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Guarding);
		Record.bTargetParrying = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying);
	}
}

void UknightHitLogSubsystem::FinishRecord(FHitRecord& Record)
{
	if (Record.Outcome.IsEmpty())
	{
		// 결과 우선순위: 패링 > 가드 > 피해 적용 > 무적 중 접촉 > 아무 결과 없음(어빌리티가 타격을 처리하지 않음 등).
		Record.Outcome = Record.bParried ? TEXT("PARRY")
			: Record.bGuarded ? TEXT("GUARD")
			: Record.bEffectApplied ? TEXT("HIT")
			: Record.bTargetInvulnerable ? TEXT("EVADE")
			: TEXT("NOEFFECT");
		float HealthAfter = -1.f;
		float PoiseAfter = -1.f;
		knightHitLog::ReadVitals(Record.Target.Get(), HealthAfter, PoiseAfter);
		if (Record.HealthBefore >= 0.f && HealthAfter >= 0.f)
		{
			Record.HealthDelta = HealthAfter - Record.HealthBefore;
			Record.PoiseDelta = PoiseAfter - Record.PoiseBefore;
		}
	}

	const FString State = FString::Printf(TEXT("%s%s%s"),
		Record.bTargetInvulnerable ? TEXT("I") : TEXT(""),
		Record.bTargetGuarding ? TEXT("G") : TEXT(""),
		Record.bTargetParrying ? TEXT("P") : TEXT(""));
	const FString PartText = Record.RawPart == Record.FinalPart
		? knightHitLog::ShortTag(Record.FinalPart)
		: FString::Printf(TEXT("%s(<-%s)"), *knightHitLog::ShortTag(Record.FinalPart), *knightHitLog::ShortTag(Record.RawPart));
	const FString Line = FString::Printf(
		TEXT("f%llu t%.2f %s -> %s %s | part %s bone %s | hp %+.1f poise %+.1f base %.1f | %s %s@%.2fs | dist %.0f reach %.0f angle %.0f | state %s"),
		Record.Frame, Record.GameTime, *Record.AttackerName, *Record.TargetName, *Record.Outcome,
		*PartText, *Record.FinalBone.ToString(), Record.HealthDelta, Record.PoiseDelta, Record.BaseDamage,
		Record.Ability.IsEmpty() ? TEXT("-") : *Record.Ability, Record.Montage.IsEmpty() ? TEXT("-") : *Record.Montage,
		Record.MontagePosition, Record.Distance2D, Record.ReachDistance, Record.AttackAngle, State.IsEmpty() ? TEXT("-") : *State);
	UE_LOG(LogknightHitLog, Log, TEXT("%s"), *Line);
	if (knightHitLog::Mode >= 2 && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, knightHitLog::ScreenDuration, knightHitLog::OutcomeColor(Record.Outcome), Line);
	}
	Records.Add(MoveTemp(Record));
}

FString UknightHitLogSubsystem::SaveCsv()
{
	if (Records.IsEmpty())
	{
		UE_LOG(LogknightHitLog, Log, TEXT("No hit records to save."));
		return FString();
	}
	if (SessionStamp.IsEmpty())
	{
		SessionStamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	}

	FString Csv = TEXT("Frame,GameTime,Source,Attacker,Target,Outcome,Ability,Montage,MontagePos,HitComponent,RawBone,FinalBone,RawPart,FinalPart,")
		TEXT("ImpactX,ImpactY,ImpactZ,Distance2D,Reach,AttackAngle,TargetInvulnerable,TargetGuarding,TargetParrying,BaseDamage,HealthDelta,PoiseDelta\n");
	for (const FHitRecord& Record : Records)
	{
		Csv += FString::Printf(TEXT("%llu,%.3f,%s,%s,%s,%s,%s,%s,%.3f,%s,%s,%s,%s,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%d,%d,%d,%.2f,%.2f,%.2f\n"),
			Record.Frame, Record.GameTime, *Record.Source,
			*knightHitLog::CsvText(Record.AttackerName), *knightHitLog::CsvText(Record.TargetName), *Record.Outcome,
			*knightHitLog::CsvText(Record.Ability), *knightHitLog::CsvText(Record.Montage), Record.MontagePosition,
			*knightHitLog::CsvText(Record.HitComponent), *Record.RawBone.ToString(), *Record.FinalBone.ToString(),
			*knightHitLog::CsvText(Record.RawPart.ToString()), *knightHitLog::CsvText(Record.FinalPart.ToString()),
			Record.ImpactPoint.X, Record.ImpactPoint.Y, Record.ImpactPoint.Z,
			Record.Distance2D, Record.ReachDistance, Record.AttackAngle,
			Record.bTargetInvulnerable ? 1 : 0, Record.bTargetGuarding ? 1 : 0, Record.bTargetParrying ? 1 : 0,
			Record.BaseDamage, Record.HealthDelta, Record.PoiseDelta);
	}

	// 같은 PIE 세션에서 여러 번 저장하면 같은 파일을 덮어써 최신 전체 기록이 남는다.
	const FString Path = FPaths::ProjectSavedDir() / TEXT("HitLogs") / FString::Printf(TEXT("HitLog_%s.csv"), *SessionStamp);
	if (!FFileHelper::SaveStringToFile(Csv, *Path, FFileHelper::EEncodingOptions::ForceUTF8))
	{
		UE_LOG(LogknightHitLog, Warning, TEXT("Failed to save hit log to %s."), *Path);
		return FString();
	}
	const FString FullPath = FPaths::ConvertRelativePathToFull(Path);
	UE_LOG(LogknightHitLog, Log, TEXT("Saved %d hit records to %s."), Records.Num(), *FullPath);
	return FullPath;
}

void UknightHitLogSubsystem::ClearRecords()
{
	Records.Reset();
	Pending.Reset();
	SessionStamp.Reset();
	UE_LOG(LogknightHitLog, Log, TEXT("Hit records cleared."));
}
