#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "knightGameplayAbility_HeukgwanCrystalCollapse.generated.h"

class AknightMonsterCharacterBase;
class AknightMonsterCrystal;
class UPhysicsAsset;
enum class EknightFinalUltimatePhase : uint8;
class UknightGameplayAbility_MonsterRockThrow;
class UAudioComponent;
class UCameraShakeBase;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UPostProcessComponent;
class UProceduralMeshComponent;
class UNiagaraComponent;
class USoundClass;
class USoundMix;
class ULightComponent;
class USkyLightComponent;
class UExponentialHeightFogComponent;
class UNiagaraSystem;
class USoundBase;
class USplineMeshComponent;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EknightCrystalCollapseStage : uint8
{
	Inactive, Absorb, PillarWarning, Rise, BlinkWarning, BreathReady, Sweep,
	SpearWarning, Spear, Reflected, Stagger, BlastWarning, Blast, Collapse, SweepRecovery, SpearRecovery,
	/** 3막 1차 과부하: 내려찍기로 결정 가시 고리 두 겹을 퍼뜨린다. */
	Overload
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
	void SpawnSoulSmoke(const FknightCollapseEffect& Effect, const FVector& At);
	void UpdateBlinkDeparture();
	void UpdateBlinkArrival();
	void ClearBlinkDeparture();
	void BeginBlinkDissolve();
	void SetBlinkDissolveRadius(float Radius);
	void EndBlinkDissolve();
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
	FVector FlameSprayerOffset = FVector(-3.f, 0.f, -3.f);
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
	void StopPresentation();
	void FadeEndingEffects();
	void CleanupEndingEffects();
	void Step();
	void SetStage(EknightCrystalCollapseStage Next);
	UFUNCTION()
	void OnFinalPhase(AknightMonsterCharacterBase* Monster, EknightFinalUltimatePhase Phase, int32 Round);
	void OnFallenLoop(UAnimMontage* Down, FName Section, bool bLooped);
	void FormPillars();
	void LaunchPillars();
	void ClearAbsorbShards();
	bool BlinkGroundAt(const FVector& Desired, FVector& Out) const;
	bool IsFirstBreathLandingClear(const FVector& Ground, float PillarClearance) const;
	bool HasBreathSight(const APawn& Player) const;
	bool WarnBlink(bool bToCenter);
	void Blink();
	void Sweep(float Before);
	AknightMonsterCrystal* CoverFor(const APawn& Player) const;
	EknightHitOutcome Hit(APawn& Player, float Damage, bool bParry, const FVector& From) const;
	/** 결정 창 하나. 여러 개가 동시에 날 수 있고, 궁극기 단계와 따로 매 틱 움직인다. */
	struct FCollapseSpear
	{
		enum class EPhase : uint8 { Forming, Flying, Passing, Embedded, Returning };
		EPhase Phase = EPhase::Forming;
		TWeakObjectPtr<UStaticMeshComponent> Tip;
		TWeakObjectPtr<UNiagaraComponent> Effect;
		TWeakObjectPtr<UAudioComponent> Sound;
		FVector Start = FVector::ZeroVector;
		FVector Bend = FVector::ZeroVector;
		FVector Turn = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Formation = 0.f;
		/** 플레이어에서 멈춤 지점 쪽 방향. 멈춤 지점은 플레이어를 따라 움직인다. */
		FVector HoldOffset = FVector::UpVector;
		/** 돌진을 시작한 위치. */
		FVector RushFrom = FVector::ZeroVector;
		FVector RushTarget = FVector::ZeroVector;
		int32 Number = 0;
		int32 MarkerId = 0;
	};
	/** Count개를 쏜다. bChained면 앞 창이 끝난 뒤 Spacing 뒤에, 아니면 앞 창 발사 Spacing 뒤에 다음 창이 자라기 시작한다. */
	void StartSpearVolley(int32 Count, float Spacing, bool bChained, bool bSetStage = true);
	void SpawnSpear();
	void LaunchSpear(FCollapseSpear& Shot);
	void UpdateSpears(float Delta);
	/** false를 돌려주면 그 창은 끝났다. */
	bool UpdateSpear(FCollapseSpear& Shot, float Delta);
	void ParrySpear(FCollapseSpear& Shot, const FVector& Contact, const FVector& Previous);
	void SpearReturned(FCollapseSpear& Shot);
	void EmbedSpear(FCollapseSpear& Shot, const FVector& At, const FVector& Normal);
	void FinishSpear(FCollapseSpear& Shot);
	void ClearSpears();
	bool HasSpearsLeft() const { return !Spears.IsEmpty() || SpearsToLaunch > 0; }
	void UpdateSpearPath(FCollapseSpear& Shot) const;
	/** 돌진 직전 패링 신호: 창끝 섬광과 높은 결정음. */
	void FlashSpear(const FCollapseSpear& Shot);
	/** 창 뱉기 동작 동안 화면을 잠깐 조이는 포스트 프로세스(색 번짐·비네트·채도). 발사 순간 최고, 0.4초에 걸쳐 풀린다. */
	void StartSpearPulse(float Rise);
	void UpdateSpearPulse(float Delta);
	void StopSpearPulse();
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> SpearPulse;
	float SpearPulseAge = -1.f;
	float SpearPulseRise = .6f;
	void PoseSpearTip(const FCollapseSpear& Shot, const FVector& Direction, float Growth) const;
	static FVector SpearPoint(const FCollapseSpear& Shot, float Alpha);
	void ShatterSpear(const FVector& At, const FVector& Direction);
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
	TArray<FCollapseSpear> Spears;
	int32 SpearsToLaunch = 0;
	int32 SpearsLaunched = 0;
	float SpearSpacing = 0.f;
	float NextSpearIn = 0.f;
	bool bSpearChained = false;
	void AfterSpear();

