#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "Camera/knightCameraVolume.h"
#include "GameplayTagContainer.h"
#include "knightCameraComponent.generated.h"

class AknightCameraVolume;
class UknightCameraMode;
class UknightCameraFadeHandler;
class UknightCameraModeStack;
class UknightCameraOcclusionHandler;
struct FknightCameraModeView;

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
 * 다른 시스템(보스 최후 궁극기 카메라 등)이 잠시 바꾸는 구도. 지금 카메라 모드(기본·락온 등)가 만든 시점 위에 더한다.
 * SetExternalFraming의 BlendTime 동안 부드럽게 따라가고, 벽 판정은 더한 뒤에 한다(벽에 막히면 당겨진다).
 */
USTRUCT(BlueprintType)
struct FknightCameraFraming
{
	GENERATED_BODY()

	/** 카메라를 보는 방향 뒤로 더 빼는 거리. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin=0, Units="cm"))
	float ExtraArmLength = 0.f;

	/** 더 넓힐 시야각. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin=-30, ClampMax=40, Units="deg"))
	float ExtraFOV = 0.f;

	/** 더 올려다볼 각도(양수 = 위). 피벗을 중심으로 돌아서 나이트는 화면의 같은 자리에 남는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin=-30, ClampMax=30, Units="deg"))
	float ExtraPitch = 0.f;

	/** FocusLocation 쪽으로 시점을 돌리는 정도(0 = 그대로, 1 = 정면으로 봄). 시점만 돌리고 조작 회전은 그대로다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin=0, ClampMax=1))
	float FocusWeight = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FVector FocusLocation = FVector::ZeroVector;

	/** 뒤로 뺀 뒤 피벗~카메라 거리 상한(0 = 없음). 카메라 모드가 이미 이보다 멀면 당기지는 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin=0, Units="cm"))
	float MaxArmLength = 0.f;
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

	/**
	 * Framing을 지금 카메라 모드 위에 더한다. BlendTime은 새 값으로 따라가는 대략적인 시간(임계 감쇠 스프링).
	 * 같은 값을 매 프레임 불러도 된다(움직이는 대상을 FocusLocation으로 따라갈 때).
	 */
	void SetExternalFraming(const FknightCameraFraming& Framing, float BlendTime);

	/** 더한 구도를 BlendTime 동안 0으로 돌린다. 돌아오는 동안에는 마지막 FocusLocation을 쓴다. */
	void ClearExternalFraming(float BlendTime);

	/** 가리는 것 흐리기 담당. 가려진 나이트 실루엣·보스 가림 부분 투명 모디파이어가 가림 판정(전부 가림·일부 가림)을 읽는다. */
	UknightCameraFadeHandler* GetFadeHandler() const { return FadeHandler; }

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

