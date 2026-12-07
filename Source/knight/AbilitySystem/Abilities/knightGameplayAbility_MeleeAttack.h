#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "Combat/knightGhostTrailActor.h"
#include "Character/knightThrusterComponent.h"
#include "Input/knightMovePressTracker.h"
#include "knightGameplayAbility_MeleeAttack.generated.h"

class ACharacter;
class UAnimMontage;
class UNiagaraSystem;

/** 앞 공격 위치에 맞춘 이음 몽타주 한 칸(UknightGameplayAbility_MeleeAttack::LinkedMontages). */
USTRUCT(BlueprintType)
struct FknightLinkedAttackMontage
{
	GENERATED_BODY()

	/** 앞 공격 몽타주 위치(몽타주 초)가 이 값 이하일 때 이 칸을 쓴다. */
	UPROPERTY(EditAnywhere, Category="Link", meta=(ClampMin=0, Units="s"))
	float FromPositionMax = 1.5f;

	/** 양손 스탠스 이음 몽타주. 비어 있으면 AttackMontage. */
	UPROPERTY(EditAnywhere, Category="Link")
	TObjectPtr<UAnimMontage> Montage;

	/** 한손 스탠스 이음 몽타주. 비어 있으면 OneHandedAttackMontage. */
	UPROPERTY(EditAnywhere, Category="Link")
	TObjectPtr<UAnimMontage> OneHandedMontage;
};

/**
 * One melee attack: plays a montage, and turns every Event.Melee.Hit from the weapon trace into a
 * resolved hit through UknightCombatLibrary::ApplyMeleeHit.
 *
 * The montage carries the timing: Knight Melee Trace notifies for the active frames, and Knight Gameplay
 * Tag Window notifies for Window.Combo and Window.Cancel. A combo is a chain of these abilities; the next
 * step activates from the input buffer when the combo window opens and replaces this one.
 *
 * Chaining steps that share one InputTag: give step N an ActivationOwnedTag (for example Combo.Greatsword.1,
 * defined in Config/Tags), make step N+1 require it (ActivationRequiredTags), and make the first step
 * block on the whole Combo.Greatsword family (ActivationBlockedTags). Only the correct next step can then
 * activate for the press.
 *
 * The WarpTargetName warp target is set before the montage starts (the locked target, or without a lock the
 * closest enemy in the attack direction), so root motion inside a Motion Warping notify window steers into it.
 *
 * Drawing: with DrawMontage set and the weapon not in the hand (WeaponHandSocket), DrawMontage plays instead (its
 * Knight Attach Weapon notify moves the sword to the hand). With bAttackAfterDraw the attack follows at
 * DrawAttackStartTime; otherwise the press only draws, and moving once the sword is in hand ends the draw early.
 *
 * Movement cancels the recovery: while Window.Cancel is open, any movement input stops the montage
 * (RecoveryCancelBlendOut) and ends the attack, so the Knight walks off instead of finishing the follow-through.
 *
 * 이동 캔슬은 '새로 누른' 이동 입력에만 반응한다. 공격 전부터 누르고 있던 방향키는 무시하고,
 * 뗐다가 다시 누르거나 누른 채로 다른 키를 더 눌러 방향이 크게 바뀌면(W → W+D 등) 캔슬한다.
 * 방향키를 누른 채 공격하면 이동 캔슬 없이 후딜까지 재생되어, 이동-공격이 빠르게 반복되지 않는다.
 * 또 공격·가드·대시 입력이 버퍼에 남아 있으면 이동 캔슬보다 그 입력이 우선이다.
 *
 * 행동 속도(ActionSpeed): 공격·발도 몽타주는 PlayRate / DrawPlayRate에 행동 속도를 곱한 배속으로 재생한다.
 * 캔슬·콤보 창과 공격 판정은 몽타주 노티파이라 같이 빨라지고, 돌진 시간과 발도 후 공격 시작 시점도 같은 배속을 따른다.
 * 몽타주가 끝난 뒤의 콤보 유예(ComboGraceTime)는 입력 여유라서 그대로 둔다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MeleeAttack : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_MeleeAttack(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** (2026-10-22) Avatar의 무기(WeaponComponentTag가 붙은 메시)가 HandSocket에 붙어 있는지. 무기가 없으면 true. */
	static bool IsWeaponInHandFor(const AActor* Avatar, FName HandSocket = TEXT("weapon_r"), FName WeaponTag = TEXT("Weapon"));

	/** 검을 뽑기만 하는 누름이면 행동 에너지를 쓰지 않는다. */
	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

