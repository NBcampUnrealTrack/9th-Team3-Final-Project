#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "knightAttackSlopeComponent.generated.h"

class ACharacter;
class UMeshComponent;
class USkeletalMeshComponent;

/**
 * 경사·턱에서 땅을 내려찍는 공격의 칼끝이 땅을 파고들거나(오르막·앞쪽 턱) 허공을 치지(내리막) 않게, 공격하는 동안 몸 전체를 앞뒤로 기울인다.
 * 연출 전용이다(판정은 기울어진 칼 위치를 그대로 쓴다).
 *
 * 원인: 내려찍기 애니메이션은 평평한 바닥에서 만들어져 칼끝이 발밑 높이(발 앞 2m쯤)에 닿는다. 앞쪽 바닥이 높으면 그만큼 칼이 땅에 묻히고,
 * 낮으면 칼이 바닥에 닿지 않는다(12도 오르막에서 약 40cm).
 *
 * 하는 일(매 프레임, 애니메이션이 뼈를 움직인 뒤):
 * 1. 땅 위에 서서(걷기 상태) 공격 어빌리티(태그 Ability.Attack)를 쓰는 중일 때만 본다.
 * 2. 칼끝(무기 메시 TipSocket)이 몸 앞쪽(MinTipReach 이상)에 있고, 발밑 높이에 가까이 내려가면(FadeTipHeight → FullTipHeight) 켜진다.
 *    칼이 빠르게 내려오는 중이면 TipLookAheadTime 뒤 높이로 미리 켠다(내려찍는 순간에 늦지 않게).
 * 3. 발밑 바닥과 칼끝 밑 바닥의 높이 차 / 칼끝까지 앞쪽 거리로 각도를 구해, 그만큼 메시를 발(메시 원점) 기준으로 앞뒤로 돌린다.
 *    오르막·앞쪽 턱이면 몸이 뒤로 젖혀져 칼끝이 올라가고, 내리막이면 앞으로 숙여 칼끝이 바닥까지 내려간다. 평지에서는 0도라 그대로다.
 *    경사면에서는 두 발도 경사면에 맞춰진다.
 * 4. 공격이 끝나거나 칼이 올라가면 TiltOutSpeed로 천천히 돌아온다. 땅에서 떨어지면 바로 원래대로 돌린다.
 *
 * 다른 기능(체공 기울기, 낙하 공격 몸 숙이기)이 메시를 돌리고 있으면 손대지 않는다(메시가 이 컴포넌트가 마지막으로 둔 자세와 다르면 물러난다).
 *
 * 쓰는 법: 나이트(AknightCharacter)가 기본으로 가진다. 값은 BP_Knight의 AttackSlope 컴포넌트에서 조정한다.
 * 콘솔: knight.AttackSlope 0 으로 끄고 비교한다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightAttackSlopeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightAttackSlopeComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	/** 끄면 아무것도 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope")
	bool bEnabled = true;

	/** 무기 메시를 찾을 컴포넌트 태그. 파츠 컴포넌트가 무기 메시에 붙이는 태그(Weapon). */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope")
	FName WeaponMeshTag = TEXT("Weapon");

	/** 칼끝 소켓. 근접 판정(Knight Melee Trace)의 끝 소켓과 같다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope")
	FName TipSocket = TEXT("weapon_end");

	/**
	 * 칼끝이 발밑보다 이 높이 아래로 내려오면 기울기를 다 준다(cm, 애니메이션 자세 기준).
	 * 바뀔 수 있는 값: 내려찍기 애니메이션은 평지에서 칼끝이 0~10cm까지 내려온다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(Units="cm"))
	float FullTipHeight = 40.f;

	/** 칼끝이 이 높이보다 위에 있으면 기울이지 않는다(cm). FullTipHeight와 사이에서 서서히 켜진다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(Units="cm"))
	float FadeTipHeight = 120.f;

	/**
	 * 칼이 내려오는 속도로 이 시간 뒤 칼끝 높이를 미리 보고 켠다(초). 0이면 지금 높이만 본다.
	 * 바뀔 수 있는 값: 내려찍기는 칼이 120cm에서 바닥까지 0.1초 안팎에 내려와, 지금 높이만 보면 기울기가 닿은 뒤에 따라온다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0, Units="s"))
	float TipLookAheadTime = 0.1f;

	/** 칼끝이 몸(발 사이) 앞쪽으로 이 거리보다 가까우면 기울이지 않는다(cm). 옆·뒤로 내린 칼, 몸 가까이 꽂는 칼은 그대로 둔다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0, Units="cm"))
	float MinTipReach = 60.f;

	/** 뒤로 젖히는 최대 각도(오르막·앞쪽 턱). 바뀔 수 있는 값: 12도 오르막에서 12도를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0, ClampMax=45, Units="Degrees"))
	float MaxUpAngle = 20.f;

	/** 앞으로 숙이는 최대 각도(내리막·앞쪽이 낮은 곳). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0, ClampMax=45, Units="Degrees"))
	float MaxDownAngle = 15.f;

	/**
	 * 칼끝 밑 바닥을 발밑 높이 위아래로 이만큼 안에서 찾는다(cm). 이보다 높은 턱(벽)이나 깊은 낭떠러지 위로 칼을 내리면 기울이지 않는다.
	 * 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=1, Units="cm"))
	float FloorProbeHeight = 80.f;

	/** 기울기가 커질 때 따라가는 빠르기(FInterpTo 속도). 바뀔 수 있는 값: 클수록 내려찍는 순간에 맞지만 몸이 툭 꺾여 보인다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0))
	float TiltInSpeed = 14.f;

	/** 기울기가 줄어들 때(칼을 들어 올리거나 공격이 끝날 때) 돌아오는 빠르기. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Attack Slope", meta=(ClampMin=0))
	float TiltOutSpeed = 6.f;

private:
	/** 땅에서 떨어지면(점프·낙하) 바로 원래 자세로 돌린다. 체공 기울기 기능이 기울어진 자세를 기준으로 잡지 않게 한다. */
	UFUNCTION()
	void HandleMovementModeChanged(ACharacter* Character, EMovementMode PrevMovementMode, uint8 PreviousCustomMode);

	/** 공격 어빌리티(Ability.Attack)를 쓰는 중인가. */
	bool IsAttacking() const;

	/** 무기 메시(WeaponMeshTag + TipSocket). 찾은 것을 기억해 둔다. */
	UMeshComponent* FindWeaponMesh();

	/**
	 * 이번 프레임 목표 각도(도, +면 앞이 올라감). 칼끝이 앞쪽 바닥 가까이 없거나 바닥을 못 찾으면 false.
	 * 칼끝은 '안 기울인 메시'에 얹어 계산해, 기울이기가 다음 프레임 계산을 바꾸지 않는다.
	 */
	bool ComputeTargetPitch(const ACharacter& Character, const USkeletalMeshComponent& Mesh, float DeltaTime, float& OutPitch);

	/** Point 바로 밑 바닥 높이. 발밑 높이 BaseZ ± FloorProbeHeight 안에서, 사람·몬스터(폰)는 건너뛴다. */
	bool TraceFloor(const FVector& Point, float BaseZ, float& OutZ) const;

	/** 메시를 발(메시 원점) 기준으로 Pitch만큼 앞뒤로 돌린다. */
	void ApplyPitch(USkeletalMeshComponent& Mesh, float Pitch);

	/** 원래 자세로 돌리고 손을 뗀다. */
	void RestoreMesh(USkeletalMeshComponent& Mesh);

	/** 메시 상대 자세가 주어진 회전·위치와 같은가(다른 기능이 메시를 움직였는지 보려고). */
	static bool IsMeshAt(const USkeletalMeshComponent& Mesh, const FQuat& Rotation, const FVector& Location);

	TWeakObjectPtr<UMeshComponent> WeaponMesh;

	/** 시작할 때 메시 상대 위치·회전(캡슐 기준). 기울이기는 늘 이 자세에서 시작한다. */
	FVector RestLocation = FVector::ZeroVector;
	FQuat RestRotation = FQuat::Identity;
	bool bHasRest = false;

	/** 이 컴포넌트가 메시를 돌리고 있는 중. */
	bool bActive = false;
	float CurrentPitch = 0.f;
	FQuat LastWrittenRotation = FQuat::Identity;

	/** 지난 프레임 칼끝 높이(발밑 기준, 안 기울인 자세). 내려오는 속도를 구한다. */
	float LastTipHeight = 0.f;
	bool bHasLastTip = false;
};
