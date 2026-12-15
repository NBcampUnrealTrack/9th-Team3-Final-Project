#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"
#include "knightMonsterMovementComponent.generated.h"

class UAbilitySystemComponent;
class UAnimMontage;

/**
 * 거대 몬스터용 이동 컴포넌트. 움직임 대부분은 공격·이동 몽타주의 루트 모션에서 나오고,
 * 이 컴포넌트는 나머지에 쓸 느리고 묵직한 기본값과 AI용 회전 헬퍼를 제공한다.
 *
 * 몬스터에게 LockTags 중 하나라도 있으면(다운, 경직, 포효, 사망, 제자리 기술) StateTree가 무엇을 요청하든 걷지도
 * 돌지도 않는다. 비틀거리는 몬스터는 플레이어를 따라 돌지 않고 제자리에서 휘청인다. 반응 몽타주의
 * 루트 모션은 그대로 재생된다. SlowTags(탈진)가 있으면 느리게 걷고 느리게 돌며, 타깃이 조금 벗어난 정도로는
 * 돌지 않는다(SlowSpeedScale, SlowTurnScale, SlowTurnStartAngle).
 *
 * 캡슐은 작게 유지하고(AknightMonsterCharacterBase 참고) 몸체 충돌은 피직스 에셋으로 부위마다 처리한다.
 * NavAgentProps는 몬스터 크기 등급에 맞는 내비게이션 에이전트로 설정한다.
 */
