// 보스 최후 궁극기 카메라
//
// 어려움 난이도 보스가 체력 0에서 최후 궁극기(AknightMonsterCharacterBase::OnFinalUltimateChanged)를 쓰는 동안 나이트 카메라를 맞춘다.
// 원칙: 조작하는 동안은 플레이어 카메라(거리·시야각·올려다보기·보스 쪽 끌림만 더함), 피할 공격이 없는 짧은 순간만 연출 카메라.
//   1. 발동(Preparing): 보스를 크게 잡는 연출 컷을 재생한다. 컷을 정상 종료하면 카메라와 조작을 돌려주고 게임 모드에 알린다.
//   2. 궁극기 동안: 보스 어빌리티의 단계 신호(OnStageChanged)마다 프로필의 Stages[단계 이름] 구도로 바꾼다. 없는 단계는 Base.
//      구도는 지금 카메라 모드(기본·락온) 위에 더한다(UknightCameraComponent::SetExternalFraming).
//      단계가 시작될 때 흔들림(ShakeIntensity)이나 짧은 연출 컷(ShotSeconds, 잔향 추락·흑관 붕괴)을 낼 수 있다.
//   3. 처형 대기(ExecutionReady): Stages["ExecutionReady"]가 있으면 그 구도, 없으면 평소 카메라로 돌아온다.
//   4. 처형(Executing)·사망(Finished)·레이드 실패: 구도를 풀고 손을 뗀다. 처형 카메라와 처치 연출이 이어받는다.
//      연출 컷이 돌고 있었어도 시점이 이미 다른 카메라(처치 연출 등)로 넘어갔으면 건드리지 않는다.
//   5. 처형 컷(Exec_*_Cut1~5)과 처형 뒤 여운 컷(Exec_*_Finale)은 처형 연출(UknightFinalUltimateExecutionComponent)이
//      PlayExternalShot으로 부른다. 컷 구도 스타일(거리·높이·회전·시야각 변화)은 cpp의 ResolveCinematicCutStyle.
//   6. 연출 컷이 화면에 있는 동안(컷이 끝나 플레이어 카메라로 돌아가는 블렌드 포함, IsShotOnScreen) HUD(AknightHUD)가
//      HUD를 숨기고, 처형으로 끝난 레이드는 결과 화면을 여운 컷과 복귀 블렌드가 끝난 뒤에 연다.
// 단계 이름 = 각 어빌리티 단계 enum 값의 이름(잔열 EknightCoreOverloadStage, 잔향 EknightResonanceStage,
// 흑관 EknightCrystalCollapseStage). 예: Ring, GrandResonance, BlastWarning.
// 조절(BP_Knight → FinalUltimateCamera): 보스별 프로필 Janyeol·Janhyang·Heukgwan, 어빌리티를 못 찾았을 때 DefaultProfile.
// 확인: 출력 로그 LogknightCamera의 "final ultimate camera" 줄, 화면 표시 knight.Camera.DebugFinalUltimate 1.

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "Components/ActorComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_HeukgwanCrystalCollapse.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanhyangResonance.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "knightFinalUltimateCameraComponent.generated.h"

class ACineCameraActor;
class APlayerController;
class UGameplayAbility;
class UPointLightComponent;
class UknightCameraComponent;

/** 짧은 연출 컷 하나. 보스 몸을 기준으로 놓고, 컷 동안 보스를 계속 바라본다. */
USTRUCT(BlueprintType)
struct FknightFinalUltimateShot
{
	GENERATED_BODY()

