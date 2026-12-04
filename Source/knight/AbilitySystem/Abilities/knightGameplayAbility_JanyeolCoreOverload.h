#pragma once

#include "AbilitySystem/Abilities/knightGameplayAbility.h"
#include "Camera/CameraShakeBase.h"
#include "Monster/knightMonsterKnockback.h"
#include "knightGameplayAbility_JanyeolCoreOverload.generated.h"

class AknightMonsterCharacterBase;
class ACharacter;
class USkeletalMeshComponent;
enum class EknightFinalUltimatePhase : uint8;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class UCameraShakeBase;
class UNiagaraComponent;
class UNiagaraSystem;
class UGameplayEffect;
class UStaticMeshComponent;
class UStaticMesh;
class UGameplayAbility;
class UAnimMontage;
class UPointLightComponent;
class USoundBase;
class USoundAttenuation;
class UAbilitySystemComponent;
class UInstancedStaticMeshComponent;
class UAnimSequenceBase;
class UAudioComponent;

/**
 * 잔열 노심 폭주 단계. Breath·RingWarning·Ring은 예전 흐름(불뿜기·불의 고리)에서 쓰던 이름으로 지금은 쓰지 않는다
 * (카메라 프로필이 단계 이름으로 구도를 찾아서 지우지 않고 둔다).
 * BodyDrop(1회차만 점프) → Roar(포효·오버클록) → CoreExposed(화염지대·파동, 노심을 칠 수 있음) → Push(아파함 → 포효·불 반구로 밀어냄) → 다음 회차.
 * 3회차 노심 타격 뒤에는 Down(쓰러짐, 4페이즈): 쓰러진 노심에 강한 공격이 맞으면 처형.
 */
UENUM(BlueprintType)
enum class EknightCoreOverloadStage : uint8
{
	Inactive, BodyDrop, Breath, RingWarning, Ring, CoreExposed, Push, Roar, Down
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FknightCoreOverloadChanged, EknightCoreOverloadStage, Stage, int32, Round, int32, Ring);

