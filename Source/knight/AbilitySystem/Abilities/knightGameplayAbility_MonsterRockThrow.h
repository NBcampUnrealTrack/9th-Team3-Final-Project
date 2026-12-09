#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAttack.h"
#include "Monster/knightMonsterCrystal.h"
#include "knightGameplayAbility_MonsterRockThrow.generated.h"

class AknightMonsterCharacterBase;
class UAbilityTask_Repeat;
class UAnimMontage;
class USoundBase;

/**
 * 바위 던지기(흑관). 몬스터 앞 공중에서 바위 조각이 동굴 벽 쪽에서 날아와 뭉쳐 기믹 바위(AknightMonsterCrystal)가 되고,
 * 타깃 쪽으로 돌며 공중에서 격렬하게 흔들리다가, 균열이 번쩍이는 섬광(팀 공통 공격 예고)과 함께 조준이 고정되고,
 * LaunchTime(앞발 휘두르기)에 조준점을 향해 곧게 쏘아진다. 날아오며 플레이어를 들이받고, 땅에 박힌 바위는 그대로
 * 엄폐·오염·폭발 기믹이 된다. 공중 투척 변형도 같은 바위 생성·회수·발사 처리를 쓴다.
 *
 * - 시간 순서: LiftTime 뭉치기 시작 → (Form.FormTime) 조준·흔들림 → LaunchTime - FlashTime 섬광·조준 고정 → LaunchTime 발사.
 * - 착지 예상 지점은 그리지 않는다. 흔들림과 섬광, 예고음으로 읽는다.
 * - 발사 전에 공격이 끊기면 바위는 부서져 사라진다.
 * - 상한에 도달하면 발사 후 착지한 바위 중 정상 바위, 오염 바위 순으로 오래된 것부터 회수한다.
 * - 시각은 몬스터 시간(히트스톱 반영)으로 잰다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterRockThrow : public UknightGameplayAbility_MonsterAttack
{
	GENERATED_BODY()

public:
	const FknightThrownRockForm& GetRockForm() const { return Form; }
	const FknightThrownRockImpact& GetRockImpact() const { return Impact; }

	UknightGameplayAbility_MonsterRockThrow(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const override;
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 이 어빌리티의 바위 설정을 재사용하는 공격에서도 상한과 회수 규칙을 거친다. */
	bool CanFormRock(const AknightMonsterCharacterBase& Monster) const;
	AknightMonsterCrystal* FormRock(AknightMonsterCharacterBase& Monster, const FVector& Center) const;
	FVector FlashRock(const AknightMonsterCharacterBase& Monster, AknightMonsterCrystal& Formed, int32& WarningId) const;
	bool LaunchRock(AknightMonsterCharacterBase& Monster, AknightMonsterCrystal& Thrown, const FVector& Aim,
		const UGameplayAbility& SourceAbility) const;
	static void StopRockWarning(UWorld* World, int32& WarningId);
	float GetFlashTime() const { return FlashTime; }

