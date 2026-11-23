#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightHitLogSubsystem.generated.h"

class UAbilitySystemComponent;
class UknightMeleeTraceComponent;
struct FGameplayEffectSpec;
struct FGameplayEventData;

/**
 * 타격·피격 판정 기록(#739). knight.Combat.HitLog 를 켜면 플레이어와 몬스터의 모든 판정을 한 건씩 기록한다.
 *   0 = 끔(기본), 1 = 출력 로그(LogknightHitLog) + CSV, 2 = 1 + 화면 왼쪽 위에 최근 판정 표시
 * CSV는 PIE를 끝낼 때(또는 knight.Combat.HitLog.Save) Saved/HitLogs/HitLog_날짜_시각.csv 로 저장된다(엑셀에서 바로 열림).
 *
 * 한 건 = 공격자, 피격자, 결과(HIT/GUARD/PARRY/EVADE/NOEFFECT/EFFECT), 어빌리티, 몽타주와 그 재생 위치(초),
 * 맞은 컴포넌트·본, 부위(락온 보정 전/후), 타격 지점, 거리(공격자~피격자, 공격자~타격 지점), 피격자 정면 기준 공격 각도,
 * 판정 순간 피격자 상태(무적·가드·패링), 체력·그로기 변화량, 프레임 번호·게임 시각.
 *
 * 다른 판정 코드는 고치지 않고, 이미 열려 있는 신호만 듣는다.
 * - 무기 판정 접촉: UknightMeleeTraceComponent::OnMeleeHit(근접 판정과 MeleeArea 범위 판정)
 * - 패링: 공격자 ASC의 Event.Parried / 가드: 피격자 ASC의 Event.Guarded
 * - 피해 적용: 공격자 ASC의 OnGameplayEffectAppliedDelegateToTarget(SetByCaller.Damage가 있는 효과)
 * 접촉 뒤 같은 프레임에 들어온 신호로 결과를 정하고 다음 틱에 기록한다. 접촉 없이 피해만 들어온 것(브레스·투척 등)은 EFFECT로 남긴다.
 * 개발 빌드 전용이다.
 */
UCLASS()
class KNIGHT_API UknightHitLogSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual bool IsTickable() const override;

	/** 지금까지 쌓인 기록을 CSV로 저장한다. 저장한 파일 경로(없으면 빈 문자열). */
	FString SaveCsv();
	void ClearRecords();

private:
	struct FHitRecord
	{
		double GameTime = 0.0;
		uint64 Frame = 0;
		TWeakObjectPtr<AActor> Attacker;
		TWeakObjectPtr<AActor> Target;
		FString AttackerName;
		FString TargetName;
		/** Melee(무기 판정 접촉) 또는 Effect(접촉 없이 들어온 피해). */
		FString Source;
		FString Ability;
		FString Montage;
		float MontagePosition = -1.f;
		FString HitComponent;
		FName RawBone;
		FName FinalBone;
		FGameplayTag RawPart;
		FGameplayTag FinalPart;
		FVector ImpactPoint = FVector::ZeroVector;
		float Distance2D = 0.f;
		float ReachDistance = 0.f;
		/** 피격자 정면 기준 공격자 방향(도). 0 = 정면, 180 = 등 뒤. 가드 범위 확인용. */
		float AttackAngle = 0.f;
		bool bTargetInvulnerable = false;
		bool bTargetGuarding = false;
		bool bTargetParrying = false;
		/** 효과에 담긴 기본 피해(SetByCaller.Damage). 부위·방어·가드 계산 전 값. 없으면 -1. */
		float BaseDamage = -1.f;
		float HealthBefore = -1.f;
		float PoiseBefore = -1.f;
		float HealthDelta = 0.f;
		float PoiseDelta = 0.f;
		bool bParried = false;
		bool bGuarded = false;
		bool bEffectApplied = false;
		FString Outcome;
	};

	void BindNewSources();
	void HandleMeleeHit(const FHitResult& Hit, TWeakObjectPtr<UknightMeleeTraceComponent> Trace);
	void HandleParried(const FGameplayEventData* Payload);
	void HandleGuarded(const FGameplayEventData* Payload);
	void HandleEffectApplied(UAbilitySystemComponent* TargetASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle,
		TWeakObjectPtr<UAbilitySystemComponent> SourceASC);

	/** 같은 프레임에 접촉한 (공격자, 피격자) 기록. 없으면 nullptr. */
	FHitRecord* FindPending(const AActor* Attacker, const AActor* Target);
	void FillAttackerState(FHitRecord& Record, AActor* Attacker) const;
	void FillTargetState(FHitRecord& Record, AActor* Target) const;
	void FinishRecord(FHitRecord& Record);

	TArray<FHitRecord> Pending;
	TArray<FHitRecord> Records;

	TMap<TWeakObjectPtr<UknightMeleeTraceComponent>, FDelegateHandle> BoundTraces;
	struct FBoundAbilitySystem
	{
		FDelegateHandle Parried;
		FDelegateHandle Guarded;
		FDelegateHandle EffectApplied;
	};
	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FBoundAbilitySystem> BoundAbilitySystems;

	double NextBindTime = 0.0;
	FString SessionStamp;
};