UCLASS()
class KNIGHT_API UknightMonsterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UknightMonsterMovementComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/**
	 * 이번 프레임에 소유자를 WorldLocation 쪽으로 초당 최대 TurnRate도만큼 회전시킨다.
	 * TurnAcceleration이 있으면 회전 속도를 서서히 올리고, 목표 각도에 가까워지면 서서히 줄여 멈춘다(큰 몸이 툭 돌았다 툭 서지 않게).
	 * ToleranceDegrees 이내로 바라보면 true를 반환한다. 그때 남은 회전 속도는 TickComponent가 관성으로 줄여 멈춘다
	 * (움직이는 타깃을 따라 도는 중에도 허용 각도에만 들어오면 끝나므로, 회전이 끝나지 않는 일이 없다). 잠긴 동안에는 아무것도 하지 않고 false를 반환한다.
	 * 몽타주가 있는 회전이라면 이 함수 대신 몽타주를 재생한다.
	 */
	bool TurnTowards(const FVector& WorldLocation, float DeltaTime, float TurnRate, float ToleranceDegrees);

	/**
	 * 상태를 바꾸지 않고 DurationSeconds 동안 TurnTowards를 적용했을 때 누적되는 예상 yaw 변화량(도)을 계산한다.
	 */
	float PredictTurnTowardsYawDelta(const FVector& WorldLocation, float DurationSeconds, float TurnRate, float ToleranceDegrees) const;

	/** 소유자에게 LockTags 중 하나라도 있으면 true. */
	bool IsMovementLocked() const;

	/** 소유자에게 SlowTags 중 하나라도 있으면 true. */
	bool IsMovementSlowed() const;

	/** TurnTowards로 돌고 있거나, 회전을 끝내고 남은 속도를 관성으로 줄이는 중이면 true. */
	bool IsTurning() const { return !FMath::IsNearlyZero(TurnSpeed); }

	/**
	 * 달리다가 걷는 속도(MaxWalkSpeed)로 줄이는 중이면 true. 이 동안에는 RunBrakingDeceleration으로 천천히 감속한다.
	 * 공격 전 Knight Face Target이 이게 끝날 때까지 기다려서, 달리는 자세에서 공격 몽타주로 바로 넘어가지 않게 한다.
	 */
	bool IsSlowingFromRun() const;

	/** 평소 이동(걷기·달리기)으로 낼 수 있는 가장 빠른 속도. 달리기가 없으면 MaxWalkSpeed. 돌진·도약 같은 어빌리티 이동은 포함하지 않는다. */
	float GetLocomotionTopSpeed() const { return FMath::Max(MaxWalkSpeed, RunSpeed); }

	/** 지금 회전 속도에 곱할 값. SlowTags가 있으면 SlowTurnScale, 없으면 1. */
	float GetTurnScale() const { return IsMovementSlowed() ? SlowTurnScale : 1.f; }

	/**
	 * knightMonsterTurn이 재생한 회전 몽타주와 기본 재생 속도. 도는 동안 매 틱 몬스터 정의의 TurnEaseInTime·TurnEaseOutTime 감속을
	 * 곱해 재생 속도를 정한다. 같은 몽타주로 다시 부르면 기본 속도만 바꾼다.
	 */
	void SetTurnMontage(const UAnimMontage* Montage, float BaseRate);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual float GetMaxSpeed() const override;
	virtual FRotator GetDeltaRotation(float DeltaTime) const override;
	virtual void PhysicsRotation(float DeltaTime) override;
	virtual bool ApplyRequestedMove(float DeltaTime, float MaxAccel, float MaxSpeed, float Friction, float BrakingDeceleration,
		FVector& OutAcceleration, float& OutRequestedSpeed) override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
	virtual void ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration) override;
	virtual void StopMovementImmediately() override;
	/**
	 * 기믹 바위(AknightMonsterCrystal)에 걸으며 부딪히면 바위 둘레(접선) 방향으로 같은 거리만큼 미끄러지고, 닿은 바위를 기억한다(SteerAroundRock).
	 * 바위는 내비메시에 없어서 바위 바로 뒤의 목표로 가면 둥근 바위에 정면으로 밀기만 하고 멈췄다(표면 방향 성분이 거의 0).
	 */
	virtual FVector ComputeSlideVector(const FVector& Delta, const float Time, const FVector& Normal, const FHitResult& Hit) const override;

	/**
	 * 몸이 Direction(수평) 쪽으로 액터 가운데에서 얼마나 튀어나와 있는지(cm). 지금 자세의 뼈 중 그 방향으로 가장 먼 뼈까지의 거리다
	 * (뼈 끝에서 피부까지는 BodyStopMargin이 맡는다). 흑관처럼 캡슐이 뒤쪽에 있고 머리·가슴이 앞으로 길게 나온 몬스터는 앞쪽 값이 캡슐 반경보다 훨씬 크다.
	 * 메시 에셋 바운드는 앞뒤로 대칭에 가깝게 크게 잡혀(흑관 앞 11.4 m) 쓰지 않는다.
	 */
	float GetBodyReach(const FVector& Direction) const;
	/**
	 * How far a planned straight lunge can travel before its body reaches a wall. Does not move the pawn.
	 * MinBodyReach: a swing reaches further than the current pose, so a forecast can pass the farthest reach the swing will have.
	 */
	FVector PredictStraightRootMotion(const FVector& Delta, float MinBodyReach = 0.f) const { return LimitMoveByBody(Delta, true, MinBodyReach); }

	/**
	 * 애니메이션 루트 모션의 높이(Z) 이동에만 곱하는 배율. 이동 배율(AnimRootMotionTranslationScale)은 높이까지 같이 줄이므로,
	 * 도약 거리를 줄이면서 높이는 지키고 싶을 때 쓴다(점프 돌진). 비행 모드처럼 루트 모션의 Z를 따르는 동안만 의미가 있다. 쓴 쪽이 1로 되돌린다.
	 */
	void SetRootMotionHeightScale(float Scale) { RootMotionHeightScale = Scale; }

