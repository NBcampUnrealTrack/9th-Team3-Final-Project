#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Camera/CameraShakeBase.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightGameplayAbility_JanyeolCoreOverload.generated.h"

class AknightMonsterCharacterBase;
class AknightMonsterGroundFire;
class USkeletalMeshComponent;
enum class EknightFinalUltimatePhase : uint8;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UCameraShakeBase;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USoundBase;

UENUM(BlueprintType)
enum class EknightCoreOverloadStage : uint8
{
	Inactive, BodyDrop, Breath, RingWarning, Ring, CoreExposed, Push
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FknightCoreOverloadChanged, EknightCoreOverloadStage, Stage, int32, Round, int32, Ring);

/** Granted to Janyeol. The final-ultimate event starts it independently of ordinary attack selection. */
UCLASS()
class KNIGHT_API UknightGameplayAbility_JanyeolCoreOverload : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr int32 RoundCount = 3;

	UknightGameplayAbility_JanyeolCoreOverload(const FObjectInitializer& Initializer);

	/** Player interaction checks the same window, distance and round before playing its stab. */
	UFUNCTION(BlueprintPure, Category="Knight|Core Overload")
	bool CanStabCore(APawn* Player, int32 ExpectedRound) const;
	static constexpr float CoreReach = 550.f;

	/** Called after stab 1/2, or on the execution interaction in round 3. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Core Overload")
	bool ConfirmCoreStab(APawn* Player, int32 ExpectedRound);

	UPROPERTY(BlueprintAssignable, Category="Knight|Core Overload")
	FknightCoreOverloadChanged OnStageChanged;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	EknightCoreOverloadStage Stage = EknightCoreOverloadStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Round = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Ring = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	FVector Center = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	float RingRadius = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	float GapYaw = 0.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Core Overload")
	float GapHalfAngle = 26.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Knight|Core Overload")
	float RingHalfWidth = 45.f;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	friend class AknightRaidGameMode;
	bool ApplyCoreStab(APawn* Player, int32 ExpectedRound);

	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> BodyDropMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> BreathMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> PushMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UMaterialInterface> ScorchMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;

	// ---- 연출(#954 콘티 J-2·J-3). 판정은 위 값 그대로이고, 아래는 보이는 것·들리는 것만 정한다. ----

	/**
	 * 불의 고리 데칼 재질. 판정과 같은 반지름·두께·틈(RingRadius·RingHalfWidth·GapYaw·GapHalfAngle)을 매 프레임 넘겨
	 * 보이는 틈과 실제로 지나갈 수 있는 틈이 같다. 재질 파라미터: Center·RingRadius·HalfWidth·GapYaw·GapHalfAngle·Opacity.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UMaterialInterface> RingMaterial;

	/** 고리 위에 세우는 불꽃(반복 이펙트). 틈 구간을 빼고 RingFlameSpacing 간격으로 놓고, 고리를 따라 옮긴다. 비우면 안 세운다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> RingFlameEffect;

	/** 고리 위 불꽃 사이 간격(cm). 바뀔 수 있는 값: 좁을수록 촘촘하지만 이펙트 수가 늘어난다(RingFlameMaxCount까지). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=50, Units="cm"))
	float RingFlameSpacing = 420.f;

	/** 고리 위 불꽃 최대 개수. 고리가 커져도 이보다 많이 세우지 않는다(간격이 넓어진다). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=96))
	int32 RingFlameMaxCount = 36;

	/** 고리 예고(RingWarning): 고리가 나가기 직전 잔열 발밑의 박동 이펙트와 소리. 박자가 일정해 고리 간격을 귀로 잴 수 있다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> RingWarningEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> RingWarningSound;

	/** 브레스 흩뿌리기 예고: 불줄기가 떨어질 줄을 따라 찍는 붉은 균열 데칼, 줄 가운데 경고 이펙트, 소리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UMaterialInterface> FireWarningDecal;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> FireWarningEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> FireWarningSound;

	/**
	 * 흩뿌리기로 깔린 불줄기 이펙트(반복). 피해 지대(AknightMonsterGroundFire)는 판정·그을림만 있어,
	 * 평소 브레스는 노티파이(Knight Spawn Ground FX)가 같은 자리에 이 이펙트를 띄운다. 지대를 지울 때 함께 끈다. 비우면 안 띄운다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> StripFireEffect;

	/**
	 * 불줄기 이펙트를 같은 자리에 새로 띄우는 간격(초). 이 이펙트는 불이 확 솟았다가 사그라드는데 궁극기 불줄기(피해 지대)는 찌를 때까지 남아서,
	 * 이 간격마다 새것을 겹쳐 띄워 불이 비는 순간이 없게 한다(3.5초면 불이 안 보이는데 화상이 들어가는 틈이 생겼다). 0이면 다시 띄우지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, Units="s"))
	float StripFireRefresh = 1.2f;

	/** 불줄기가 떨어지기 이만큼(초) 전에 그 자리에 예고를 띄운다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, Units="s"))
	float FireWarningLead = 0.6f;

	/** 예고 균열 점 하나의 반지름(cm). 줄마다 3개를 줄을 따라 찍는다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=10, Units="cm"))
	float FireWarningDotRadius = 170.f;

	// ---- 노심 노출(J-4)·밀어내기 충격파(J-5) ----

	/** 노심을 붙이는 잔열 뼈(가슴). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	FName CoreBone = TEXT("chest");

	/** 노심 노출(CoreExposed) 동안 가슴에 붙이는 빛 이펙트(반복). 찌를 수 있는 동안만 켠다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> CoreGlowEffect;

	/** 노심 불빛 색과 박동 최대 밝기(칸델라). 박동마다 이 밝기로 확 켜졌다가 35%까지 사그라든다. 하얗게 뜨지 않게 주황 쪽. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	FLinearColor CoreLightColor = FLinearColor(1.f, 0.5f, 0.22f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0))
	float CoreLightIntensity = 1200.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, Units="cm"))
	float CoreLightRadius = 1400.f;

	/** 노심 박동 간격(초)과 박동마다 내는 소리. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.1, Units="s"))
	float CorePulsePeriod = 0.9f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> CorePulseSound;
	/** 박동 소리 크기(1 = 원본). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=2))
	float CorePulseVolume = 0.35f;

	/** 찌른 뒤(1·2회차) 가슴에서 터지는 불티 이펙트와 비명. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> CoreBurstEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> CoreScreamSound;
	/** 비명 소리 크기(1 = 원본). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=2))
	float CoreScreamVolume = 0.45f;

	/**
	 * 밀어내기 충격파: 고리 재질(RingMaterial)을 주황·두꺼운 띠로 다시 써서 ShockwaveDuration 동안 ShockwaveRadius까지 퍼뜨린다.
	 * 피할 대상이 아니라 다음 회차를 여는 연출이다(피해 없음). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, Units="cm"))
	float ShockwaveRadius = 3200.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.05, Units="s"))
	float ShockwaveDuration = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=1, Units="cm"))
	float ShockwaveHalfWidth = 160.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	FLinearColor ShockwaveColor = FLinearColor(1.f, 0.42f, 0.12f);
	/** 충격파 띠 밝기(고리 재질 Intensity). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0))
	float ShockwaveIntensity = 6.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> ShockwaveSound;
	/** 충격파 '쿵' 소리 크기(1 = 원본). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=2))
	float ShockwaveVolume = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftClassPtr<UCameraShakeBase> ShockwaveShake;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> CoreGlow;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> CoreLight;
	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> ShockwaveDecal;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShockwaveMaterialInstance;
	float CorePulseTime = 0.f;
	/** 충격파가 퍼진 시간(초). 음수면 없음. */
	float ShockwaveTime = -1.f;

	// ---- 몸 열기(회차별 색)·장갑 탈락(2회차)·처형 뒤 식음 ----

	/** 잔열 몸에 덧씌우는 열기 재질(M_Janyeol_CoreHeat). HeatColor·HeatIntensity·HeatAmount·CharAmount·CorePosition·CoolRadius를 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UMaterialInterface> HeatOverlayMaterial;

	/** 회차별 몸 열빛 색(1 붉음, 2 주황빛 붉음, 3 밝은 주황). 흰색·노랑은 모래빛에 묻히거나 하얗게 떠서 3회차도 주황으로 세기만 올린다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TArray<FLinearColor> HeatRoundColors;
	/** 회차별 열빛 세기(재질 HeatIntensity). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TArray<float> HeatRoundIntensities;
	/** 새 회차 색으로 바뀌는 데 걸리는 시간(초). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.05, Units="s"))
	float HeatBlendTime = 1.2f;

	/**
	 * 2회차로 넘어갈 때(1회차 찌른 뒤) 등 장갑이 떨어져 나가는 연출: 이 뼈들 자리에서 비늘 조각 이펙트와 부서지는 소리.
	 * 실제 부위 파괴(보상·판정)는 건드리지 않는 보여주기용이다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TArray<FName> ArmorShedBones;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UNiagaraSystem> ArmorShedEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.01))
	float ArmorShedEffectScale = 2.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> ArmorShedSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=2))
	float ArmorShedVolume = 0.6f;

	/**
	 * 처형이 끝나면(Finished) 붉은빛이 몸 끝에서 노심 쪽으로 빠지며 검게 굳는다.
	 * CoolStartRadius(노심에서 cm)부터 0까지 CoolDuration초에 걸쳐 줄이고, 굳은 곳은 CoolCharAmount만큼 검게 덮는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.1, Units="s"))
	float CoolDuration = 3.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, Units="cm"))
	float CoolStartRadius = 1600.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0, ClampMax=1))
	float CoolCharAmount = 0.9f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<USoundBase> CoolSound;
	/** 다 식은 뒤 노심 자리에 남는 불씨 빛(칸델라)과 꺼지기까지 걸리는 시간(초). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0))
	float EmberIntensity = 400.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.1, Units="s"))
	float EmberFadeTime = 1.5f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HeatMaterialInstance;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> EmberLight;
	TWeakObjectPtr<USkeletalMeshComponent> HeatMesh;
	/** 열기 재질을 씌우기 전 겹치기 재질(처형 없이 끝나면 되돌린다). */
	TWeakObjectPtr<UMaterialInterface> PreviousOverlay;
	FLinearColor HeatColorFrom = FLinearColor::Black;
	FLinearColor HeatColorTo = FLinearColor::Black;
	float HeatIntensityFrom = 0.f;
	float HeatIntensityTo = 0.f;
	float HeatAmountFrom = 0.f;
	float HeatAmountTo = 0.f;
	float HeatBlend = 1.f;
	/** 식기 시작한 뒤 지난 시간(초). 음수면 아직 안 식음. */
	float CoolTime = -1.f;
	FTimerHandle CoolClock;
	double CoolLastTick = 0.;

	/** 회차 색으로 열기를 올린다(처음이면 재질을 씌운다). */
	void SetRoundHeat(int32 InRound);
	/** 회차 사이 색 전환을 진행한다(Step에서 매 프레임). */
	void TickHeat(float Delta);
	/** 열기 재질을 걷고 원래 겹치기 재질로 되돌린다. */
	void RemoveHeat();
	/** 등 장갑이 떨어지는 연출(이펙트·소리). */
	void ShedArmor();
	/** 처형 진행을 보고 식음 연출을 시작한다(능력이 끝난 뒤에도 받는다). */
	UFUNCTION()
	void HandleFinalUltimateChanged(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 InRound);
	/** 식음·불씨를 진행한다(CoolClock). */
	void TickCooling();

	/** 노심 노출 연출을 켜고 끈다(CoreExposed 단계 동안). */
	void StartCoreGlow();
	void StopCoreGlow(bool bDestroy);
	/** 찌른 뒤 가슴 불티·비명·충격파·화면 흔들림. */
	void StartShockwave();
	/** 노심 박동·충격파를 매 프레임 진행한다. */
	void TickCorePresentation(float Delta);

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> RingDecal;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingMaterialInstance;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> RingFlames;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RingWarningComponent;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> StripFires;
	/** 불줄기 자리(다시 띄울 때 쓴다)와 마지막으로 띄운 뒤 지난 시간. */
	TArray<FTransform> StripFireTransforms;
	float StripFireAge = 0.f;
	/** 불줄기 이펙트 하나를 띄운다. */
	UNiagaraComponent* SpawnStripFire(const FTransform& Transform);

	/** 줄마다 띄운 예고(데칼·이펙트). 불이 깔리면 그 줄 것을 끈다. */
	struct FFireWarning
	{
		TArray<TWeakObjectPtr<UDecalComponent>> Decals;
		TWeakObjectPtr<UNiagaraComponent> Effect;
	};
	TArray<FFireWarning> FireWarnings;

	void SetStage(EknightCoreOverloadStage NewStage);
	void StartRound();
	void Step();
	void SpreadFire(float Progress);
	void PrepareRing();
	void AdvanceRing(float Delta);
	void ClearFire();
	bool CanContinue() const;

	/** 흩뿌리기 Index번째 불줄기의 방향(SpreadFire와 같은 식). */
	FRotator FireStripDirection(int32 Index, int32 Count) const;
	/** 흩뿌리기 Index번째 불줄기가 깔리는 단계 시각(초). */
	static float FireStripTime(int32 Index, int32 Count);
	/** 떨어지기 FireWarningLead초 전이 된 불줄기의 예고를 띄운다(Breath 단계). */
	void UpdateFireWarnings();
	/** Index번째 불줄기 예고를 끈다(불이 깔렸거나 회차가 끝남). 음수면 모두. */
	void ClearFireWarnings(int32 Index = INDEX_NONE);
	/** 고리 데칼·불꽃을 지금 판정 값(반지름·틈)에 맞춘다. 고리가 없으면 숨긴다. */
	void UpdateRingVisual();
	/** 고리 데칼·불꽃·예고를 숨기거나 지운다. bDestroy면 컴포넌트까지 지운다(능력 끝). */
	void HideRingVisual(bool bDestroy);
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TArray<TWeakObjectPtr<AknightMonsterGroundFire>> FireZones;
	TSet<TWeakObjectPtr<APawn>> RingContacts;
	TMap<TWeakObjectPtr<APawn>, float> PreviousDistances;
	FknightMonsterKnockback Push;
	FTimerHandle Clock;
	double LastTick = 0.;
	float StageTime = 0.f;
	float ApproachYaw = 0.f;
	int32 FireCount = 0;
	FVector JumpStart;
	bool bJumping = false;
};
