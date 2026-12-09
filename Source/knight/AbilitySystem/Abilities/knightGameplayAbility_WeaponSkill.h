#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MeleeAttack.h"
#include "NativeGameplayTags.h"
#include "UObject/ObjectKey.h"
#include "knightGameplayAbility_WeaponSkill.generated.h"

class UAbilitySystemComponent;
class UAnimMontage;
class UMaterialInterface;
class UMeshComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UTexture2D;

namespace knightWeaponSkill
{
	/** 무기 스킬 입력(E). 입력 설정(DA_Knight_InputConfig)에서 IA_WeaponSkill과 묶고, 무기 어빌리티 세트의 스킬 두 개가 이 태그를 쓴다. */
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Skill);

	/** 무기 스킬 식별자. Ability.Attack 아래라서 공격과 같은 스탠스 행동 에너지 보정을 받는다. */
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Skill);
}

/** 무기 스킬이 땅을 내려찍는 순간 그 자리에 터지는 이펙트 하나. */
USTRUCT(BlueprintType)
struct FknightSkillImpactEffect
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Skill FX")
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY(EditDefaultsOnly, Category="Skill FX", meta=(ClampMin=0.01))
	float Scale = 1.f;

	/** 땅에서 이만큼 띄워서 낸다(타격 폭발·왜곡은 땅에 묻히지 않게 조금 띄운다). */
	UPROPERTY(EditDefaultsOnly, Category="Skill FX", meta=(Units="cm"))
	float HeightOffset = 0.f;
};

/** 이 스킬이 나가는 스탠스. 무기 하나에 스탠스마다 스킬 하나씩, 같은 E 키를 쓴다. */
UENUM(BlueprintType)
enum class EknightSkillStance : uint8
{
	OneHanded,
	TwoHanded
};

/**
 * 무기 스킬. 무기 데이터(UknightWeaponItemDefinition)의 어빌리티 세트에 넣으면 장착하는 동안 쓸 수 있고,
 * 강화 단계가 어빌리티 레벨(1 + 강화 단계)로 들어온다.
 *
 * 무기마다 스킬 두 개(한손용, 양손용)를 같은 입력 태그(InputTag.Skill, E)로 넣는다. SkillStance가 지금 스탠스와 맞는 것만 발동한다.
 * 칼이 손에 있을 때만 쓴다(스탠스는 칼을 든 동안에만 있다).
 *
 * 사용 조건 = 쿨다운 + 행동 에너지(부스트 게이지)
 *   - 쿨다운: 발동(CommitAbility)할 때부터 GetCooldownDuration초. 강화 단계마다 CooldownReductionPerLevel초씩 줄고 MinCooldown 아래로는 안 내려간다.
 *     같은 무기의 한손·양손 스킬은 쿨다운을 공유한다(한쪽을 쓰면 스탠스를 바꿔도 다른 쪽도 기다려야 한다).
 *     무기를 바꿨다가 같은 무기를 다시 끼워도 남은 쿨다운은 이어진다(무기를 바꿔 끼워 쿨다운을 없애지 못하게).
 *   - 행동 에너지: StaminaCost(기본 30)만큼 남아 있어야 발동한다(bRequireFullStaminaCost 기본 켜짐). 과열(State.Overheated) 중에는 못 쓴다.
 *
 * 모션·판정·돌진·히트스톱·카메라 킥은 근접 공격(UknightGameplayAbility_MeleeAttack)과 같다. AttackMontage에 스킬 몽타주를 넣는다
 * (한손 스킬도 AttackMontage에 넣으면 된다. OneHandedAttackMontage가 비어 있으면 그것을 쓴다).
 *
 * HUD는 GetSkillForStance / GetCurrentSkill로 스킬을 찾아 이름·아이콘·남은 쿨다운을 읽는다.
 *
 * 스킬 연출(Skill|FX, 차지 공격보다 눈에 띄게): 발동하면 칼에 검신 이펙트(SkillBladeEffect), 발밑에 오라(SkillBodyAura),
 * 칼날에 휘두르기 궤적(SkillSwingTrail)이 붙고, 내려찍는 순간(몽타주의 첫 Ground Impact, 없으면 Melee Area, 없으면 Melee Trace 끝 위치)
 * 칼끝 아래 땅에 ImpactEffects가 터지며 잠깐 슬로모션(ImpactSlowMo*)이 걸린다. 오라·궤적은 그때 꺼지고 검신은 조금 더 남는다.
 * 슈퍼아머(State.SuperArmor) 동안 몸에 겹치기 머티리얼(SuperArmorOverlayMaterial)을 입힌다. 비운 칸은 쓰지 않는다.
 */