	/**
	 * 보스 하단 구도: 나이트가 거대 몬스터 몸 아래로 파고들면 카메라를 피벗 기준으로 아래로 돌려 위를 올려다보는 구도로 바꾼다.
	 * 몸 아래에서는 보스 배·다리가 화면을 덮어 다음 동작이 안 보이던 문제(튜터 피드백 #721).
	 * 판정: 나이트 머리 위로 UnderCheckHeight까지 구를 쓸어 올려, 락온할 수 있는 몬스터 몸(메시 물리 바디)에 닿으면 '아래에 있음'.
	 * 시점만 돌리고 조작 회전(이동·락온 방향)은 그대로다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss")
	bool bUnderBossFraming = true;

	/** 머리 위로 몬스터 몸을 찾는 높이와 구 반지름. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderCheckHeight = 1500.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=1, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderCheckRadius = 80.f;

	/**
	 * 나이트 바로 위가 몸에 덮였을 때, 앞뒤좌우로 이만큼 떨어진 곳도 검사해 몸에 덮인 비율만큼 구도를 바꾼다.
	 * 몸 가장자리에서는 조금만, 배 한가운데로 들어갈수록 끝까지 바뀌어 켜짐/꺼짐처럼 느껴지지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderProbeSpread = 150.f;

	/** 몸 아래일 때 더할 시야각(도). 배 아래에서도 몸 윤곽이 화면에 들어오게. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, ClampMax=30, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderExtraFOV = 6.f;

	/** 이 크기(락온 반지름) 이상인 몬스터만 대상(미노타우르스 같은 사람 크기 몬스터는 제외). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderMinTargetRadius = 700.f;

	/** 몸 아래일 때 시점을 위로 더 드는 각도와 상한(도). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, ClampMax=60, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderPitchUp = 25.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, ClampMax=80, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderMaxPitch = 45.f;

	/**
	 * 상한(UnderMaxPitch)에 가까워지면 이 폭(도)부터 점점 덜 올라가게 한다. 상한에서 딱 멈추면 각도가 걸리는 느낌이 났다.
	 * 0이면 상한에서 바로 멈춘다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=30, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderPitchSoftKnee = 10.f;

	/**
	 * 바라보는 방향: 카메라가 보스 몸 바깥쪽을 볼 때 UnderPitchUp에 곱하는 배율(몸 한가운데를 볼 때 1).
	 * 바깥을 볼 때는 카메라가 배 밑에 있어 많이 올려다보면 배만 보였다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=1, EditCondition="bUnderBossFraming"))
	float UnderAwayPitchScale = 0.5f;

	/** 보스 중심에서 이 거리 안이면 방향 보정을 점점 뺀다(중심 바로 아래에서는 방향이 막 바뀌어 흔들리지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=1, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderDirectionRadius = 250.f;

	/**
	 * 배 높이: 나이트 머리에서 보스 몸까지 높이가 Low 이하면 LowScale, High 이상이면 HighScale을 UnderPitchUp에 곱한다.
	 * 배가 높이 떠 있는 보스(흑관)는 아래로 내려가 올려다볼 공간이 있어 다 주고, 배가 낮은 보스(잔열·잔향)나
	 * 그로기로 엎드린 몸 아래에서는 조금만 든다. 반대로(낮을수록 더) 두었더니 잔열·잔향 아래에서 카메라가
	 * 바닥까지 내려갔고, 잔향 그로기 때 가장 심했다. 실제 배 높이는 knight.Camera.DebugUnderBoss 1로 본다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderLowBellyHeight = 200.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderHighBellyHeight = 700.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=2, EditCondition="bUnderBossFraming"))
	float UnderLowBellyPitchScale = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=2, EditCondition="bUnderBossFraming"))
	float UnderHighBellyPitchScale = 1.f;

	/**
	 * 원래 시점 각도: 플레이어 시점이 UnderLookDownPitch 이하(아래를 봄)면 LookDownScale, UnderLookUpPitch 이상(이미 위를 봄)이면
	 * LookUpScale을 UnderPitchUp에 곱한다. 이미 올려다보는데 25도를 더 들면 바로 상한에 붙었다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=-89, ClampMax=89, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderLookDownPitch = -20.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=-89, ClampMax=89, Units="deg", EditCondition="bUnderBossFraming"))
	float UnderLookUpPitch = 30.f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=2, EditCondition="bUnderBossFraming"))
	float UnderLookDownPitchScale = 1.1f;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0, ClampMax=2, EditCondition="bUnderBossFraming"))
	float UnderLookUpPitchScale = 0.5f;

	/** 방향·배 높이 보정이 바뀌는 데 걸리는 대략적인 시간(임계 감쇠 스프링). 카메라를 돌리거나 배 높이가 바뀌어도 각도가 부드럽게 변한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0.05, Units="s", EditCondition="bUnderBossFraming"))
	float UnderAngleSmoothTime = 0.7f;

	/**
	 * 최종적으로 더 올려다볼 각도(모든 보정을 합친 값)를 따라가는 대략적인 시간(임계 감쇠 스프링).
	 * 방향·배 높이·시점 각도가 동시에 바뀌면 각도가 휙휙 바뀌던 것을 한 번 더 다듬는다. 클수록 느긋하다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss|Angle", meta=(ClampMin=0.05, Units="s", EditCondition="bUnderBossFraming"))
	float UnderPitchSmoothTime = 0.5f;

	/** 몸 아래일 때 카메라 거리 배율(배 아래 공간이 좁아서 조금 당긴다). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0.3, ClampMax=1, EditCondition="bUnderBossFraming"))
	float UnderArmScale = 0.8f;

	/** 몸에서 벗어난 뒤에도 이 시간 동안은 하단 구도를 유지한다(몸 가장자리에서 구도가 깜빡이지 않게). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, Units="s", EditCondition="bUnderBossFraming"))
	float UnderHoldTime = 0.5f;

	/**
	 * 하단 구도로 바뀌고 돌아오는 데 걸리는 대략적인 시간(초). 스프링(임계 감쇠)으로 따라가서 출발·도착이 모두 부드럽다.
	 * 클수록 느긋하게 바뀐다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0.05, Units="s", EditCondition="bUnderBossFraming"))
	float UnderSmoothTime = 0.6f;

	/**
	 * 하단 구도에서 카메라가 내려갈 수 있는 가장 낮은 높이(나이트 발바닥 기준, cm). 이보다 내려가 바닥에 닿으면 벽 판정이
	 * 카메라를 순간적으로 당겨 화면이 툭툭 끊겼다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Under Boss", meta=(ClampMin=0, Units="cm", EditCondition="bUnderBossFraming"))
	float UnderMinCameraHeight = 70.f;

	/**
	 * 보스 가림 구도: 거대 몬스터 몸(다리·날개)이 카메라와 나이트 사이를 가리면 카메라를 피벗 기준으로 위로 돌려 내려다보는
	 * 구도로 바꾼다(몸 너머로 나이트가 보이게). 흑관 근접전에서 앞다리·날개가 화면을 덮어 나이트가 안 보이던 문제.
	 * 흐름: 페이드 핸들러가 매 프레임 재는 표본 선 가림 비율(나이트 몸 5곳, GetMonsterCoverFraction)이 CoverMinFraction 이상이면
	 * 켜고, 가림이 풀려도 CoverHoldTime 동안 유지한다(들어 올려 가림이 풀리자마자 내려오며 출렁이지 않게). 몸 아래
	 * (보스 하단 구도)에서는 쓰지 않는다. 시점만 돌리고 조작 회전은 그대로다. 일부만 가리는 경우는 가려진 나이트
	 * 실루엣(UknightCameraModifier_KnightSilhouette)이 맡는다.
	 * 조절: BP_Knight → 카메라(FollowCamera) → Boss Cover. 확인: 콘솔 knight.Camera.BossCoverFraming 0/1로 비교,
	 * knight.Camera.DebugFade 1로 표본 선과 가린 비율, knight.Camera.DebugUnderBoss 1로 구도 값을 본다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover")
	bool bBossCoverFraming = true;

	/** 표본 선(5개) 중 이 비율 이상을 몸이 막으면 켠다(0.2 = 한 개). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=0.1, ClampMax=1, EditCondition="bBossCoverFraming"))
	float CoverMinFraction = 0.2f;

	/** 가려졌을 때 더 내려다볼 각도(도). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=0, ClampMax=30, Units="deg", EditCondition="bBossCoverFraming"))
	float CoverPitchDown = 10.f;

	/** 이보다 더 내려다보지는 않는다(플레이어가 이미 내려다보고 있으면 바꾸지 않는다). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=-80, ClampMax=0, Units="deg", EditCondition="bBossCoverFraming"))
	float CoverMinPitch = -40.f;

	/** 가림이 풀린 뒤에도 이 시간 동안 구도를 유지한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=0, Units="s", EditCondition="bBossCoverFraming"))
	float CoverHoldTime = 1.5f;

	/** 구도로 바뀌고 돌아오는 데 걸리는 대략적인 시간(임계 감쇠 스프링). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=0.05, Units="s", EditCondition="bBossCoverFraming"))
	float CoverSmoothTime = 0.45f;

	/** 이 크기(락온 반지름) 이상인 몬스터에 가려질 때만 쓴다(사람 크기 몬스터는 제외). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Camera|Boss Cover", meta=(ClampMin=0, Units="cm", EditCondition="bBossCoverFraming"))
	float CoverMinTargetRadius = 500.f;

private:
	/**
	 * 나이트가 들어 있는 카메라 볼륨(AknightCameraVolume) 중 Priority가 가장 높은 것을 고르고, 그 값(VolumeSettings)과
	 * 섞인 정도(VolumeAlpha)를 갱신한다. 볼륨에서 나오면 마지막 값을 두고 VolumeAlpha만 0으로 돌아간다.
	 */
	void UpdateCameraVolume(float DeltaTime);
	TWeakObjectPtr<AknightCameraVolume> ActiveVolume;
	FknightCameraVolumeSettings VolumeSettings;
	float VolumeAlpha = 0.f;
	float VolumeAlphaRate = 0.f;
	float VolumeBlendTime = 0.6f;

