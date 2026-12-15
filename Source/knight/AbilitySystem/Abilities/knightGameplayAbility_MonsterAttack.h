#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightAttackWarningSubsystem.h"
#include "Monster/knightMonsterGuardPushComponent.h"
#include "knightGameplayAbility_MonsterAttack.generated.h"

class UknightAbilityTask_FrameTick;
class ACharacter;
class UAnimMontage;
struct FknightMeleeHitParams;
struct FknightParryTellTarget;

class UAbilitySystemComponent;

UENUM(BlueprintType)
enum class EknightTargetAirborneRule : uint8
{
	Any,
	/** 대공 기술. */
	OnlyAirborne,
	/** 날고 있는 플레이어에게는 빗나가는 지상 기술. */
	OnlyGrounded
};

/** 타깃이 몬스터의 어느 쪽에 있어야 고를 수 있는지. 한쪽으로 움직이며 치는 기술(옆구르기)에 쓴다. */
UENUM(BlueprintType)
enum class EknightTargetSide : uint8
{
	Any,
	Left,
	Right
};

/** 몬스터가 공격을 고를 수 있는 조건과, 사용 가능한 공격 중에서 뽑힐 확률. */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightMonsterAttackSelection
{
	GENERATED_BODY()

	/** 몬스터와 타깃 원점 사이의 수평 거리. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="cm"))
	float MinRange = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="cm"))
	float MaxRange = 600.f;

	/** 몬스터 정면과 타깃 사이 |yaw|의 최댓값. 180이면 모든 방향을 허용한다(꼬리 휩쓸기, 회전 공격). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float MaxAngle = 60.f;

	/** 몬스터 정면과 타깃 사이 |yaw|의 최솟값. 타깃이 옆이나 뒤에 있을 때만 쓰는 기술(꼬리 휩쓸기)에 쓴다. 0이면 정면도 허용. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float MinAngle = 0.f;

	/**
	 * Any가 아니면 타깃이 이쪽에 있을 때만 고를 수 있다(MinAngle·MaxAngle은 그쪽 각도에 적용). 몸을 돌리면 의미가 없는 기술이라
	 * 각도를 무시하는 선택(bIgnoreAngle)에서도 각도와 방향을 검사한다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection")
	EknightTargetSide TargetSide = EknightTargetSide::Any;

	/** 지금 사용 가능한 공격들 사이의 상대 확률. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0))
	float Weight = 1.f;

	/** 발동 후 이 공격을 다시 고를 수 있을 때까지의 시간(초). 기술 패턴이 단조롭지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="s"))
	float Cooldown = 0.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection")
	EknightTargetAirborneRule AirborneRule = EknightTargetAirborneRule::Any;

	/**
	 * 타깃이 등 뒤(타기팅 컴포넌트의 BehindAngle)에 이 시간(초) 이상 머물러야 고를 수 있다. 0이면 보지 않는다.
	 * 등 뒤에 숨어 있는 플레이어를 응징하는 뒤쪽 공격(꼬리 휩쓸기)에 쓴다. 바로 쓰지 않아서 돌아서는 동안 공격할 틈이 남는다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="s"))
	float MinTargetBehindTime = 0.f;

	/** 몬스터가 마지막으로 맞은 뒤 이 시간(초)이 지나야 고를 수 있다. 0이면 보지 않는다. 공격하는 동안 맞지 않았을 때만 쓰는 행동(물러나기)에 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="s"))
	float MinTimeSinceHit = 0.f;

	/** 조우 후 이 시간(초)이 지나야 고를 수 있다. 0이면 보지 않는다. 조우 직후 패턴 봉인에 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(ClampMin=0, Units="s"))
	float MinTimeSinceEngage = 0.f;

	/** 켜면 AI가 직접 고르지 않고 다른 공격의 연계(FollowUpAttacks)로만 나온다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection")
	bool bOnlyAsFollowUp = false;

	/** 몬스터에 이 태그가 모두 있어야 한다(분노 전용 기술이면 State.Monster.Enraged). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(Categories="State"))
	FGameplayTagContainer RequiredOwnerTags;

	/** 몬스터에 이 태그가 하나도 없어야 한다(탈진 상태에서 쓰기엔 무거운 기술이면 State.Monster.Exhausted). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Selection", meta=(Categories="State"))
	FGameplayTagContainer BlockedOwnerTags;
};

/** 공격 선택에 쓰는 현재 상황 정보. Make로 만든다. */
struct KNIGHT_API FknightMonsterAttackContext
{
	const UAbilitySystemComponent* MonsterASC = nullptr;
	const AActor* Monster = nullptr;
	const AActor* Target = nullptr;
	bool bHasTarget = false;
	/** 원거리 견제를 정해진 횟수만큼 잇달아 썼다(AknightMonsterCharacterBase::MustApproach). 원거리 견제 공격은 고를 수 없다. */
	bool bMustApproach = false;
	/** 원거리 견제 공용 쿨타임(MonsterDefinition::RangedHarassCooldown) 중이다. 대상 공격(UsesRangedHarassCooldown)은 연계로도 고를 수 없다. */
	bool bRangedHarassOnCooldown = false;
	float Distance = 0.f;
	/** 타깃까지의 부호 있는 yaw(도). */
	float AngleToTarget = 0.f;
	/** 각도 조건(MinAngle, MaxAngle)을 검사하지 않는다. 발동 전에 몸을 돌리는 흐름에서 쓴다. */
	bool bIgnoreAngle = false;
	bool bTargetAirborne = false;
	/** 타깃이 등 뒤에 계속 머문 시간(초). */
	float TargetBehindTime = 0.f;
	/** 몬스터가 마지막으로 맞은 뒤 지난 시간(초). 맞은 적이 없으면 아주 큰 값이다. */
	float TimeSinceHit = UE_BIG_NUMBER;
	/** 첫 조우 후 지난 시간(초). 몬스터 참조가 없는 합성 컨텍스트에서는 제한에 걸리지 않도록 아주 큰 값이다. */
	float TimeSinceEngage = UE_BIG_NUMBER;
	double WorldTime = 0.0;

	static FknightMonsterAttackContext Make(const AActor* Monster, const AActor* Target);
};

/**
 * StateTree의 Knight Activate Ability Task가 고르는 몬스터 공격의 베이스 클래스. 하위 클래스 하나가 기술 하나이고,
 * Selection이 사용 가능 조건과 뽑힐 확률을 정하므로 기술 구성은 어빌리티별로 조정한다.
 *
 * 어빌리티는 액터마다 인스턴스가 만들어지므로 쿨다운은 인스턴스에서 관리한다.
 */
UCLASS(Abstract)
class KNIGHT_API UknightGameplayAbility_MonsterAttack : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MonsterAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 현재 상황에서의 선택 가중치. 이 공격을 고르면 안 될 때는 0이다. */
	virtual float GetSelectionWeight(const FknightMonsterAttackContext& Context) const;

	/** Selection.Cooldown이 끝나 이 공격을 다시 쓸 수 있을 때까지 남은 시간(초). 준비되었으면 0이다. */
	virtual float GetCooldownRemaining(double WorldTime) const;

	/** 마지막으로 발동한 시각(월드 초). 한 번도 쓰지 않았으면 아주 작은 값이다. */
	double GetLastActivationTime() const { return LastActivationTime; }

	const FknightMonsterAttackSelection& GetSelection() const { return Selection; }

	/**
	 * 실제로 쓰는 최소 거리. MinRangeFromAttack이 있으면 그 공격의 MaxRange, 없으면 Selection.MinRange다.
	 * 거리 판정은 Selection.MinRange 대신 이것을 쓴다.
	 */
	float GetMinRange() const;

	/** At a tutorial windup cue, can the upcoming hit reach the defender at its current position? */
	virtual bool PredictGuardContact(const ACharacter& Defender) const { return false; }

	/** 공격 판정이 없는 이동 행동(옆걸음, 물러나기)이면 false. 공중 턴의 공격 횟수에 세지 않는다. */
	virtual bool CountsAsAttack() const { return true; }

	/**
	 * 패링 예고(UknightParryTellSubsystem)에 쓸 다음 타격: 지금부터 남은 몬스터 시간과 달아오를 부위. 알릴 타격이 없으면 false.
	 * 근접 공격은 몽타주의 판정 구간, 범위 공격은 Impacts로 정한다.
	 */
	virtual bool GetParryTell(FknightParryTellTarget& Out) const { return false; }

	/** 지금 패링 예고를 띄워도 되는가: 패링할 수 있는 공격이고, 가드·패링 불가 경고(Warning)나 분노 중 패링 불가가 걸려 있지 않다. */
	bool IsParryTellAllowed() const;

	/**
	 * 튜토리얼 분노 첫 공격으로 구르기를 가르치는 공격이면, DiveApproach 지점을 알린 뒤 맞을 때까지의 시간(초). 아니면 음수.
	 * 튜토리얼은 이 시간 동안 구르기 안내를 띄운다(도약 내리꽂기, 돌진).
	 */
	virtual float GetRollLessonDuration() const { return -1.f; }

	/** 실행 중인 이 공격이 DiveApproach를 알린 뒤 실제로 맞을 때까지 남은 시간(초). 기본은 GetRollLessonDuration. */
	virtual float GetRollLessonSecondsToImpact() const { return GetRollLessonDuration(); }

	/**
	 * 원거리 견제로 집계하는가. 기본은 Ability.Attack.Ranged이고 Ability.Attack.Approach가 아닌 공격이다.
	 * 몬스터 정의의 MaxRangedAttackStreak만큼 잇달아 쓰면 다가갈 때까지 고르지 않는다.
	 */
	virtual bool IsRangedHarass() const;

	/**
	 * 원거리 견제 공용 쿨타임(MonsterDefinition::RangedHarassCooldown)의 대상인가. 원거리 견제 중 옆·뒤 전용(MinAngle > 0)
	 * 공격은 자리를 응징하는 공격이라 뺀다. IsRangedHarass는 MaxRangedAttackStreak가 쓰므로 따로 둔다.
	 */
	bool UsesRangedHarassCooldown() const;

	/**
	 * 몬스터 몸에서 Target으로 가는 선(위에서 본)을 땅에 선 기믹 바위가 가로막는가.
	 * 근접·돌진·도약 판정에서 물리 엄폐를 확인한다.
	 * 공중에 뜬 몬스터(State.Monster.Airborne)는 바위 위에서 치므로 막지 않는다.
	 */
	bool IsBlockedByRock(const AActor& Target) const;

	/**
	 * 이 공격이 끝난 뒤 쉬지 않고 바로 이어 쓸 공격을 FollowUpAttacks에서 고른다. Selection 조건(사거리·각도·태그)은 보되
	 * 쿨다운은 보지 않는다. 연계가 없으면 AfterAttackMoves에서 고른다. 이어 쓸 게 없으면 무효 핸들.
	 * 이번 발동이 연속 패링의 앞 타로 패링당했으면 확률 없이 ParriedFollowUpAttacks에서 먼저 고른다.
	 */
	FGameplayAbilitySpecHandle PickFollowUp(UAbilitySystemComponent& ASC, const FknightMonsterAttackContext& Context) const;
	bool HasFollowUps() const { return !FollowUpAttacks.IsEmpty() || !AfterAttackMoves.IsEmpty() || !ParriedFollowUpAttacks.IsEmpty(); }
	/** 연계로 나온 뒤에도 다음 연계를 잇는가(bChainFollowUps). */
	bool ChainsFollowUps() const { return bChainFollowUps && HasFollowUps(); }

	/**
	 * 쉬는 동안의 이동 행동(Knight Rest)으로 고를 때의 가중치. Selection 조건과 쿨다운은 보고, bOnlyAsFollowUp은 보지 않는다
	 * (연계·휴식 전용 이동 행동이 공격 상태나 간 보기 상태에서 따로 뽑히지 않게 bOnlyAsFollowUp을 켜 둘 수 있다).
	 */
	float GetRestMoveWeight(const FknightMonsterAttackContext& Context) const { return GetSelectionWeightInternal(Context, true); }

	/**
	 * 지금 발동하면 시작할 때 몸을 돌리는가(StartTurnYaw, bStartTurnToTarget, bAutoFaceTarget). 돌면 true이고, OutYawOffset은
	 * 바라볼 방향을 타깃 방향에서 튼 각도(StartTurnYaw)다. StateTree가 큰 회전을 회전 몽타주로 먼저 돌 때 쓴다.
	 */
	bool WillTurnAtStart(float& OutYawOffset) const;

	/**
	 * 진행 중인 초동 회전(StartTurn)이 앞으로 TimeFromNow(초) 동안 추가로 돌 예상 yaw 각도(도)를 반환한다.
	 */
	float PredictRemainingStartTurnYaw(const AActor& Target, float TimeFromNow) const;

	/**
	 * 탈진(State.Monster.Exhausted) 중에는 어떤 공격도 시작하지 않는다. 이미 시작한 공격은 끝까지 한다.
	 * ActivationBlockedTags는 BP와 몬스터 생성기가 부위 파괴 태그로 통째로 덮어쓰므로 여기서 검사한다.
	 */
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** 직전 공격이 예약한 반격 후 첫 공격. 이동 행동은 이 예약을 소비하지 않는다. */
	bool bCounterFollowup = false;

	/**
	 * 연속 패링: 판정 직전에 이 히트가 앞 타(bParryContinuesAttack)인지, 앞 타를 모두 패링한 마지막 타(bParryChainFinish)인지 채운다.
	 * 앞 타는 판정 구간이 bParryContinues이거나, ParriedFollowUpAttacks 중 지금 이어 쓸 공격이 있을 때다.
	 * 이어 쓸 공격이 없으면(사거리·각도 밖) 평소처럼 패링 경직이 나도록 앞 타로 치지 않는다.
	 */
	void PrepareChainParry(FknightMeleeHitParams& Params, const class UknightMeleeTraceComponent* Trace) const;
	/** 판정 결과를 몬스터의 연속 패링 기록에 남기고, 앞 타가 패링당했으면 공격이 끝난 뒤 ParriedFollowUpAttacks로 잇게 한다. */
	void NoteChainParryOutcome(EknightHitOutcome Outcome, const FknightMeleeHitParams& Params);

	/** 이번 발동에서 연속 패링의 앞 타(판정 구간 플래그가 아닌 공격 단위)가 패링당했다. */
	bool bChainParried = false;

	void FinishFollowupDamage();
	void StopStartTurn();
	/** 발동할 때 시작한 몸 돌리기(StartTurn)가 아직 진행 중인가. */
	bool IsStartTurning() const;

	UPROPERTY(EditDefaultsOnly, Category="Selection")
	FknightMonsterAttackSelection Selection;

	/**
	 * 지정하면 이 공격의 최소 거리를 그 공격의 MaxRange로 쓴다(Selection.MinRange는 무시). 근접 장판기가 닿는 곳까지는
	 * 장판기가, 그 바깥부터는 이 공격이 맡게 해서, 한쪽 사거리만 바꿔도 경계가 함께 움직인다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Selection")
	TSubclassOf<UknightGameplayAbility_MonsterAttack> MinRangeFromAttack;

	/**
	 * 가드·패링 불가 공격의 예고(#198). 켜면 예비 동작부터 첫 판정까지 플레이어 HUD에 경고 마커를 띄우고 공격 부위에 섬광·불씨를 붙인다.
	 * 첫 판정 시각은 하위 클래스가 자기 타이밍 값(WindupTime, 판정 노티파이 등)으로 정해 StartAttackWarning에 넘긴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Warning")
	FknightAttackWarningSettings Warning;

	/**
	 * 켜면 분노(State.Monster.Enraged) 중에는 이 공격을 패링할 수 없고, Warning이 꺼져 있어도 Warning의 소켓·불씨 크기로 예고를 띄운다.
	 * 평소에는 HitParams 설정 그대로다(흑관: 평소 패링되는 앞발 내려찍기가 분노 중에는 패링 불가).
	 * 근접·범위·투사체 공격(HitParams를 가진 하위 클래스)에서 동작한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Warning")
	bool bUnparryableWhenEnraged = false;

	/** 하위 클래스의 피격 설정(HitParams). bUnparryableWhenEnraged가 발동마다 패링 가능 여부를 바꾼다. 없으면 nullptr. */
	virtual FknightMeleeHitParams* GetEditableHitParams() { return nullptr; }

	/** Warning이 켜져 있으면 예고를 시작한다. TimeToHit은 지금부터 첫 판정까지의 몬스터 시간(초)이고, 다 차면 예고가 저절로 끝난다. */
	void StartAttackWarning(float TimeToHit);
	/** 판정 전에 공격이 바뀌거나 끊길 때 예고를 끈다. EndAbility에서도 부른다. */
	void StopAttackWarning();

	/**
	 * 발동하면 타깃 방향에서 이 각도(도)만큼 틀어진 쪽으로 몸을 돌린다. 양수는 오른쪽, 음수는 왼쪽, 0이면 돌지 않는다.
	 * 정면이 아닌 쪽을 치는 공격이 타깃을 판정 안에 두도록 쓴다(오른쪽 앞을 덮는 공격이면 -45: 왼쪽으로 몸을 틀어
	 * 타깃이 오른쪽 앞에 오게 한다). 회전은 몸을 다 돌리거나 StartTurnMaxTime이 지나면 멈춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn", meta=(ClampMin=-180, ClampMax=180, Units="deg"))
	float StartTurnYaw = 0.f;

	/**
	 * 켜면 StartTurnYaw가 0이어도 발동할 때 타깃 쪽으로 돈다. AI가 공격 전에 몸을 돌려 주지 않는 연계(FollowUpAttacks)로
	 * 나오는 공격이 옆을 보고 발동하지 않게 한다. 이미 타깃을 보고 있으면 바로 끝난다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn")
	bool bStartTurnToTarget = false;

	/**
	 * 켜면 실행 중에 State.Monster.HoldPosition을 붙여 제자리를 지킨다: StateTree는 반응 때처럼 기다리고(추격·회전·다른 공격 없음),
	 * 이동 컴포넌트는 걷기와 회전을 막는다. 몽타주의 루트 모션은 그대로 재생된다. 분노 마무리처럼 StateTree 밖에서
	 * 발동해 StateTree가 붙잡아 두지 않는 긴 기술에 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	bool bHoldPosition = false;

	/**
	 * 0보다 크면 첫 타격(GetRootMotionFitTime) 순간에 남은 루트 모션 이동을 타깃까지 남은 거리에 맞춰 줄인다: 남은 전진 거리가
	 * (타깃 거리 - RootMotionReach)보다 길면 그 비율로 이동 배율(AnimRootMotionTranslationScale)을 낮춘다. 늘리지는 않는다.
	 * 철산처럼 타격 뒤 회복 동작에서 수 미터를 걸어 나가는 애니가 타깃을 지나쳐 버리지 않게 한다. 타격 전 거리는 돌진(Lunge)이 좁힌다.
	 * 어빌리티가 끝나면 1로 돌린다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Root Motion", meta=(ClampMin=0, Units="cm"))
	float RootMotionReach = 0.f;

	/**
	 * 켜면 어빌리티 동안 몽타주의 애니 루트 모션을 쓰지 않는다(포즈는 제자리, 몸은 코드가 옮긴다). 엔진은 애니 루트 모션이 있으면
	 * 루트 모션 힘(돌진·도약 궤적)을 무시하므로, 몸을 코드로 옮기는 공격이 루트 모션 애니(철산)를 쓸 때 켠다.
	 * 근접 공격의 Lunge·Recoil은 이 값과 상관없이 힘이 걸린 동안만 애니 루트 모션을 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Root Motion")
	bool bIgnoreAnimRootMotion = false;

	/** 애니 루트 모션을 끈다(겹쳐 불러도 되고 Pop과 짝을 맞춘다). EndAbility가 남은 것을 되돌린다. */
	void PushIgnoreAnimRootMotion();
	UFUNCTION()
	void PopIgnoreAnimRootMotion();

	/** RootMotionReach가 쓰는 몽타주(하위 클래스의 공격 몽타주). 없으면 nullptr. */
	virtual const UAnimMontage* GetRootMotionMontage() const { return nullptr; }
	/** RootMotionReach가 거리를 맞추는 몽타주 시각(첫 타격). 0 이하면 발동하자마자 몽타주 전체 이동을 맞춘다. */
	/** 남은 루트모션을 맞출 몽타주 위치(첫 타격). 음수면 맞추지 않는다. */
	virtual float GetRootMotionFitTime() const { return -1.f; }

	/**
	 * 정면 공격(옆·뒤 전용이 아니고 둘레 전체를 덮지 않는 공격)이 발동할 때 타깃이 AutoFaceMinAngle 이상 벗어나 있으면
	 * bStartTurnToTarget처럼 타깃 쪽으로 돈다. 목이 타깃을 따라보는(Look At) 이동 행동 뒤에 몸이 덜 돈 채 바로 공격이 나오면
	 * 머리만 타깃을 보고 공격은 몸 정면으로 나가 빗나가기 때문이다. 이동 행동, 공중 상태에서는 돌지 않는다.
	 * 직접 조준하며 움직이는 공격(돌진, 도약, 활공 등)은 생성자에서 끈다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn")
	bool bAutoFaceTarget = true;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn", meta=(ClampMin=0, ClampMax=90, Units="deg", EditCondition="bAutoFaceTarget"))
	float AutoFaceMinAngle = 8.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn", meta=(ClampMin=1, EditCondition="StartTurnYaw != 0 || bStartTurnToTarget || bAutoFaceTarget"))
	float StartTurnRate = 180.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Turn", meta=(ClampMin=0, Units="s", EditCondition="StartTurnYaw != 0 || bStartTurnToTarget"))
	float StartTurnMaxTime = 0.5f;

	/**
	 * 이 공격이 끝나면 쉬는 시간 없이 바로 이어 쓸 공격 후보(연계). 지금 쓸 수 있는 것 중 Selection.Weight로 하나를 고른다.
	 * 자기 자신을 넣으면 한 번 더 쓴다(연타). 이어서 쓴 공격의 연계는 다시 잇지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp")
	TArray<TSubclassOf<UknightGameplayAbility_MonsterAttack>> FollowUpAttacks;

	/**
	 * 켜면 이 공격이 연계로 나왔을 때도 자기 FollowUpAttacks를 잇는다(분노 광란처럼 여러 단계를 잇는 연타). 끄면 연계는 한 단계에서 멈춘다.
	 * 끝없이 돌지 않게 마지막 단계는 FollowUpAttacks를 비운다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp")
	bool bChainFollowUps = false;

	/** 몬스터에 이 태그가 모두 있으면 FollowUpChance로, 아니면 FollowUpChanceWithoutTags로 잇는다(잔향은 공명해방 State.Monster.Enraged). 비우면 항상 FollowUpChance. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp")
	FGameplayTagContainer FollowUpRequiredTags;

	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp", meta=(ClampMin=0, ClampMax=1))
	float FollowUpChance = 1.f;

	/** FollowUpRequiredTags가 모두 있지는 않을 때(잔향은 공명해방 전) 잇는 확률. 0이면 잇지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp", meta=(ClampMin=0, ClampMax=1))
	float FollowUpChanceWithoutTags = 0.f;

	/**
	 * 연계가 나오지 않았을 때 이 공격 뒤에 바로 쓸 이동 행동 후보(물러나기 등). FollowUpRequiredTags·FollowUpChance를 보지 않고
	 * 각자의 Selection 조건(예: MinTimeSinceHit)만 본다. 연계 전용으로 두려면 그쪽 Selection.bOnlyAsFollowUp을 켠다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp")
	TArray<TSubclassOf<UknightGameplayAbility_MonsterAttack>> AfterAttackMoves;

	/**
	 * 연속 패링: 이 공격이 패링당하면 경직 대신 이 중 하나로 바로 잇는다(FollowUpChance와 상관없이). 비우면 평소처럼 경직.
	 * 이어 쓸 공격이 Selection 조건(사거리·각도) 밖이면 그 패링은 평소처럼 경직을 낸다.
	 * 이어지는 공격(마지막 타)은 자기 판정을 그대로 두어 패링하면 경직이 나게 한다.
	 * 한 몽타주 안의 연타는 대신 판정 구간(Knight Melee Trace)의 bParryContinues를 켠다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp")
	TArray<TSubclassOf<UknightGameplayAbility_MonsterAttack>> ParriedFollowUpAttacks;

	/**
	 * 연속 패링: 앞 타가 패링당하면 플레이어가 밀려난 만큼 다시 밀고 들어온다(최대 이 거리, 0이면 끔).
	 * 패링 순간의 타깃 거리로 돌아갈 만큼만 움직이므로 그때보다 가까이 붙지 않는다.
	 * 판정 구간 bParryContinues로 정한 앞 타와 ParriedFollowUpAttacks로 정한 앞 타 모두에 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Chain Parry", meta=(ClampMin=0, Units="cm"))
	float ChainParryAdvanceMaxDistance = 0.f;

	/** 패링부터 전진 시작까지(실제 초). 패링 히트스톱과 플레이어가 밀려나는 시간이 끝난 뒤로 둔다(그 전에 재면 벌어진 거리가 없다). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Chain Parry", meta=(ClampMin=0, Units="s", EditCondition="ChainParryAdvanceMaxDistance > 0"))
	float ChainParryAdvanceDelay = 0.15f;

	/** 전진에 걸리는 시간. 애니메이션 루트 모션에 더해지고, 앞 공격이 끝나 다음 공격으로 넘어가도 이어진다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Chain Parry", meta=(ClampMin=0.05, Units="s", EditCondition="ChainParryAdvanceMaxDistance > 0"))
	float ChainParryAdvanceDuration = 0.3f;

	/**
	 * 0보다 크면 AdvanceStartTime ~ AdvanceEndTime 동안 타깃 쪽으로 최대 이만큼 밀고 들어가며 친다(공격 전진).
	 * 애니메이션 루트 모션을 끄지 않고 그 위에 더하므로(가산), 제자리에서 휘두르는 애니에도 몸무게가 실린 전진이 생긴다.
	 * 거리는 전진을 시작할 때 타깃까지 남은 거리에서 AdvanceStopDistance를 뺀 만큼이라, 이미 붙어 있으면 움직이지 않는다.
	 * 공격이 끝나거나 끊기면(경직·패링) 그 자리에서 멈춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Advance", meta=(ClampMin=0, Units="cm"))
	float AdvanceMaxDistance = 0.f;

	/** 전진을 멈출 타깃과의 거리(몬스터 중심 기준). 판정이 닿는 거리보다 조금 짧게 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Advance", meta=(ClampMin=0, Units="cm", EditCondition="AdvanceMaxDistance > 0"))
	float AdvanceStopDistance = 700.f;

	/** 발동부터 몬스터 시간 초(광폭 시간 배율이 걸리면 실제로는 더 빨리 온다). Play Rate 구간이 있으면 줄어든 시간으로 적는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Advance", meta=(ClampMin=0, Units="s", EditCondition="AdvanceMaxDistance > 0"))
	float AdvanceStartTime = 0.f;

	/** 판정 순간 무렵에 끝나게 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Advance", meta=(ClampMin=0, Units="s", EditCondition="AdvanceMaxDistance > 0"))
	float AdvanceEndTime = 0.5f;

	/** 연계가 나오지 않았을 때 AfterAttackMoves를 쓸 확률. 낮추면 공격 뒤 그 자리에 남아 반격할 틈이 생긴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|FollowUp", meta=(ClampMin=0, ClampMax=1))
	float AfterAttackMoveChance = 1.f;

	/**
	 * 이 공격을 가드로 막았을 때의 반응(밀리는 거리, 가드 브레이크). 거리는 몬스터의 UknightMonsterGuardPushComponent에서 정한다.
	 * 공격 무게 단계(히트스톱)와 맞춘다: 지속형 0.04 / 약 0.06 / 중 0.08 / 강 0.10 / 최강 0.12.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Guard")
	EknightMonsterGuardReaction GuardReaction = EknightMonsterGuardReaction::Light;

	/** 가드로 막힌 타격이면 GuardReaction만큼 밀어낸다. ExistingPushDistance보다 멀게 밀었으면 true(부른 쪽은 자기 가드 넉백을 걸지 않는다). */
	bool HandleGuardPush(AActor& Target, EknightHitOutcome Outcome, float ExistingPushDistance = 0.f) const;

	/**
	 * 구체 판정(Center, Radius)이 이번 공격에 맞지 않은 플레이어 몸 가까이(몬스터 정의 NearMissMargin)를 지나가면 바람 소리를 예약한다.
	 * 범위 판정(ApplyAreaMeleeHits) 바로 뒤에 부른다. 회피 무적으로 흘린 타격은 HandleGuardPush에서 따로 처리한다.
	 */
	void CheckNearMiss(const FVector& Center, float Radius, const TSet<TWeakObjectPtr<AActor>>& HitActors) const;

	/**
	 * 지금부터 끝날 때까지 제자리를 지킨다(bHoldPosition과 같다: State.Monster.HoldPosition + 걷던 경로·속도 끊기). 이미 지키고 있으면 그대로.
	 * 회오리·활공의 지친 착지처럼 기술 중간부터 지켜야 할 때 부른다. 분노 피날레 회오리는 StateTree 밖에서 발동해,
	 * 착지 순간 피날레가 끝나면 StateTree가 추격을 다시 시작해 누운 몸이 플레이어 쪽으로 약 2m 미끄러졌다.
	 */
	void BeginHoldPosition();

	/**
	 * 월드 시간 Interval을 몬스터 시간으로 바꾼다. 히트스톱은 몬스터의 CustomTimeDilation만 낮춰 몸(몽타주·이동)을 멈추고
	 * 월드 타이머·AbilityTask_Repeat는 그대로 흐른다. 공격 시계와 회전을 이 값으로 세야 히트스톱 동안 몸과 같이 멈춘다.
	 */
	float GetMonsterTimeStep(float Interval) const;

private:
	float GetSelectionWeightInternal(const FknightMonsterAttackContext& Context, bool bCheckCooldown) const;

	/** Classes 중 지금 쓸 수 있는 것(Selection 조건, 쿨다운 제외)을 가중치로 하나 고른다. */
	FGameplayAbilitySpecHandle PickWeighted(UAbilitySystemComponent& ASC, const FknightMonsterAttackContext& Context,
		const TArray<TSubclassOf<UknightGameplayAbility_MonsterAttack>>& Classes) const;

	UFUNCTION()
	void HandleStartTurnTick(float DeltaTime);
	/** 정면 공격이라 발동할 때 타깃 쪽으로 몸을 돌려야 하는지(bAutoFaceTarget). */
	bool ShouldAutoFaceTarget() const;


	TWeakObjectPtr<UknightAbilityTask_FrameTick> StartTurnTask;
	bool bHoldTagApplied = false;
	bool bRootMotionScaled = false;
	int32 IgnoreAnimRootMotionCount = 0;
	uint8 SavedRootMotionMode = 0;
	void FitRootMotionToTarget();
	void FitRootMotionAfter(float FromTime);
	UFUNCTION()
	void HandleRootMotionFitTime();
	UFUNCTION()
	void StartAttackAdvance();
	/** 걸어 둔 공격 전진의 루트 모션 소스 ID. 0이면 없음. */
	uint16 AttackAdvanceId = 0;
	double LastActivationTime = -1.e9;
	int32 ActiveWarningId = 0;

	/** 발동할 때 분노 여부에 맞춰 HitParams의 패링 가능 여부를 정한다(bUnparryableWhenEnraged). */
	void UpdateEnragedParry();

	/** 발동할 때 몬스터의 원거리 견제 연속 횟수를 센다. 견제면 하나 늘리고, 근접·접근 공격이면 0으로 되돌린다. 이동 행동은 그대로 둔다. */
	void UpdateRangedAttackStreak() const;
	bool bHasBaseCanBeParried = false;
	bool bBaseCanBeParried = true;
	bool bEnragedUnparryableActive = false;
};
