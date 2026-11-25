// 최후 궁극기 처형·잔열 노심 찌르기 상호작용 컴포넌트
//
// 보스 코드를 고치지 않고 나이트 쪽에서 최후 궁극기 상호작용(F, UknightGameplayAbility_Interact)을 붙인다.
// 흐름:
//   1. 잔열 노심 노출(CoreExposed): 임시 상호작용 지점(AknightFinalUltimateInteractPoint)을 잔열 위치에 활성화한다.
//      - CanInteract는 잔열 어빌리티의 CanStabCore(플레이어, 현재 회차)를 그대로 따른다.
//      - 1~2회차 F: 무적(State.Invulnerable) + 입력 잠금(State.InputBlocked) + 옆에서 잡는 1초 연출 컷
//        (UknightFinalUltimateCameraComponent::PlayExternalShot) + 타격 멈칫 → ConfirmCoreStab 호출(밀려남 시작).
//      - 3회차 F: ConfirmCoreStab(3)으로 처형 진입 후 곧바로 처형 연출로 이어진다.
//   2. 보스 쓰러짐(ExecutionReady): 상호작용 지점을 보스 위치에 활성화한다.
//      - F: BeginFinalExecution → 무적 + 입력 잠금 + 처형 연출 컷(ExecutionDuration) → CompleteFinalExecution(플레이어).
//      - 완료 시 기존 처치 연출이 시점을 가져갔으면 건드리지 않고, 아니면 플레이어 카메라로 돌려놓는다.
//   3. 레이드 실패·귀환, 플레이어 사망, 보스 소멸, EndPlay 시 걸어 둔 태그·타이머·상호작용 지점을 모두 정리한다.
// 조절(BP_Knight → FinalUltimateExecution): 상호작용 문구·거리 여유·표시 이펙트, 찌르기/처형 컷 구도·길이·몽타주·히트스톱·흔들림.
// 확인: 출력 로그 LogknightCombat의 "final ultimate execution:" 줄, 화면 표시 knight.Combat.DebugFinalExecution 1.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_JanyeolCoreOverload.h"
#include "Camera/knightFinalUltimateCameraComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "knightFinalUltimateExecutionComponent.generated.h"

class AknightFinalUltimateInteractPoint;
class AknightMonsterCharacterBase;
class APawn;
class UAnimMontage;
class UNiagaraSystem;
class UknightAbilitySystemComponent;
class UknightFinalUltimateCameraComponent;

UENUM(BlueprintType)
enum class EknightFinalUltimateInteractMode : uint8
{
	None,
	CoreStab,
	Execution
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FknightFinalUltimateInteractStateChanged, bool, bAvailable,
	EknightFinalUltimateInteractMode, Mode, FText, Prompt);

UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightFinalUltimateExecutionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightFinalUltimateExecutionComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** 상호작용 가능 여부가 바뀔 때(UI 표시 연결용). */
	UPROPERTY(BlueprintAssignable, Category="Final Ultimate Execution")
	FknightFinalUltimateInteractStateChanged OnInteractStateChanged;

	/** 지금 열린 상호작용 종류(없으면 None). */
	UFUNCTION(BlueprintPure, Category="Final Ultimate Execution")
	EknightFinalUltimateInteractMode GetInteractMode() const { return InteractMode; }

	/** 지금 떠 있는 상호작용 지점 액터(없으면 nullptr). */
	UFUNCTION(BlueprintPure, Category="Final Ultimate Execution")
	AknightFinalUltimateInteractPoint* GetInteractPoint() const { return InteractPoint.Get(); }

	/** 찌르기 또는 처형 연출이 재생 중인지. */
	UFUNCTION(BlueprintPure, Category="Final Ultimate Execution")
	bool IsSequenceActive() const { return SequenceMode != EknightFinalUltimateInteractMode::None; }

	/** AknightFinalUltimateInteractPoint에서 호출. */
	bool CanInteractPoint(AActor* Interactor) const;
	void HandlePointInteract(AActor* Interactor);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 잔열 1~2회차 노심 찌르기 표시 문구. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	FText CoreStabPrompt;

	/** 처형(잔열 3회차·잔향·흑관) 표시 문구. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	FText ExecutionPrompt;

	/** 쓰러진 보스의 락온 반지름에 더해 처형 상호작용을 허용하는 수평 거리 여유. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=0, Units="cm"))
	float ExecutionReachMargin = 350.f;

	/** 잔열 노심 찌르기 감지 구 반지름(플레이어 상호작용 반경 250cm와 합쳐 CoreReach 550cm를 덮는다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=50, Units="cm"))
	float CoreStabSphereRadius = 320.f;

	/** 보스 발밑 기준 상호작용 지점을 둘 높이. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(Units="cm"))
	float PointHeightOffset = 90.f;

	/** 노심 찌르기 바닥 표시 이펙트(비어 있으면 표시하지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> CoreStabMarkerEffect;

	/** 처형 대기 바닥 표시 이펙트(비어 있으면 표시하지 않는다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> ExecutionMarkerEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=0.01))
	float MarkerEffectScale = 1.f;

	/** 잔열 1~2회차 노심 찌르기 연출 길이. 끝나는 순간 ConfirmCoreStab을 부른다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1, Units="s"))
	float CoreStabDuration = 1.0f;

	/** 찌르기 시작 후 검이 노심에 박히는 시점(히트스톱·흔들림 타이밍). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabImpactDelay = 0.45f;

	/** 검이 박히는 순간 짧은 멈칫(히트스톱). 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabHitStop = 0.08f;

	/** 검이 박히는 순간 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=2))
	float CoreStabShake = 0.55f;

	/** ConfirmCoreStab 직후 밀려남 초반까지 무적을 유지하는 여유 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabInvulnerableGrace = 0.5f;

	/** 잔열 노심 찌르기 옆면 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	FknightFinalUltimateShot CoreStabShot;

	/** 잔열 노심 찌르기 때 재생할 플레이어 몽타주(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1))
	float CoreStabMontagePlayRate = 1.f;

	/** 처형 연출 길이. 끝나는 순간 CompleteFinalExecution을 부른다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution", meta=(ClampMin=0.2, Units="s"))
	float ExecutionDuration = 2.0f;

	/** 처형 시작 후 일격이 꽂히는 시점(히트스톱·흔들림 타이밍). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution", meta=(ClampMin=0, Units="s"))
	float ExecutionImpactDelay = 0.85f;

	/** 처형 일격 히트스톱. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution", meta=(ClampMin=0, Units="s"))
	float ExecutionHitStop = 0.14f;

	/** 처형 일격 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution", meta=(ClampMin=0, ClampMax=2))
	float ExecutionShake = 1.0f;

	/** 처형 연출 기본 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution")
	FknightFinalUltimateShot ExecutionShot;

	/** 처형 때 재생할 플레이어 몽타주(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution")
	TObjectPtr<UAnimMontage> ExecutionMontage;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution", meta=(ClampMin=0.1))
	float ExecutionMontagePlayRate = 1.f;

private:
	UFUNCTION()
	void HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 Round);

	UFUNCTION()
	void HandleCoreOverloadStage(EknightCoreOverloadStage Stage, int32 Round, int32 Ring);

	void HandleActorSpawned(AActor* Actor);
	void BindMonster(AknightMonsterCharacterBase* Monster);
	void BindCoreOverload(AknightMonsterCharacterBase& Monster);
	void UnbindCoreOverload();

	void ActivatePoint(AknightMonsterCharacterBase& Monster, EknightFinalUltimateInteractMode Mode, const FText& Prompt, float SphereRadius,
		UNiagaraSystem* MarkerEffect);
	void DeactivatePoint();
	void UpdatePointLocation();

	void StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round);
	void StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player);
	void HandleSequenceImpact();
	void FinishCoreStabSequence();
	void FinishExecutionSequence();
	void CancelSequence(const TCHAR* Reason);

	void ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput);
	void ClearPlayerProtection();
	void ClearInvulnerableLater();

	float GetExecutionReach(const AknightMonsterCharacterBase& Monster) const;
	FVector GetBossGroundPoint(const AknightMonsterCharacterBase& Monster) const;
	void FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const;
	void PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate) const;

	UknightAbilitySystemComponent* GetOwnerASC() const;
	UknightFinalUltimateCameraComponent* GetUltimateCamera() const;
	void NotifyInteractState(bool bAvailable, EknightFinalUltimateInteractMode Mode, const FText& Prompt);
	void UpdateTickEnabled();
	void DrawDebug() const;

	TArray<TWeakObjectPtr<AknightMonsterCharacterBase>> BoundMonsters;
	FDelegateHandle ActorSpawnedHandle;

	TWeakObjectPtr<AknightMonsterCharacterBase> PointBoss;
	TWeakObjectPtr<UknightGameplayAbility_JanyeolCoreOverload> CoreOverloadAbility;
	EknightFinalUltimateInteractMode InteractMode = EknightFinalUltimateInteractMode::None;

	UPROPERTY(Transient)
	TObjectPtr<AknightFinalUltimateInteractPoint> InteractPoint;

	TWeakObjectPtr<AknightMonsterCharacterBase> SequenceBoss;
	TWeakObjectPtr<APawn> SequencePlayer;
	EknightFinalUltimateInteractMode SequenceMode = EknightFinalUltimateInteractMode::None;
	int32 SequenceStabRound = 0;
	double SequenceEndTime = 0.0;

	FTimerHandle ImpactTimer;
	FTimerHandle SequenceTimer;
	FTimerHandle InvulnerableGraceTimer;

	bool bInvulnerableApplied = false;
	bool bInputBlockedApplied = false;
	bool bLastPromptAvailable = false;
	EknightFinalUltimateInteractMode LastPromptMode = EknightFinalUltimateInteractMode::None;
};