UCLASS(Abstract)
class KNIGHT_API UknightGameplayAbility_WeaponSkill : public UknightGameplayAbility_MeleeAttack
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_WeaponSkill(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;
	virtual void GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		float& TimeRemaining, float& CooldownDuration) const override;

	EknightSkillStance GetSkillStance() const { return SkillStance; }

	/** 화면에 보여 줄 스킬 이름. */
	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	FText GetSkillName() const { return SkillName; }

	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	FText GetSkillDescription() const { return SkillDescription; }

	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	UTexture2D* GetSkillIcon() const;

	/** 이 스킬의 쿨다운 길이(초). 강화 단계(어빌리티 레벨)를 반영한다. */
	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	float GetCooldownDurationForLevel(int32 AbilityLevel) const;

	/** 남은 쿨다운(초). 0이면 쓸 수 있다. 부여된 스킬 인스턴스에서 부른다. */
	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	float GetCooldownRemainingSeconds() const;

	/** 이 스킬이 쓰는 행동 에너지(스탠스 보정 반영). */
	UFUNCTION(BlueprintPure, Category="Knight|Skill")
	float GetSkillStaminaCost() const;

	/** ASC에 부여된 무기 스킬 중 Stance용 스킬(인스턴스). 없으면 null. */
	UFUNCTION(BlueprintCallable, Category="Knight|Skill")
	static UknightGameplayAbility_WeaponSkill* GetSkillForStance(UAbilitySystemComponent* ASC, EknightSkillStance Stance);

	/** 지금 스탠스(State.Stance.TwoHanded)의 무기 스킬. 칼을 넣은 상태면 한손 스킬. */
	UFUNCTION(BlueprintCallable, Category="Knight|Skill")
	static UknightGameplayAbility_WeaponSkill* GetCurrentSkill(UAbilitySystemComponent* ASC);

	/** 이 ASC의 무기 스킬 쿨다운을 모두 지운다. 모션 전시 맵이 한 바퀴마다 부른다(게임에서는 쓰지 않는다). */
	static void ResetCooldowns(const UAbilitySystemComponent* ASC);
	/** Clear only this weapon's shared one-/two-handed cooldown. */
	void ResetEquippedWeaponCooldown() const;

