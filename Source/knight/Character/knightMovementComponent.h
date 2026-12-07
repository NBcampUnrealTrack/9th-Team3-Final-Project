#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "knightMovementComponent.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UCameraShakeBase;
class UCurveFloat;
class UNiagaraSystem;
class USoundBase;
struct FGameplayAttribute;

/**
 * 나이트 이동. 메카의 무게감을 살리도록 템플릿보다 무겁게 조정되어 있다
 * (느린 가속·회전, 강한 중력).
 *
 * 부스트 비행은 엔진의 MOVE_Flying 물리를 쓴다. 비행 어빌리티가 비행을 시작·종료하고 게이지를 소모한다.
 * 부스트 대시는 이동 모드가 아니다: 대시 어빌리티가 루트 모션 소스를 건다.
 *
 * 이동 상태는 소유자 ASC에 루즈 태그(State.Flying, State.Airborne, State.Sprinting)로 반영되므로,
 * 어빌리티가 무브먼트 컴포넌트에 묻지 않고도 이 상태를 조건으로 쓸 수 있다.
 * State.Sprinting (2026-10-12): 달리기를 원하고, 땅 위에서, 걷기 최대 속도보다 빠르게 움직이는 동안.
 *   달리기 공격(GA_Knight_RunAttack)이 이 태그를 요구하고, 일반 1타(GA_Knight_Attack_1)는 이 태그가 있으면 막힌다.
 *   예전에는 Sprint 어빌리티가 붙였는데, Shift 달리기를 InputTag.Run 네이티브 입력으로 옮기면서 여기로 옮겼다.
 *
 * 속도 스탯 연결:
 *   걷기 속도 = BaseWalkSpeed x WalkSpeed 배율 x 중량 계수
 *   달리기 속도 = BaseRunSpeed x RunSpeed 배율 x 중량 계수
 *   점프 힘 = BaseJumpZVelocity x JumpSpeed 배율 (중량은 점프에 영향 없음)
 * 배율·중량·적재 한도는 메카 속성 세트(UknightAttributeSet)에서 매번 읽으므로,
 * 파츠 교체나 부위 파괴로 스탯이 바뀌면 바로 반영된다.
 *
 * 출발·정지 Easing:
 *   출발: 땅 위의 가속 = MaxAcceleration x 출발 곡선(지금 속도 / 최고 속도) x 중량 계수.
 *         기본 곡선은 느리게 떼고(0.35배) 중간에 붙었다가(1.0배) 최고 속도 근처에서 부드럽게 닿는(0.6배) S자.
 *   정지: 방향키를 떼면 StopBrakingFriction·StopBrakingDeceleration으로 미끄러지며 멈춘다(속도가 줄수록 감속도 약해짐).
 *         이동 잠금(가드·퀵스텝 경직) 중에는 엔진 값(GroundFriction·BrakingDecelerationWalking)으로 지금처럼 빨리 멈춘다.
 *   중량 계수는 가속과 정지 감속에도 곱한다. 최고 속도도 같은 비율로 줄어서 출발·정지에 걸리는 시간은 가벼울 때와 같다.
 *   PIE에서 값 바꾸기·측정: knight.Player.Easing, knight.Player.MoveLog (knightDev 치트)
 */
