#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Combat/knightCombatTypes.h"
#include "Containers/Ticker.h"
#include "Engine/StreamableManager.h"
#include "knightGameplayAbility_JanhyangResonance.generated.h"

class AknightMonsterCharacterBase;
class UAnimSequence;
class UAudioComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;
class UknightMonsterHoverComponent;
class USoundClass;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USoundMix;

UENUM(BlueprintType)
enum class EknightResonanceStage : uint8
{
	Inactive, Ascend, Wingbeat, Outward, WallWarning, Echo, GrandResonance, RoarRecovery, Fall,
	/** 공중에서 가운데를 축으로 선회해 다음 발원점으로 옮겨 간다. */
	Relocate,
	/** 막이 바뀔 때 날개를 크게 펼친다. */
	Rally,
	/** 피날레: 곡의 웅장한 구간 박자에 맞춰 맵 전체로 퍼지는 비명 파동을 쏘고, 마지막에 가장 큰 비명을 지른다. */
	ScreamVolley
};

/** 공명에서 쓰는 효과 하나. OnlyEmitters가 비어 있지 않으면 그 이미터만 켜고 나머지는 끈다(외부 팩 효과의 일부만 쓸 때). */
USTRUCT(BlueprintType)
struct FknightResonanceEffect
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category="Effect")
	TSoftObjectPtr<UNiagaraSystem> System;

	UPROPERTY(EditDefaultsOnly, Category="Effect")
	TArray<FName> OnlyEmitters;

	UPROPERTY(EditDefaultsOnly, Category="Effect", meta=(ClampMin=0.01))
	float Scale = 1.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightResonanceStageChanged, EknightResonanceStage, Stage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightResonanceBeat, int32, Beat);

/**
 * Monster-side final ultimate. The wall cue and expanding waves use the same origins as combat.
 *
 * 연출: 떠오를 때 시야를 어둠으로 덮고, 음파 고리가 지나가는 자리만 어둠이 걷힌다(카메라 어둠 모디파이어의 Echo).
 * 효과와 소리는 모두 이 어빌리티가 켜고, 끝나거나 끊기면(레이드 실패, 보스 제거) EndAbility에서 한꺼번에 끈다.
 * 비명(포효)의 소리와 충격파는 AM_Janhyang_Roar의 노티파이가 이미 내므로 여기서 더하지 않는다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_JanhyangResonance : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	UknightGameplayAbility_JanhyangResonance(const FObjectInitializer& Initializer);

	UPROPERTY(BlueprintAssignable, Category="Knight|Resonance")
	FknightResonanceStageChanged OnStageChanged;
	UPROPERTY(BlueprintAssignable, Category="Knight|Resonance")
	FknightResonanceBeat OnGrandBeat;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	EknightResonanceStage Stage = EknightResonanceStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	int32 WaveNumber = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	FVector WaveOrigin = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	float WaveRadius = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	FVector WallPoint = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Resonance")
	bool bScreamReflected = false;

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
	/** 받는 순간 효과와 소리를 미리 불러 둔다. 궁극기가 시작될 때 처음 불러오며 멈칫하지 않게 한다. */
	virtual void OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	virtual void OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