protected:
	/** 이 스킬이 나가는 스탠스. 한 무기에 한손용 하나, 양손용 하나를 넣는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill")
	EknightSkillStance SkillStance = EknightSkillStance::TwoHanded;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|UI")
	FText SkillName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|UI", meta=(MultiLine=true))
	FText SkillDescription;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|UI")
	TObjectPtr<UTexture2D> SkillIcon;

	/** 스킬을 쓰는 동안 무기 오라(무기 데이터의 WeaponAuraEffect)를 켠다. 오라는 평소에는 꺼져 있다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|Effects")
	bool bShowWeaponAura = true;

	/** 강화 0단계(어빌리티 레벨 1)의 쿨다운(초). 0이면 쿨다운 없음. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|Cooldown", meta=(ClampMin=0, Units="s"))
	float Cooldown = 15.f;

	/** 강화 단계 하나마다 줄어드는 쿨다운(초). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|Cooldown", meta=(ClampMin=0, Units="s"))
	float CooldownReductionPerLevel = 0.5f;

	/** 강화로 줄어도 이 아래로는 안 내려간다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Skill|Cooldown", meta=(ClampMin=0, Units="s"))
	float MinCooldown = 5.f;

	/** 발동부터 내려찍을 때까지(그 뒤 BladeEffectLingerTime까지) 칼날에 붙는 검신 이펙트. 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TObjectPtr<UNiagaraSystem> SkillBladeEffect;

	/** 검신 이펙트 사용자 값 배율(이름 → 배율, User. 없이). 팩 이펙트가 거대 기계 칼에 비해 작거나 많을 때. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TMap<FName, float> BladeEffectParamScale;

	/** 검신·궤적 이펙트 길이 = 칼날 길이(BladeStartSocket~BladeEndSocket) x 이 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0.1))
	float BladeEffectLengthScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	FName BladeStartSocket = TEXT("weapon_start");

	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	FName BladeEndSocket = TEXT("weapon_end");

	/** 내려찍은 뒤 검신 이펙트가 더 남는 시간(실제 시간, 초). */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0, Units="s"))
	float BladeEffectLingerTime = 0.35f;

	/** 발동부터 내려찍을 때까지 발밑 오라. 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TObjectPtr<UNiagaraSystem> SkillBodyAura;

	/** 발밑 오라 크기(팩 오라는 사람 크기 기준이라 거대 기계에 맞춰 키운다). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0.1))
	float BodyAuraScale = 1.5f;

	/**
	 * 발밑 오라를 땅에 맞춘다: 켜 둔 동안 발밑으로 땅을 찾아 그 높이에 놓고 바닥 기울기에 맞춰 눕힌다(바라보는 방향은 그대로).
	 * 비탈에서 한쪽이 묻히거나 턱 끝에서 떠 보이지 않게 한다. 끄면 예전처럼 메시 원점에 똑바로 붙는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	bool bAlignBodyAuraToGround = true;

	/** 땅을 찾을 때 발밑(메시 원점)보다 얼마나 아래까지 볼지. 턱 아래 땅까지 닿게 정한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(EditCondition="bAlignBodyAuraToGround", ClampMin=0, Units="cm"))
	float BodyAuraGroundTraceDepth = 150.f;

	/**
	 * 기울기를 잴 때 발밑에서 앞·뒤·왼·오른쪽으로 떨어진 거리. 발밑 한 점만 보면 계단에서는 평평한 디딤판만 보여
	 * 오라가 눕지 않는다. 다섯 점(발밑 + 네 방향)의 높이로 평균 기울기를 구해 계단에서도 경사로처럼 눕힌다.
	 * 오라 크기에 맞춘 값(75cm). 0이면 발밑 한 점의 바닥 기울기만 쓴다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(EditCondition="bAlignBodyAuraToGround", ClampMin=0, Units="cm"))
	float BodyAuraGroundSampleRadius = 75.f;

	/** 땅에서 오라를 띄우는 높이(바닥에 파묻혀 깜빡이지 않게). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(EditCondition="bAlignBodyAuraToGround", Units="cm"))
	float BodyAuraGroundOffset = 2.f;

	/** 발동부터 내려찍은 직후(SwingTrailLingerTime)까지 칼날에 남는 휘두르기 궤적. 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TObjectPtr<UNiagaraSystem> SkillSwingTrail;

	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0, Units="s"))
	float SwingTrailLingerTime = 0.12f;

	/** 내려찍는 순간 칼끝 아래 땅에 터지는 이펙트들(타격 폭발·공간 왜곡·대지 균열 등). */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TArray<FknightSkillImpactEffect> ImpactEffects;

	/** 내려찍는 순간 슬로모션 배속과 길이(실제 시간). 길이 0이면 끔. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0.01, ClampMax=1))
	float ImpactSlowMoDilation = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category="Skill|FX", meta=(ClampMin=0, Units="s"))
	float ImpactSlowMoDuration = 0.12f;

	/** 슈퍼아머(State.SuperArmor) 동안 몸·파츠·무기에 입히는 겹치기 머티리얼. 비우면 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Skill|FX")
	TObjectPtr<UMaterialInterface> SuperArmorOverlayMaterial;

private:
	bool IsStanceMatching(const UAbilitySystemComponent* ASC) const;

	void StartSkillFx();
	void TickSkillFx();

	/** 발밑 오라를 발밑 땅 높이·기울기에 맞춘다(bAlignBodyAuraToGround). 땅이 없으면(공중) 메시 원점으로 돌려 둔다. */
	void AlignBodyAuraToGround();
	void SpawnImpactFx();
	void StopSkillFx();
	void SetSuperArmorOverlay(bool bActive);
	UMeshComponent* FindWeaponMesh() const;
	bool GetBladeAttach(const UMeshComponent* WeaponMesh, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const;
	/** 칼날 가운데에 칼날 방향(이펙트 +Z)으로 붙이고 User.SwordLength를 칼날 길이로 넣은 뒤 켠다. */
	UNiagaraComponent* SpawnOnBlade(UNiagaraSystem* System, const TMap<FName, float>& ParamScale) const;
	/** 몽타주에서 땅을 치는 위치: 첫 Ground Impact, 없으면 첫 Melee Area, 없으면 첫 Melee Trace가 끝나는 위치. 없으면 -1. */
	static float FindImpactPosition(const UAnimMontage* Montage);

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveBladeFX;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveBodyAuraFX;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ActiveSwingTrailFX;

	FTimerHandle SkillFxTimer;
	TWeakObjectPtr<UAnimMontage> ImpactMontage;
	float ImpactPosition = -1.f;
	bool bImpactDone = false;
	double ImpactRealTime = 0.0;
	TArray<TWeakObjectPtr<UMeshComponent>> OverlayMeshes;
	TWeakObjectPtr<UMaterialInterface> AppliedOverlay;

	void SetWeaponAuraActive(const FGameplayAbilityActorInfo* ActorInfo, bool bActive) const;
	static double GetWorldTime(const FGameplayAbilityActorInfo* ActorInfo);

	/**
	 * 쿨다운을 찾는 키: (ASC, 스킬을 준 무기 = 스펙의 SourceObject). 같은 무기의 한손·양손 스킬이 같은 키를 쓴다.
	 * SourceObject가 없으면(무기 없이 직접 준 스킬) 스펙 핸들로 따로 센다.
	 */
	using FCooldownKey = TPair<FObjectKey, FString>;
	static FCooldownKey MakeCooldownKey(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo);

	/**
	 * 쿨다운 끝 시각(월드 시간)과 길이. 엔진이 CDO와 인스턴스 어느 쪽에서 쿨다운을 물어도 같은 값을 보도록 정적 맵에 둔다.
	 */
	static TMap<FCooldownKey, TPair<double, float>> CooldownEnds;
};