	/** 보스 정면에서 돌아간 각도(양수 = 보스 기준 오른쪽). 컷이 시작될 때 방향을 정하고 컷 동안 바꾸지 않는다. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=-180, ClampMax=180, Units="deg"))
	float Yaw = 25.f;

	/** 보스 몸 반지름(락온 반지름)의 몇 배 떨어져서 잡을지. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=0.5, ClampMax=10))
	float DistanceScale = 2.2f;

	/** 몸 가운데에서 카메라 높이(몸 반높이의 배율). 음수면 아래에서 올려다본다. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=-2, ClampMax=3))
	float HeightScale = 0.2f;

	/** 몸 가운데에서 바라보는 점의 높이(몸 반높이의 배율). */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=-1, ClampMax=1))
	float AimHeightScale = 0.2f;

	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=20, ClampMax=120, Units="deg"))
	float FieldOfView = 60.f;

	/** 보스가 움직이면 카메라가 따라가는 대략적인 시간. 0이면 처음 자리에 서서 바라보기만 한다. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=0, Units="s"))
	float FollowTime = 0.5f;

	/** 플레이어 카메라에서 이 컷으로 넘어오는 시간과 다시 돌아가는 시간. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=0, Units="s"))
	float BlendIn = 0.3f;

	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=0, Units="s"))
	float BlendOut = 0.6f;

	/** 컷 동안 이동·시점 입력을 막는다. */
	UPROPERTY(EditAnywhere, Category="Shot")
	bool bBlockInput = true;

	/** true면 보스 정면 대신 '보스→플레이어 방향'을 기준(0°)으로 삼아 플레이어와 보스를 함께 잡는다. */
	UPROPERTY(EditAnywhere, Category="Shot")
	bool bAlignToPlayerAxis = false;

	/** 바라보는 점을 보스 중심(0)에서 플레이어 쪽(1)으로 섞는 비율. 찌르기·처형 2샷 구도에 쓴다. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=0, ClampMax=1))
	float AimPlayerWeight = 0.f;

	/** 컷이 흐르는 동안 카메라가 안쪽으로 파고드는(양수) 또는 빠지는(음수) 비율. */
	UPROPERTY(EditAnywhere, Category="Shot", meta=(ClampMin=-0.5, ClampMax=0.5))
	float DriftIn = 0.f;
};

/** 한 단계 동안의 카메라. 거리·시야각·올려다보기·보스 쪽 끌림은 지금 카메라 모드 위에 더하는 양이다. */
USTRUCT(BlueprintType)
struct FknightFinalUltimateCameraBeat
{
	GENERATED_BODY()

	/** 카메라를 뒤로 더 빼는 거리. 경기장이 더 보이게. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0, Units="cm"))
	float ExtraArmLength = 250.f;

	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=-30, ClampMax=40, Units="deg"))
	float ExtraFOV = 5.f;

	/** 더 올려다볼 각도(하늘에 뜬 잔향을 화면 위쪽에 두기). */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=-30, ClampMax=30, Units="deg"))
	float ExtraPitch = 0.f;

	/** 보스 쪽으로 시점을 돌리는 정도(0~1). 조작 회전은 그대로라 다른 곳을 봐도 보스가 화면 가장자리로 들어온다. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0, ClampMax=1))
	float BossPull = 0.f;

	/** 이 구도로 바뀌는 데 걸리는 대략적인 시간. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0.05, Units="s"))
	float BlendTime = 0.8f;

	/** 단계가 시작될 때 흔들림 세기(카메라 매니저의 HeavyImpactShake). 0이면 흔들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 0.f;

	/** 단계가 시작될 때 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). 흑관 결정 창 패링 반격 등에 쓴다. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 1.f;

	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.f;

	/** 피할 공격이 시작되는 단계. 연출 컷이 돌고 있으면 바로 플레이어 카메라로 돌려준다. */
	UPROPERTY(EditAnywhere, Category="Beat")
	bool bReturnControl = false;

	/** 0보다 크면 단계가 시작될 때 Shot 컷을 이 시간 동안 보여 준다. */
	UPROPERTY(EditAnywhere, Category="Beat", meta=(ClampMin=0, Units="s"))
	float ShotSeconds = 0.f;

	UPROPERTY(EditAnywhere, Category="Beat", meta=(EditCondition="ShotSeconds > 0"))
	FknightFinalUltimateShot Shot;
};

/** 보스 최후 궁극기 발동·패턴 구간 화면 색보정(PostProcess). 처형 대기·종료 시 자연스럽게 0으로 복귀한다. */
USTRUCT(BlueprintType)
struct FknightFinalUltimateColorGrade
{
	GENERATED_BODY()

