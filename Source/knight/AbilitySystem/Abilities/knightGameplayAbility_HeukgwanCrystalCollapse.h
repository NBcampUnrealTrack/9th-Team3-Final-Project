#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "knightGameplayAbility_HeukgwanCrystalCollapse.generated.h"

class AknightMonsterCharacterBase;
class AknightMonsterCrystal;
enum class EknightFinalUltimatePhase : uint8;
class UknightGameplayAbility_MonsterRockThrow;
class UAudioComponent;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;
class USplineMeshComponent;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EknightCrystalCollapseStage : uint8
{
	Inactive, Absorb, PillarWarning, Rise, BlinkWarning, BreathReady, Sweep,
	SpearWarning, Spear, Reflected, Stagger, BlastWarning, Blast, Collapse, SweepRecovery, SpearRecovery
};

/** 궁극기 연출 이펙트 하나. 외부 팩 시스템은 일부 이미터만 켜고 입력값을 덮어써 쓸 수 있다. */
USTRUCT(BlueprintType)
struct FknightCollapseEffect
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Effect")
	TSoftObjectPtr<UNiagaraSystem> System;

	/** 비어 있으면 모든 이미터를 켠다. */
	UPROPERTY(EditDefaultsOnly, Category="Effect")
	TArray<FName> OnlyEmitters;

	UPROPERTY(EditDefaultsOnly, Category="Effect", meta=(ClampMin=0.01))
	float Scale = 1.f;

	/** 놓는 자리에서 위로 띄우는 높이(cm). 바닥 지점에 놓는 이펙트에만 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Effect", meta=(Units="cm"))
	float Height = 0.f;

	/** 시스템 사용자 입력(float). 예: User._AoeVfxDuration */
	UPROPERTY(EditDefaultsOnly, Category="Effect")
	TMap<FName, float> FloatParameters;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightCollapseStageChanged, EknightCrystalCollapseStage, Stage);

/** Heukgwan's final ultimate. Stage changes expose the same locations and directions used by combat. */
UCLASS()
class KNIGHT_API UknightGameplayAbility_HeukgwanCrystalCollapse : public UknightGameplayAbility
{
	GENERATED_BODY()
public:
	UknightGameplayAbility_HeukgwanCrystalCollapse(const FObjectInitializer& Initializer);
	UPROPERTY(BlueprintAssignable, Category="Knight|Crystal Collapse")
	FknightCollapseStageChanged OnStageChanged;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	EknightCrystalCollapseStage Stage = EknightCrystalCollapseStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	TArray<FVector> PillarLocations;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	FVector BlinkDestination = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	bool bCenterBlink = false;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	int32 SweepNumber = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	float BreathYaw = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	FVector SpearPosition = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Crystal Collapse")
	int32 SpearNumber = 0;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		FGameplayAbilityActivationInfo Activation, bool bReplicateEnd, bool bCancelled) override;
	virtual void OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	virtual void OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