	/** 지금 거대 몬스터 몸 아래에 있는 정도(0..1, 부드럽게 따라감). */
	float EvaluateUnderBossAlpha(float DeltaTime);
	float SmoothedUnderBoss = 0.f;
	float UnderBossRate = 0.f;
	float LastUnderCoverage = 0.f;
	double LastUnderBossTime = -1.0;
	/** 마지막으로 나이트 바로 위를 덮은 보스와, 머리에서 그 몸까지 높이(cm). */
	TWeakObjectPtr<AActor> LastUnderActor;
	float LastUnderBellyHeight = 0.f;

	/** 하단 구도에서 더 올려다볼 각도의 배율(바라보는 방향 × 배 높이, 부드럽게 따라감). */
	float EvaluateUnderAngleScale(float DeltaTime, const FRotator& ViewRotation);
	float SmoothedUnderAngleScale = 1.f;
	float UnderAngleScaleRate = 0.f;
	/** 디버그 표시용: 마지막으로 계산한 방향·배 높이 배율(스프링 전). */
	float LastUnderDirectionScale = 1.f;
	float LastUnderHeightScale = 1.f;
	/** 지금 더 올려다보는 각도(도, 스프링으로 따라감). */
	float SmoothedUnderExtraPitch = 0.f;
	float UnderExtraPitchRate = 0.f;

