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
struct FOnAttributeChangeData;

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
 * 접촉 뒤 같은 프레임에 들어온 신호로 결과를 정하고 몇 프레임 뒤에 기록한다.
 * 무기 접촉 없이 들어온 피해(브레스·투척·능력 코드가 직접 처리하는 범위 공격)는 Source=Effect. 피해는 체력·그로기 속성
 * 변경 알림으로 재고, 같은 프레임의 가드·패링 이벤트로 GUARD/PARRY를 가른다. 범위 공격을 구르기로 피한 것은 신호가 없어 남지 않는다.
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
		/**
		 * 효과에 담긴 공격 계수(SetByCaller.MotionValue)와 기본 그로기 피해(SetByCaller.PoiseDamage). 없으면 -1.
		 * 나이트 공격은 고정 피해(BaseDamage 0) 대신 공격력 × 공격 계수로 피해를 내서, 공격별 비교는 이 값으로 한다.
		 */
		float MotionValue = -1.f;
		float BasePoiseDamage = -1.f;
		float HealthBefore = -1.f;
		float PoiseBefore = -1.f;
		float HealthDelta = 0.f;
		float PoiseDelta = 0.f;
		bool bParried = false;
		bool bGuarded = false;
		bool bEffectApplied = false;
		/** 체력·그로기 변화량을 속성 변경 알림으로 이미 재었다(전·후 비교를 하지 않음). */
		bool bDeltaKnown = false;
		FString Outcome;
	};

	void BindNewSources();
	void HandleMeleeHit(const FHitResult& Hit, TWeakObjectPtr<UknightMeleeTraceComponent> Trace);
	void HandleParried(const FGameplayEventData* Payload);
	void HandleGuarded(const FGameplayEventData* Payload);
	void HandleEffectApplied(UAbilitySystemComponent* TargetASC, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle,
		TWeakObjectPtr<UAbilitySystemComponent> SourceASC);
	void HandleHealthChanged(const FOnAttributeChangeData& Data, TWeakObjectPtr<UAbilitySystemComponent> ASC);
	void HandlePoiseChanged(const FOnAttributeChangeData& Data, TWeakObjectPtr<UAbilitySystemComponent> ASC);
	/** 피격자 ASC에 이번 프레임에 쌓인 체력·그로기 변화를 꺼내고 비운다(효과 하나의 변화량). */
	bool ConsumeAttributeDelta(const UAbilitySystemComponent* ASC, float& OutHealth, float& OutPoise);
	/** 기본 기록(누가, 누구에게, 언제)을 만든다. */
	FHitRecord MakeRecord(AActor* Attacker, AActor* Target, const TCHAR* Source) const;

	/** 같은 프레임에 접촉한 (공격자, 피격자) 기록. 없으면 nullptr. */
	FHitRecord* FindPending(const AActor* Attacker, const AActor* Target);
	void FillAttackerState(FHitRecord& Record, AActor* Attacker) const;
	void FillTargetState(FHitRecord& Record, AActor* Target) const;
	void FinishRecord(FHitRecord& Record);
	/** 피해 효과의 SetByCaller 값(기본 피해·공격 계수·그로기 피해)을 기록에 옮긴다. */
	static void FillSpecValues(FHitRecord& Record, const FGameplayEffectSpec& Spec);

	TArray<FHitRecord> Pending;
	TArray<FHitRecord> Records;

	TMap<TWeakObjectPtr<UknightMeleeTraceComponent>, FDelegateHandle> BoundTraces;
	struct FBoundAbilitySystem
	{
		FDelegateHandle Parried;
		FDelegateHandle Guarded;
		FDelegateHandle EffectApplied;
		FDelegateHandle HealthChanged;
		FDelegateHandle PoiseChanged;
	};
	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FBoundAbilitySystem> BoundAbilitySystems;

	/** ASC별 이번 프레임에 아직 기록에 쓰지 않은 체력·그로기 변화. 프레임이 바뀌면 버린다. */
	struct FAttributeDelta
	{
		uint64 Frame = 0;
		float Health = 0.f;
		float Poise = 0.f;
	};
	TMap<TWeakObjectPtr<const UAbilitySystemComponent>, FAttributeDelta> AttributeDeltas;

	double NextBindTime = 0.0;
	FString SessionStamp;
};