	// ---- 몽타주 구간 재생, 방향 전환 ----
	/** BlinkBack 몽타주의 비행 동작을 TrackStart부터 Rate로 재생한다(몽타주 트랙 시간 기준). */
	void PlayFlightClip(float TrackStart, float Rate);
	/** 몽타주 첫 슬롯의 애니메이션만 TrackStart부터 재생한다. 원래 공격의 피해 노티파이는 실행되지 않는다. */
	void PlayMontageClip(UAnimMontage* Montage, float TrackStart, float Rate);
	/** 지상에서 바라볼 방향. 매 틱 TurnSpeed로 돌아간다. 쓸기·추적 중에는 쓰지 않는다. */
	void TurnToward(const FVector& Location);
	void UpdateTurn(float Delta);
	float TurnYaw = 0.f;
	bool bTurning = false;

	// ---- 1막: 결정 낙하 ----
	struct FFallingCrystal
	{
		FVector At = FVector::ZeroVector;
		float Age = 0.f;
		float WarnAt = 0.f;
		bool bMarked = false;
		TWeakObjectPtr<UNiagaraComponent> Mark;
		TWeakObjectPtr<UStaticMeshComponent> Shard;
	};
	void DropCrystal(const FVector& Near, float Delay);
	void UpdateFallingCrystals(float Delta);
	void ClearFallingCrystals();
	TArray<FFallingCrystal> FallingCrystals;