protected:
	virtual FVector CalcAnimRootMotionVelocity(const FVector& RootMotionDeltaMove, float DeltaSeconds, const FVector& CurrentVelocity) const override;

	/**
	 * 엔진은 애니메이션 루트 모션이 있으면 다른 루트 모션 소스를 모두 건너뛴다. 가산(Additive) 소스(공격 전진, 연속 패링 전진)는
	 * 공격 몽타주의 루트 모션 위에 더해야 의미가 있으므로, 애니메이션 속도를 정한 뒤 가산 속도를 더한다.
	 */
	virtual void ApplyRootMotionToVelocity(float DeltaTime) override;

	/**
	 * 루트 모션(공격 몽타주, 돌진·덮치기·도약의 루트 모션 소스)으로 움직이는 이동을 몸 앞 끝 기준으로 줄인다.
	 * 캐릭터 이동은 캡슐 하나만 막히므로 캡슐 앞으로 나온 머리·몸통이 맵 외곽 벽이나 기믹 바위 속으로 파고들었다.
	 */
	virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep, FHitResult* OutHit = nullptr,
		ETeleportType Teleport = ETeleportType::None) override;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Monster")
	FGameplayTagContainer LockTags;

	/** 소유자에게 이 태그 중 하나라도 있으면 최고 속도에 SlowSpeedScale을 곱한다(탈진). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Monster")
	FGameplayTagContainer SlowTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster", meta=(ClampMin=0, ClampMax=1))
	float SlowSpeedScale = 0.5f;

	/**
	 * 0보다 크면 타깃이 RunStartDistance보다 멀 때 MaxWalkSpeed 대신 이 속도로 달려 거리를 좁힌다. RunStopDistance 안으로
	 * 들어오면 다시 걷는다(두 거리 사이에서는 하던 대로). 탈진(SlowTags) 중에는 달리지 않는다. 0이면 끈다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Run", meta=(ClampMin=0, Units="cm/s"))
	float RunSpeed = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Run", meta=(ClampMin=0, Units="cm", EditCondition="RunSpeed > 0"))
	float RunStartDistance = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Run", meta=(ClampMin=0, Units="cm", EditCondition="RunSpeed > 0"))
	float RunStopDistance = 1500.f;

	/**
	 * 달리는 속도에서 걷는 속도까지 줄일 때의 감속(cm/s²). 엔진 기본 동작은 걷기로 바뀌는 순간 속도를 바로 낮추고,
	 * 멈출 때도 지면 마찰로 0.1~0.2초 만에 서 버려서 큰 몸이 뚝 멈춘다. 걷는 속도 아래는 원래 제동을 쓴다. 0이면 끈다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Run", meta=(ClampMin=0, Units="CentimetersPerSecondSquared", EditCondition="RunSpeed > 0"))
	float RunBrakingDeceleration = 1000.f;

	/** SlowTags가 있을 때 회전 속도(TurnTowards의 TurnRate, 이동 방향 회전의 RotationRate, 제자리 회전 몽타주의 재생 속도)에 곱한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster", meta=(ClampMin=0, ClampMax=1))
	float SlowTurnScale = 0.5f;

	/**
	 * SlowTags가 있을 때 TurnTowards는 타깃이 정면에서 이 각도 이상 벗어나야 돌기 시작한다. 그 안이면 이미 바라보는 것으로 친다.
	 * 한 번 돌기 시작하면 허용 각도까지 돈다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float SlowTurnStartAngle = 40.f;

	/**
	 * 0보다 크면 걸어서 이동할 때(추적, 둘레 걷기) 이동 방향을 몸 정면에서 이 각도 안으로 제한한다. 타깃이 옆·뒤에 있을 때 몸은 돌면서도
	 * 이동은 처음부터 타깃 쪽으로 해서 옆으로 미끄러지는 대신, 정면 쪽으로 걸으며 호를 그려 돈다. 0이면 끈다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Facing Move", meta=(ClampMin=0, ClampMax=180, Units="deg"))
	float FacingMoveAngle = 0.f;

	/**
	 * 가려는 방향이 FacingMoveAngle보다 더 벗어나 있으면 속도를 cos(벗어난 각 - FacingMoveAngle)배로 줄이되 이 비율보다는 줄이지 않는다.
	 * 뒤로 가려 할 때 정면으로 멀리 걸어가 버리지 않고 거의 제자리에서 돌게 한다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Facing Move", meta=(ClampMin=0, ClampMax=1, EditCondition="FacingMoveAngle > 0"))
	float FacingMoveMinSpeedRatio = 0.25f;

	/** TurnTowards의 회전 가속·감속(도/초²). 0이면 처음부터 TurnRate로 돌고 바로 멈춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster", meta=(ClampMin=0))
	float TurnAcceleration = 480.f;

	/** 기믹 바위를 돌아갈 때 (엄폐 반경 + 캡슐 반경)에 더 벌리는 거리. 바위 표면이 울퉁불퉁해 닿지 않게 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Rock", meta=(ClampMin=0, Units="cm"))
	float RockSteerMargin = 60.f;

	/** 바위 테두리에서 이 거리 안에 들어와야 돌아가기 시작한다. 멀리서부터 돌면 바위를 지나치게 크게 돈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Rock", meta=(ClampMin=0, Units="cm"))
	float RockSteerRange = 600.f;

	/**
	 * 루트 모션으로 움직일 때 몸 앞 끝(GetBodyReach)이 벽·지형(WorldStatic)이나 몬스터를 막는 기믹 바위에 닿으면 그 앞에서 멈추고,
	 * 남은 이동은 벽면을 따라 미끄러지게 한다. 돌진은 멈춘 속도로 막힘을 알아채 Stop으로 넘어간다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Body Front")
	bool bLimitRootMotionByBody = true;

	/** 가장 앞 뼈와 벽 사이에 남기는 거리(뼈 끝에서 피부까지 두께 + 여유). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Knight|Monster|Body Front", meta=(ClampMin=0, Units="cm", EditCondition="bLimitRootMotionByBody"))
	float BodyStopMargin = 100.f;

private:
	float RootMotionHeightScale = 1.f;
	UAbilitySystemComponent* GetOwnerASC() const;

	/** TurnTowards와 PredictTurnTowardsYawDelta가 공유하는 한 스텝 회전량 계산. */
	bool ComputeTurnStep(float CurrentYaw, float DesiredYaw, float DeltaTime, float TurnRate, float ToleranceDegrees,
		float& InOutTurnSpeed, float& OutStep, bool& OutCoasting) const;

	/** 몬스터 정의의 bTurnMontageBeforeMove: 걸어서 출발하려는 방향이 많이 벗어나 있으면 회전 몽타주를 재생한다. 재생했으면 true. */
	bool TryStartMoveTurn();

	/** SetTurnMontage로 받은 회전 몽타주의 재생 속도에 처음·끝 감속을 곱한다. 몽타주가 끝났으면 잊는다. */
	void UpdateTurnMontageRate();

	mutable TWeakObjectPtr<UAbilitySystemComponent> CachedASC;

	/** 루트 모션 이동 Delta를 몸 앞 끝이 벽·바위에 닿기 전까지로 줄이고 남은 만큼 벽을 따라 돌린다. 막히지 않으면 그대로. */
	FVector LimitMoveByBody(const FVector& Delta, bool bPredict = false, float MinBodyReach = 0.f) const;
	mutable double LastBodyLimitLogTime = -1.0;

	/**
	 * 가려는 방향(입력 가속·AI 요청 속도)이 가까운 기믹 바위를 지나면 바위 테두리를 스치는 접선 방향으로 돌린다.
	 * 바위는 내비메시에 없어서, 이렇게 안 하면 바위 뒤의 목표로 가며 정면으로 밀기만 했다(미끄러짐은 마찰·정면 이동 제한·회전 몽타주에 막혀 거의 0).
	 * 출발 회전 몽타주보다 먼저 돌려서 몸도 한 번만 돌아 바위를 돌아 걷는다. 목표가 바위에 가리지 않으면 원래 방향으로 돌아간다.
	 */
	void SteerAroundRock();
	FVector SteerAroundRock(const FVector& Desired) const;

	/** 지금 돌아가는 바위와 도는 방향(+1/-1). 같은 바위를 도는 동안 유지해 좌우로 떨지 않는다. */
	mutable TWeakObjectPtr<const AActor> SteerRock;
	mutable float RockSteerSide = 0.f;

	TWeakObjectPtr<const UAnimMontage> TurnMontage;
	float TurnMontageBaseRate = 1.f;

	/** 지금 회전 속도(도/초, 부호 = 방향). TurnTowards가 회전을 끝냈거나 더 불리지 않으면 TickComponent가 0까지 줄인다. */
	float TurnSpeed = 0.f;
	double LastTurnTime = -1.0;
	/** TurnTowards가 허용 각도에 들어와 회전을 넘겼다. 남은 속도는 관성으로 감속한다. */
	bool bCoastingTurn = false;
	/** RunSpeed로 달리는 중(RunStartDistance를 넘었고 아직 RunStopDistance 안으로 들어오지 않음). */
	mutable bool bRunning = false;
};