protected:
	/** Called after each resolved hit. Override for on-hit effects (gauge gain, combo counters). */
	virtual void OnHitResolved(const FHitResult& Hit, EknightHitOutcome Outcome) {}

	/** 양손 스탠스(State.Stance.TwoHanded)의 공격 몽타주. OneHandedAttackMontage가 비어 있으면 한손에서도 이것을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> AttackMontage;

	/** (2026-10-15) 한손 스탠스의 공격 몽타주. 검을 뽑으면 한손이고, Q(스탠스 전환)로 양손과 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TObjectPtr<UAnimMontage> OneHandedAttackMontage;

	/**
	 * 비어 있지 않으면 발동할 때마다 이 중 하나를 무작위로 골라 AttackMontage 대신 쓴다(양손 스탠스. 한손 목록이 비었으면 한손에서도).
	 * 둘 이상이면 바로 앞 발동에 나온 것은 다시 고르지 않는다. 패링 반격(GA_Knight_ParryCounter)이 쓴다. 기본 빈칸(다른 공격은 그대로).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TArray<TObjectPtr<UAnimMontage>> RandomAttackMontages;

	/** 한손 스탠스용 RandomAttackMontages. 비어 있으면 RandomAttackMontages, 그것도 비면 OneHandedAttackMontage. */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	TArray<TObjectPtr<UAnimMontage>> OneHandedRandomAttackMontages;

	/**
	 * 앞 공격에서 이어질 때의 몽타주(이음 애니). 이 공격이 발동하는 순간 LinkFromMontages 중 하나가 아직 재생 중이면
	 * (블렌드 아웃 중 포함) 그 위치에 맞는 LinkedMontages 항목의 몽타주를 AttackMontage·OneHandedAttackMontage 대신 쓴다.
	 * 예: 1타 = 4타(AM_Knight_Attack_4_Slam03·AM_Knight_1H_Attack_4)를 끊고 이어질 때, 4타가 끊기는 자세에서 1타로 섞는 몽타주.
	 * 이음 몽타주는 원래 몽타주와 길이·노티파이가 같고 앞부분 자세만 다르다. 비우면 지금과 같다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Link")
	TArray<TObjectPtr<UAnimMontage>> LinkFromMontages;

	/**
	 * 앞 공격 몽타주 위치별 이음 몽타주. 위에서부터 앞 공격 위치(몽타주 초)가 FromPositionMax 이하인 첫 항목을 쓴다.
	 * 이음 애니는 앞 공격의 한 자세에서 시작하므로, 끊기는 위치가 여러 곳이면(예: 양손 4타는 미리 누르면 1.36, 후딜 끝에 누르면 1.62)
	 * 그 자세마다 항목을 둔다. 맞는 항목이 없으면(한참 뒤에 누름) 원래 몽타주. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Link")
	TArray<FknightLinkedAttackMontage> LinkedMontages;

	/**
	 * 개발용(모션 전시 맵 콤보 비교). 켜면 무작위 목록(RandomAttackMontages·OneHandedRandomAttackMontages)은
	 * 전시 나이트(액터 태그 ShowcaseRandomIndex=N)만 그 N번째를 쓰고, 다른 캐릭터(플레이어)는 무작위로 고르지 않는다.
	 * 플레이어는 콘솔 knight.Player.ComboVariant가 0 이상이면 목록의 그 번째, -1(기본)이면 AttackMontage·OneHandedAttackMontage.
	 * 전시 감독의 디테일 '플레이어 콤보'로도 바꾼다. 양손 콤보 후보를 비교하는 동안 GA_Knight_Attack_1~4가 켠다.
	 * 패링 반격처럼 게임에서 무작위를 쓰는 GA는 끈 채로 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	bool bRandomMontagesShowcaseOnly = false;

	/**
	 * 양손 스탠스에서만 쓰는 역경직(히트 스톱, 초). 0이면 HitParams.HitStopDuration 그대로(한손·양손 같음).
	 * 한손·양손이 같은 GA를 쓰는 공격(GA_Knight_Attack_1~4)에서 양손만 더 무겁게 할 때 쓴다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack", meta=(ClampMin=0, Units="s"))
	float TwoHandedHitStopDuration = 0.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack", meta=(ClampMin=0.01))
	float PlayRate = 1.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FName StartSection = NAME_None;

	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FknightMeleeHitParams HitParams;

	/**
	 * 맞혔을 때(가드·패링·회피가 아닌 실제 타격) 맞은 곳에서 추가로 실행할 게임플레이 큐. 한 번 휘두를 때 한 번만 나온다.
	 * 비우면 없음(기본). 패링 반격(GA_Knight_ParryCounter)이 GameplayCue.Hit.ParryCounter로
	 * 패링 때처럼 큰 불꽃·묵직한 타격음·화면 흔들림을 더한다(큐 에셋 GCN_Hit_ParryCounter에서 조정).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack")
	FGameplayTag HitCueTag;

	/** Played first when the weapon is not in the hand (sword on the back). Leave empty to draw instantly. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	TObjectPtr<UAnimMontage> DrawMontage;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw", meta=(ClampMin=0.01))
	float DrawPlayRate = 1.f;

	/** False: the first press with the sword on the back only draws it. True: the attack follows the draw. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	bool bAttackAfterDraw = false;

	/** Montage time (s) at which the attack takes over from the draw, so the settle at its end is skipped. 0: when it blends out. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw", meta=(ClampMin=0, Units="s"))
	float DrawAttackStartTime = 0.f;

	/**
	 * (2026-10-22 사용자 요청) 등에서 칼을 뽑는 동안 이동 입력을 막는다. 걷다가 뽑으면 발도 모션(상체)과 다리 걷기가 같이 나왔다.
	 * 칼이 손에 들어오면(WeaponHandSocket) 바로 풀어 다시 움직일 수 있다. 끄면 예전처럼 걷며 뽑는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	bool bLockMovementWhileDrawing = true;

	/**
	 * (2026-10-22 사용자 요청) 칼이 등에 있을 때(DrawMontage가 있고 손에 없을 때) ActivationBlockedTags에서 무시할 태그.
	 * 예: 1타·달리기 공격 = State.LockOn.Far. 멀리 락온해도 칼이 등에 있으면 돌진 베기 대신 이 공격이 먼저 칼을 뽑는다.
	 * (돌진 베기는 bRequireWeaponInHand로 칼이 등에 있으면 나가지 않는다.)
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	FGameplayTagContainer DrawIgnoredBlockedTags;

	/** The weapon counts as drawn while it is attached to this socket. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	FName WeaponHandSocket = TEXT("weapon_r");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Draw")
	FName WeaponComponentTag = TEXT("Weapon");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping")
	FName WarpTargetName = TEXT("AttackTarget");

	/** How far the warp may pull the Knight toward the locked target. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float MaxWarpDistance = 300.f;

	/**
	 * (2026-10-14) 코드 돌진(StartAttackLunge)을 쓸지. 공격 애니에 앞으로 가는 루트 모션이 있으면 끈다.
	 * 루트 모션 + 모션 워핑 위에 코드 돌진까지 겹치면 이동이 두 번 들어가 순간 이동처럼 미끄러진다.
	 * 제자리 공격 애니(루트 모션 없음)일 때만 켠다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping")
	bool bLungeWithCode = false;

	/** The lunge toward the warp location takes at most this long and ends with the warp window (the first trace). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0.05, Units="s", EditCondition="bLungeWithCode"))
	float MaxLungeTime = 0.35f;

	/**
	 * 대상 쪽으로 돌진할 때(워프 대상을 찾았을 때) 락온 돌진과 같은 잔상을 워프 구간 끝까지 남긴다.
	 * 대쉬공격(GA_Knight_RunAttack)이 켠다. 다른 공격은 꺼 둔다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Ghost Trail")
	bool bLungeGhostTrail = false;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Ghost Trail", meta=(EditCondition="bLungeGhostTrail"))
	FknightGhostTrailSettings LungeGhostTrailSettings;

	/**
	 * 락온 중일 때만 선딜레이(초, 실제 시간). 0이면 예전처럼 바로 공격.
	 * 대상 쪽으로 돌아 공격 몽타주의 첫 자세로 멈춘 채(달리던 속도는 버리고 이동 입력은 막음) StartupDelayEffect를 켜고(예열),
	 * 이 시간이 지나면 워프 대상을 다시 잡고 공격한다. 대쉬공격(GA_Knight_RunAttack)은 0.4로 넣었다가 0(락온 대쉬를 뺌). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup", meta=(ClampMin=0, Units="s"))
	float LockOnStartupDelay = 0.f;

	/**
	 * 켜면 스탠스가 공격을 느리게 할 때(양손, 스탠스 공격 속도 < 1) 느리게 재생하지 않고,
	 * 그만큼(몽타주 전체 기준으로 늘어나던 시간)을 선딜레이로 바꾼다: 첫 자세로 멈춰 예열(StartupDelayEffect)한 뒤 감속 없이 휘두른다.
	 * 공격 전체 시간은 예전과 같다. 대쉬공격(GA_Knight_RunAttack)이 켠다(양손 약 0.29초). 한손(빠르게 하는 쪽)은 그대로.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	bool bStanceSlowdownAsStartupDelay = false;

	/**
	 * 스탠스·락온과 상관없이 늘 넣는 선딜레이(초, 실제 시간). 락온 선딜·양손 스탠스 감속분에 더한다.
	 * 0이면 예전과 같다. 대쉬공격(GA_Knight_RunAttack)이 기 모으는 시간으로 켠다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup", meta=(ClampMin=0, Units="s"))
	float BaseStartupDelay = 0.f;

	/**
	 * 선딜레이 동안 재생할 자세 몽타주. 비우면 공격 몽타주의 첫 자세로 멈춘다.
	 * 대쉬공격은 차지 유지 자세(AM_Knight_Charge_Loop, 두 다리를 벌리고 버팀). 차지 시작 자세(Charge_Start)는 빠르게 돌아 움찔거려서 바꿨다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	TObjectPtr<UAnimMontage> StartupDelayPoseMontage;

	/** 한손 스탠스에서 쓸 선딜레이 자세 몽타주. 비우면 StartupDelayPoseMontage를 쓴다. 대쉬공격은 AM_Knight_1H_Charge_Loop. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	TObjectPtr<UAnimMontage> OneHandedStartupDelayPoseMontage;

	/**
	 * 자세 몽타주 배속. 0이면 선딜레이 길이에 맞춰 끝까지 재생되도록 맞춘다(0.5~3배, 자세를 잡는 동작용).
	 * 반복 자세(차지 유지 등)는 1처럼 고정 배속으로 둔다. 대쉬공격 1. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup", meta=(ClampMin=0))
	float StartupDelayPoseRate = 0.f;

	/**
	 * 자세 몽타주로 들어가는 블렌드 시간(초). 0이면 몽타주에 정한 블렌드(보통 0.1초 직선).
	 * 0보다 크면 천천히 시작해 천천히 끝나는 블렌드(HermiteCubic)로 이 시간 동안 자세를 잡는다. 대쉬공격 0.25(선딜 약 0.29초). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup", meta=(ClampMin=0, Units="s"))
	float StartupDelayPoseBlendIn = 0.f;

	/** 선딜레이 동안 켜는 예열 이펙트(예: NS_Knight_Thruster). 비우면 이펙트 없이 멈추기만 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	TObjectPtr<UNiagaraSystem> StartupDelayEffect;

	/** 예열 이펙트를 붙일 소켓(나이트 메시). 기본은 등 추진기 두 개. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	TArray<FName> StartupDelayEffectSockets = { TEXT("thruster_l"), TEXT("thruster_r") };

	/**
	 * 선딜레이 동안 계속 뿜는 부스터(나이트의 부스터 컴포넌트 노즐, BP_Knight → Thrusters). 노즐이나 이펙트를 비우면 없다.
	 * 대쉬공격은 등 가운데·팔꿈치에서 뒤로 약하게(기 모으는 느낌). 선딜레이가 끝나면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	FknightThrustSettings StartupDelayThrust;

	/**
	 * 공격이 나가는 순간 짧게 뿜는 부스터. 노즐이나 이펙트를 비우면 없다.
	 * 대쉬공격은 등 가운데·팔꿈치에서 뒤로 세게(찌르며 밀고 나가는 느낌). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Startup")
	FknightThrustSettings AttackStartThrust;

	/**
	 * (2026-10-14) 공격 중 애니 루트 모션 이동 거리 배율(ACharacter::AnimRootMotionTranslationScale).
	 * 1 = 애니 그대로, 0.5 = 절반만 나아간다. 공격이 끝나면 1로 되돌린다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0, ClampMax=2))
	float RootMotionTranslationScale = 1.f;

	/**
	 * 0보다 크면 락온 대상으로 끌려가지 않고, 바라보는 방향으로 이 거리(cm)만큼 나간다.
	 * 앞에 적(다른 폰)이 있으면 그 표면에서 WarpStopDistance 앞에서, 벽이면 벽 앞에서 멈춘다(락온 여부와 상관없음).
	 * 대쉬공격(GA_Knight_RunAttack)이 500. 0이면 예전처럼 락온 대상 쪽으로 MaxWarpDistance까지. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float ForwardLungeDistance = 0.f;

	/**
	 * 켜면 락온이 아닐 때 이동 방향을 보고 공격한다. 누르고 있는 이동 입력 방향이 먼저, 입력이 없으면 이동 속도 방향,
	 * 둘 다 없으면 지금 보는 방향. 대쉬공격(GA_Knight_RunAttack)이 켜서 달리던 쪽으로 나간다.
	 * 기본 꺼짐(다른 공격은 캐릭터가 지금 보는 방향, 카메라 정면으로 돌리지 않는다).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping")
	bool bFaceMoveDirectionIfUnlocked = false;

	/** The warp stops this far in front of the target's surface (or part point), so the blade lands instead of the body. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0, Units="cm"))
	float WarpStopDistance = 150.f;

	/** Without a lock, steer into the closest enemy in the attack direction. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping")
	bool bUseSoftTarget = true;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=0, Units="cm", EditCondition="bUseSoftTarget"))
	float SoftTargetRange = 500.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping", meta=(ClampMin=1, ClampMax=180, Units="deg", EditCondition="bUseSoftTarget"))
	float SoftTargetAngle = 75.f;

	/**
	 * 패링 반격용. 켜면 락온이 아닐 때 화면 정면 대신 방금 패링한 적(투사체면 쏜 쪽,
	 * ASC GetParryCounterTarget)을 보고 그쪽으로 MaxWarpDistance까지 돌진한다. 락온 중이면 지금처럼 락온 지점으로.
	 * 돌진하는 동안(모션 워핑 구간) 목표를 대상의 지금 위치로 계속 바꿔 굴러가는 적도 따라간다(UpdateTrackedWarpTarget).
	 * 일반 공격은 끈 채로 둔다(락온 없이 주변 적 쪽으로 휘지 않게 한 설계 유지).
	 * 전에는 락온 없이 패링하면 반격이 제자리 정면으로 나가, 패링으로 4~6m 밀려나 다운된 적에게 닿지 않았다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Motion Warping")
	bool bWarpToParriedAttacker = false;

	/**
	 * Movement input during Window.Cancel stops the montage and ends the attack.
	 * ASC의 bOnlyDashCancelsAttackRecovery가 켜져 있으면(공격 후딜은 퀵스텝만) 이동으로는 끊지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Recovery")
	bool bCancelRecoveryOnMove = true;

	/**
	 * Also cancel while Window.Combo is open. True: movement right after the swing walks off at once, but holding
	 * a direction while mashing attack can break the combo. False: movement only cancels after the combo window.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Recovery", meta=(EditCondition="bCancelRecoveryOnMove"))
	bool bMoveCancelInComboWindow = true;

	/** Blend out used when movement cancels the recovery. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Recovery", meta=(ClampMin=0, Units="s", EditCondition="bCancelRecoveryOnMove"))
	float RecoveryCancelBlendOut = 0.25f;

	/**
	 * 이동 입력으로 후딜을 끊을 때, 빠지는 몽타주(RecoveryCancelBlendOut 동안)의 루트 모션을 끈다.
	 * 끄지 않으면 블렌드 아웃 동안 몽타주 루트 모션이 이동 입력을 덮어 속도가 0으로 떨어졌다가, 몽타주가 다 빠진 뒤에야 걷는다
	 * (일어난 뒤 약 0.25초 멈칫). 켜면 자세는 그대로 섞이고 이동은 끊는 순간 시작한다.
	 * 기본 켜짐. 후딜에 큰 걸음이 있는 공격(양손 콤보 4타 72cm, 패링 반격 B·C 57cm 등)은 블렌드 동안 발이 살짝 미끄러질 수 있어,
	 * 거슬리면 그 어빌리티에서만 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Recovery", meta=(EditCondition="bCancelRecoveryOnMove"))
	bool bMoveCancelDropsRootMotion = true;

	/**
	 * 공격이 캔슬 없이 끝난 뒤에도 콤보 단계 태그(ActivationOwnedTags, 예: Combo.Greatsword.1)를 남겨 두는 시간.
	 * 이 안에 누르면 1타로 돌아가지 않고 다음 단계가 나간다. 공격은 몽타주 블렌드 아웃이 시작될 때 끝나므로, 그 직후의 늦은 입력을 받아 준다.
	 * (플레이 피드백으로 0.05초 추가)
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Combo", meta=(ClampMin=0, Units="s"))
	float ComboGraceTime = 0.05f;

	/**
	 * 콤보 이어받기: 다른 공격 뒤에 이 공격이 이어지게 한다. 이 태그 중 하나가 있으면(앞 공격의 콤보 단계 태그)
	 * ActivationBlockedTags 대신 ComboLinkBlockedTags로 막힘을 본다. 필요한 태그·다른 어빌리티가 막는 태그는 그대로 본다.
	 * 예: 1타(GA_Knight_Attack_1) = Combo.Greatsword.Run(대쉬공격), Combo.Greatsword.4(4타).
	 *     1타는 평소 Combo.Greatsword 계열과 달리기 중(State.Sprinting)에 막혀서, 이것 없이는 대쉬공격 직후 Shift를 누른 채로는 이어지지 않는다.
	 * 비우면 지금과 같다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Combo")
	FGameplayTagContainer ComboLinkFromTags;

	/** 콤보 이어받기 중에 대신 보는 막는 태그. 예: 1타 = 원래 목록에서 콤보 계열·달리기·먼 락온만 뺀 것(사망·피격·공중·반격 대기). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Combo")
	FGameplayTagContainer ComboLinkBlockedTags;

	/**
	 * 콤보 창(Window.Combo)이 닫히면 콤보를 끊는다.
	 * 끄면 콤보 창이 닫혀도 몽타주가 끝날 때까지 다음 단계가 나간다. 그래서 칼을 내리는 중에 누르면 칼을 휙 돌려 다음 타로 이었다.
	 * 켜면 이 공격의 콤보 창이 닫힌 뒤 공격이 끝날 때까지 Window.ComboClosed 태그를 붙이고, 콤보 유예(ComboGraceTime)도 주지 않는다.
	 * GA 설정과 같이 쓴다:
	 *   - 다음 단계(2~4타)는 ActivationBlockedTags에 Window.ComboClosed를 넣어 막는다.
	 *   - 1타는 ComboLinkFromTags에 Window.ComboClosed를 넣는다. 그러면 꼬리에서 누를 때 1타부터 새로 시작한다.
	 *     1타 첫 자세는 기본 자세라, 칼을 내리던 자세에서 넘어가도 칼을 크게 돌리지 않는다.
	 *   - 1타는 실행 중 재발동(Retrigger Instanced Ability)도 켠다. 1타 꼬리에서 누르면 지금 1타를 끝내고 새 1타로 시작한다.
	 *     창이 닫히기 전에는 자기 단계 태그(Combo.Greatsword.1)에 막혀 재발동되지 않고 2타가 나간다.
	 * 콤보 창이 없는 몽타주는 영향이 없다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Combo")
	bool bBreakComboAfterWindow = false;

	/** 콤보 이어받기(ComboLinkFromTags)가 걸려 있으면 막는 태그를 ComboLinkBlockedTags로 바꿔 본다. 아니면 기본 검사. */
	virtual bool DoesAbilitySatisfyTagRequirements(const UAbilitySystemComponent& AbilitySystemComponent,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

private:
	/** 스탠스 보정(GetStanceScaledHitParams)에 양손 역경직(TwoHandedHitStopDuration)까지 넣은 이번 공격의 판정 값. */
	FknightMeleeHitParams GetAttackHitParams() const;

	/** ComboGraceTime 동안 콤보 단계 태그를 루즈 태그로 남긴다. */
	void KeepComboStepTags();

	/**
	 * bBreakComboAfterWindow: Window.Combo가 모두 빠질 때 이 공격 몽타주가 자기 콤보 창 시작을 지났으면 창이 닫힌 것으로 보고
	 * Window.ComboClosed를 붙인다. 앞 단계 몽타주의 창이 늦게 빠지는 것(이번 공격 시작 직후)은 몽타주 위치로 걸러 낸다.
	 */
	void OnComboWindowTagChanged(const FGameplayTag Tag, int32 NewCount);
	/** 위 감시를 풀고, 붙인 Window.ComboClosed를 뗀다. */
	void StopComboWindowWatch();
	FDelegateHandle ComboWindowTagHandle;
	TWeakObjectPtr<UAnimMontage> ComboWatchMontage;
	/** 이번 몽타주의 콤보 창 시작(몽타주 초). */
	float ComboWindowStart = 0.f;
	/** Window.ComboClosed를 붙였는지(콤보 창이 닫힘). */
	bool bComboWindowClosed = false;

	UFUNCTION()
	void OnMontageFinished();

	UFUNCTION()
	void OnMeleeHitEvent(FGameplayEventData Payload);

	UFUNCTION()
	void OnDrawFinished();

	UFUNCTION()
	void OnDrawInterrupted();

	void StartAttack();
	/** ForwardLungeDistance: 바라보는 방향 앞 지점(적·벽이 있으면 그 앞)으로 워프 대상을 잡는다. */
	bool SetForwardLungeWarpTarget(FVector& OutLocation, FRotator& OutRotation, float& OutTravel) const;

	/**
	 * bFaceMoveDirectionIfUnlocked면 이동 입력(없으면 이동 속도) 방향으로 몸을 돌린다. 락온 중에는 돌지 않는데,
	 * 달리기 중에만 나가는 공격(ActivationRequiredTags에 State.Sprinting, 달리기 공격)은 락온 중에도 달리던 방향으로 돈다.
	 */
	void FaceAttackMoveDirection() const;

	/** 달리기 중에만 나가는 공격인지(ActivationRequiredTags에 State.Sprinting). 락온 중에도 대상 대신 달리던 방향으로 공격한다. */
	bool IsRunDirectionAttack() const;
	/** bWarpToParriedAttacker이고 락온이 아닐 때 돌진할 패링한 적. 없거나 죽었으면 null. */
	AActor* GetParriedWarpTarget() const;
	/** 지금 스탠스에 맞는 공격 몽타주. 무작위 목록이 있으면 이번 발동에 처음 부를 때 하나를 골라 끝날 때까지 같은 것을 준다. */
	UAnimMontage* GetStanceAttackMontage() const;
	/** 이번 발동에 무작위 목록(RandomAttackMontages)에서 고른 몽타주와 고른 적이 있는지. 발동할 때 지운다. */
	mutable TWeakObjectPtr<UAnimMontage> ChosenRandomMontage;
	mutable bool bRandomMontageChosen = false;
	/** 이번 발동에 쓸 LinkedMontages 번호(발동 순간에 정한다). 이어지지 않았으면 INDEX_NONE. */
	int32 LinkedMontageIndex = INDEX_NONE;
	/** LinkFromMontages 중 재생 중(블렌드 아웃 포함)인 것의 위치로 LinkedMontages 번호를 고른다. 없으면 INDEX_NONE. */
	int32 FindLinkedMontageIndex() const;
	/** 바로 앞 발동에 고른 몽타주. 같은 것이 연달아 나오지 않게 한다. */
	mutable TWeakObjectPtr<UAnimMontage> LastRandomMontage;
	/** 이번 발동에 HitCueTag를 이미 실행했는지. 여러 부위·여러 적을 맞혀도 한 번만 나오게 한다. 발동할 때 지운다. */
	bool bHitCuePlayed = false;
	void CheckDrawMoveCancel();
	/** (2026-10-22) 발도 중 이동 잠금(bLockMovementWhileDrawing). 칼이 손에 들어오거나 공격이 끝나면 푼다. */
	void SetDrawMovementLocked(bool bLock);
	bool bDrawMovementLocked = false;
	bool IsWeaponInHand() const;
	void CheckMoveCancel();

	FTimerHandle MoveCancelTimer;
	FTimerHandle DrawTimer;
	bool bAttackStarted = false;

	/** 선딜레이(LockOnStartupDelay + 스탠스 감속분): 첫 자세로 멈춰 예열하고, 끝나면 StartAttack을 다시 부른다. */
	void BeginStartupDelay(float Delay);
	/** bStanceSlowdownAsStartupDelay일 때 양손 감속 대신 넣을 선딜레이(초). 아니면 0. */
	float GetStanceStartupDelay() const;
	/** bStanceSlowdownAsStartupDelay일 때 공격 배속에서 스탠스 감속을 빼는 배율(1 ÷ 스탠스 공격 속도). 아니면 1. */
	float GetStanceRateCompensation() const;
	void OnStartupDelayFinished();
	void StopStartupDelay();
	FTimerHandle StartupDelayTimer;
	bool bStartupDelayDone = false;
	/** 예열 동안 멈춰 둔 몽타주(공격이 시작되면 같은 몽타주를 처음부터 다시 튼다). 끊기면 EndAbility에서 내린다. */
	TWeakObjectPtr<UAnimMontage> StartupDelayMontage;
	TArray<TWeakObjectPtr<class UNiagaraComponent>> StartupDelayEffects;
	/** 지금 뿜고 있는 선딜레이·공격 시작 부스터(부스터 컴포넌트 번호). 0이면 없음. */
	int32 StartupDelayThrustId = 0;
	int32 AttackStartThrustId = 0;
	/** 부스터를 끈다(Id가 0이면 아무것도 안 함). Id는 0으로 돌린다. */
	void StopThrust(int32& ThrustId) const;

	/**
	 * 패링 반격 추적: bWarpToParriedAttacker 공격은 몽타주의 모션 워핑 구간이 끝날 때(휘두르기 직전)까지
	 * 돌진 목표를 대상의 지금 위치로 계속 바꾼다. 패링으로 다운되며 옆으로 굴러가는 적에게 반격이 빗나가던 것.
	 * 이동은 공격을 시작한 자리에서 MaxWarpDistance까지만.
	 */
	void UpdateTrackedWarpTarget();
	FTimerHandle TrackWarpTimer;
	TWeakObjectPtr<UAnimMontage> TrackWarpMontage;
	FVector TrackWarpStart = FVector::ZeroVector;
	float TrackWarpEndTime = -1.f;

	/** 이 공격이 루트 모션 배율을 바꿨는지. 끝날 때 1로 되돌린다. */
	bool bRootMotionScaleApplied = false;

	/** 이번 발동이 검을 뽑기만 하는지(공격 없음). 비용을 내기 전에 정한다. */
	bool bDrawOnlyActivation = false;

	/** 이번 공격 중 이동 키를 새로 눌렀는지. 공격 전부터 누르고 있던 방향은 무시한다. (가드와 같이 쓰려고 공용 구조체로 옮김) */
	FknightMovePressTracker MovePress;
};
