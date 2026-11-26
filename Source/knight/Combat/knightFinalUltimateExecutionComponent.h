// Plays the approved core stab or final execution and visualizes the authoritative interaction range.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Camera/knightFinalUltimateCameraComponent.h"
#include "Raid/knightRaidTypes.h"
#include "knightFinalUltimateExecutionComponent.generated.h"

class ULineBatchComponent;
class UNiagaraComponent;
class APawn;
class UAnimMontage;
class UNiagaraSystem;
class USoundBase;
class UknightAbilitySystemComponent;
class UknightFinalUltimateCameraComponent;

/** 처형 컷씬 안의 개별 카메라 컷. */
USTRUCT(BlueprintType)
struct FknightExecutionCut
{
	GENERATED_BODY()

	/** 처형 시작 후 이 컷으로 전환할 시점(게임 시간, 초). 0이면 시작과 동시에 사용. */
	UPROPERTY(EditAnywhere, Category="Cut", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 이 컷의 카메라 구도(BlendIn=0이면 이전 컷에서 즉시 하드컷 전환). */
	UPROPERTY(EditAnywhere, Category="Cut")
	FknightFinalUltimateShot Shot;
};

/** 보스 한 마리의 처형 컷씬 프로필(잔열·잔향·흑관·기본). */
USTRUCT(BlueprintType)
struct FknightFinalExecutionProfile
{
	GENERATED_BODY()

	/** 전체 처형 컷씬 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.3, Units="s"))
	float Duration = 2.4f;

	/** 처형 시작 후 일격이 꽂히는 시점(히트스톱·슬로모션·섬광·흔들림·이펙트·사운드 타이밍). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float ImpactDelay = 0.85f;

	/** 일격 히트스톱(초). 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float HitStop = 0.14f;

	/** 일격 순간 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 0.35f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.45f;

	/** 일격 순간 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 1.0f;

	/** 일격 순간 흰 섬광 알파(0이면 끔)와 페이드 길이(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=1))
	float FlashAlpha = 0.55f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, Units="s"))
	float FlashDuration = 0.35f;

	/** 양손검(기본) 처형 몽타주(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage2H;

	/** 한손검 자세일 때 우선 재생할 처형 몽타주(비어 있으면 Montage2H 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage1H;

	UPROPERTY(EditAnywhere, Category="Execution|Animation", meta=(ClampMin=0.1))
	float MontagePlayRate = 1.f;

	/** 일격 순간 보스 쪽에 띄울 타격 이펙트와 효과음(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	UPROPERTY(EditAnywhere, Category="Execution|FX", meta=(ClampMin=0.01))
	float ImpactEffectScale = 1.5f;

	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<USoundBase> ImpactSound;

	/** 순서대로 전환되는 멀티컷 카메라 목록(비어 있으면 기본 ExecutionShot 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Camera")
	TArray<FknightExecutionCut> Cuts;
};

UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightFinalUltimateExecutionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightFinalUltimateExecutionComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	bool IsSequenceActive() const { return SequenceMode != EknightUltimateInteraction::None; }
	bool IsRangeMarkerVisible() const { return bRangeMarkerVisible; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 노심 찌르기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> CoreStabMarkerEffect;

	/** 처형 대기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> ExecutionMarkerEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=0.01))
	float MarkerEffectScale = 1.f;

	/** 잔열 1~2회차 노심 찌르기 연출 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1, Units="s"))
	float CoreStabDuration = 1.0f;

	/** 찌르기 시작 후 검이 노심에 박히는 시점(히트스톱·슬로모션·섬광·흔들림·이펙트·사운드 타이밍). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabImpactDelay = 0.45f;

	/** 검이 박히는 순간 짧은 멈칫(히트스톱). 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabHitStop = 0.08f;

	/** 검이 박히는 순간 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.05, ClampMax=1))
	float CoreStabSlowMotionDilation = 0.55f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabSlowMotionSeconds = 0.18f;

	/** 검이 박히는 순간 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=2))
	float CoreStabShake = 0.55f;

	/** 검이 박히는 순간 짧은 섬광 알파(0이면 끔). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=1))
	float CoreStabFlashAlpha = 0.28f;

	/** ConfirmCoreStab 직후 밀려남 초반까지 무적을 유지하는 여유 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabInvulnerableGrace = 0.5f;

	/** 잔열 노심 찌르기 옆면 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	FknightFinalUltimateShot CoreStabShot;

	/** 잔열 노심 찌르기 양손검(기본) 몽타주(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage;

	/** 잔열 노심 찌르기 한손검 자세 우선 몽타주(비어 있으면 CoreStabMontage 사용). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage1H;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1))
	float CoreStabMontagePlayRate = 1.f;

	/** 잔열 노심 찌르기 임팩트 이펙트와 효과음(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UNiagaraSystem> CoreStabImpactEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.01))
	float CoreStabImpactEffectScale = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<USoundBase> CoreStabImpactSound;

	/** 잔열 3회차 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanyeolExecution;

	/** 잔향 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanhyangExecution;

	/** 흑관 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile HeukgwanExecution;

	/** 위 세 보스에 해당하지 않을 때 쓰는 기본 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile DefaultExecution;

	/** 프로필의 Cuts가 비어 있을 때 대신 쓰는 기본 처형 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution")
	FknightFinalUltimateShot ExecutionShot;

private:
	UFUNCTION()
	void HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round, EknightUltimateInteraction Interaction, FGuid RequestId);

	UFUNCTION()
	void HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase);

	void UpdateRangeMarker(APawn* Player);
	void HideRangeMarker();
	void StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round);
	void StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player);
	void AdvanceExecutionCut(double Elapsed);
	void HandleSequenceImpact();
	void FinishSequence();
	void CancelSequence(const TCHAR* Reason);

	void ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput);
	void ClearPlayerProtection();
	void ClearInvulnerableLater();

	const FknightFinalExecutionProfile& SelectExecutionProfile(const AknightMonsterCharacterBase& Monster, FName& OutProfileName) const;
	UAnimMontage* SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H, UAnimMontage* Montage1H) const;
	void SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player, UNiagaraSystem* Effect, float Scale,
		USoundBase* Sound) const;
	void PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const;
	void FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const;
	void PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate) const;

	UknightAbilitySystemComponent* GetOwnerASC() const;
	UknightFinalUltimateCameraComponent* GetUltimateCamera() const;

	UPROPERTY(Transient)
	TObjectPtr<ULineBatchComponent> RangeLines;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RangeEffect;
	FVector MarkerCenter = FVector::ZeroVector;
	EknightUltimateInteraction MarkerKind = EknightUltimateInteraction::None;
	bool bRangeMarkerVisible = false;

	TWeakObjectPtr<AknightMonsterCharacterBase> SequenceBoss;
	TWeakObjectPtr<APawn> SequencePlayer;
	EknightUltimateInteraction SequenceMode = EknightUltimateInteraction::None;
	FGuid SequenceRequestId;
	int32 SequenceStabRound = 0;
	double SequenceStartTime = 0.0;
	double SequenceEndTime = 0.0;
	const FknightFinalExecutionProfile* ActiveExecutionProfile = nullptr;
	FName ActiveExecutionProfileName;
	int32 ActiveCutIndex = INDEX_NONE;

	FTimerHandle ImpactTimer;
	FTimerHandle SequenceTimer;
	FTimerHandle InvulnerableGraceTimer;

	bool bInvulnerableApplied = false;
	bool bInputBlockedApplied = false;
};