	/** 전체 화면 색조. 흰색이면 색을 바꾸지 않는다. */
	UPROPERTY(EditAnywhere, Category="Color Grade")
	FLinearColor SceneTint = FLinearColor::White;

	/** 하이라이트·광원 색감 배율. */
	UPROPERTY(EditAnywhere, Category="Color Grade")
	FLinearColor ColorGain = FLinearColor::White;

	/** 화면 채도 배율(1 = 원본). */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0.4, ClampMax=1.6))
	float Saturation = 1.f;

	/** 화면 명암 대비 배율(1 = 원본). */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0.7, ClampMax=1.5))
	float Contrast = 1.f;

	/** 가장자리 비네트 세기. */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0, ClampMax=1))
	float VignetteIntensity = 0.45f;

	/** 발동 컷(Preparing) 동안 적용할 색보정 강도(0 = 끔). */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0, ClampMax=1))
	float IntroWeight = 0.f;

	/** 궁극기 본편(Active) 조작 중 유지할 색보정 강도(시인성을 위해 발동 컷보다 낮게 둔다). */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0, ClampMax=1))
	float ActiveWeight = 0.f;

	/** 색보정이 들어오는 시간. */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0.05, Units="s"))
	float FadeInTime = 0.35f;

	/** 처형 대기·종료 시 색보정이 빠지는 시간. */
	UPROPERTY(EditAnywhere, Category="Color Grade", meta=(ClampMin=0.05, Units="s"))
	float FadeOutTime = 0.75f;
};

/** 최후 궁극기 보스별 색보정을 플레이어 카메라 매니저 후처리에 부드럽게 덧씌우는 모디파이어. */
UCLASS()
class KNIGHT_API UknightCameraModifier_FinalUltimateGrade : public UCameraModifier
{
	GENERATED_BODY()

public:
	void SetGrade(const FknightFinalUltimateColorGrade& InGrade, float InTargetWeight);
	void ClearGrade(float InFadeOutTime);

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
	virtual void ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings) override;

private:
	FknightFinalUltimateColorGrade Grade;
	float CurrentWeight = 0.f;
	float TargetWeight = 0.f;
	float ActiveFadeOutTime = 0.75f;
};

/** 보스 한 마리의 최후 궁극기 카메라. */
USTRUCT(BlueprintType)
struct FknightFinalUltimateCameraProfile
{
	GENERATED_BODY()

	/** 발동 순간 컷(체력 0이 되는 순간 보스를 크게 잡는다). */
	UPROPERTY(EditAnywhere, Category="Profile")
	FknightFinalUltimateShot Intro;

	/** 발동 컷 길이. 0이면 컷 없이 바로 플레이어 카메라. */
	UPROPERTY(EditAnywhere, Category="Profile", meta=(ClampMin=0, Units="s"))
	float IntroSeconds = 1.5f;

	/** 발동 컷·궁극기 본편 화면 색보정. */
	UPROPERTY(EditAnywhere, Category="Profile")
	FknightFinalUltimateColorGrade ColorGrade;

	/** 단계 구도가 없을 때 쓰는 구도. */
	UPROPERTY(EditAnywhere, Category="Profile")
	FknightFinalUltimateCameraBeat Base;

	/** 단계 이름 → 구도. 'ExecutionReady'는 처형 대기에 들어갈 때. */
	UPROPERTY(EditAnywhere, Category="Profile")
	TMap<FName, FknightFinalUltimateCameraBeat> Stages;
};

UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightFinalUltimateCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightFinalUltimateCameraComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 지금 카메라를 맞추고 있는 보스. 최후 궁극기 중이 아니면 nullptr. */
	AknightMonsterCharacterBase* GetBoss() const { return Boss.Get(); }

	/** 연출 컷이 돌고 있는지. */
	bool IsPlayingShot() const { return bShotActive; }

	/**
	 * 연출 컷이 화면에 나와 있거나, 컷이 끝나 플레이어 카메라로 돌아가는 블렌드 중인지.
	 * HUD가 이 동안 HUD를 숨기고, 처형으로 끝난 레이드의 결과 화면을 여운 컷과 복귀 블렌드 뒤로 미룰 때 본다.
	 */
	bool IsShotOnScreen() const;

	/**
	 * 외부 시스템(잔열 찌르기, 처형 연출 등)이 보스를 기준으로 짧은 연출 컷을 재생할 때 쓴다.
	 * 시점이 플레이어 카메라(또는 기존 연출 컷)일 때만 잡고, 시작했으면 true.
	 */
	bool PlayExternalShot(AknightMonsterCharacterBase* TargetBoss, const FknightFinalUltimateShot& InShot, float Seconds, FName Label = NAME_None);

	/**
	 * 지금 나오는 연출 컷을 타격 순간에 맞춰 흔든다: 조준점 쪽으로 Distance만큼 파고들며 시야각을 FovDelta만큼 좁히고 Roll만큼 기울인 채
	 * HoldSeconds 동안 버티다가, ReturnSeconds 동안 반대쪽으로 한 번 튕기며 돌아온다(모두 실제 초). 컷이 바뀌면 사라진다.
	 */
	void PunchShot(float Distance, float FovDelta, float Roll, float HoldSeconds, float ReturnSeconds);

	/** 외부에서 시작한 연출 컷을 멈춘다. 시점이 아직 이 컷일 때만 플레이어 카메라로 돌려놓는다. */
	void StopExternalShot(float BlendOut);

	/**
	 * 에디터·PIE 검수용 미리보기. ShotKey에 'Intro', 'Fall', 'Collapse' 등을 넘기면 해당 보스 프로필의 컷과 색보정을 재생한다.
	 * 'Clear'를 넘기면 컷과 색보정을 즉시 해제한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Final Ultimate Camera")
	bool PreviewUltimateShot(AknightMonsterCharacterBase* TargetBoss, FName ShotKey, float Seconds = 2.f);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera")
	FknightFinalUltimateCameraProfile Janyeol;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera")
	FknightFinalUltimateCameraProfile Janhyang;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera")
	FknightFinalUltimateCameraProfile Heukgwan;

	/** 보스에게서 위 세 궁극기 어빌리티를 못 찾았을 때. 단계 신호가 없어 Base와 발동 컷만 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera")
	FknightFinalUltimateCameraProfile DefaultProfile;

	/** 뒤로 뺀 뒤 피벗~카메라 거리 상한(락온 카메라가 이미 멀리 빼 둔 위에 더해도 이 이상은 멀어지지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera", meta=(ClampMin=0, Units="cm"))
	float MaxArmLength = 1100.f;

	/** 피할 공격 단계가 와서 컷을 끊을 때 플레이어 카메라로 돌아오는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera", meta=(ClampMin=0, Units="s"))
	float ReturnControlBlendTime = 0.25f;

	/** 처형 대기·처형·레이드 실패 때 더한 구도를 푸는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera", meta=(ClampMin=0.05, Units="s"))
	float ReleaseBlendTime = 0.6f;

	/** 연출 컷 카메라가 벽·바닥에 묻히지 않게 몸 가운데에서 쓸어 보는 구 반지름. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Camera", meta=(ClampMin=0, Units="cm"))
	float ShotProbeRadius = 30.f;

private:
	UFUNCTION()
	void HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 Round);

	UFUNCTION()
	void HandleCoreOverloadStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring);

	UFUNCTION()
	void HandleResonanceStage(EknightResonanceStage Stage);

	UFUNCTION()
	void HandleCollapseStage(EknightCrystalCollapseStage Stage);

	void HandleActorSpawned(AActor* Actor);
	void BindMonster(AknightMonsterCharacterBase* Monster);

	void BeginSession(AknightMonsterCharacterBase& Monster);
	void TryStartIntro();
	void FinishIntro();
	void SetIntroProtection(bool bProtected);

	UFUNCTION()
	void HandleRoundChanged(AknightMonsterCharacterBase* Monster, int32 Round);
	/** 구도를 BlendTime 동안 풀고 손을 뗀다. 연출 컷은 시점이 아직 이 컷일 때만 플레이어 카메라로 돌린다. */
	void EndSession(float BlendTime, const TCHAR* Reason);
	/** 보스의 최후 궁극기 어빌리티를 찾아 단계 신호에 붙고, 쓸 프로필을 고른다. */
	void BindUltimateAbility(AknightMonsterCharacterBase& Monster);
	void UnbindUltimateAbility();
	const FknightFinalUltimateCameraProfile& ResolveProfile(const AknightMonsterCharacterBase& Monster, FName& OutName) const;
	void ApplyColorGrade(const FknightFinalUltimateColorGrade& Grade, float TargetWeight);
	void ClearColorGrade();

	/** Key 단계의 구도로 바꾼다(없으면 Base). 흔들림·연출 컷·컷 끊기도 여기서. */
	void ApplyBeat(FName Key);
	void PushFraming();

	bool StartShot(AknightMonsterCharacterBase* TargetBoss, const FknightFinalUltimateShot& InShot, float Seconds, FName Label, bool bExternal);
	void EndShot(float BlendOut);
	void UpdateShotCamera(float DeltaTime, bool bSnap);

	/** 보스 몸 가운데(메시 경계 중심), 반지름(락온 반지름), 반높이. */
	bool GetBossBody(FVector& OutCenter, float& OutRadius, float& OutHalfHeight) const;
	bool GetBossBody(const AknightMonsterCharacterBase* Monster, FVector& OutCenter, float& OutRadius, float& OutHalfHeight) const;
	APlayerController* GetLocalController() const;
	UknightCameraComponent* GetCamera() const;
	void SetInputBlocked(bool bBlocked);
	void UpdateTickEnabled();
	void DrawDebug() const;

	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	/** 보스 하나의 최후 궁극기를 맡고 있는지(발동 ~ 처형 시작). */
	bool bSession = false;
	bool bIntroPending = false;
	bool bIntroProtected = false;
	/** 궁극기 패턴이 돌고 있는지(Active). 처형 대기 뒤의 단계 신호(어빌리티가 끝나며 보내는 Inactive)는 무시한다. */
	bool bPatternActive = false;
	TWeakObjectPtr<UGameplayAbility> UltimateAbility;
	TArray<TWeakObjectPtr<AknightMonsterCharacterBase>> BoundMonsters;
	FDelegateHandle ActorSpawnedHandle;

	/** 고른 프로필(이 컴포넌트의 프로필 중 하나)과 이름. */
	const FknightFinalUltimateCameraProfile* Profile = nullptr;
	FName ProfileName;

	/** 지금 구도와 그 단계 이름(로그·화면 표시용). */
	FknightFinalUltimateCameraBeat Beat;
	FName BeatName;
	bool bFraming = false;

	UPROPERTY(Transient)
	TObjectPtr<ACineCameraActor> ShotCamera;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> ShotHeroLight;
	TWeakObjectPtr<AknightMonsterCharacterBase> ShotBoss;
	FknightFinalUltimateShot Shot;
	FName ShotLabel;
	bool bShotActive = false;
	bool bExternalShot = false;
	/** 시점을 이 컷으로 넘긴 뒤 아직 돌려놓지 않았는지. */
	bool bViewOnShot = false;
	bool bInputBlocked = false;
	double ShotStartTime = 0.0;
	float ShotDuration = 0.f;
	double ShotEndTime = 0.0;
	/** 컷이 끝나 플레이어 카메라로 돌아가는 블렌드가 끝나는 월드 시각(IsShotOnScreen). 음수면 돌아가는 중이 아니다. */
	double ShotReturnEndTime = -1.0;
	/** 컷 방향(월드, 컷이 시작될 때 정함)과 따라가는 카메라 위치. */
	FVector ShotDirection = FVector::ForwardVector;
	FVector ShotLocation = FVector::ZeroVector;

	/** PunchShot 상태(실제 시각 기준). ReturnSeconds가 0이면 꺼져 있다. */
	double PunchStartRealTime = 0.0;
	float PunchDistance = 0.f;
	float PunchFovDelta = 0.f;
	float PunchRoll = 0.f;
	float PunchHoldSeconds = 0.f;
	float PunchReturnSeconds = 0.f;
};