	/** 지금 보스 가림 구도 정도(0..1, 스프링으로 따라감). UnderBoss가 켜져 있으면 0으로 돌아간다. */
	float EvaluateBossCoverAlpha(float DeltaTime, float UnderBoss);
	float SmoothedBossCover = 0.f;
	float BossCoverRate = 0.f;
	double LastBossCoverTime = -1.0;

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

	/** 외부 구도(SetExternalFraming)를 스프링으로 따라가 ModeView에 더한다. 시야각은 CurrentFraming.ExtraFOV로 나중에 더한다. */
	void ApplyExternalFraming(float DeltaTime, FknightCameraModeView& ModeView);
	FknightCameraFraming TargetFraming;
	/** 지금 값. FocusLocation은 대상이 순간이동해도 시점이 튀지 않게 따라가는 값이다. */
	FknightCameraFraming CurrentFraming;
	float FramingArmRate = 0.f;
	float FramingFOVRate = 0.f;
	float FramingPitchRate = 0.f;
	float FramingFocusRate = 0.f;
	float FramingBlendTime = 0.5f;
	bool bFramingFocusValid = false;

	UPROPERTY(Transient)
	TObjectPtr<UknightCameraModeStack> ModeStack;

	UPROPERTY(Transient)
	TSubclassOf<UknightCameraMode> TemporaryMode;

	double TemporaryModeEndTime = 0.0;
};