private:
	/** 퍼져 나가는 음파 고리 하나. 단계와 따로 매 틱 움직여 여러 개가 동시에 있을 수 있다(나가는 파동과 반사파의 교차). */
	struct FRing
	{
		FVector Origin = FVector::ZeroVector;
		/** 반사파를 만드는 벽. 나가는 파동은 여기까지 퍼진다. */
		FVector Wall = FVector::ZeroVector;
		/** 반사파가 돌아갈 방향의 기준(나간 파동의 발원점). */
		FVector Source = FVector::ZeroVector;
		float Radius = 0.f;
		float Reach = 0.f;
		float Speed = 0.f;
		/** 이 고리가 벽에서 만드는 반사파의 속도. */
		float EchoSpeed = 0.f;
		/** 벽에 닿은 뒤 반사파가 되돌아 나오기까지 머무는 시간. */
		float EchoHold = 0.f;
		bool bEcho = false;
		/** 반사파: 벽에서 튕겨 발원점 쪽으로 오므라든다. 이때 Reach는 사라지는 반지름이다. */
		bool bInward = false;
		bool bSpawnsEcho = false;
		/** 대공명 박과 비명이 퍼지는 연출 고리. 맞지 않고 어둠만 걷는다. */
		bool bHarmless = false;
		bool bScream = false;
		/** 마지막 비명: 가장 크고 아프다. */
		bool bFinal = false;
		/** 곡 시각(초). 0보다 크면 앞선이 이 시각에 정확히 플레이어에 닿도록 매 틱 속도를 맞춘다. */
		float ArriveAt = 0.f;
		float LastMusicTime = 0.f;
		/** 소리의 벽: 앞선 벽과 뒤따르는 파문 두 줄. 매 틱 반지름에 맞춰 다시 그린다. */
		TWeakObjectPtr<UProceduralMeshComponent> Wall3D;
		FLinearColor LeadColor = FLinearColor::White;
		FLinearColor TrailColor = FLinearColor::White;
		float Height = 200.f;
		/** 앞선 물보라를 다음에 튀길 때까지 남은 시간. */
		float SplashIn = 0.f;
		TWeakObjectPtr<UNiagaraComponent> Effect;
		TSet<TWeakObjectPtr<APawn>> Contacts;
		TMap<TWeakObjectPtr<APawn>, float> PreviousOffsets;
	};
	/** 벽에서 반사파가 나오기 전 예고. ReleaseAt에 도달하면 벽에서 반사파 고리가 나온다. */
	struct FWallCue
	{
		FVector Wall = FVector::ZeroVector;
		FVector Source = FVector::ZeroVector;
		float ReleaseAt = 0.f;
		float EchoSpeed = 0.f;
		TWeakObjectPtr<UNiagaraComponent> Effect;
	};

	void Step();
	void SetStage(EknightResonanceStage NewStage);
	/** 다음 날갯짓을 지금 시작할지 정한다. 도착 간격 규칙을 지킬 수 있을 때까지 기다린다. */
	void TryStartWingbeat();
	void PrepareWingbeat();
	/** 날갯짓 박에서 나가는 파동을 쏜다. Index는 한 박 안의 몇 번째 고리인지(이중 고리는 0, 1). */
	void ReleaseRing(int32 Index);
	void LaunchRing(const FVector& Origin, const FVector& Wall, const FVector& Source, float Speed, float EchoRingSpeed, bool bEcho, bool bSpawnsEcho);
	/** 다음 박의 발원점으로 선회를 시작한다. */
	void BeginRelocate(float Degrees, float Seconds);
	void UpdateRelocate();
	/** 공중의 잔향 아래 바닥 높이 지점. 고리의 발원점이다. */
	FVector BossGround() const;
	/** 잔향이 플레이어 쪽을 보게 돌린다. */
	void FaceTarget(float Delta);
	void UpdateRings(float Delta);
	/** false면 고리가 끝나 지워야 한다. */
	bool UpdateRing(FRing& Ring, float Delta);
	void UpdateWallCues();
	void ClearRings();
	/** 고리의 소리의 벽을 만들고(처음 한 번) 지금 반지름에 맞춰 다시 그린다. */
	void UpdateRingWall(FRing& Ring);
	/** 고리 종류에 맞는 색과 높이. */
	void StyleRing(FRing& Ring, bool bFast, bool bBright) const;
	/** 보스 테두리 빛: 늘 약하게 켜 두고, 쏘기 직전 차오른 뒤 쏘는 순간 터진다. */
	void UpdateBodyGlow(float Delta);
	void RestoreBodyGlow();
	/** 다가오는 고리가 가까우면 그 방향 화면 가장자리를 빛낸다(등 뒤 반사파 포함). */
	void UpdateEdgeWarning(const FRing* Approaching, float Ahead);
	/** From을 지나 플레이어 너머 경계에서 반사파를 만들 벽을 찾는다. */
	FVector FindWall(const FVector& From, const FVector& Through) const;
	/** Origin에서 Speed로 Release 시각에 나간 고리가 플레이어에 닿는 시각. 반사파도 같이 계산한다. */
	float PredictArrival(const FVector& Origin, float Speed, float Release) const;
	float PredictEchoArrival(const FVector& Origin, float Speed, float EchoRingSpeed, float Release) const;
	/** 벽에 닿은 고리가 되돌아 나오기 전 머무는 시간. 나가는 고리와 반사파가 플레이어에 닿는 간격을 최소 MinEchoFollow로 둔다. */
	float EchoHoldFor(const FVector& Origin, float Speed, float EchoRingSpeed) const;
	/** 고리 앞선이 플레이어까지 남은 거리(지나갔으면 음수). 오므라드는 반사파도 같은 뜻이다. */
	float FrontAhead(const FRing& Ring, const FVector& At) const;
	/** Arrival이 이미 예약한 도착 시각들과 Gap 이상 떨어졌는가. */
	bool IsArrivalFree(float Arrival, float Gap) const;
	const APawn* Target() const;
	void BeginGrandResonance();
	/** 대공명 박: 날개를 내리치는 순간 북소리, 몸 번쩍임, 바닥에 짧게 퍼지는 고리(피해 없음), 흔들림. */
	void GrandBeat(int32 Beat);
	/** 비명이 맵 전체로 퍼지는 순간의 연출: 강한 흔들림, 포효 화면 효과 최대, 어둠을 쓸고 가는 빛. */
	void ScreamPresentation();
	/** 맞지 않는 연출 고리를 띄운다. */
	void LaunchHarmlessRing(const FVector& Origin, float Speed, float Reach, bool bScream);
	/** 모든 플레이어 카메라를 흔든다. */
	void ShakeAll(float Strength) const;
	void StartSilence();
	void EndSilence();
	/** 다 쏟아낸 뒤 천천히 내려앉는다. 땅에 닿으면 쓰러져 처형으로 넘어간다. */
	void BeginFall();
	/** 피날레 곡(Enrage 원곡)에서 지금 재생 위치(초). 궁극기 시작 때 FinaleMusicStart부터 튼다. */
	float MusicTime() const;
	void StartFinaleMusic();
	void StopFollowingMusic();
	/** 대공명 셋째 박의 비명에서 시작한다. 곡 박자에 맞춘 비명 파동들과 마지막 비명. */
	void BeginScreamVolley();
	void UpdateScreamVolley();
	/** 곡 박자에 맞춘 비명 파동 하나(돌아오지 않는다). bFinal이면 마지막 비명. */
	void LaunchScreamWave(bool bFinal);
	/** 마지막 비명의 여운: 폭풍, 자글거리는 화면, 잦아드는 흔들림. */
	void UpdateFinale(float Delta);
	void EndStorm();
	void PlayMotion(UAnimSequence* Sequence, float Rate = 1.f);
	/** bVolley: 피날레 연타의 음파. 맞아도 경직을 짧게 끊어 다음 음파를 다시 패링할 수 있게 한다. */
	EknightHitOutcome HitPlayer(APawn& Player, bool bScream, const FVector& From, bool bVolley = false);

	void SetDarkness(bool bOn);
	/** 지금 음파를 어둠에 그린다. 음파가 없는 단계에서는 세기 0으로 꺼 나간다. */
	void UpdateEcho();
	UNiagaraComponent* SpawnEffect(const FknightResonanceEffect& Effect, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator);
	UNiagaraComponent* SpawnEffectAttached(const FknightResonanceEffect& Effect, FName Socket);
	UAudioComponent* PlaySound(USoundBase* Sound, const FVector& Location, float Pitch = 1.f, float Volume = 1.f);
	UAudioComponent* PlaySoundAttached(USoundBase* Sound, float Pitch = 1.f, float Volume = 1.f);
	/** 음파 고리 효과를 끈다(남은 입자는 사라지게 둔다). */
	void ReleaseWaveEffect(TWeakObjectPtr<UNiagaraComponent>& Effect);
	/** 켠 효과·소리·어둠을 모두 끈다. 정상 종료와 중간에 끊긴 경우 모두 여기로 온다. */
	void StopPresentation();
	/** 바닥 높이의 음파 중심. WallPoint는 플레이어 허리 높이에서 찾은 벽이라 바닥으로 내린다. */
	FVector GroundAt(const FVector& Location) const;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> WingMotion;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimMontage> RoarMotion;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> FallMotion;
	/** 이중 고리: 날개를 가로로 휘둘러 첫 고리, 되돌아 내리치며 두 번째 고리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> DoubleMotion;
	/** 3막 빠른 고리: 날개를 치켜들었다 내리치며 외친다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> FastMotion;
	/** 막이 바뀔 때 날개를 크게 펼친다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> RallyMotion;
	/** 선회 이동: 왼쪽, 오른쪽. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> GlideLeftMotion;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance")
	TSoftObjectPtr<UAnimSequence> GlideRightMotion;

	/** 음파 고리. 매 틱 반경을 WaveRadiusParameter로 넘긴다. 바닥 높이 원점에 놓는다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect WaveEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect OutwardWaveEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect EchoWaveEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect WallWarningEffect;
	/** WaveEffect에 넘기는 반경(cm) 파라미터 이름. 효과가 이 이름을 쓰지 않으면 처음 크기로 남는다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FName WaveRadiusParameter = TEXT("User.Radius");
	/** 반경(cm)을 효과 파라미터 값으로 바꾸는 배율. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	float WaveRadiusParameterScale = 1.f;
	/** 날갯짓 박마다 잔향 몸에서 터지는 효과. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect WingbeatEffect;
	/** 대공명에서 힘을 모을 때 입에 붙는 효과. 추락하거나 끝나면 끈다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect ChargeEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FName MouthSocket = TEXT("head");
	/** 음파에 맞은 플레이어 자리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect WaveHitEffect;
	/** 퍼펙트 가드로 비명을 되받아친 순간, 플레이어에서 잔향 쪽으로. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect ReflectEffect;
	/** 되받아친 비명이 잔향에 닿는 자리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect ReflectImpactEffect;
	/** 추락해 바닥에 닿은 자리. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect LandEffect;

	/** 어둠 속 음파 띠 앞선에 더하는 빛. 나가는 파동과 벽에서 돌아오는 파동의 색을 나눈다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FLinearColor OutwardTint = FLinearColor(0.10f, 0.05f, 0.22f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FLinearColor EchoTint = FLinearColor(0.04f, 0.14f, 0.20f);
	/** 비명이 지나가며 맵을 드러내는 빛. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FLinearColor ScreamTint = FLinearColor(0.32f, 0.24f, 0.55f);
	/** 소리의 벽 재질. 정점 색(RGB 색, A 세기)과 UV.y(아래 0 → 위 1)로 그린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	TSoftObjectPtr<UMaterialInterface> RingWallMaterial;
	/** 궁극기 동안 잔향 몸에 입히는 테두리 빛. 어둠 속에서도 몸짓이 보이게 한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	TSoftObjectPtr<UMaterialInterface> BodyGlowOverlay;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FLinearColor BodyGlowColor = FLinearColor(0.10f, 0.09f, 0.42f);
	/** 고리 앞선이 물과 닿는 곳의 물보라. 플레이어 쪽 앞선 구간에만 짧게 튄다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect SplashEffect;
	/** 대공명 박마다 잔향 몸에서 터지는 효과. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FknightResonanceEffect GrandBeatEffect;
	/** 피날레 곡. 궁극기가 시작되면 지금 전투곡에서 크로스페이드로 넘어가 FinaleMusicStart부터 튼다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> FinaleMusic;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(Units="s"))
	float FinaleMusicStart = 150.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(ClampMin=0, Units="s"))
	float FinaleMusicFade = 3.f;
	/** 피날레 박자 미세 조정(초). 양수면 비명 파동·대공명 박이 그만큼 늦게 나온다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(ClampMin=-0.3, ClampMax=0.3, Units="s"))
	float FinaleBeatOffset = 0.f;
	/** 비명 파동의 반구형 바람 막 재질(정점 색 = 색·투명도, 가장자리만 빛나는 매끈한 막). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	TSoftObjectPtr<UMaterialInterface> WindDomeMaterial;
	/** 마지막 비명과 함께 잔향을 중심으로 불어닥치는 폭풍. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	TSoftClassPtr<AActor> StormClass;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Effects")
	FLinearColor StormTint = FLinearColor(.42f, .3f, .62f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> StormSound;
	/** 비명 직전 정적에서 낮추는 사운드 클래스(음악은 그대로 둔다). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TArray<TSoftObjectPtr<USoundClass>> SilencedClasses;

	/** 소리. 비어 있으면 그 박은 소리 없이 지나간다. 전용 소리를 만들면 여기만 바꾼다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> WingbeatSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> WaveSound;
	/** 벽에서 반사파가 돌아오기 직전, 벽 자리에서 난다. 플레이어 등 뒤에서 들려 방향을 알린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> WallWarningSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> EchoSound;
	/** 대공명 박 1·2·3. 거리 감쇠 없이 경기장 전체에 울린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> DrumSound;
	/** 북소리 세기. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(ClampMin="0"))
	float DrumVolume = 1.2f;
	/** 한 옥타브 위로 겹치는 층의 세기. 북소리는 60Hz 아래에 몰려 있어 이 층이 없으면 작은 스피커에서 거의 들리지 않는다. 0이면 겹치지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(ClampMin="0"))
	float DrumBodyVolume = .6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> WaveHitSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> ReflectSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> LandSound;
	/** 이중 고리의 무거운 날갯짓. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> HeavyWingSound;
	/** 3막 빠른 고리의 외침. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> FastCrySound;
	/** 막이 바뀔 때 날개를 펼치며 지르는 짧은 외침. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> RallySound;
	/** 선회 이동의 바람 소리. 잔향을 따라 움직여 어둠 속에서도 어디로 가는지 들린다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> GlideSound;
	/** 고리가 플레이어를 지나가는 순간(맞든 피하든). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds")
	TSoftObjectPtr<USoundBase> PassSound;
	/** 끊길 때 남은 소리를 줄이는 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Resonance|Sounds", meta=(ClampMin=0, Units="s"))
	float SoundFadeOutTime = 0.4f;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;
	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	TWeakObjectPtr<UknightMonsterHoverComponent> Hover;
	FTimerHandle Clock;
	FVector Start = FVector::ZeroVector;
	FVector Center = FVector::ZeroVector;
	FBox Arena{ForceInit};
	float StageTime = 0.f;
	/** 궁극기가 시작된 뒤 흐른 시간. 도착 시각 예약에 쓴다. */
	float Elapsed = 0.f;
	double LastTime = 0.;
	TArray<FRing> Rings;
	TArray<FWallCue> WallCues;
	/** 고리들이 플레이어에 닿을 것으로 예약한 시각(Elapsed 기준). 새 고리는 이 시각들과 간격을 둔다. */
	TArray<float> Arrivals;
	/** 지금 박에서 쏜 고리 수와 첫 고리 뒤 흐른 시간(이중 고리 간격). */
	int32 ReleaseIndex = 0;
	float SinceRelease = 0.f;
	/** 선회를 마친 박. 같은 박에서 두 번 옮기지 않는다. */
	int32 RelocatedFor = -1;
	float MoveFromAngle = 0.f;
	float MoveToAngle = 0.f;
	float MoveFromRadius = 0.f;
	float MoveSeconds = 1.f;

	TSharedPtr<FStreamableHandle> Preload;
	TWeakObjectPtr<UNiagaraComponent> Charge;
	/** 이 어빌리티가 켠 효과와 소리. 끝날 때 남은 것을 모두 끈다. */
	TArray<TWeakObjectPtr<UNiagaraComponent>> Effects;
	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
	bool bDarknessOn = false;
	/** 비명 뒤 포효 화면 효과를 덮어쓰는 남은 시간. 노티파이가 연 창의 세기를 최대로 올린다. */
	float ScreamFxLeft = 0.f;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyGlow;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> PreviousOverlay;
	bool bOverlaySet = false;
	float GlowFlash = 0.f;
	bool bEdgeWarning = false;
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> SilenceMix;
	bool bSilenced = false;
	bool bLanded = false;
	/** 피날레 곡을 튼 오디오 시각. */
	double MusicStartedAt = 0.;
	/** 실제 재생 위치와 시계 추정의 차이(초). 재생 진행 알림으로 보정한다. */
	float MusicDrift = 0.f;
	bool bMusicDriftKnown = false;
	TWeakObjectPtr<UAudioComponent> FinaleAudio;
	void HandleMusicPlayback(const UAudioComponent* Component, const USoundWave* Wave, float Percent);
	/** 일시정지를 지켜보는 틱. 게임 틱이 멈춘 동안에도 돈다. */
	FTSTicker::FDelegateHandle PauseWatch;
	/** 일시정지 동안 피날레 곡과 바람 소리를 멈춰 두었는가. */
	bool bMusicPaused = false;
	bool WatchPause(float DeltaTime);
	/** 궁극기 중 일시정지에만 곡을 멈춘다. 다른 때는 일시정지 메뉴에서도 음악이 계속 흐른다. */
	void SetMusicPaused(bool bPause);
	/** 다음에 쏠 비명 파동(곡 박자 목록의 번호). */
	int32 VolleyIndex = 0;
	bool bVolleyMotion = false;
	bool bFinalGathering = false;
	bool bFinalWarned = false;
	bool bFinalScreamed = false;
	int32 FinalWarningId = 0;
	/** 마지막 비명 뒤 흐른 시간. 폭풍과 화면 떨림이 이 시간에 맞춰 잦아든다. */
	float FinaleAge = -1.f;
	float NextAftershock = 0.f;
	TWeakObjectPtr<AActor> Storm;
	TWeakObjectPtr<UAudioComponent> StormAudio;
};