UCLASS()
class KNIGHT_API UknightMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UknightMovementComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** 부스트 비행에 들어간다. 비행할 수 없으면(이동할 컴포넌트가 없거나 이미 비행 중) false. */
	UFUNCTION(BlueprintCallable, Category="Knight|Movement")
	bool StartFlight();

	/** 부스트 비행을 끝내고 낙하한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Movement")
	void StopFlight();

	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	bool IsInFlight() const { return MovementMode == MOVE_Flying; }

	/** 비행 중 상하 입력을 더한다. Scale은 -1..1 (하강..상승). */
	void AddFlightVerticalInput(float Scale);

	/**
	 * 달리기 상태를 켜고 끈다. 지상 이동 속도가 걷기 대신 달리기 기준으로 바뀐다.
	 * 조작은 '누르고 있는 동안 달리기'(LeftShift, 캐릭터의 SetRunning이 부른다). 토글 설정은 뺐다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Movement")
	void SetWantsToRun(bool bNewWantsToRun) { bWantsToRun = bNewWantsToRun; }

	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	bool GetWantsToRun() const { return bWantsToRun; }

	/**
	 * 지금 실제로 달리는 중인지: 달리기 키를 누르고, 달리기·이동이 막히지 않았고, 땅 위에서 이동 입력이 있을 때.
	 * 달리기 키만 누르고 서 있거나 공중이면 아니다. 달리는 동안 행동 에너지 회복을 멈추는 데 쓴다(UknightAbilitySystemComponent).
	 */
	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	bool IsRunning() const;

	/**
	 * 애니메이션이 볼 '공중' 여부. 점프·날아가기는 떨어지는 동안 내내 공중이다.
	 * 턱에서 걸어 내려간 낙하는 떨어진 높이가 LandingActionDelayMinLedgeDrop 이상이 된 뒤부터 공중으로 본다.
	 * 그래서 낮은 턱에서는 낙하·착지 자세 없이 걷던 자세 그대로 내려서고, 착지 후딜레이와 착지 자세가 늘 함께 나온다.
	 */
	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	bool IsFallingForAnimation() const;

	/**
	 * 데모 애님BP 상태 머신(IsInAir → JumpStart/JumpLoop/JumpEnd)에 넘길 '공중' 여부.
	 * 턱에서 걸어 내려간 낙하는 낙하·착지 몽타주(bPlayLedgeFallMontages)가 맡으므로 공중으로 넘기지 않는다
	 * → 점프 시작 동작(JumpStart)이 끼어들지 않는다. 그 밖에는 IsFallingForAnimation과 같다.
	 */
	bool IsInAirForAnimStateMachine() const;

	/**
	 * 중량 계수. 적재율(중량 / 적재 한도)이 0이면 1.0, 1이면 MinWeightSpeedFactor.
	 * WeightSpeedCurve가 있으면 직선 대신 그 커브를 쓴다. 퀵스텝 등 다른 이동에서도 쓰도록 공개한다.
	 */
	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	float GetWeightSpeedFactor() const;

	/**
	 * 퀵스텝 거리용 중량 계수. 적재율이 DodgeWeightStartRatio 이하면 1.0이고,
	 * 그 뒤 적재율 1에서 MinDodgeWeightFactor가 되도록 직선으로 줄어든다. 이동용 GetWeightSpeedFactor보다 늦게·약하게 걸린다.
	 */
	UFUNCTION(BlueprintPure, Category="Knight|Movement")
	float GetDodgeWeightFactor() const;

	/**
	 * 이동 입력으로 가속하지 못하게 막는다. 입력 값은 그대로 들어오므로 방향은 읽을 수 있고,
	 * 가속이 0이라 지금 속도에서 제동으로 미끄러지며 멈춘다(이동 방향으로 몸도 돌지 않는다). 퀵스텝 경직·가드에서 쓴다.
	 * 잠금 요청 수를 센다: true로 켠 쪽이 반드시 false로 한 번 끈다. 퀵스텝 경직 중 가드를 올리는 것처럼
	 * 겹쳐도 먼저 끝난 쪽이 다른 쪽의 잠금을 풀지 않게 하려는 것.
	 */
	void SetMoveInputLocked(bool bLocked) { MoveInputLockCount = FMath::Max(0, MoveInputLockCount + (bLocked ? 1 : -1)); }

	/** 이동 잠금 중인지. 잠금 중에는 정지에 엔진 값(빨리 멈춤)을 쓴다. */
	bool IsMoveInputLocked() const { return MoveInputLockCount > 0; }

	/**
	 * 이동 입력 방향으로 몸이 돌지 않게 막는다(bOrientRotationToMovement를 끈다). 이동 입력은 그대로 받는다.
	 * 공격·공중 공격 도중 카메라를 돌리면 카메라 기준 입력을 따라 몸이 돌던 것을 막는다(어빌리티가 SetFacingLocked로 켜고 끈다).
	 * 락온 중 대상 바라보기는 그대로다. 잠금 요청 수를 센다: true로 켠 쪽이 반드시 false로 한 번 끈다.
	 */
	void SetRotationLocked(bool bLocked) { RotationLockCount = FMath::Max(0, RotationLockCount + (bLocked ? 1 : -1)); }
	bool IsRotationLocked() const { return RotationLockCount > 0; }

	/**
	 * 지금부터 Seconds 동안 락온 대상 쪽으로 몸을 돌리지 않는다(패링 성공 뒤 밀려나는 동안). 더 긴 쪽이 남는다.
	 * 회전 잠금(SetRotationLocked)·패링 창(State.Parrying) 중에도 락온 대상을 따라 돌지 않는다.
	 * 잔향이 어둠 속에서 플레이어 둘레를 돌 때 패링·공격하던 캐릭터가 따라서 한 바퀴 돌던 문제.
	 */
	void BlockLockOnTurnFor(float Seconds);

	/**
	 * 달리기를 막는다(수리 키트 사용 중). 달리기 키를 누르고 있어도 걷기 속도(줄지 않음)로 움직이고,
	 * 풀리면 키 상태대로 돌아간다. 이동 잠금처럼 요청 수를 센다: true로 켠 쪽이 반드시 false로 한 번 끈다.
	 */
	void SetRunLocked(bool bLocked) { RunLockCount = FMath::Max(0, RunLockCount + (bLocked ? 1 : -1)); }

	virtual float GetMaxSpeed() const override;
	virtual float GetMaxAcceleration() const override;

	/**
	 * 몬스터 몸에 밀려나는 동안 이동 입력을 잠깐 막는다(몬스터 밀어내기 컴포넌트가 밀어내는 프레임마다 부른다).
	 * Seconds 동안 OutDirection 반대쪽(몸 쪽)으로 가는 입력은 버리고, 나머지 입력에는 InputScale을 곱한다(0 = 못 움직임, 1 = 그대로).
	 * 밀리는 중에 계속 움직이면 다시 파고들어 떨리기 때문이다.
	 */
	void BlockMoveInput(const FVector& OutDirection, float Seconds, float InputScale);
	virtual FVector ConstrainInputAcceleration(const FVector& InputAcceleration) const override;
	/** 입력이 막힌 동안에도 캐릭터는 누른 방향(막기 전 입력)을 보게 한다. 안 그러면 몸 쪽 입력이 지워져 몬스터를 바라보지 못한다. */
	virtual FRotator ComputeOrientToMovementRotation(const FRotator& CurrentRotation, float DeltaTime, FRotator& DeltaRotation) const override;

	/** 착지 후딜레이(LandingActionDelay) 중인지. 점프·구르기·공격 어빌리티가 발동 조건에서 본다. */
	bool IsInLandingActionDelay() const;

	/** 착지 때문에 이동이 막혔는지: 착지 경직(세게 떨어짐) 또는 착지 후딜레이(bLandingActionDelayLocksMovement). */
	bool IsLandingMovementLocked() const;