private:
	UNiagaraComponent* SpawnEffect(const FknightCollapseEffect& Effect, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator);
	UNiagaraComponent* SpawnEffectAttached(const FknightCollapseEffect& Effect, FName Socket);
	UAudioComponent* PlaySound(const TSoftObjectPtr<USoundBase>& Sound, const FVector& Location);
	UAudioComponent* PlaySoundAttached(const TSoftObjectPtr<USoundBase>& Sound, USceneComponent* Parent, FName Socket = NAME_None);
	static void StopEffect(TWeakObjectPtr<UNiagaraComponent>& Effect);
	void StopSound(TWeakObjectPtr<UAudioComponent>& Sound) const;
	void OnStageEntered();
	void UpdateBlinkFlame();
	void StopBlinkFlame();
	void SpawnBlinkTrail(const FVector& FromFeet, const FVector& ToFeet);
	float SprayBreath(float Delta, float& SurfaceReach);
	void PrepareBreathVolume();
	void UpdateBreathVolume(const FVector& Mouth, const FVector& Heading, const APawn& Player);
	void StopBreathVolume();
	void UpdateBreathSilhouette(const AknightMonsterCrystal& Rock, const FVector& Mouth);
	/** 쓸기 브레스를 화염방사 이펙트로 보여 준다. 끄면 기존 볼륨 브레스(FirstBreathSystem)와 메시 불을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bUseFlameSprayer = true;
	/** 계속 뿜는 화염방사 이펙트. 입 소켓에 붙여 쓸기 동안 켜 둔다(흑염이라 분노 여부와 관계없이 하나). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(EditCondition="bUseFlameSprayer"))
	TSoftObjectPtr<UNiagaraSystem> FlameSprayerSystem;
	/** 입 소켓 기준 위치(소켓 공간, 메시 스케일을 받는다). 벌어진 입 안에서 불이 시작하도록 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(EditCondition="bUseFlameSprayer"))
	FVector FlameSprayerOffset = FVector(16.f, 0.f, -5.f);
	void PrepareFlameSprayer();
	void UpdateFlameSprayer(const FVector& Aim, const AknightMonsterCrystal* CoverRock, const FVector& CoverContact);
	void StopFlameSprayer(bool bLetFinish);
	TWeakObjectPtr<UNiagaraComponent> FlameSprayer;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UNiagaraSystem> FirstBreathSystem;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UNiagaraSystem> FaceRecoilSystem;
	TWeakObjectPtr<UNiagaraComponent> BreathVolume;
	TWeakObjectPtr<UNiagaraComponent> FaceRecoil;
	TWeakObjectPtr<AknightMonsterCrystal> LastVolumeContact;
	TWeakObjectPtr<const AknightMonsterCrystal> SilhouetteRock;
	FVector SilhouetteView = FVector::ZeroVector;
	float SilhouetteEdges[16] = {};
	TArray<FVector2D> BreathYawHistory;
	float VolumeStartTime = 0.f;
	float VolumeContactAge = -1.f;
	void UpdateContactFire(AknightMonsterCrystal* Rock, const FVector& Tip, const FVector& Forward);
	void StopFinalBreath();
	FVector FinalBreathEnd(const FVector& Mouth, const FVector& Forward, AknightMonsterCrystal*& CoverRock) const;
	TWeakObjectPtr<USplineMeshComponent> FinalBreath;
	TWeakObjectPtr<USplineMeshComponent> GroundFlame;
	TWeakObjectPtr<USplineMeshComponent> CoverFlames[2];
	TWeakObjectPtr<USplineMeshComponent> ContactFeed;
	TWeakObjectPtr<UStaticMeshComponent> ContactShells[2];
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ContactFire;
	float ContactStart = 0.f;
	float LastContact = 0.f;
	void BreakPillar(AknightMonsterCrystal& Rock);
	void ImpactSpear(const FVector& At);
	void StopPresentation();
	void Step();
	void SetStage(EknightCrystalCollapseStage Next);
	UFUNCTION()
	void OnFinalPhase(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 Round);
	void FormPillars();
	void LaunchPillars();
	void ClearAbsorbShards();
	bool BlinkGroundAt(const FVector& Desired, FVector& Out) const;
	bool IsFirstBreathLandingClear(const FVector& Ground) const;
	bool HasBreathSight(const APawn& Player) const;
	bool WarnBlink(bool bToCenter);
	void Blink();
	void Sweep(float Before);
	AknightMonsterCrystal* CoverFor(const APawn& Player) const;
	EknightHitOutcome Hit(APawn& Player, float Damage, bool bParry, const FVector& From) const;
	void PrepareSpear();
	void UpdateSpearPath();
	void PoseSpearTip(const FVector& Direction, float Growth);
	void RemoveSpearTip();
	FVector SpearPoint(float Alpha) const;
	void AdvanceSpear(float Before);
	void StopSpearMarker();
	void ShatterSpear();
	void ClearSpearFragments();
	void UpdateSpearFragments(float Delta);
	struct FSpearFragment
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector Velocity;
		float Spin = 0.f;
		float Age = 0.f;
		float RestAge = 0.f;
		bool bCanBounce = false;
		bool bLanded = false;
	};
	TArray<FSpearFragment> SpearFragments;
	FVector DeflectionDirection = FVector::ZeroVector;
	float BrakeAlpha = .5f;
	int32 SpearMarkerId = 0;
	void AfterSpear();
	void BeginBlast();
	void StartOverloadGround();
	void UpdateOverloadGround(float ChargeAge);
	void StopOverloadGround();
	void FinishPattern();
	bool GroundAt(const FVector& At, FVector& Ground) const;
	APawn* Target() const;
	FVector Chest() const;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftClassPtr<AknightMonsterCrystal> PillarClass;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftClassPtr<UknightGameplayAbility_MonsterRockThrow> RockThrowClass;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> RoarMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> AbsorbMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> BlinkMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> StaggerMontage;
	// ---- 연출. 중간에 끊기면 EndAbility에서 모두 끈다. ----
	/** 흡수: 삼켜지는 결정마다 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect AbsorbCrystalEffect;
	/** 기둥 예고: 솟을 자리마다 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect PillarWarningEffect;
	/** 순간이동 예고: 도착점 바닥. 예고 동안 켜 두고 순간이동할 때 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TArray<FknightCollapseEffect> BlinkWarningEffects;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SweepDestinationCore;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SweepDestinationSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlinkDepartEffect;
	/** 도착점에서 BlinkArriveHeight만큼 위 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlinkArriveEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(Units="cm"))
	float BlinkArriveHeight = 350.f;
	/** 출발점에서 도착점까지 BlinkTrailSpacing마다 한 토막 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlinkTrailEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(ClampMin=50, Units="cm"))
	float BlinkTrailSpacing = 500.f;
	/** 브레스 준비: 입에 붙는 충전. 분노 중이면 Rage 쪽을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BreathChargeEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BreathChargeRageEffect;
	/** 쓸기: BreathSprayInterval마다 입에서 떼어 놓는 불덩이 묶음 (기존 순간이동 브레스와 같은 방식) */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BreathSprayEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> FinalBreathMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> GroundFlameMesh;
	/** Shared by both sweeps. Clear to use the original ground-flame branches. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> RockContactMesh;
	/** Short flame tongues distributed along the ground span of each sweep. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> FirstSweepGroundMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> FirstSweepAirMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> FirstSweepFlameMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> BlinkFlameMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BreathSprayRageEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FName BreathSocket = TEXT("mouth");
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FRotator BreathSprayRotation = FRotator(-25.f, 0.f, 0.f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(ClampMin=0.02, Units="s"))
	float BreathSprayInterval = .08f;
	/** 기둥이 브레스를 처음 막을 때(금) */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect PillarCrackEffect;
	/** 기둥이 부서질 때 (두 번째 막기, 과부하 폭발) */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect PillarBreakEffect;
	/** 결정 창 예고: 가슴에서 모임 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearWarningEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> SpearTipMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TArray<TSoftObjectPtr<UStaticMesh>> SpearShardMeshes;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> SpearTipMaterial;
	/** 결정 창: SpearPosition을 따라간다 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearImpactEffect;
	/** 패링으로 튕겨 낸 순간 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearReflectEffect;
	/** 과부하 예고: 가슴에 모임 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlastChargeEffect;
	/** 끄면 기존의 순차 기둥 발광을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bUseGroundOverload = true;
	/** 끄면 이전 바닥 파동과 상승 균열을 사용한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bUsePressureFront = true;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> PressureGravelMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> PressureDustMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> PressureFaultMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> OverloadWaveMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> OverloadVeinMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> OverloadConduitMesh;
	/** 과부하 폭발: 발밑 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlastEffect;
	/** Clear the mesh to use the original overload-to-down presentation. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> CollapseAfterglowCard;
	/** 붕괴: 굳어 금이 간 채 쓰러짐 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect CollapseEffect;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> AbsorbLoopSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> PillarWarningSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> PillarRiseSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BlinkWarningSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BlinkArriveSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BreathChargeSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BreathSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> PillarCrackSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> PillarBreakSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SpearWarningSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SpearFlySound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SpearImpactSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SpearReflectSound;
	/** 폭발 전 고음이 올라가는 소리. 맞는 소리가 없어 지금은 결정 폭발 경고음을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BlastRiseSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BlastSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> CollapseSound;
	/** 중간에 끊길 때 소리를 줄이는 시간 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds", meta=(ClampMin=0, Units="s"))
	float SoundFadeOutTime = .4f;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> Playing;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Pillars;
	TArray<TPair<FVector, TWeakObjectPtr<UStaticMeshComponent>>> AbsorbShards;
	TArray<TWeakObjectPtr<UNiagaraComponent>> LandingMarks;
	TArray<TWeakObjectPtr<AknightMonsterCrystal>> Absorbed;
	TSet<TWeakObjectPtr<AknightMonsterCrystal>> Blocked;
	TSet<TWeakObjectPtr<APawn>> Contacts;
	FVector Center = FVector::ZeroVector;
	FVector Layout = FVector::ZeroVector;
	FVector SpearStart = FVector::ZeroVector;
	FVector SpearBend = FVector::ZeroVector;
	FVector SpearEnd = FVector::ZeroVector;
	FVector ReturnStart = FVector::ZeroVector;
	float SpearTime = 0.f;
	TWeakObjectPtr<APawn> TrackedBreathTarget;
	float AimYaw = 0.f;
	float Age = 0.f;
	double LastTime = 0.;
	int32 BlinkRetries = 0;
	FTimerHandle Clock;

	TSharedPtr<FStreamableHandle> Preload;
	TArray<TWeakObjectPtr<UNiagaraComponent>> Effects;
	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
	TArray<TWeakObjectPtr<UNiagaraComponent>> BlinkMarks;
	TWeakObjectPtr<UStaticMeshComponent> BlinkFlame;
	struct FOverloadPillar
	{
		TWeakObjectPtr<AknightMonsterCrystal> Rock;
		TWeakObjectPtr<UStaticMeshComponent> Surface;
		TWeakObjectPtr<UDecalComponent> Wave;
		TWeakObjectPtr<UMaterialInstanceDynamic> Ripple;
		TWeakObjectPtr<UMaterialInstanceDynamic> Veins;
		TWeakObjectPtr<USplineMeshComponent> Gravel;
		TWeakObjectPtr<USplineMeshComponent> Dust;
		TMap<int32, TStrongObjectPtr<UMaterialInterface>> WornSurfaces;
		TStrongObjectPtr<UMaterialInterface> PreviousOverlay;
		float ContactTime = 0.f;
	};
	TArray<FOverloadPillar> OverloadPillars;
	TWeakObjectPtr<UStaticMeshComponent> OverloadConduit;
	FVector BlinkCueOrigin = FVector::ZeroVector;
	TWeakObjectPtr<UNiagaraComponent> Charge;
	TWeakObjectPtr<UNiagaraComponent> Spear;
	TWeakObjectPtr<UStaticMeshComponent> SpearTip;
	TWeakObjectPtr<UAudioComponent> Loop;
	float SprayCountdown = 0.f;
	bool bRageBreath = false;
	bool bBlasted = false;
};