protected:
	virtual FknightMeleeHitParams* GetEditableHitParams() override { return &Impact.HitParams; }

	/** 연출용. 어빌리티가 끝나면 멈춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation")
	TObjectPtr<UAnimMontage> Montage;

	/** 발동부터 몽타주를 틀기까지. 바위가 뭉치고 흔들리는 동안 버티고 서 있다가 발사에 맞춰 휘두르게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Presentation", meta=(ClampMin=0, Units="s"))
	float MontageDelay = 0.f;

	/** 던질 바위. 발동마다 하나를 고른다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock")
	TArray<TSubclassOf<AknightMonsterCrystal>> RockClasses;

	/** 바위가 뭉칠 자리 아래 바닥(몬스터 로컬, X가 정면). Y는 크기만 쓰고 타깃이 있는 쪽으로 치우친다. 발동할 때 정하고 몸이 돌아도 그 자리에 있다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock")
	FVector LiftOffset = FVector(300.f, 800.f, 0.f);

	/** 뭉친 바위 바닥이 땅에서 떨어진 높이. */
	UPROPERTY(EditDefaultsOnly, Category="Rock", meta=(ClampMin=0, Units="cm"))
	float HoverHeight = 1100.f;

	/** 발동부터 조각이 날아오기 시작하기까지. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing", meta=(ClampMin=0, Units="s"))
	float LiftTime = 0.f;

	/** 발동부터 발사까지(앞발을 휘두르는 순간). 뭉치기(Form.FormTime)와 섬광(FlashTime)이 그 안에 들어가야 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing", meta=(ClampMin=0, Units="s"))
	float LaunchTime = 3.4f;

	/** 발사 직전 균열이 번쩍이는 시간. 섬광이 시작될 때 타깃 몸통으로 조준을 고정하고 팀 공통 공격 예고를 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing", meta=(ClampMin=0.05, Units="s"))
	float FlashTime = 0.5f;

	/** 섬광 동안 바위에 띄우는 공통 공격 예고(반짝임·불씨·예고음). 소켓은 비우고 Offset은 바위 메시 로컬로 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing")
	FknightAttackWarningSettings FlashWarning;

	/** 발사 뒤 어빌리티가 끝나기까지. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing", meta=(ClampMin=0, Units="s"))
	float RecoveryTime = 1.f;

	/** 발사 전까지 몸을 타깃 쪽으로 돌리는 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Timing", meta=(ClampMin=0, Units="deg"))
	float AimTurnRate = 90.f;

	/** 뭉치기와 조준 흔들림. */
	UPROPERTY(EditDefaultsOnly, Category="Rock")
	FknightThrownRockForm Form;

	/** 날아가 부딪힐 때의 판정과 연출. */
	UPROPERTY(EditDefaultsOnly, Category="Rock")
	FknightThrownRockImpact Impact;

	/** 뭉치거나 날아가는 바위를 포함한 투척 바위의 동시 상한. */
	UPROPERTY(EditDefaultsOnly, Category="Rock", meta=(ClampMin=1))
	int32 MaxThrownRocks = 3;

	/** 전체 바위 상한. 다시 솟아날 맵 배치 바위의 자리도 센다. 0이면 투척 바위 상한만 적용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock", meta=(ClampMin=0))
	int32 MaxTotalActiveRocks = 0;

	/** 던진 바위가 남아 있는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Rock", meta=(ClampMin=0.1, Units="s"))
	float RockLifetime = 30.f;

	/** 마지막 체력 문턱에 사용하는 좌·중·우 3발 일제 투척. */
	UPROPERTY(EditDefaultsOnly, Category="Rock")
	bool bRockBarrage = false;

	/** 발사 순간 바위에서 재생한다. */
	UPROPERTY(EditDefaultsOnly, Category="Rock|Presentation")
	TObjectPtr<USoundBase> LaunchSound;

private:
	UFUNCTION()
	void HandleTick(int32 ActionNumber);
	void PlayMontage();
	bool Lift();
	void Flash();
	void Throw();
	/** 새 투척에 필요한 회수 대상을 고른다. 자리를 만들 수 없으면 false다. */
	bool FindRocksToReclaim(const AknightMonsterCharacterBase& Monster, int32 RequiredSlots, TArray<AknightMonsterCrystal*>& OutRocks) const;
	bool HasRockSlots(const AknightMonsterCharacterBase& Monster, int32 RequiredSlots) const;
	void ReclaimRocks(const AknightMonsterCharacterBase& Monster, const TArray<AknightMonsterCrystal*>& RocksToReclaim) const;
	void StartRockWarning(AknightMonsterCrystal& Formed, int32& WarningId) const;
	FVector FindGround(const FVector& Location) const;

	struct FBarrageShot
	{
		TWeakObjectPtr<AknightMonsterCrystal> Rock;
		FVector Aim = FVector::ZeroVector;
		FVector PathStart = FVector::ZeroVector;
		FVector Landing = FVector::ZeroVector;
		int32 WarningId = 0;
		bool bHasAim = false;
		bool bLaunched = false;
	};

	bool LiftBarrage(AknightMonsterCharacterBase& Monster);
	bool FlashBarrage(const AknightMonsterCharacterBase& Monster);
	bool TryBarrageAim(FBarrageShot& Shot, const FVector& Aim) const;
	bool ThrowBarrage(AknightMonsterCharacterBase& Monster);
	bool IsBarrageSettled();
	void FinishBarrageWithoutVolley(const TCHAR* Reason);

	TArray<FBarrageShot, TInlineAllocator<3>> BarrageShots;
	FVector BarrageForward = FVector::ForwardVector;
	double BarrageFlightDeadline = 0.0;

	TWeakObjectPtr<AknightMonsterCrystal> Rock;
	TWeakObjectPtr<UAbilityTask_Repeat> TickTask;
	FVector LiftLocation = FVector::ZeroVector;
	FVector AimPoint = FVector::ZeroVector;
	int32 FlashWarningId = 0;
	float Elapsed = 0.f;
	bool bMontageStarted = false;
	bool bLifted = false;
	bool bFlashed = false;
	bool bThrown = false;
};