protected:
	/** 착지 충격 (2026-10-12): 떨어지던 속도로 카메라를 흔들고, 세게 떨어지면 잠깐 발이 묶인다. */
	virtual void ProcessLanded(const FHitResult& Hit, float remainingTime, int32 Iterations) override;
	void HandleLandingImpact(float ImpactSpeed);
	void EndLandingRecovery();

	/** 착지할 때 카메라 흔들림. 비워 두면 흔들지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing")
	TSubclassOf<UCameraShakeBase> LandingShake;

	/**
	 * (2026-10-22) 착지 소리. 흔들림과 같은 기준(LandingShakeMinSpeed 이상으로 떨어졌을 때)으로 내고, 빠를수록 크게(MinVolume~MaxVolume).
	 * 비워 두면 나지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing")
	TObjectPtr<USoundBase> LandingSound;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0))
	float LandingSoundMinVolume = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0))
	float LandingSoundMaxVolume = 1.f;

	/** 이 속도(아래로) 이상으로 떨어져야 흔들린다. 제자리 점프 착지는 약 600. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LandingShakeMinSpeed = 450.f;

	/** 이 속도에서 흔들림이 최대(LandingShakeMaxScale)가 된다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=1, Units="CentimetersPerSecond"))
	float LandingShakeMaxSpeed = 1600.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0))
	float LandingShakeMinScale = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0))
	float LandingShakeMaxScale = 1.2f;

	/** 이 속도 이상으로 떨어지면 착지 경직: 잠깐 이동 입력으로 가속하지 못한다. 0이면 경직 없음. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LandingRecoveryMinSpeed = 1100.f;

	/** 착지 경직 시간. LandingRecoveryMinSpeed에서 0, LandingShakeMaxSpeed에서 이 값이 된다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="s"))
	float LandingRecoveryMaxTime = 0.3f;

	/**
	 * 착지 후딜레이: 착지하고 이 시간 동안은 점프·구르기·공격·가드가 나가지 않고, 이동도 막힌다(다른 동작의 후딜레이처럼). 0이면 없음. 바뀔 수 있는 값.
	 * 착지 애니메이션(ABP JumpEnd의 Jump_Landing 시퀀스 8개)은 RateScale을 길이/0.6으로 맞춰 이 시간에 끝나게 했다
	 * (서서 착지 Landing_01은 앞 0.8초만 남기고 잘라 1.33배, 움직이며 착지 Landing_Jog는 0.72배). 이 값을 바꾸면 RateScale도 같이 바꿀 것.
	 * 막을 어빌리티는 어빌리티의 bBlockedDuringLandingDelay로 고른다. 이 동안 누른 입력은 입력 버퍼(0.5초)가 들고 있다가 끝나면 나간다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="s"))
	float LandingActionDelay = 0.6f;

	/** 켜면 착지 후딜레이 동안 이동 입력으로 가속하지 못한다(착지 경직처럼 미끄러지며 멈추고, 이동 방향으로 몸도 돌지 않음). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing")
	bool bLandingActionDelayLocksMovement = true;

	/** 이 속도(아래로) 이상으로 떨어져야 착지 후딜레이가 생긴다. 제자리 점프 착지는 약 600, 턱에서 살짝 떨어지는 건 더 느리다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LandingActionDelayMinSpeed = 300.f;

	/**
	 * 턱에서 걸어 내려가 떨어질 때(점프·날아가기처럼 위로 솟으며 떨어지기 시작한 게 아닐 때)는, 떨어진 높이가 이 값(cm) 이상일 때만 착지 후딜레이가 생긴다.
	 * 이보다 낮은 턱은 낙하·착지 모션 없이 걷던 자세 그대로 내려서 바로 이어 걷는다(IsFallingForAnimation).
	 * 120cm = 30cm 계단 네 칸. 점프·날아가기 착지는 지금처럼 LandingActionDelayMinSpeed로 정한다. 0이면 구분하지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="cm"))
	float LandingActionDelayMinLedgeDrop = 120.f;

	/** 떨어지기 시작할 때 위로 이 속도(cm/s) 이상이면 점프·날아가기로 본다(그보다 느리면 턱에서 걸어 내려간 것). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float LandingLaunchMinUpSpeed = 50.f;

	/**
	 * 턱에서 걸어 내려가 높이 떨어질 때의 자세를 몽타주로 낸다. 바뀔 수 있는 값.
	 *   공중: 떨어진 높이가 LandingActionDelayMinLedgeDrop 이상이 되면 떨어지는 자세(LedgeFallLoop, 반복)를 재생한다.
	 *   땅에 닿는 순간: 착지 자세(LedgeLanding)만 바로 재생한다(착지 후딜레이가 걸리는 착지일 때).
	 * 애님BP 상태 머신은 이 낙하를 공중으로 보지 않아(IsInAirForAnimStateMachine) 점프 시작 동작이 끼어들지 않는다.
	 * 점프·날아가기 착지는 지금처럼 애님BP(JumpStart → JumpLoop → JumpEnd)가 맡는다.
	 * 다른 몽타주(낙하 공격·피격 등)가 재생 중이면 끼어들지 않는다. 끄면 예전처럼 애님BP가 맡는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall")
	bool bPlayLedgeFallMontages = true;

	/** 한손 스탠스에서 떨어지는 동안의 자세(반복). 비우면 공중 몽타주 없이 착지만 낸다. BP_Knight: UE4_1H_Jump_Loop_01_Seq. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages"))
	TObjectPtr<UAnimSequenceBase> LedgeFallLoop;

	/** 양손 스탠스(State.Stance.TwoHanded)에서 떨어지는 동안의 자세. 비우면 한손 칸을 쓴다. BP_Knight: UE4_2H_Jump_Loop_01_Seq. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages"))
	TObjectPtr<UAnimSequenceBase> TwoHandedLedgeFallLoop;

	/** 한손 스탠스 착지 자세. 비우면 착지 몽타주를 내지 않는다. BP_Knight: UE4_1H-A_Jump_Landing_01_Seq(애님BP 서서 착지와 같은 것). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages"))
	TObjectPtr<UAnimSequenceBase> LedgeLanding;

	/** 양손 스탠스 착지 자세. 비우면 한손 칸을 쓴다. BP_Knight: UE4_2H-A_Jump_Landing_01_Seq. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages"))
	TObjectPtr<UAnimSequenceBase> TwoHandedLedgeLanding;

	/**
	 * 착지 몽타주 재생 속도. 0이면 착지 후딜레이(LandingActionDelay)가 끝날 때 착지 동작도 끝나게 맞춘다
	 * (시퀀스의 RateScale까지 셈한다. 데모 Landing_01은 RateScale로 이미 0.6초에 맞춰져 있어 1배가 된다). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages", ClampMin=0))
	float LedgeLandingPlayRate = 0.f;

	/** 떨어지는 자세로 섞여 들어가는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages", ClampMin=0, Units="s"))
	float LedgeFallBlendIn = 0.2f;

	/** 땅에 닿을 때 착지 자세로 바뀌는 시간(짧을수록 닿는 순간 바로 착지 자세). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages", ClampMin=0, Units="s"))
	float LedgeLandingBlendIn = 0.05f;

	/**
	 * 구르다가 턱 아래로 높이 떨어져 착지하면(LandingActionDelayMinLedgeDrop 이상) 그 순간 구르기를 끝내고 착지 자세만 낸다.
	 * 끄면 구르기 몽타주가 그대로 이어져 착지 자세 없이 착지 후딜레이만 걸리고, 남은 구르기 힘에 미끄러진다.
	 * 낮은 턱(기준 높이 미만)에서는 구르기가 그대로 이어진다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages"))
	bool bLedgeLandingEndsRoll = true;

	/** 착지 몽타주가 끝나며 이동 자세로 돌아가는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing|Ledge Fall", meta=(EditCondition="bPlayLedgeFallMontages", ClampMin=0, Units="s"))
	float LedgeLandingBlendOut = 0.2f;

	/**
	 * 차지 공격 중(State.Charging: 모으는 동안 + 해방 모션) 몸을 계속 돌릴지. 켜면 비락온은 화면 중앙(카메라 방향),
	 * 락온은 대상 쪽으로 계속 돈다. 끄면(기본) 차지 시작·해방 순간에만 강공격 어빌리티가 방향을 맞추고,
	 * 그 사이에는 방향이 고정돼 모으는 동안·날아가는 동안 방향이 바뀌지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Rotation")
	bool bTurnWhileCharging = false;

	/** 강하게 착지할 때 발밑에서 메카 중량감이 느껴지는 흙먼지 이펙트를 피어오르게 할지 여부. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing")
	bool bSpawnLandingDust = true;

	/** 착지 흙먼지 이펙트 (비우면 NS_Monster_GroundDust). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust"))
	TObjectPtr<UNiagaraSystem> LandingDustEffect;

	/**
	 * 착지 흙먼지 배율: 살짝 떨어지면(LandingShakeMinSpeed) Min, 세게 떨어지면(LandingShakeMaxSpeed) Max.
	 * 바뀔 수 있는 값: 먼지가 화면을 가린다는 피드백으로 0.55~1.25에서 줄였다. 플레이 테스트로 맞춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0))
	float LandingDustMinScale = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0))
	float LandingDustMaxScale = 0.5f;

	/**
	 * 물 위(발밑이 수면 아래)에 착지하면 흙먼지 대신 발밑 수면에서 낼 물보라. 비우면 NS_Knight_WaterDust
	 * (땅 흙먼지를 물 위용으로 낮고 물색으로 고친 것: 무릎~허리 높이로 둘레 2~3m에 퍼진다).
	 * 땅 흙먼지를 그대로 쓰면 물 위에서 하늘까지 솟아 화면을 가렸다. 몸이 물에 닿는 첨벙(물결 시스템)은 이와 따로 난다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust"))
	TObjectPtr<UNiagaraSystem> LandingWaterSplashEffect;

	/** 물 위 착지 물보라 배율(살짝 ~ 세게). 바뀔 수 있는 값: 플레이 테스트로 맞춘다. 구르기(등 닿음)는 몽타주 노티파이에서 0.6. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0))
	float LandingWaterSplashMinScale = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0))
	float LandingWaterSplashMaxScale = 1.1f;

	/** 물 위 착지 때 수면에 낼 물결(반지름·세기). 세기는 살짝 떨어지면 절반, 세게 떨어지면 그대로. 0이면 물결 없음. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0, Units="Centimeters"))
	float LandingWaterRippleRadius = 300.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Landing", meta=(EditCondition="bSpawnLandingDust", ClampMin=0))
	float LandingWaterRippleDepth = 25.f;

	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity) override;

	/** 지금 State.Sprinting을 붙일 상태인지: 달리기를 원하고, 땅 위에서, 걷기 최대 속도 x SprintTagSpeedRatio보다 빠르다. */
	bool ShouldHaveSprintTag() const;

	/** 달리기 태그가 붙는 속도. 걷기 최대 속도에 대한 비율이다. 1보다 조금 크게 둬서 걷기와 섞이지 않게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0.5, ClampMax=2))
	float SprintTagSpeedRatio = 1.05f;

	/** (2026-10-28) 달리기가 시작될 때(State.Sprinting이 붙는 순간) 소리. 비우면 없다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed")
	TObjectPtr<USoundBase> SprintStartSound;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0))
	float SprintStartVolume = 0.8f;

	/** 달렸다 멈췄다를 빠르게 반복할 때 소리가 겹치지 않게 하는 최소 간격. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0, Units="s"))
	float SprintStartCooldown = 1.f;
	virtual bool DoJump(bool bReplayingMoves, float DeltaTime) override;
	virtual void ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration) override;

	void SyncMovementTags() const;

	/** 메카 속성 값을 읽는다. 소유자에게 ASC나 해당 속성 세트가 없으면 Fallback을 돌려준다. */
	float GetMechAttributeValue(const FGameplayAttribute& Attribute, float Fallback) const;

	/** 적재율 = 중량 / 적재 한도 (0~1로 자름). 중량 계수 두 개가 같이 쓴다. */
	float GetLoadRatio() const;

	/**
	 * 배율 1.0일 때의 걷기 속도. 바뀔 수 있는 값.
	 * 600 → 540 (-10%): '게임이 너무 스피디하다'는 의견으로 시험. MaxAcceleration도 같이 낮춤(생성자, 1200 → 1100).
	 * (2026-10-28) 540 → 450: 이동 중 미끄러지는 느낌 수정. 조깅 애니(원래 384cm/s)를 1.17배로 재생해 이 속도에 맞췄다.
	 *   블렌드스페이스(UE4_*_Jog_*_BlendSpace, BS_Knight_Locomotion) 샘플 위치·재생 배율과 같이 바꿔야 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float BaseWalkSpeed = 450.f;

	/**
	 * 배율 1.0일 때의 달리기 속도. 무거운 메카 느낌을 위해 걷기의 1.5배로 시작한다. 바뀔 수 있는 값.
	 * 900 → 810 (-10%), 걷기와 같은 이유.
	 * (2026-10-28) 810 → 650: 달리기 애니(원래 480cm/s)를 1.35배로 재생해 맞췄다. 걷기와 같은 이유.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float BaseRunSpeed = 650.f;

	/**
	 * 락온 중에는 이동 방향이 앞(캐릭터가 보는 쪽)과 이 값 이상으로 겹칠 때만 달린다(내적, 1 = 정면).
	 * 0.5면 W+A·W+D(약 0.71)는 달리고, A·D만(0)이나 뒤로는 걷는다. 전에는 뒤로 갈 때만 막아서 옆으로도 달렸다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=-1, ClampMax=1, EditCondition="!bLockOnRunFacesMove"))
	float LockOnRunMinForwardDot = 0.5f;

	/**
	 * 켜면 락온 중에도 달리는 동안(달리기 키 + 이동 입력)은 락온 대상 대신 달리는 방향으로 몸을 돌리고, 옆·뒤로도 달린다.
	 * 걷는 동안은 지금처럼 대상을 바라보며 옆걸음한다. 달리다 공격하면 달리는 방향으로 나간다(달리기 공격).
	 * 끄면 예전처럼 락온 중엔 늘 대상을 보고, LockOnRunMinForwardDot보다 옆·뒤로 갈 때는 걷는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed")
	bool bLockOnRunFacesMove = true;

	/** 락온 때문에 달리기가 막히는지: bLockOnRunFacesMove가 꺼져 있고 락온 중 옆·뒤로 갈 때. */
	bool IsRunBlockedByLockOn() const;

	/** 배율 1.0일 때의 점프 힘(위쪽 초기 속도). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Speed", meta=(ClampMin=0, Units="CentimetersPerSecond"))
	float BaseJumpZVelocity = 600.f;

	/** 적재 한도까지 꽉 채웠을 때의 중량 계수. 커브가 없을 때만 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Weight", meta=(ClampMin=0, ClampMax=1))
	float MinWeightSpeedFactor = 0.7f;

	/** 선택 사항. X = 적재율(0~1), Y = 중량 계수. 비워 두면 1.0 → MinWeightSpeedFactor 직선. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Weight")
	TObjectPtr<UCurveFloat> WeightSpeedCurve;

	/**
	 * 퀵스텝 거리는 이동보다 늦게·약하게 무게를 탄다. 적재율이 이 값 이하면 퀵스텝 거리가 줄지 않는다.
	 * 이동과 같은 계수(0%부터 최대 30%)를 쓸 때 잔열 보통 풀세트(적재율 43%)로 2페이즈에 맞은 횟수가 기본 메카의 두 배였다.
	 * 50%면 보통 풀세트는 영향이 없고, 소켓까지 끼운 무거운 조합(67%)부터 조금 짧아진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Weight", meta=(ClampMin=0, ClampMax=0.99))
	float DodgeWeightStartRatio = 0.5f;

	/** 적재 한도까지 꽉 채웠을 때의 퀵스텝 거리 계수(0.85 = 15% 짧아짐). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Weight", meta=(ClampMin=0, ClampMax=1))
	float MinDodgeWeightFactor = 0.85f;

	/**
	 * 출발 곡선. X = 지금 속도 / 최고 속도(0~1), Y = 가속 배율(MaxAcceleration에 곱함). 땅 위에서만 쓴다.
	 * 기본값(S자로 조금 더 묵직하게, 바뀔 수 있는 값): 0 → 0.35, 0.5 → 1.0, 1.0 → 0.6 (직선 보간).
	 * 이때 최고 속도까지 걷기 약 0.73초, 달리기 약 1.09초.
	 * 초반 움직임을 더 느리게(로봇 느낌) 0 → 0.15, 0.2 → 0.45 로 출발을 더 늦췄다. 나머지는 같다. 키를 모두 지우면 일정한 가속(배율 1)으로 돌아간다.
	 * 걷기·달리기 속도 -10%, MaxAcceleration 1200 → 1100(생성자). 위 곡선과 합쳐 최고 속도까지 원래보다 약 20% 더 걸린다:
	 * 걷기 약 0.89초, 달리기 약 1.33초. (MaxAcceleration 900으로 곡선 변경과 겹쳤을 때는 +50%라 1100으로 맞춤)
	 * 배율이 0이면 출발할 수 없으므로 0.05 아래로는 내려가지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Easing")
	FRuntimeFloatCurve StartAccelerationCurve;

	/**
	 * 방향키를 뗐을 때(달리기 → 걷기로 속도가 줄 때 포함)의 마찰. 속도에 비례하는 감속이라 멈추는 끝이 부드럽다. 클수록 빨리 멈춘다.
	 * 엔진이 BrakingFrictionFactor(기본 2)를 곱해서 쓴다.
	 * 기본값 2(바뀔 수 있는 값): StopBrakingDeceleration 600과 함께 걷기 약 0.40초·86cm, 달리기 약 0.48초·145cm에 멈춘다
	 * (걷기 600·달리기 900 기준. 속도를 10% 낮춰서 지금은 조금 더 짧게 멈춘다).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Easing", meta=(ClampMin=0))
	float StopBrakingFriction = 2.f;

	/** 방향키를 뗐을 때 마찰과 따로 더하는 일정한 감속(cm/s²). 0이면 느린 속도에서 오래 미끄러진다. 기본값 600(바뀔 수 있는 값). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Movement|Easing", meta=(ClampMin=0))
	float StopBrakingDeceleration = 600.f;

private:
	/** BlockMoveInput: 밀려나는 방향, 풀리는 시각(월드 시간), 남기는 입력 비율. */
	FVector BlockedOutDirection = FVector::ZeroVector;
	double BlockedInputUntil = -1.0;
	float BlockedInputScale = 1.f;
	/** 막기 전의 이동 입력(가속도). 막힌 동안 바라보는 방향에 쓴다. */
	mutable FVector BlockedRawInput = FVector::ZeroVector;

	bool bWantsToRun = false;
	int32 MoveInputLockCount = 0;
	int32 RotationLockCount = 0;
	/** BlockLockOnTurnFor가 정한, 락온 대상 쪽으로 다시 돌기 시작하는 월드 시각. */
	double LockOnTurnBlockedUntil = 0.0;
	int32 RunLockCount = 0;
	bool bSprintTagged = false;
	double LastSprintStartSoundTime = -1000.0;
	bool bLandingRecovery = false;
	FTimerHandle LandingRecoveryTimer;
	/** 착지 후딜레이가 끝나는 월드 시각. */
	double LandingActionDelayEndTime = -1000.0;
	/** 이번 낙하가 점프·날아가기로 시작했는지, 낙하를 시작한 높이(Z). 착지 후딜레이를 턱 낙하와 나눠 정할 때 쓴다. */
	bool bFallStartedUpward = false;
	double FallStartZ = 0.0;
	/** 지금 낙하가 턱에서 걸어 내려간 것이고 아직 LandingActionDelayMinLedgeDrop만큼 떨어지지 않았는지. */
	bool IsLowLedgeDrop() const;

	/** 지금 낙하가 턱에서 걸어 내려간 것이고 낙하·착지 몽타주가 맡는지(bPlayLedgeFallMontages, 착지 칸이 있을 때). */
	bool UsesLedgeFallMontages() const;

	/** 떨어지는 동안 매 갱신: 걸어 내려간 낙하가 기준 높이를 넘으면 떨어지는 자세 몽타주를 건다. */
	void UpdateLedgeFallMontage();

	/** 걸어 내려간 높은 낙하가 땅에 닿은 순간: 떨어지는 자세를 끊고 착지 자세만 재생한다. */
	void PlayLedgeLandingMontage();

	/** 떨어지는 자세 몽타주가 아직 재생 중이면 멈춘다(물에 빠짐 등 착지 말고 다른 이유로 낙하가 끝날 때). */
	void StopLedgeFallMontage(float BlendOutTime);

	/** 지금 스탠스(한손·양손)에 맞는 칸. 양손 칸이 비면 한손 칸. */
	UAnimSequenceBase* PickStanceAnim(UAnimSequenceBase* OneHanded, UAnimSequenceBase* TwoHanded) const;

	/** 재생 중인 떨어지는 자세 몽타주(내가 건 것만 끊으려고 기억한다). */
	TWeakObjectPtr<UAnimMontage> LedgeFallMontage;
};
