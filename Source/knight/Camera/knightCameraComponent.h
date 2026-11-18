#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "GameplayTagContainer.h"
#include "knightCameraComponent.generated.h"

class UknightCameraMode;
class UknightCameraFadeHandler;
class UknightCameraModeStack;
class UknightCameraOcclusionHandler;

/** Use CameraMode while the owner's ASC has RequiredTag. Rules are checked in order; the first match wins. */
USTRUCT(BlueprintType)
struct FknightCameraModeRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Camera", meta=(Categories="State"))
	FGameplayTag RequiredTag;

	UPROPERTY(EditAnywhere, Category="Camera")
	TSubclassOf<UknightCameraMode> CameraMode;
};

/**
 * Camera driven by a blended stack of camera modes.
 *
 * Each frame the mode is chosen as: an active temporary override (parry punch-in, finisher), else the first
 * rule whose tag the owner has (State.Flying -> Flight, State.LockedOn -> LockOn, State.Boosting -> Boost),
 * else DefaultCameraMode. Mode changes blend over the new mode's BlendTime.
 *
 * With no DefaultCameraMode set, it behaves like a plain camera component (the template spring arm setup),
 * so Blueprints keep working until they are configured.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightCameraComponent : public UCameraComponent
{
	GENERATED_BODY()

public:
	UknightCameraComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;

	/** Forces a mode for Duration seconds regardless of rules (parry, finishers, scripted beats). */
	UFUNCTION(BlueprintCallable, Category="Knight|Camera")
	void SetTemporaryCameraMode(TSubclassOf<UknightCameraMode> CameraMode, float Duration);

	UFUNCTION(BlueprintCallable, Category="Knight|Camera")
	void ClearTemporaryCameraMode();

	/** Mode currently on top of the stack, for debugging. */
	UknightCameraMode* GetActiveCameraMode() const;

	/**
	 * 공격 휘두르기 카메라 연출. 기계식 타이밍(FknightMechAttackTiming)이 부른다.
	 * Windup = 준비 동작의 락(칼을 젖힌 순간): 시야각을 살짝 조인다. Swing = 휘두르는 순간: 조임을 풀며 시야각이 튀고
	 * 카메라가 보는 방향으로 밀렸다가 돌아온다. Strength 1 = 한손 기준(양손은 더 크게 넘긴다).
	 */
	void StartAttackWindup(float Strength);
	void StartAttackSwing(float Strength);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera")
	TSubclassOf<UknightCameraMode> DefaultCameraMode;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera", meta=(TitleProperty="RequiredTag"))
	TArray<FknightCameraModeRule> CameraModeRules;

	UPROPERTY(EditDefaultsOnly, Instanced, Category="Knight|Camera")
	TObjectPtr<UknightCameraOcclusionHandler> OcclusionHandler;

	/** Fades or hides monsters and tagged props between the camera and the Knight. */
	UPROPERTY(EditDefaultsOnly, Instanced, Category="Knight|Camera")
	TObjectPtr<UknightCameraFadeHandler> FadeHandler;

	/**
	 * 공격 휘두르기 카메라 연출을 쓸지(휘두르는 건 묵직한데 화면이 너무 정적이라 넣음).
	 * PIE 콘솔 knight.Camera.AttackKick 0/1로 바로 비교할 수 있다. 아래 값은 모두 바뀔 수 있는 값.
	 * 기본은 끔(공격 때 카메라 흔들림은 일단 뺌). 다시 쓰려면 BP_Knight에서 켜면 된다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick")
	bool bAttackCameraKick = false;

	/**
	 * 준비 동작(락) 동안 시야각 변화(음수 = 조임). 휘두르면 SwingRiseTime 동안 풀린다.
	 * 너무 인위적으로 흔들려서 크기를 절반으로(조임 -2 → -1, 튐 4 → 2, 밀기 25 → 12)
	 * 하고, 한 프레임에 최대치로 튀던 것을 부드럽게 올라갔다 내려오게 바꿨다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(Units="deg", EditCondition="bAttackCameraKick"))
	float WindupFOV = -1.f;

	/** 휘두를 때 시야각이 넓어지는 크기. SwingRiseTime 동안 올라가고 SwingKickDuration에 0으로 돌아온다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(Units="deg", EditCondition="bAttackCameraKick"))
	float SwingFOV = 2.f;

	/** 휘두를 때 카메라를 보는 방향(캐릭터 쪽)으로 미는 거리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(ClampMin=0, Units="cm", EditCondition="bAttackCameraKick"))
	float SwingPush = 12.f;

	/** 휘두르기 연출이 최대가 되기까지 걸리는 시간(이만큼 부드럽게 올라간다). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(ClampMin=0.01, Units="s", EditCondition="bAttackCameraKick"))
	float SwingRiseTime = 0.06f;

	/** 휘두르기 연출 전체 길이(올라가는 시간 포함). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(ClampMin=0.05, Units="s", EditCondition="bAttackCameraKick"))
	float SwingKickDuration = 0.45f;

	/** 준비 동작 조임이 들어가는 시간. 휘두르기가 안 오면(공격이 끊김) WindupTimeout 뒤 저절로 풀린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(ClampMin=0.01, Units="s", EditCondition="bAttackCameraKick"))
	float WindupBlendTime = 0.12f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Attack Kick", meta=(ClampMin=0.1, Units="s", EditCondition="bAttackCameraKick"))
	float WindupTimeout = 0.6f;

	/**
	 * 몬스터에 가까이 붙으면 시야각을 넓히고 카메라를 뒤·위로 뺀다. 거대 몬스터 바로 앞에서 몬스터 다리만 화면을 채우고
	 * 공격이 안 보이던 문제. 락온 중이면 락온 대상, 아니면 가장 가까운 몬스터를 기준으로 한다(모든 카메라 모드에 같이 적용).
	 * 락온 중 근접 구도는 세 군데가 나눠 맡는다: 락온 카메라 모드(몬스터 크기만큼 거리·피벗 높이), 타깃 락 컴포넌트의
	 * Close Framing(가까우면 바라보는 높이를 낮추고 피치 상한을 CloseMaxPitch로), 여기(몸에 붙으면 뒤·위로 빼고 시야각 확대).
	 * 여기서는 거리를 CloseTargetMaxArmLength까지만 늘리고, 벽 근접 시야각과는 더하지 않고 큰 쪽만 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target")
	bool bCloseTargetFraming = true;

	/** 몬스터 몸(캡슐) 표면까지 거리가 이 안으로 들어오면 보정이 시작된다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetStartDistance = 900.f;

	/** 몬스터 몸 표면까지 거리가 이 이하이면 보정이 최대가 된다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetFullDistance = 150.f;

	/** 최대로 붙었을 때 더할 시야각. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, ClampMax=40, Units="deg", EditCondition="bCloseTargetFraming"))
	float CloseTargetExtraFOV = 10.f;

	/** 최대로 붙었을 때 카메라를 뒤로 빼는 거리. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetPullBack = 150.f;

	/**
	 * 뒤로 빼도 피벗~카메라 거리가 이 값을 넘지 않는다. 락온 카메라 모드(CM_Knight_LockOn)는 몬스터 크기·거리로 이미
	 * 거리를 늘리고 MaxArmLength(760)에서 멈추는데, 그 위에 위 거리를 그대로 더하면 거대 몬스터 앞에서 850cm 가까이 멀어졌다.
	 * 락온 MaxArmLength와 같게 둔다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetMaxArmLength = 760.f;

	/** 최대로 붙었을 때 카메라를 올리는 높이. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetRaise = 50.f;

	/**
	 * 몬스터 크기(락온 반지름)가 이 이상이면 보정을 다 주고, 작으면 그 비율만큼만 준다. 작은 몬스터에 붙을 때 화면이 멀어지지 않게.
	 * 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=1, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetReferenceRadius = 600.f;

	/** 보정이 따라가는 속도. 작을수록 부드럽지만 늦다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0.1, EditCondition="bCloseTargetFraming"))
	float CloseTargetBlendSpeed = 3.f;

	/** 락온이 아닐 때 가까운 몬스터를 찾는 반경. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Close Target", meta=(ClampMin=0, Units="cm", EditCondition="bCloseTargetFraming"))
	float CloseTargetSearchRadius = 3000.f;

private:
	/** 지금 몬스터에 붙은 정도(0..1, 크기 비율 포함). 몬스터 찾기는 CloseTargetSearchInterval마다 한 번. */
	float EvaluateCloseTargetAlpha(float DeltaTime);
	/** 반경 안에서 락온할 수 있는 가장 가까운 몬스터. */
	static AActor* FindClosestTargetable(const AActor* Owner, float Radius);
	float SmoothedCloseTarget = 0.f;
	TWeakObjectPtr<AActor> CachedCloseTarget;
	double NextCloseTargetSearchTime = 0.0;
	/** 지금 프레임의 공격 연출 시야각 변화와 앞으로 미는 거리. */
	void EvaluateAttackKick(float& OutFOV, float& OutPush) const;

	double WindupStartTime = -1.0;
	float WindupStrength = 0.f;
	double SwingStartTime = -1.0;
	float SwingStrength = 0.f;
	/** 휘두르기가 시작될 때 남아 있던 연출(준비 동작 조임·앞 공격의 휘두르기). 새 휘두르기가 올라가는 동안 부드럽게 풀어 끊김이 없게 한다. */
	float CarriedFOVAtSwing = 0.f;
	float CarriedPushAtSwing = 0.f;

	TSubclassOf<UknightCameraMode> DetermineCameraMode() const;

	UPROPERTY(Transient)
	TObjectPtr<UknightCameraModeStack> ModeStack;

	UPROPERTY(Transient)
	TSubclassOf<UknightCameraMode> TemporaryMode;

	double TemporaryModeEndTime = 0.0;
};