/**
 * 잔열 어려움 최후 궁극기 「노심 폭주」. 최후 궁극기 이벤트로 시작한다(일반 공격 선택과 별개).
 *
 * 흐름: 1회차만 가운데로 몸 박기 → 포효하며 노심 오버클록 → 잔열 주변 땅이 익어 약한 화상(회차마다 반경이 커짐),
 * 작은 원 파동이 규칙 있는 랜덤으로 터짐(구르기·막기·빠져나가기로 피함) → 가슴 주위에 강한 공격(CoreBreakAbilities)이 맞으면
 * 1·2회차는 찌르기 카메라 컷 뒤 포효·불 반구로 밀어내고 다음 회차(점프 없음), 3회차는 바로 처형. F 상호작용은 없다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_JanyeolCoreOverload : public UknightGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr int32 RoundCount = 3;

	UknightGameplayAbility_JanyeolCoreOverload(const FObjectInitializer& Initializer);

	/** 노심을 칠 수 있는 단계·회차·거리인지(게임 모드가 찌르기 컷·처형 요청 전에 본다). 타격 판정이 가슴 근처를 이미 보므로 거리는 넉넉하다. */
	UFUNCTION(BlueprintPure, Category="Knight|Core Overload")
	bool CanStabCore(APawn* Player, int32 ExpectedRound) const;
	static constexpr float CoreReach = 900.f;

	/** 1·2회차 찌르기 컷이 끝난 뒤, 또는 3회차 처형 요청 때 부른다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Knight|Core Overload")
	bool ConfirmCoreStab(APawn* Player, int32 ExpectedRound);

	UPROPERTY(BlueprintAssignable, Category="Knight|Core Overload")
	FknightCoreOverloadChanged OnStageChanged;

	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	EknightCoreOverloadStage Stage = EknightCoreOverloadStage::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Round = 0;
	/** 이번 회차에 터뜨린 작은 원 파동 묶음 수(카메라·로그용). */
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	int32 Ring = 0;
	UPROPERTY(BlueprintReadOnly, Category="Knight|Core Overload")
	FVector Center = FVector::ZeroVector;

	/** 노심 타격으로 인정하는 공격인지(어빌리티 종류·차지량만 본다. 맞은 자리는 따로 본다). */
	bool IsCoreBreakAttack(const UGameplayAbility* SourceAbility) const;

	/**
	 * 무적 중 막힌 타격을 받는다(몬스터 OnHitWhileInvulnerable). 노심 노출 중 가슴 주위에 강한 공격이면 찌르기 컷·처형을 요청한다.
	 * 강한 공격이 아니면 EstimatedDamage(무적이 아니었다면 들어갔을 피해)만큼 에너지 핵 체력을 깎고, 0이 되면 똑같이 요청한다.
	 * 자동 검사도 이 함수로 강한·약한 타격을 흉내 낸다(피해를 안 넘기면 0이라 핵 체력은 그대로).
	 */
	void HandleBlockedHit(AActor* Attacker, const FHitResult& Hit, const UGameplayAbility* SourceAbility, float EstimatedDamage = 0.f);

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
	/** 포효(1회차 오버클록 시작, 밀어내기). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> RoarMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<USoundBase> RoarSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, ClampMax=2))
	float RoarVolume = 0.6f;
	/** 노심을 맞은 뒤 아파하는 몽타주와 그 시간(초). 이 시간이 지나면 포효하며 밀어낸다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimMontage> HurtMontage;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="s"))
	float HurtDuration = 0.8f;
	/** 포효로 밀어낼 때 플레이어를 띄우는 위쪽 속도(cm/s). 1000이면 약 5m 떴다가 약 2초 뒤 착지(770이면 약 3m, 450이면 약 1m). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="cm/s"))
	float PushLiftSpeed = 1000.f;
	/**
	 * 포효로 밀어내는 평균 속도(cm/s)와 시간(초). 미는 거리 = 속도 x 시간(1500 x 2.0 = 30m).
	 * 시간은 공중에 떠 있는 시간에 맞춰 끝까지 포물선처럼 날아가게(짧으면 허공에서 멈췄다 수직으로 떨어진다). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0))
	float PushSpeed = 1500.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0.05, Units="s"))
	float PushTime = 2.f;
	/**
	 * 밀려 날아가다 앞에 걸을 수 없는 턱(옆면)이 있으면 이 높이(cm)까지 몸을 들어 올려 넘긴다. 더 높은 벽은 그대로 막힌다.
	 * 공용 밀어내기(FknightMonsterKnockback)는 그대로 두고 이 능력에서만 처리한다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="cm"))
	float PushLedgeClimb = 150.f;
	/** 밀려 날아가는 방향 앞에 PushLedgeClimb 안의 턱이 있으면 그 위로 들어 올린다. */
	void ClimbPushLedge(ACharacter& Character);
	/**
	 * 포효로 밀려 날아가는 동안 플레이어 무적: 밀기가 끝나고 땅에 닿은 뒤 PushInvulnerableAfterLanding초까지(최대 PushInvulnerableMax초).
	 * 날아가다 파동·불기둥·화염지대에 맞지 않게. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="s"))
	float PushInvulnerableAfterLanding = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0.1, Units="s"))
	float PushInvulnerableMax = 3.f;
	/**
	 * 4페이즈(3회차 노심이 깨진 뒤): 쓰러지지 않고 서서 헐떡인다. 이 애니를 DefaultSlot에서 반복(재생 배속 ExhaustedPlayRate)하고
	 * 숨소리를 반복한다. 강한 공격이 노심에 맞으면 처형 컷 → 사망 몽타주로 쓰러지며 식고 정산. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<UAnimSequenceBase> ExhaustedAnim;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0.1, ClampMax=3))
	float ExhaustedPlayRate = 1.5f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload")
	TSoftObjectPtr<USoundBase> ExhaustedSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, ClampMax=2))
	float ExhaustedVolume = 0.6f;
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> PlayingMontage;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ExhaustedAudio;
	/** 4페이즈 헐떡임을 시작한다(아파함이 끝난 뒤). */
	void StartExhausted();
	bool bExhausted = false;
	/** 3회차 노심이 깨진 뒤 이 시간(초)이 지나야 처형을 받는다(헐떡임을 먼저 보여 준다). 그 전 타격은 튕긴다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="s"))
	float ExecutionReadyDelay = 1.6f;
	bool bExecutionOffered = false;

	// ---- 노심 타격(페이즈 넘기기) ----

	/**
	 * 노심을 강하게 친 것으로 인정하는 공격(이 어빌리티이거나 그 자식). 기본: 약공격 4타, 대쉬 찌르기, 차지 해방(풀차지만).
	 * 무기 스킬은 bWeaponSkillBreaksCore로 따로 켠다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	TArray<TSoftClassPtr<UGameplayAbility>> CoreBreakAbilities;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	bool bWeaponSkillBreaksCore = true;
	/** 차지 해방은 이 차지량(0~1) 이상이어야 인정(1 = 풀차지). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break", meta=(ClampMin=0, ClampMax=1))
	float CoreBreakChargeAlpha = 0.99f;
	/**
	 * 가슴 주위: 맞은 부위가 CoreBreakParts 중 하나이고, 맞은 지점이 가슴 뼈(CoreBone)에서 수평으로 CoreHitRadius(cm) 안이어야 인정.
	 * 높이는 보지 않는다(가슴 뼈는 땅에서 약 4m라 플레이어 키 높이의 타격도 받도록). 플레이어 키에서 가슴 둘레로 닿는 곳은 몸통 아래와 앞다리라
	 * 기본은 몸통·양 앞다리(머리·뒷다리·꼬리는 아님). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	FGameplayTagContainer CoreBreakParts;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break", meta=(ClampMin=10, Units="cm"))
	float CoreHitRadius = 560.f;
	/**
	 * 에너지 핵 체력(1~3회차, 회차마다 새로 채움). 노심 노출 중 핵(위 가슴 주위 판정)에 맞은 공격 중 강한 공격이 아닌 것은
	 * 무적이 아니었다면 들어갔을 피해만큼 이 체력을 깎고, 0이 되면 강한 공격과 똑같이 찌르기 컷(3회차는 처형)으로 넘어간다.
	 * 강하지 않은 공격은 약공격 1~3타와 점프 공격뿐이라(한 번에 약 35~45) 200이면 5~6번쯤. 기본은 세 회차 모두 200 하나로 둔다. 회차 수보다 짧으면 마지막 값을 쓴다. 0이면 이 방식을 끈다(강한 공격만). 바뀔 수 있는 값.
	 * 4페이즈(서서 헐떡이는 노심 → 처형)는 강한 공격으로만 받는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	TArray<float> CoreHealthByRound;
	/** 이번 회차 에너지 핵의 남은 체력과 최대 체력. 노심이 드러날 때 채운다. */
	float CoreHealth = 0.f;
	float CoreHealthMax = 0.f;
	/** 이번 회차 핵 최대 체력(CoreHealthByRound, 0이면 끔). */
	float GetCoreHealthForRound() const;
	/** 노심 노출 동안 락온 지점(에너지 핵)의 부위 태그. 락온 부위 보정이 이 부위로 맞춘다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	FGameplayTag CoreLockPart;
	/** 인정되지 않은 타격(약한 공격·핵이 아닌 곳)에 '튕겨 나감'을 보여 주는 큐(가드 불꽃·쇳소리)와 같은 공격에서 다시 보이기까지 간격(초). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break")
	FGameplayTag DeflectCue;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Core Break", meta=(ClampMin=0, Units="s"))
	float DeflectCueGap = 0.15f;
	float LastDeflectTime = -1.f;

	// ---- 화염지대(잔열 주변 약한 화상) ----

	/**
	 * 회차별 화염지대 반지름(cm). 이 안에 있으면 CookBurnInterval마다 CookBurnEffect를 건다.
	 * 1회차는 몸 주변, 2·3회차는 밀려 내려앉는 곳(약 30m 밀기, 벽이 가까우면 그 앞)에 맞춰 23m·38m: 2회차는 바깥에, 3회차는 안쪽에 내려앉는다.
	 * 2·3회차 반지름은 노심을 맞고 밀어내는 포효와 함께 넓어진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TArray<float> CookRadiusByRound;
	/** 화염지대 화상(기본 UknightGameplayEffect_CoreZoneBurn: 파동 화상보다 약하고 죽이지 않음). 세기는 이 효과의 블루프린트 하위 클래스에서 조정. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TSubclassOf<UGameplayEffect> CookBurnEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0.1, Units="s"))
	float CookBurnInterval = 0.5f;
	/**
	 * 화염지대 바닥 데칼 재질(M_Janyeol_CoreCrackZone: 잔열 지면 화염 패턴의 갈라진 땅을 원 반지름에 맞춘 것, 금 크기는 재질 CrackCell)과 밝기.
	 * 쓰러질 때는 재질의 Cooling·Progress로 식으며 굳는다. CookColor는 경계 불길 색. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TSoftObjectPtr<UMaterialInterface> CookMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	FLinearColor CookColor = FLinearColor(0.85f, 0.05f, 0.02f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0))
	float CookIntensity = 6.f;
	/**
	 * 갈라진 땅 위에 한 겹 더 씌우는 용암 데칼(M_Janyeol_CoreLavaFlow: 검게 굳은 판 사이로 틈이 빛나고 녹은 웅덩이가 천천히 흐름)과 그 불투명도·밝기. 불투명도 0이면 끈다.
	 * 갈라진 땅(SortOrder 0)과 불 뿜는 자리 예고(10) 사이(SortOrder 1)에 그린다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TSoftObjectPtr<UMaterialInterface> CookOverlayMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0, ClampMax=1))
	float CookOverlayOpacity = 0.9f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0))
	float CookOverlayIntensity = 3.f;
	/** 겹치는 용암 색(갈라진 땅에 섞이게 진한 진홍). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	FLinearColor CookOverlayColor = FLinearColor(0.45f, 0.02f, 0.01f);
	/** 화염지대 경계에 두르는 낮은 불길 줄(파동 불벽과 같은 재질, 틈 없음)의 높이(cm)·밝기. 0이면 끈다(지금은 끔: 경계는 용암 가장자리 빛만). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0, Units="cm"))
	float CookEdgeHeight = 0.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0))
	float CookEdgeIntensity = 6.f;
	/**
	 * 갈라진 땅을 진하게: 재질의 Scorch(탄 땅이 덮는 정도)·CharStrength(금 둘레 그을음)·BaseColor(탄 땅 색). 원래 패턴 기본값은 0.75·0.6.
	 * 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0, ClampMax=1))
	float CookCrackScorch = 0.95f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0, ClampMax=1))
	float CookCrackChar = 0.9f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	FLinearColor CookCrackBaseColor = FLinearColor(0.06f, 0.008f, 0.004f);
	/** 3회차 노심이 깨져 쓰러질 때 화염지대가 잔열 쪽으로 줄어들며 꺼지는 시간(초). 줄어드는 동안은 화상이 없다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone", meta=(ClampMin=0.05, Units="s"))
	float CookFadeTime = 1.5f;
	/** 잔열 발밑의 열기 일렁임(반복). 화염지대 동안 켠다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TSoftObjectPtr<UNiagaraSystem> CookHeatEffect;
	/** 화염지대가 넓어지는 순간(포효) 잔열 발밑에서 터지는 불길. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Zone")
	TSoftObjectPtr<UNiagaraSystem> CookIgniteEffect;

	// ---- 불 뿜는 자리(화염지대 안, 장판 예고 → 계속 불을 뿜음) ----

	/**
	 * 회차마다 새로 넓어진 띠(이전 반지름 ~ 새 반지름)에 놓는 불 뿜는 자리 수. 밀어내는 포효(날아가는 동안)·노심 노출 동안 VentFirstDelay초 뒤부터 VentSpawnInterval초마다
	 * 하나씩 차례로 장판 예고(바닥 원)가 뜨고, VentWarnTime 뒤부터 그 자리에서 불 분출 이펙트가 계속 쏟아지며 닿으면 피해·경직·밀림(VentHitDamage).
	 * 띠를 개수만큼 고르게 나눈 각 칸에 하나씩 흩뿌린다(한쪽으로 몰리지 않게, 나오는 순서는 섞음). 플레이어 발밑(VentPlayerClearance, 날아가는 중이면 내려앉을 자리)만 비우고,
	 * 다 뿌리도록 잔열로 오는 길목에 하나도 없으면 마지막 것을 길목에 놓는다(VentPathCount).
	 * 불길은 3회차가 끝날 때까지 남고, 3회차 노심이 깨져 쓰러지면 새 분출을 멈추고 예고 장판은 VentShrinkTime초에 걸쳐 줄어든다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TArray<int32> VentCountByRound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=50, Units="cm"))
	float VentRadius = 230.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1, Units="s"))
	float VentWarnTime = 1.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, Units="s"))
	float VentFirstDelay = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1, Units="s"))
	float VentSpawnInterval = 0.35f;
	/** 플레이어 발밑에는 놓지 않는다: 플레이어에서 이 거리(cm, 불 자리 반지름 제외) 안은 피한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, Units="cm"))
	float VentPlayerClearance = 300.f;
	/**
	 * 턱에 걸친 자리는 피한다: 가운데와 둘레 8곳(발판 반 너비 × 1.3)의 땅 높이로 평면을 맞추고, 평면에서 이 높이(cm)보다 벗어난 점이 있으면 버린다.
	 * 고르게 기울어진 땅은 통과(바위·발판을 그 기울기에 맞춰 깐다). 걸을 수 없을 만큼 가파른 곳도 버린다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=1, Units="cm"))
	float VentFlatTolerance = 25.f;
	/**
	 * 잔열로 오는 길목(잔열~플레이어 선에서 불 자리 반지름+1m 안)에 불 자리가 VentPathCount개보다 적으면, 회차의 마지막 것들을 길목
	 * (잔열에서 플레이어 쪽 방향 ± VentPathSpread도)에 놓아 곧장 달려오지 못하게 한다. 플레이어 발밑(VentPlayerClearance)은 그래도 비운다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0))
	int32 VentPathCount = 1;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, ClampMax=90, Units="deg"))
	float VentPathSpread = 10.f;
	/** 불 분출 이펙트(VentFireEffect)를 다시 띄우는 간격(초)과 하나가 켜져 있는 시간(초). 간격보다 길게 겹쳐 계속 쏟아져 보이게. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1, Units="s"))
	float VentEruptInterval = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1, Units="s"))
	float VentEruptLife = 1.2f;
	/**
	 * 불 뿜는 자리에 닿으면: VentHitDamage 피해 + 그로기 VentPoiseOnHit, 맞는 경직과 함께 바깥으로 살짝 밀리며(VentPushOut cm/s로 VentPushTime초) VentBurnEffect.
	 * 막으면 밀리지 않고 그로기만(파동 막기와 같은 WavePoiseOnGuard), 구르기(무적)는 피한다. 맞은 뒤 VentHitCooldown초는 다시 맞지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0))
	float VentHitDamage = 16.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0))
	float VentPoiseOnHit = 20.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, Units="cm/s"))
	float VentPushOut = 500.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.05, Units="s"))
	float VentPushTime = 0.2f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1, Units="s"))
	float VentHitCooldown = 1.5f;
	/**
	 * 바위판 발판: 바위 메시 대신 사각형 충돌 하나(플레이어만 막음)를 땅처럼 깔아 계단처럼 밟고 올라서게 한다.
	 * 잔열(폰)에 붙이면 엔진이 폰 위에 선 캐릭터를 튕겨 내므로(JumpOff) 따로 띄운 액터에 단다.
	 * VentStepHalfSize = 사각형 반 너비(cm, 불기둥 범위 VentRadius에 맞춤), VentStepHeight = 땅 위로 올라오는 높이(cm, 플레이어가 한 번에 오르는 높이 45cm보다 낮게). 바뀔 수 있는 값.
	 * 밀어내는 포효로 날아가는 동안(무적 동안)은 발판 충돌을 모두 꺼서 공중에서 발판 옆면에 걸려 멈추지 않게 한다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=10, Units="cm"))
	float VentStepHalfSize = 230.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=1, Units="cm"))
	float VentStepHeight = 20.f;
	/**
	 * 바위판 메시 크기·박힘: 가로 크기 = VentRadius × VentCrackScale(메시 반지름 약 1.15 단위라 1.25면 바깥 끝이 약 3.3m),
	 * 높이 배율 VentCrackHeightScale(cm/단위), 땅에 박는 깊이 VentCrackSink(cm). 판 윗면이 발판 높이(VentStepHeight) 근처가 되게 맞춘다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.1))
	float VentCrackScale = 1.25f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=1))
	float VentCrackHeightScale = 140.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, Units="cm"))
	float VentCrackSink = 40.f;
	float VentHitReadyTime = 0.f;
	FknightMonsterKnockback VentPush;
	/** 불기둥에 맞으면 더 거는 효과. 기본은 없음(맞는 피해·경직·밀림만). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSubclassOf<UGameplayEffect> VentBurnEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<UNiagaraSystem> VentWarnEffect;
	/**
	 * 불 뿜는 자리 바닥: 땅이 밀려 올라 깨진 바위판 메시(SM_Janyeol_VentCrack, 반지름 약 110cm)와 재질(M_Janyeol_VentCrack, Heat 0~1).
	 * 예고가 뜨면 VentRadius에 맞춰 깔고 예고 동안 Heat를 올려 판 아래·구멍부터 달아오르게, 불이 솟는 동안은 다 달아오른 채 남는다.
	 * 메시가 있으면 VentWarnEffect(땅 밑 불티)는 쓰지 않는다. 비우면 예전 이펙트로. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<UStaticMesh> VentCrackMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<UMaterialInterface> VentCrackMaterial;
	/** 계속 불을 뿜는 이펙트(반복, 켜 둔다). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<UNiagaraSystem> VentFireEffect;
	/**
	 * 불기둥·파동 불벽이 시야를 가리지 않게: 불이 솟거나 파동이 퍼지는 동안 매 프레임 플레이어 위치를 이 컬렉션의 PlayerLocation에 넣는다.
	 * 불 재질(M_Janyeol_FirePillarLoop, M_Janyeol_CoreFireWallBand)이 이 값을 읽어 카메라와 플레이어 사이에 있는 불을 흐리게 한다.
	 * 흐리는 정도·폭은 컬렉션의 ViewFadeOpacity(남길 진하기)·ViewFadeRadius(시선에서 이 거리 안을 흐림, cm)로 조정. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<UMaterialParameterCollection> VentViewFadeCollection;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<USoundBase> VentStartSound;
	/** 불이 솟을 때 분출 소리(VentStartSound) 크기. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, ClampMax=2))
	float VentStartVolume = 0.5f;
	/**
	 * 불기둥이 타는 동안 그 자리에서 반복하는 불소리. 불이 솟으면 켜고 쓰러질 때(VentShrinkTime) 서서히 줄여 끈다.
	 * 여러 개가 함께 타므로 하나당 크기 VentFireLoopVolume은 작게. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	TSoftObjectPtr<USoundBase> VentFireLoopSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0, ClampMax=2))
	float VentFireLoopVolume = 0.35f;
	/**
	 * 땅이 부서지는 소리: 파동이 나갈 때·포효할 때(잔열 자리), 불기둥 바위가 다 올라와 불이 솟을 때(그 자리) 기존 소리에 더해 낸다.
	 * 소리에 거리 감쇠가 없을 수 있어 GroundBreakAttenuation을 붙여 튼다. 크기 GroundBreakVolume. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Sound")
	TSoftObjectPtr<USoundBase> GroundBreakSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Sound")
	TSoftObjectPtr<USoundAttenuation> GroundBreakAttenuation;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Sound", meta=(ClampMin=0, ClampMax=2))
	float GroundBreakVolume = 0.8f;
	void PlayGroundBreak(const FVector& Location);
	/** 장판 예고 색. 붉은 용암 위에서도 보이게 밝은 주황. 예고 데칼은 용암·파동 데칼보다 위에 그린다(SortOrder). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents")
	FLinearColor VentWarnColor = FLinearColor(1.f, 0.55f, 0.08f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Fire Vents", meta=(ClampMin=0.05, Units="s"))
	float VentShrinkTime = 0.7f;

	// ---- 파동(잔열에서 퍼지는 불의 고리, 틈 랜덤) ----

	/**
	 * 회차별 파동 시작 간격(초, 가장 빠름)·최대 간격(초)과 처음 퍼지는 속도(cm/s). 간격은 회차 안에서 1초마다 WaveIntervalGrow초씩 늘어
	 * 최대 간격까지 점점 느려지고 ±WaveIntervalJitter 비율로 흔들지만, 어떤 경우에도 WaveMinGap보다 짧아지지 않는다
	 * (구르기 전체 0.8 + 후딜 0.4 = 1.2초에 0.2초를 더한 1.4초).
	 * 속도는 멀리 퍼질수록 줄어 WaveReach에서 처음의 WaveEndSpeedRatio배가 된다. 파동마다 속도 변화가 같아서 플레이어에게 닿는 간격도 나가는 간격과 같다.
	 * 틈은 파동마다 1~3개(WaveGapCountWeights 비율), 반각 WaveGapHalfAngle. 첫 틈은 잔열에서 본 플레이어 방향 ±WaveGapNearPlayerHalfAngle 안에
	 * 반드시 하나, 나머지는 랜덤(서로 70° 이상 떨어짐). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TArray<float> WaveIntervalByRound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TArray<float> WaveIntervalMaxByRound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TArray<float> WaveSpeedByRound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, Units="s"))
	float WaveIntervalGrow = 0.06f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=180))
	float WaveGapNearPlayerHalfAngle = 60.f;
	/**
	 * 핵에서 멀리 있을 때 첫 틈 자리: 가만히 서 있으면 맞도록 플레이어 자리(틈 반폭 + 몸 + WaveGapStandMargin cm)는 비키고,
	 * 파동이 닿기 전에 WaveGapReachSpeed(cm/s, 걷는 빠르기 어림) x WaveGapReachRatio만큼 둘레를 따라 걸어서 들어갈 수 있는 거리 안에 낸다.
	 * 최대는 WaveGapNearPlayerHalfAngle(도). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, Units="cm"))
	float WaveGapStandMargin = 60.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=50, Units="cm/s"))
	float WaveGapReachSpeed = 450.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.1, ClampMax=1))
	float WaveGapReachRatio = 0.6f;
	/**
	 * 플레이어가 에너지 핵에서 WaveNearCoreDistance(cm, 수평) 안에 있으면(노심을 치러 붙어 있음) 파동 간격을 WaveNearCoreIntervalScale배로
	 * 늦추고, 첫 틈을 플레이어 방향 ±WaveNearCoreGapAngle(도) 안에 내며 그 파동의 틈 너비를 WaveNearCoreGapScale배로 넓힌다.
	 * 가까이서 공격하다 바로 나온 파동에 막히지 않게. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, Units="cm"))
	float WaveNearCoreDistance = 600.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=1))
	float WaveNearCoreIntervalScale = 1.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=60))
	float WaveNearCoreGapAngle = 4.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=1, ClampMax=3))
	float WaveNearCoreGapScale = 1.6f;
	/** 플레이어가 에너지 핵 가까이 붙어 있는지(WaveNearCoreDistance). */
	bool IsPlayerNearCore() const;
	/** 노심이 맞으면 남은 파동은 그 자리에 멈춰 판정이 꺼지고 WaveFadeTime초에 걸쳐 낮아지며 사라진다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.05, Units="s"))
	float WaveFadeTime = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.2, Units="s"))
	float WaveMinGap = 1.4f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=0.9))
	float WaveIntervalJitter = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.1, ClampMax=1))
	float WaveEndSpeedRatio = 0.5f;
	/** 틈 1·2·3개가 나올 비율. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TArray<float> WaveGapCountWeights;
	/**
	 * 틈의 반폭(cm). 반지름이 커져도 틈 너비가 그대로가 되도록 각은 반지름마다 다시 구한다(멀리 갈수록 각이 작아진다).
	 * 잔열 가까이에서는 각이 WaveGapHalfAngle(°)를 넘지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=20, Units="cm"))
	float WaveGapHalfWidth = 180.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=3, ClampMax=60))
	float WaveGapHalfAngle = 13.f;
	/** 반지름 Radius에서 틈의 반각(°). */
	float GapHalfAngleAt(float Radius) const;
	/** 파동 띠 반폭(cm)과 퍼져 나가는 최대 반지름(cm). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=10, Units="cm"))
	float WaveHalfWidth = 70.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=500, Units="cm"))
	float WaveReach = 4000.f;
	/** 맞았을 때 피해·그로기, 막았을 때 그로기(막으면 화상이 없는 대신 맞을 때보다 그로기가 크다. 가드 감쇠 전 값). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveDamage = 8.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WavePoiseOnHit = 6.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WavePoiseOnGuard = 30.f;
	/** 맞으면 거는 화상(막거나 구르면 없음). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSubclassOf<UGameplayEffect> WaveBurnEffect;
	/** 파동 발밑 바닥 띠 데칼 재질(M_Janyeol_CoreWave: 바깥 끝이 또렷한 띠, 틈 최대 3개)과 색·밝기. 불벽이 지금 어디까지 왔는지 바닥에 표시한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftObjectPtr<UMaterialInterface> WaveMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	FLinearColor WaveColor = FLinearColor(1.f, 0.1f, 0.015f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveIntensity = 9.f;
	/**
	 * 파동 불벽: 세운 판(WaveWallMesh, 기본 SM_Janyeol_FireWallStrip = 세로로 24칸 나눈 100x100 판)을 원 둘레에 이어 붙인 고리(인스턴스)에 불벽 재질
	 * (M_Janyeol_CoreFireWallBand: 블렌더로 구운 옆으로 긴 불길 띠를 둘레에 끊김 없이 감고, 위쪽은 보호막처럼 안쪽으로 꺾음, 틈 최대 3개)을 씌운다. 조각마다 그 자리 바닥 높이에 세워 기울어진 땅에서도 묻히지 않는다.
	 * 화염지대 경계·불기둥도 같은 고리를 쓴다. 높이(cm)·밝기는 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftObjectPtr<UStaticMesh> WaveWallMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftObjectPtr<UMaterialInterface> WaveWallMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=10, Units="cm"))
	float WaveWallHeight = 640.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveWallIntensity = 10.f;
	/**
	 * 파동 불벽이 퍼질수록 낮아지다가 WaveReach에서 사라진다: 높이 = WaveWallHeight x (1 - 반지름/WaveReach)^WaveShrinkExponent.
	 * 클수록 빨리 낮아진다. 옅어지는 건 마지막 WaveFadeStart 비율 뒤부터. 판정 높이도 같이 낮아진다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.1, ClampMax=4))
	float WaveShrinkExponent = 0.7f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=1))
	float WaveFadeStart = 0.85f;
	/**
	 * 파동 불벽 위쪽이 진행 방향(바깥)으로 숙는 정도(불벽 높이 배수). 꼭대기가 바깥으로 WaveWallLean x 높이만큼 나가 밀려가는 불길처럼 보인다.
	 * 0이면 곧게 선다. 화염지대 테두리는 같은 재질이지만 안쪽으로 휜 모양 그대로다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=1))
	float WaveWallLean = 0.25f;
	/**
	 * 파동이 지나간 흔적: 불벽 뒤 바닥에 달아오른 그을림이 WaveTrailLength(cm)에 걸쳐 남았다가 식는다(파동 속도로 약 1초). 밝기 WaveTrailGlow.
	 * 틈 자리에는 남지 않는다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, Units="cm"))
	float WaveTrailLength = 1500.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveTrailGlow = 0.35f;
	/**
	 * 틈 길 표시: 파동 앞 바닥에 틈이 지나갈 길을 식은 어두운 줄로 WaveGapLaneLength(cm)까지 미리 보여 준다(멀수록 흐려짐). 진하기 WaveGapLaneOpacity.
	 * 0이면 끈다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, Units="cm"))
	float WaveGapLaneLength = 900.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=1))
	float WaveGapLaneOpacity = 0.6f;
	/** 반지름 Radius에서 파동 불벽 높이(cm)와 불투명도. */
	float WaveHeightAt(float Radius) const;
	float WaveOpacityAt(float Radius) const;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftObjectPtr<USoundBase> WaveSound;
	/** 파동이 나갈 때 땅 울림 소리 크기. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=2))
	float WaveSoundVolume = 1.f;
	/**
	 * 파동 전조: 파동이 나가기 WaveWarnTime초 전부터 노심 박동 소리(WaveWarnSound, 기본 S_Janyeol_Core_Heartbeat 0.585초, WaveWarnTime보다 길면 끝부분만)·약한 화면 흔들림(WaveWarnShake, 세기 WaveWarnShakeScale)·
	 * 노심 충전(CoreChargeIntensity)과 함께, 마지막 WaveWarnPulseTime초 동안 화염지대 용암 금이 잔열 발밑으로 달아오르며 빨려 든다(용암 재질 PulseRadius).
	 * 띠 시작 거리 = 화염지대 반지름 x WaveWarnPulseStartRatio(최소 WaveWarnRingRadius cm, 화염지대보다 멀지 않게), 띠 폭 = WaveWarnPulseWidth + 반지름 x WaveWarnPulseWidthPerRadius,
	 * 밝기 배수 WaveWarnPulseGain. 노심에는 모으기 불티(CoreGlowEffect)를 WaveWarnChargeScale배로 하나 더 띄운다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.1, Units="s"))
	float WaveWarnTime = 0.6f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftObjectPtr<USoundBase> WaveWarnSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=2))
	float WaveWarnVolume = 0.8f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=100, Units="cm"))
	float WaveWarnRingRadius = 900.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=20, Units="cm"))
	float WaveWarnPulseWidth = 250.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveWarnPulseWidthPerRadius = 0.1f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=1))
	float WaveWarnPulseStartRatio = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0.05, Units="s"))
	float WaveWarnPulseTime = 0.4f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveWarnPulseGain = 1.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0))
	float WaveWarnChargeScale = 2.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves")
	TSoftClassPtr<UCameraShakeBase> WaveWarnShake;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Waves", meta=(ClampMin=0, ClampMax=2))
	float WaveWarnShakeScale = 0.25f;

	// ---- 불 반구(밀어내기) ----

	/** 밀어낼 때 잔열 가운데에서 부풀어 오르는 불 반구(구 메시 + 반투명 불 재질, 땅 아래 반은 가려진다). */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Push")
	TSoftObjectPtr<UStaticMesh> DomeMesh;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Push")
	TSoftObjectPtr<UMaterialInterface> DomeMaterial;
	/** 반구가 다 부푼 반지름(cm)·부푸는 시간(초). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Push", meta=(ClampMin=100, Units="cm"))
	float DomeRadius = 2600.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Push", meta=(ClampMin=0.1, Units="s"))
	float DomeDuration = 0.9f;

	/** 고리 데칼 재질(M_Janyeol_CoreRing). 밀어내기 충격파와 불 뿜는 자리 장판 예고(차오르는 원)가 같은 재질을 쓴다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	TSoftObjectPtr<UMaterialInterface> RingMaterial;

	// ---- 노심 노출(J-4)·밀어내기 충격파(J-5) ----

	/**
	 * 에너지 핵 자리: 가슴 뼈(CoreBone)에서 배 쪽으로 CoreDrop(cm) 내려간 곳. 패턴이 시작되면 그 자리에 지점 컴포넌트(CorePoint)를 붙이고
	 * 락온·노심 판정 거리·노심 빛·불티·숨소리가 그 지점을 쓴다(가슴 뼈 로컬 +Z가 서 있을 때 땅 쪽이라 +Z로 내린다). 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	FName CoreBone = TEXT("chest");
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(Units="cm"))
	float CoreDrop = 120.f;
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> CorePoint;
	/** 에너지 핵 월드 위치(지점 컴포넌트가 없으면 가슴 뼈). */
	FVector GetCoreLocation() const;
	/** 에너지 핵에 붙일 부모(지점 컴포넌트, 없으면 메시 + 가슴 뼈). */
	USceneComponent* GetCoreAttachParent(FName& OutSocket) const;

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

	/**
	 * 노심 충전(파동 전조): 평소엔 CoreLightIntensity의 35%로 은은하다가, 파동 전조(WaveWarnTime) 동안 CoreChargeIntensity배까지
	 * 점점 세지며 CoreChargeColor(하얗게 달아오름)로 바뀌고, 파동이 나가면 CoreFlashTime초에 걸쳐 사그라든다. 노심 박동 = 파동 신호. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.35))
	float CoreChargeIntensity = 2.5f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation")
	FLinearColor CoreChargeColor = FLinearColor(1.f, 0.88f, 0.7f);
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload|Presentation", meta=(ClampMin=0.05, Units="s"))
	float CoreFlashTime = 0.4f;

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
	float ShockwaveHalfWidth = 240.f;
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


	// ---- 실행 중 상태 ----

	/** 불 뿜는 자리 하나: 예고가 뜨는 시각, 불이 켜지는 시각(PatternTime 기준), 예고 데칼·불 이펙트. */
	struct FFireVent
	{
		FVector Location = FVector::ZeroVector;
		/** 그 자리 땅에 맞춘 평면의 위쪽 방향(바위·발판을 이 기울기로 깐다). */
		FVector Normal = FVector::UpVector;
		float ShowTime = 0.f;
		float FireTime = 0.f;
		bool bShown = false;
		bool bFiring = false;
		/** 줄어들며 꺼지는 중이면 지난 시간(초). 음수면 아님. */
		float ShrinkTime = -1.f;
		TWeakObjectPtr<UDecalComponent> Decal;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		TWeakObjectPtr<UNiagaraComponent> Warning;
		/** 바닥이 깨져 들린 바위판(VentCrackMesh)과 그 재질(Heat). */
		TWeakObjectPtr<UStaticMeshComponent> Crack;
		TWeakObjectPtr<UMaterialInstanceDynamic> CrackMaterial;
		float CrackYaw = 0.f;
		/** 밟고 올라서는 사각형 충돌(VentStepHalfSize·VentStepHeight)을 단 액터. */
		TWeakObjectPtr<AActor> Step;
		/** 타는 동안의 반복 불소리(VentFireLoopSound). */
		TWeakObjectPtr<UAudioComponent> FireLoop;
		/** 지금까지 띄운 분출 수(처음 몇 번은 작게 시작해 솟아오르듯 커진다). */
		int32 EruptCount = 0;
		float NextEruptTime = 0.f;
	};
	TArray<FFireVent> Vents;
	/** 이번 회차에 차례로 놓을 띠·남은 수·다음 시각(PatternTime). */
	float VentBandInner = 0.f;
	float VentBandOuter = 0.f;
	int32 VentsToPlace = 0;
	/** 이번 회차에 아직 길목에 놓을 불 자리 수. */
	/** 이번 회차에 흩뿌릴 칸 방향(도, 섞인 순서). 하나 놓을 때마다 앞에서 꺼낸다. */
	TArray<float> VentSectorYaws;
	float VentSectorWidth = 360.f;
	float NextVentTime = 0.f;
	bool TryPlaceVent();
	/** ForRound회차의 화염지대 반지름으로 넓히고 새로 넓어진 띠에 불 뿜는 자리를 놓기 시작한다. */
	void GrowForRound(int32 ForRound);
	/** 다음 회차 화염지대를 밀어내는 포효 때 이미 넓혔는지(StartRound가 다시 넓히지 않게). */
	bool bNextRoundGrown = false;
	/** 포효와 함께 넓어지는 중이면 지난 시간(초)과 시작 반지름. 음수면 아님(평소처럼 천천히 따라감). */
	float CookGrowAge = -1.f;
	float CookGrowFrom = 0.f;

	/** 퍼지는 파동 하나. */
	struct FFireWave
	{
		float Radius = 0.f;
		/** 처음 속도(cm/s). 퍼질수록 WaveEndSpeedRatio까지 줄어든다. */
		float Speed = 1250.f;
		TArray<float> GapYaws;
		TSet<TWeakObjectPtr<APawn>> Contacts;
		TMap<TWeakObjectPtr<APawn>, float> PreviousDistances;
		TWeakObjectPtr<UDecalComponent> Decal;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Wall;
		TWeakObjectPtr<UMaterialInstanceDynamic> WallMaterial;
		/** 사라지는 중이면 지난 시간(초). 음수면 아님. */
		float FadeTime = -1.f;
		/** 이 파동 틈 너비 배율(플레이어가 핵 가까이 있을 때 넓힌다). */
		float GapScale = 1.f;
	};
	TArray<FFireWave> FireWaves;
	float NextWaveTime = 0.f;
	/** 파동 전조가 시작된 뒤 지난 시간(초). 음수면 전조 없음. */
	float WaveWarnAge = -1.f;
	/** 파동이 나간 뒤 노심 번쩍임이 사그라드는 시간(초). 음수면 없음. */
	float CoreFlashAge = -1.f;
	/** 전조 동안 노심에 더 띄운 모으기 불티. */
	TWeakObjectPtr<UNiagaraComponent> WaveWarnCharge;
	/** 파동 전조 시작(소리·흔들림·불티)과 끝(불티·용암 띠 끔). */
	void StartWaveWarning();
	void StopWaveWarning();
	/** 노심 불빛(충전·번쩍임)과 용암 띠를 갱신한다. */
	void TickWaveWarning(float Delta);

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> CookDecal;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CookMaterialInstance;
	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> CookOverlayDecal;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CookOverlayMaterialInstance;
	/** 화염지대 경계 불길 줄(원기둥 + 불벽 재질). */
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> CookEdge;
	float CookEdgeRadiusShown = -1.f;
	float CookEdgeHeightShown = -1.f;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CookEdgeMaterialInstance;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> CookHeat;
	float CookRadius = 0.f;
	float CookRadiusShown = 0.f;
	float CookBurnAge = 0.f;
	float CookTime = 0.f;
	/** 화염지대가 줄어들며 꺼지는 중인지와 지난 시간(초)·시작 반지름. */
	bool bCookFading = false;
	float CookFadeAge = 0.f;
	float CookFadeFrom = 0.f;
	/** 패턴이 시작된 뒤 지난 시간(초). 불 뿜는 자리처럼 회차를 넘어 남는 것의 시각. */
	float PatternTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Dome;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DomeMaterialInstance;
	/** 반구가 부푼 시간(초). 음수면 없음. */
	float DomeTime = -1.f;

	/** 에너지 핵이 드러나 있다는 태그(State.Monster.CoreExposed)를 보스에 붙여 두었는지. */
	bool bCoreTagApplied = false;
	void SetCoreExposedTag(bool bExposed);

	/** 노심 타격을 받아 찌르기 컷·처형을 요청해 둔 상태(파동을 멈춘다). */
	bool bCoreBreakPending = false;
	FDelegateHandle BlockedHitHandle;

	void SetStage(EknightCoreOverloadStage NewStage);
	void StartRound();
	void Step();
	bool CanContinue() const;
	/** 포효(오버클록 시작)하며 밀어낸다. 끝나면 파동 단계로. */
	void BeginRoar();
	/** 포효 몽타주·소리, 바닥 충격파, 불 반구, 플레이어를 밀고 살짝 띄운다. */
	void LaunchPush(APawn* Player);
	/** 노심이 맞은 순간: 가슴 불티와 비명. */
	void PlayCoreHurt();

	/** 화염지대: 반경을 회차 값으로 올리고(bIgnite면 불길 터짐), 매 프레임 바닥 빛·화상. */
	void SetCookRadius(float Radius, bool bIgnite);
	void TickCookedGround(float Delta);
	void ClearCookedGround(bool bDestroy);
	/** 화염지대를 잔열 쪽으로 천천히 줄이며 끈다(CookFadeTime). */
	void FadeOutCookedGround();

	/** 불 뿜는 자리: 새로 넓어진 띠(PreviousRadius~Radius)에 이번 회차 동안 차례로 놓을 수를 정한다. 예고 → 불기둥, 닿으면 화상. */
	void PlaceVents(float PreviousRadius, float Radius, int32 Count);
	void TickVents(float Delta);
	void ClearVents();
	/** 불기둥·장판 예고를 천천히 줄이며 끈다(VentShrinkTime). */
	void FadeOutVents();

	/** 파동: 랜덤 틈으로 내보내고, 퍼뜨리며 판정·이펙트를 옮긴다. */
	void TickWaves(float Delta);
	void LaunchWave();
	/** 시야 투명 재질용으로 플레이어 위치를 컬렉션(VentViewFadeCollection)에 넣는다. */
	void UpdateViewFadePlayerLocation() const;
	void ClearWaves();
	/** 남은 파동을 멈추고 낮아지며 사라지게 한다(WaveFadeTime). */
	void FadeOutWaves();

	/** 불 반구 밀어내기. */
	void StartDome();
	void TickDome(float Delta);

	TWeakObjectPtr<AknightMonsterCharacterBase> Boss;
	FknightMonsterKnockback Push;
	FTimerHandle Clock;
	double LastTick = 0.;
	float StageTime = 0.f;
	float ApproachYaw = 0.f;
	FVector JumpStart;
	bool bJumping = false;
	/** 패턴 내내 잔열이 바라보는 방향(플레이어를 따라 돌지 않는다). */
	float LockedYaw = 0.f;
	/** 찌른 뒤 아파하는 동안 밀어낼 플레이어와, 밀기를 시작했는지. */
	TWeakObjectPtr<APawn> PushTarget;
	bool bPushLaunched = false;
	/** 밀려 날아가는 동안 무적을 건 플레이어 ASC와 지난 시간·착지 뒤 시간(초). */
	TWeakObjectPtr<UAbilitySystemComponent> PushInvulnerableASC;
	float PushInvulnerableAge = 0.f;
	float PushLandedAge = 0.f;
	void StartPushInvulnerable(APawn& Player);
	/** 밀어내기를 1/60초 조각으로 나눠 진행한다(프레임이 떨어져 한 틱이 길어도 한 번에 크게 옮기다 걸리지 않게). */
	void TickPushSubstepped(float Delta);
	/**
	 * 밀기가 끝났는데 플레이어가 잔열에서 PushMinDistance(cm) 안이면 모자란 만큼 PushCorrectTime초 동안 한 번 더 민다(무적 유지).
	 * 프레임이 크게 떨어져 덜 밀려도 바로 노심을 칠 수 없게. 더 밀었으면 true. 바뀔 수 있는 값.
	 */
	bool CorrectPushDistance();
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0, Units="cm"))
	float PushMinDistance = 2900.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|Core Overload", meta=(ClampMin=0.05, Units="s"))
	float PushCorrectTime = 0.3f;
	bool bPushCorrected = false;
	void TickPushInvulnerable(float Delta);
	void StopPushInvulnerable();
	/** 불기둥 발판 충돌을 켜고 끈다(밀려 날아가는 무적 동안 끔). 끈 동안 새로 깔리는 발판도 꺼진 채로 깐다. */
	void SetVentStepsBlocking(bool bBlock);
	bool bVentStepsOff = false;

	/**
	 * 순간이동 추적(원인 확인용 로그): 패턴 중 플레이어가 한 번(약 1/60초)에 PlayerJumpLogDistance(cm) 넘게 옮겨지면
	 * 그때의 단계·거리·플레이어 몽타주·켜진 능력을 경고 로그로 남긴다. 밀어내기는 한 번에 이보다 훨씬 적게 움직인다.
	 */
	void TrackPlayerJump();
	static constexpr float PlayerJumpLogDistance = 600.f;
	FVector LastPlayerLocation = FVector::ZeroVector;
	bool bHasLastPlayerLocation = false;
};