	// ---- 2막: 엄폐 무너뜨리기, 새 기둥, 불 장판 ----
	bool FindExposingBlink(const APawn& Player, FVector& OutDestination, FVector& OutHide) const;
	bool IsCoveredFrom(const FVector& From, const FVector& At) const;
	void AddPillar(const FVector& Ground);
	void UpdateNewPillars(float Delta);
	struct FNewPillar
	{
		TWeakObjectPtr<AknightMonsterCrystal> Rock;
		TWeakObjectPtr<UNiagaraComponent> Mark;
		FVector Land = FVector::ZeroVector;
		float Age = 0.f;
		bool bLaunched = false;
	};
	TArray<FNewPillar> NewPillars;
	struct FGroundFire
	{
		FVector At = FVector::ZeroVector;
		float Age = 0.f;
		float Radius = 260.f;
		bool bDeactivated = false;
		TWeakObjectPtr<UNiagaraComponent> Effect;
	};
	void LeaveGroundFire(float FromAngle, float ToAngle);
	void UpdateGroundFire(float Delta);
	void ClearGroundFire();
	TArray<FGroundFire> GroundFires;
	/** 숨 들이쉬는 동안 불이 지나갈 바닥 길: 시작 방향의 선, 이어서 쓸 방향으로 번지는 부채꼴. */
	void ShowBreathPath();
	void ClearBreathPath(float FadeSeconds);
	TArray<TWeakObjectPtr<UDecalComponent>> BreathPathDecals;
	/** 불이 쓸고 간 바닥에 남는 그을린 균열(피해 없음). 몇 초 뒤 사라진다. */
	void LeaveScorch(float Yaw, float Reach);
	void ClearScorch();
	TArray<TWeakObjectPtr<UDecalComponent>> ScorchDecals;
	float LastScorchYaw = 1000.f;
	/** 그을린 균열 데칼. 넓은 불 위에 둥근 자국이 줄지어 찍혀 보여 꺼 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bLeaveScorch = false;
	/** 브레스 경고 마커(보스 머리). 화면 밖이면 HUD가 가장자리에 방향을 그린다. */
	int32 BreathWarningId = 0;
	void StopBreathWarning();
	/** 엄폐가 불을 막았을 때와 맞았을 때의 플레이어 쪽 반응. */
	void FeelCoverBlock(const AknightMonsterCrystal& Rock, const APawn& Hero);
	void FeelBreathHit(const APawn& Hero);
	TSet<TWeakObjectPtr<const APawn>> CoverFelt;
	float CoverFeltCooldown = 0.f;
	float BurnEdgeLeft = 0.f;
	float GroundFireCooldown = 0.f;
	float LastFireAngle = 0.f;
	float CurrentSweepSeconds = 2.f;
	bool bReturnSweep = false;

