#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MeleeAttack.h"
#include "NativeGameplayTags.h"
#include "UObject/ObjectKey.h"
#include "knightGameplayAbility_WeaponSkill.generated.h"

class UAbilitySystemComponent;
class UTexture2D;

namespace knightWeaponSkill
{
	/** 무기 스킬 입력(E). 입력 설정(DA_Knight_InputConfig)에서 IA_WeaponSkill과 묶고, 무기 어빌리티 세트의 스킬 두 개가 이 태그를 쓴다. */
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Skill);

	/** 무기 스킬 식별자. Ability.Attack 아래라서 공격과 같은 스탠스 행동 에너지 보정을 받는다. */
	KNIGHT_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Skill);
}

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

private:
	bool IsStanceMatching(const UAbilitySystemComponent* ASC) const;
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