	// ---- 3막: 바위 솟음 파도, 엄폐물 보장 ----
	/** 파도 앞선에서 솟았다가 부서지며 가라앉는 바위 조각 하나. */
	struct FSpike
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector Base = FVector::ZeroVector;
		FVector Axis = FVector::UpVector;
		/** 앞선을 따라 도는 축. 무너질 때 이 축으로 안쪽(지나온 쪽)으로 넘어간다. */
		FVector Tangent = FVector::RightVector;
		FQuat Rotation = FQuat::Identity;
		FVector LocalCenter = FVector::ZeroVector;
		float Scale = 1.f;
		float Height = 100.f;
		/** 이 지점에 파도가 도착해야 암반이 들린다. */
		float SpawnRadius = 0.f;
	};
	struct FSpikeRing
	{
		FVector Center = FVector::ZeroVector;
		float Age = 0.f;
		float Speed = 0.f;
		float Radius = 0.f;
		float SpawnedRadius = 0.f;
		bool bHit = false;
		TArray<FSpike> Spikes;
		/** 인접한 두 반경에서 측정한 지면 높이. 암반 사이의 지층도 바닥을 따른다. */
		TArray<float> InnerFloor;
		TArray<float> OuterFloor;
		int32 FloorBand = INDEX_NONE;
		int32 BedRow = INDEX_NONE;
		TWeakObjectPtr<UProceduralMeshComponent> Wall;
	};
	void UpdateShockWall(FSpikeRing& Ring) const;
	void StartSpikeRing(float Speed);
	void UpdateSpikeRings(float Delta);
	void ClearSpikeRings();
	void StartCoverDebris(const APawn& Hero);
	void UpdateCoverDebris(float Delta);
	struct FGroundDebris
	{
		TWeakObjectPtr<USplineMeshComponent> Gravel;
		TWeakObjectPtr<USplineMeshComponent> Dust;
		void SetTravel(float Travel) const;
		void Clear();
	};
	void PlaceGroundDebris(FGroundDebris& Debris, const FVector& Start, const FVector& End, float Flight, FVector2D Scale) const;
	TWeakObjectPtr<APawn> PendingRoll;
	TWeakObjectPtr<AknightMonsterCrystal> CoverDebrisTarget;
	FGroundDebris CoverDebris;
	float CoverDebrisAge = 0.f;
	void EnsureCover(int32 MinimumPillars);
	TArray<FSpikeRing> SpikeRings;
	/** 파도 바위 조각 메시(흑관 엄폐 바위를 부순 조각). 무작위로 고른다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TArray<TSoftObjectPtr<UStaticMesh>> RockWaveMeshes;
	/** 파도 앞선 바닥에서 피어오르는 먼지와 튀는 잔파편, 앞선보다 먼저 달려가는 먼지 줄 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect RockWaveDustEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect RockWaveDebrisEffect;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> RockPool;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> FreeRocks;

	// ---- 폭풍: 궁극기 동안 경기장에 몰아치는 바람 먼지와 날리는 돌조각, 막이 갈수록 세진다 ----
	/** 레벨에 놓지 않고 궁극기가 불러오는 모래폭풍(안개는 건드리지 않고 먼지만 쓴다) */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Storm")
	TSoftClassPtr<AActor> StormClass;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Storm")
	TSoftObjectPtr<USoundBase> StormSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Storm")
	FLinearColor StormDustTint = FLinearColor(.5f, .44f, .55f);
	/** 동시에 날리는 돌조각 최대 수(가장 센 바람 기준) */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Storm")
	int32 MaxPebbles = 40;
	struct FPebble
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector SpinAxis = FVector::UpVector;
		float Spin = 0.f;
		float Angle = 0.f;
		float Age = 0.f;
		float Life = 2.f;
	};
	void BeginStorm();
	void UpdateStorm(float Delta);
	void EndStorm();
	float StormTarget() const;
	void LaunchPebble(FPebble& Pebble, const FVector& Around, const FVector& Wind);
	UPROPERTY(Transient)
	TObjectPtr<AActor> Storm;
	TWeakObjectPtr<UAudioComponent> StormAudio;
	TArray<FPebble> Pebbles;
	float StormLevel = 0.f;
	float StormApplied = -1.f;
	float WindYaw = 0.f;
	UStaticMeshComponent* AcquireRock(UStaticMesh* Mesh);
	void ReleaseRock(UStaticMeshComponent* Rock);
	void SpawnLoose(const FknightCollapseEffect& Effect, const FVector& At, float Scale) const;

	// ---- 분위기: 해·하늘빛·안개를 단계에 맞춰 어둡고 검붉게, 폭발 뒤 천천히 원래대로 ----
	struct FMoodLight
	{
		TWeakObjectPtr<ULightComponent> Light;
		float Intensity = 0.f;
	};
	struct FMoodSky
	{
		TWeakObjectPtr<USkyLightComponent> Sky;
		float Intensity = 0.f;
	};
	struct FMoodFog
	{
		TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
		FLinearColor Inscattering = FLinearColor::White;
		float Density = 0.f;
	};
	void BeginMood();
	void ApplyMood(float Alpha);
	void UpdateMood(float Delta);
	void RestoreMoodStep();
	TArray<FMoodLight> MoodLights;
	TArray<FMoodSky> MoodSkies;
	TArray<FMoodFog> MoodFogs;
	float MoodAlpha = 0.f;
	double MoodLastTime = 0.;
	FTimerHandle MoodTimer;
	// ---- 몸 빛·결정화·카메라 흔들림 ----
	/** 궁극기 동안 몸에 덧씌우는 보라 테두리 빛. 어두운 화면에서도 실루엣이 보이게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> BodyGlowOverlay;
	/** 테두리 빛 세기(원본 재질 1). 높이면 몸 전체가 보라로 물든다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects", meta=(ClampMin="0", ClampMax="1"))
	float BodyGlowMix = .3f;
	/** 테두리 빛이 가장자리로 모이는 정도(원본 875). 낮을수록 얇고 흐리다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	float BodyGlowRimBoost = 250.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FLinearColor BodyGlowColor = FLinearColor(.09f, .004f, .11f);
	/** 붕괴: 쓰러진 몸을 덮는 결정 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> CrystallizeOverlay;
	/** 왼쪽 어깨 비늘의 파단면. upperarm_L 기준으로 제작한 얕은 결정층. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> ShoulderCrystalMesh;
	/** 결정 가시 고리의 가시 재질 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> SpikeMaterial;
	/** 융기한 지층 표면. 정점 색은 노출된 틈의 발광색이다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> ShockWallMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FLinearColor ShockLeadColor = FLinearColor(.98f, .40f, .095f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FLinearColor ShockTrailColor = FLinearColor(.26f, .09f, .025f);
	/** 1차 과부하 내려찍기: 바닥 균열과 충격파 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SlamGroundEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SlamWaveEffect;
	/** 대폭발 충격파 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlastShockEffect;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> PreviousOverlay;
	bool bOverlaySet = false;
	TWeakObjectPtr<USkeletalMeshComponent> OverlayMesh;
	TWeakObjectPtr<UStaticMeshComponent> ShoulderCrystal;
	void CrystallizeFallenBody();
	void SetBodyOverlay(UMaterialInterface* Overlay);
	void RestoreBodyOverlay();
	/** At에서 Strength로 흔든다. 플레이어가 Radius 밖이면 1/4까지 약해진다. */
	void ShakeAt(const FVector& At, float Strength, float Radius = 4000.f) const;
	/** 쓸기 동안 불이 플레이어 가까이 지날수록 세게 울린다. */
	void RumbleBreath(float Delta);
	float RumbleCooldown = 0.f;

	// ---- 대폭발 직전 0.5초 정적 ----
	void StartSilence();
	void EndSilence();
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> SilenceMix;
	bool bSilenced = false;
	TWeakObjectPtr<UAudioComponent> ChargeAudio;
	TWeakObjectPtr<UAudioComponent> SweepFireAudio;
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
	TSoftObjectPtr<UAnimMontage> FinalRestMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UPhysicsAsset> ExecutedHeadPhysics;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> AbsorbMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> BlinkMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> StaggerMontage;
	/** 1차 과부하: 앞발로 내려찍는 순간 가시 고리가 퍼진다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> SlamMontage;
	/** 대폭발: 공중에서 가슴에 힘을 모았다가 방출한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse")
	TSoftObjectPtr<UAnimMontage> BlastMontage;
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
	/** 도착점 가슴 높이(영혼이 닿는 자리)에 피는 연기 장막. 몸이 맺히는 동안을 가린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect BlinkVeilEffect;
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
	TSoftObjectPtr<UMaterialInterface> BlinkMistMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> BlinkSoulMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> BlinkSoulMaterial;
	/** 순간이동 동안만 몸에 바꿔 끼우는 디졸브 재질(M_Heukgwan_EnrageBlend_PartBreak의 BlinkDissolve 스위치를 켠 자식). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> BlinkDissolveMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UStaticMesh> CrystalLanceMesh;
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
	/** 압박 회차 쓸기가 지나간 바닥에 약 4초 남는 불 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect GroundFireEffect;
	/** 브레스가 지나갈 바닥 길 예고 데칼 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftObjectPtr<UMaterialInterface> BreathPathDecal;
	/** 첫 방향 바닥 균열 예고. 균열이 끊어진 점처럼 찍혀 어색해서 꺼 둔다(경고 표시와 포효로 예고). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bShowBreathPath = false;
	/** 시작 방향 선 뒤에 쓸 방향으로 번지는 부채꼴 예고. 바닥에 점선 원처럼 보여 꺼 둔다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	bool bShowBreathFan = false;
	/** 엄폐 기둥이 불을 막을 때 기둥 앞에서 양옆으로 갈라져 튀는 불 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect CoverSplashEffect;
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
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	TSoftClassPtr<UCameraShakeBase> SpearGroundShake;
	/** 패링으로 튕겨 낸 순간 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearReflectEffect;
	/** 돌진 직전 창끝의 붉고 흰 섬광(패링 신호). 경고 섬광과 함께 터진다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Effects")
	FknightCollapseEffect SpearFlashEffect;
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
	TSoftObjectPtr<USoundBase> SweepRockImpactSound;
	/** 순간이동 도착 포효. 어디로 왔는지 소리로 알린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> BlinkRoarSound;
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
	/** 1차 과부하 내려찍기 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SlamSound;
	/** 가시 고리가 지나며 결정이 터지는 소리. 고리 앞 끝의 플레이어 쪽에서 울린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> SpikeCrackSound;
	/** 순간이동 예고: 날아오르는 날갯짓 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TSoftObjectPtr<USoundBase> TakeoffSound;
	/** 대폭발 직전 정적에서 낮추는 사운드 클래스 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Crystal Collapse|Sounds")
	TArray<TSoftObjectPtr<USoundClass>> SilencedClasses;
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
	TWeakObjectPtr<APawn> TrackedBreathTarget;
	float AimYaw = 0.f;
	float HalfSweep = 0.f; // Signed half-angle; the sign selects the starting side.
	float Age = 0.f;
	double LastTime = 0.;
	int32 BlinkRetries = 0;
	FTimerHandle Clock;

	TSharedPtr<FStreamableHandle> Preload;
	TArray<TWeakObjectPtr<UNiagaraComponent>> Effects;
	TArray<TWeakObjectPtr<UNiagaraComponent>> EndingEffects;
	FTimerHandle EndingCleanupTimer;
	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
	TArray<TWeakObjectPtr<UNiagaraComponent>> BlinkMarks;
	TWeakObjectPtr<UDecalComponent> BlinkMist;
	TOptional<FVector> BlinkMeshScale;
	TWeakObjectPtr<UStaticMeshComponent> BlinkSoul;
	FVector BlinkSoulOrigin = FVector::ZeroVector;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> BlinkBodyMaterials;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BlinkDissolve;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BlinkHiddenOverlay;
	bool bBlinkOverlayHidden = false;
	/** 가슴에서 가장 먼 뼈까지 거리. 이 반지름이면 몸 전체가 보인다. */
	float BlinkDissolveReach = 0.f;
	struct FOverloadPillar
	{
		TWeakObjectPtr<AknightMonsterCrystal> Rock;
		TWeakObjectPtr<UStaticMeshComponent> Surface;
		TWeakObjectPtr<UDecalComponent> Wave;
		TWeakObjectPtr<UMaterialInstanceDynamic> Ripple;
		TWeakObjectPtr<UMaterialInstanceDynamic> Veins;
		TStrongObjectPtr<UMaterialInterface> PreviousOverlay;
		FGroundDebris Debris;
		float ContactTime = 0.f;
	};
	TArray<FOverloadPillar> OverloadPillars;
	TWeakObjectPtr<UStaticMeshComponent> OverloadConduit;
	TWeakObjectPtr<UNiagaraComponent> Charge;
	TWeakObjectPtr<UAudioComponent> Loop;
	float SprayCountdown = 0.f;
	bool bRageBreath = false;
	bool bBlasted = false;
};
