// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "GenericTeamAgentInterface.h"
#include "Interfaces/CombatInterface.h"
#include "AbilitySystem/knightAbilitySet.h"
#include "GameplayEffectTypes.h"
#include "Logging/LogMacros.h"
#include "knightCharacter.generated.h"

class UNiagaraSystem;
class USoundBase;
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
class UknightAbilitySystemComponent;
class UknightAbilityTagRelationshipMapping;
class UknightAttributeSet;
class UknightCoreAttributeSet;
class UknightInputBufferComponent;
class UknightHitReactionComponent;
class UknightHitStopComponent;
class UknightGroggyFeedbackComponent;
class UknightFinalUltimateCameraComponent;
class UknightFinalUltimateExecutionComponent;
class UknightInputConfig;
class UknightMeleeTraceComponent;
class UknightMovementComponent;
class UknightTargetLockComponent;
class UMotionWarpingComponent;
class UknightDamageVisualComponent;
class UknightPartsComponent;
class UknightPartHealthComponent;
class UknightThrusterComponent;
class UknightWeaponWaterComponent;
class UknightStatusFeedbackComponent;
class UknightAttackSlopeComponent;
class UknightBoundaryHoloComponent;
class UGameplayEffect;
struct FGameplayEffectSpec;
struct FGameplayEventData;
struct FInputActionValue;

class AknightCharacter;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FknightCharacterDeathEvent, AknightCharacter*, DeadCharacter);

/**
 * 플레이어의 나이트 메카.
 *
 * AbilitySystemComponent를 직접 가진다(싱글 게임이라 PlayerState를 거치지 않음). Core·메카 속성 세트가 붙는다.
 * 어빌리티는 빙의할 때 DefaultAbilitySets에서 받고, 이후 파츠와 무기가 더 추가한다.
 * 입력은 InputConfig를 통해 태그로 연결한다. InputConfig가 없으면 템플릿의 직접 입력 액션이 그대로 동작해서,
 * 기존 템플릿 맵도 전환 기간 동안 플레이할 수 있다.
 */
UCLASS(abstract)
class KNIGHT_API AknightCharacter : public ACharacter, public IAbilitySystemInterface, public ICombatInterface, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

	/** 캐릭터 뒤에 카메라를 두는 카메라 붐 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;

	/** 따라오는 카메라 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightInputBufferComponent> InputBuffer;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightMeleeTraceComponent> MeleeTrace;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightHitStopComponent> HitStop;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightHitReactionComponent> HitReaction;

	/** 내가 상대의 그로기를 일으키면 큰 히트스탑·이펙트(GCN_Hit_Groggy). 값은 이 컴포넌트에서 조절. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightGroggyFeedbackComponent> GroggyFeedback;

	/** 보스 최후 궁극기 동안 카메라(발동 컷, 단계별 구도). 값은 이 컴포넌트에서 조절. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightFinalUltimateCameraComponent> FinalUltimateCamera;

	/** 보스 최후 궁극기 처형·잔열 노심 찌르기 상호작용과 컷 연출. 값은 이 컴포넌트에서 조절. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightFinalUltimateExecutionComponent> FinalUltimateExecution;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightTargetLockComponent> TargetLock;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMotionWarpingComponent> MotionWarping;

	/** 메카 파츠와 무기: 메시와, 파츠가 주는 스탯·어빌리티. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightPartsComponent> Parts;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightDamageVisualComponent> DamageVisual;

	/** 부위 체력: 맞은 부위 판정, 부위 피해 분배, 파괴·복구, 최대 체력 = 부위 최대 체력의 합. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightPartHealthComponent> PartHealth;

	/** 부스터 노즐(등·팔꿈치·발) 목록과 분사. 행동(구르기 등)이 노즐 이름으로 뿜는다. 노즐 위치는 여기서 조절. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightThrusterComponent> Thrusters;

	/** 무기가 물에 닿으면 물보라와 물결을 낸다(연출 전용). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightWeaponWaterComponent> WeaponWater;

	/** 상태이상(화상 등)에 걸리면 몸 색·테두리와 화면 가장자리 색으로 알린다(연출 전용). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightStatusFeedbackComponent> StatusFeedback;

	/** 경사·턱에서 내려찍는 공격의 칼끝이 땅을 파고들지 않게, 공격하는 동안 몸을 앞뒤로 기울인다(연출 전용). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightAttackSlopeComponent> AttackSlope;

	/** 투명 벽(BlockingVolume)에 막히면 닿은 자리에 홀로그램 격자를 띄운다(연출 전용). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UknightBoundaryHoloComponent> BoundaryHolo;

	UPROPERTY()
	TObjectPtr<UknightCoreAttributeSet> CoreAttributeSet;

	UPROPERTY()
	TObjectPtr<UknightAttributeSet> MechAttributeSet;

protected:

	/** 태그 기반 입력. 지정하면 아래 템플릿 입력 액션 대신 쓰인다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Input")
	TObjectPtr<const UknightInputConfig> InputConfig;

	/** 처음 빙의할 때 한 번 부여한다. */
	UPROPERTY(EditDefaultsOnly, Category="Knight|Abilities")
	TArray<TObjectPtr<const UknightAbilitySet>> DefaultAbilitySets;

	UPROPERTY(EditDefaultsOnly, Category="Knight|Abilities")
	TObjectPtr<UknightAbilityTagRelationshipMapping> TagRelationshipMapping;

	/**
	 * 퍼펙트 가드 1번에 차는 수리 키트 게이지(메카 속성 RepairKitGauge, 100이면 키트 +1).
	 * 기본 20 = 퍼펙트 가드 5번에 키트 1개. 키트가 최대 개수(MaxRepairKitCount)면 차지 않는다. 바뀔 수 있는 값.
	 * 충전 보조 소켓 1개마다 필요한 퍼펙트 가드 수가 1번 줄어든다(5번 → 4번, 한 번에 25). 최소 1번.
	 * 그래서 실제 한 번 충전량은 100 ÷ 필요 횟수(올림한 100 ÷ 이 값에서 소켓 수를 뺀 것)로 맞춘다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit", meta=(ClampMin=0))
	float RepairKitGaugePerPerfectGuard = 20.f;

	/**
	 * 수리 키트를 얻었을 때(퍼펙트 가드 게이지가 차거나 어려움 최후 궁극기 진입) 기체 몸에 띄우는 짧은 이펙트와 소리.
	 * 이펙트 기본 NS_Knight_RepairKitGain(발밑 금빛 고리·가슴 빛·위로 오르는 금빛 알갱이, 약 1초). 한손 차지 오라(청록)와 겹치지 않게 금빛으로 따로 만들었다.
	 * 크기, 높이(cm, 발밑 기준), 켜 두는 시간(초, 지나면 끄고 남은 입자는 저절로 사라짐).
	 * 소리 기본 SFX_Knight_RepairKit_Gain(키트 획득 전용 소리, 이 소리 하나만 남), 기체에 붙여 재생. 크기는 RepairKitGainVolume.
	 * 화면 가운데를 안 보고 있어도 키트를 받은 것을 알 수 있게. HUD 쪽 연출(아이콘 반짝·+1)은 UknightHUDRepairKit. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit")
	TSoftObjectPtr<UNiagaraSystem> RepairKitGainEffect;
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit")
	TSoftObjectPtr<USoundBase> RepairKitGainSound;
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit", meta=(ClampMin=0, ClampMax=2))
	float RepairKitGainVolume = 0.7f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit", meta=(ClampMin=0.01))
	float RepairKitGainEffectScale = 1.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit", meta=(Units="cm"))
	float RepairKitGainEffectHeight = 0.f;
	UPROPERTY(EditDefaultsOnly, Category="Knight|RepairKit", meta=(ClampMin=0.1, Units="s"))
	float RepairKitGainEffectTime = 1.2f;

	/** This socket bonus is a removable GE; kit count is never replenished by a loadout refresh. */
	UPROPERTY(Transient) TObjectPtr<UGameplayEffect> SocketRepairCapacityEffect;
	FActiveGameplayEffectHandle SocketRepairCapacityHandle;
	int32 AppliedSocketRepairBonus = INDEX_NONE;
	UFUNCTION() void HandleSocketProgressionChanged();

	/** 비율 소켓(적재 한도·스테미너 회복·최대 그로기) 효과. 끼운 값이 바뀔 때만 다시 건다. */
	UPROPERTY(Transient) TObjectPtr<UGameplayEffect> SocketStatEffect;
	FActiveGameplayEffectHandle SocketStatHandle;
	float AppliedSocketLoadBonus = -1.f;
	float AppliedSocketStaminaBonus = -1.f;
	float AppliedSocketPoiseBonus = -1.f;

	/** 완전 출력 소켓: 현재 체력이 최대일 때만 공격력 x(1 + 값). 체력이 바뀔 때마다 켜고 끈다. */
	UPROPERTY(Transient) TObjectPtr<UGameplayEffect> SocketFullHealthAttackEffect;
	FActiveGameplayEffectHandle SocketFullHealthAttackHandle;
	float SocketFullHealthAttackBonus = 0.f;
	float AppliedFullHealthAttackBonus = 0.f;
	void RefreshSocketStatEffects(const class UknightProgressionSubsystem* Progression);
	void UpdateFullHealthAttackBonus();
	void HandleHealthChangedForSocket(const FOnAttributeChangeData& Data);

	/**
	 * 기본 메카 스탯 중 속성 세트 기본값과 다른 것. 파츠를 입히기 전에 기본값(Base)으로 넣는다.
	 * 그로기 자연 회복: 안 맞은 지 ASC의 PoiseRecoveryDelay(BP_Knight 3초)가 지나면 초당 이만큼 오른다. 바뀔 수 있는 값.
	 * (속성 세트 기본값은 0이고 몬스터도 같은 세트를 써서, 플레이어만 여기서 넣는다.)
	 * 10 → 5, 대기 2 → 3초: 회복이 빨라 가드·피격으로 쌓인 그로기가 금방 비어 기절이 거의 안 났다.
	 * 5 → 2: 체력 150 판에서도 7분 동안 기절 0번(맞는 간격이 평균 14초라 그 사이 다 찼다). 100이 차는 데 50초.
	 * 2 → 1: main 병합 뒤 기본 메카 판에서도 기절 0번. 100이 차는 데 100초.
	 * 1 → 2: 잔열 공격 그로기를 묶음별로 올려서(약 15·중 25·강 35) 판 내내 쌓이지 않게. 130이 차는 데 65초.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|BaseStats", meta=(ClampMin=0))
	float BasePoiseRecoveryRate = 2.f;

	/**
	 * 기본 가드 효율. 0.8이면 막을 때 피해 0.36배·그로기 0.6배(1.0이면 0.2배·0.5배).
	 * 막으면 사실상 피해가 없던 것을 낮췄다. 파츠로 올릴 여지를 둔다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|BaseStats", meta=(ClampMin=0))
	float BaseGuardEfficiency = 0.8f;

	/**
	 * 치명타 피해 배율 1.25 → 1.5. 치명타 확률은 파츠(머리)가 준다. 바뀔 수 있는 값.
	 * (속성 세트 기본값 1.25는 몬스터도 같이 쓰므로 그대로 두고, 플레이어만 여기서 넣는다.)
	 */
	UPROPERTY(EditDefaultsOnly, Category="Knight|BaseStats", meta=(ClampMin=1))
	float BaseCriticalDamageMultiplier = 1.5f;

	/** 템플릿 입력. InputConfig가 비어 있을 때만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* JumpAction;

	/** 템플릿 입력. InputConfig가 비어 있을 때만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MoveAction;

	/** 템플릿 입력. InputConfig가 비어 있을 때만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* LookAction;

	/** 템플릿 입력. InputConfig가 비어 있을 때만 쓴다. */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MouseLookAction;

public:
	const UknightInputConfig* GetKnightInputConfig() const { return InputConfig; }

	AknightCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	//~ ICombatInterface
	virtual bool CanReceiveHit(const AActor* Attacker) const override;
	virtual bool IsDead() const override;
	/** 맞은 위치 → 나이트 부위 태그(Knight.Part.*). 부위 체력 컴포넌트가 판정한다. */
	virtual FGameplayTag ResolveHitPart(const FHitResult& Hit) const override;
	/** 파괴된 부위 재피격 크리티컬과 머리 파괴 피해 증가. 부위 체력 컴포넌트가 계산한다. */
	virtual float GetPartDamageMultiplier(const FGameplayTag& PartTag) const override;

	//~ IGenericTeamAgentInterface
	virtual FGenericTeamId GetGenericTeamId() const override;

	UknightAbilitySystemComponent* GetKnightAbilitySystemComponent() const { return AbilitySystemComponent; }
	UknightInputBufferComponent* GetInputBuffer() const { return InputBuffer; }
	UknightTargetLockComponent* GetTargetLock() const { return TargetLock; }
	UknightPartHealthComponent* GetPartHealth() const { return PartHealth; }
	UknightMovementComponent* GetKnightMovementComponent() const;
	/** Recompute the equipped socket capacity without restoring spent repair kits. */
	void RefreshSocketEffects();

	/** Health가 0이 되면 한 번 발생한다. State.Dead가 붙고 Event.Death가 보내진 뒤다. */
	UPROPERTY(BlueprintAssignable, Category="Knight|Health")
	FknightCharacterDeathEvent OnDeathStarted;

protected:

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;

	/** 입력 액션 연결을 초기화한다 */
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	/** 이동 입력 */
	void Move(const FInputActionValue& Value);

	/** 시점 입력 */
	void Look(const FInputActionValue& Value);

	/** 마우스 시점: Look과 같지만 마우스 감도 설정을 쓴다. */
	void LookMouse(const FInputActionValue& Value);

	void ApplyLookInput(FVector2D LookAxisVector, bool bFromMouse);

	void MoveVertical(const FInputActionValue& Value);

	void Input_AbilityInputTagPressed(FGameplayTag InputTag);
	void Input_AbilityInputTagReleased(FGameplayTag InputTag);
	friend class AknightPlayerController;
	void PulseKeyboardLightAttack();
	void SetKeyboardChargeInput(bool bHeld, bool bCancel = false);
	bool bKeyboardChargeInputHeld = false;
	bool bMappedChargeInputHeld = false;

	void Input_LockOn();
	void Input_LockOnSwitchLeft();
	void Input_LockOnSwitchRight();

	/**
	 * 달리기 입력(InputTag.Run, 기본 LeftShift). 누르고 있는 동안만 달린다.
	 * (달리기와 퀵스텝 키 분리: Shift 달리기, Ctrl 퀵스텝, Space는 점프 예정.
	 *  전에는 Shift를 누르고 있으면 달리고 두 번 탭하면 퀵스텝이었다. 달리기 토글 설정은 뺌)
	 */
	void Input_RunPressed();
	void Input_RunReleased();

	/** 달리기를 켜고 끈다: 무브먼트 속도 + State.Sprinting(켜져 있는 동안 공격 키가 1타 대신 달리기 공격). */
	void SetRunning(bool bRun);

	void InitializeAbilitySystem();

	/** Poise 붕괴와 일반 피격은 UknightHitReactionComponent가 반응 이벤트로 바꾼다. */
	void HandleOutOfHealth(AActor* DamageInstigator, AActor* DamageCauser, const FGameplayEffectSpec* DamageEffectSpec,
		float DamageMagnitude, float OldValue, float NewValue);

	/** 퍼펙트 가드 성공(Event.ParrySucceeded): 키트가 최대보다 적으면 수리 키트 게이지를 채우고, 꽉 차면 키트 +1. */
	void HandlePerfectGuard(const FGameplayEventData* Payload);

public:

	/** Baseline used by HandlePerfectGuard before equipped socket reductions. Zero when charging is disabled. */
	int32 GetBaseRepairKitGuardsPerKit() const;

	/** 수리 키트를 얻은 순간 기체 몸에 이펙트를 띄운다(RepairKitGainEffect). 키트를 주는 쪽(퍼펙트 가드 게이지, 레이드 최후 궁극기 지급)에서 부른다. */
	void PlayRepairKitGainEffect(bool bKitGranted = true);
	FSimpleMulticastDelegate OnRepairKitGained;

	/**
	 * 몬스터 오라(흑관 분노 가루)의 오염 게이지. 오라를 가진 몬스터가 판정 주기마다 넣고, HUD(UknightHUDAuraContamination)가 읽는다.
	 * Ratio 0..1은 가득 차야 피해가 시작되는 게이지, bInside는 이번 판정에 오라 안, bDamaging은 가득 차서 피해가 들어가는 중.
	 */
	void SetAuraContamination(float Ratio, bool bInside, bool bDamaging);
	float GetAuraContamination() const { return AuraContamination; }
	bool IsInsideContaminatingAura() const { return bInsideContaminatingAura; }
	bool IsAuraContaminationDamaging() const { return bAuraContaminationDamaging; }

	/** 조작이나 UI에서 오는 이동 입력을 처리한다 */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	/** 조작이나 UI에서 오는 시점 입력을 처리한다 */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLook(float Yaw, float Pitch);

	/** 조작이나 UI에서 오는 점프 누름을 처리한다 */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	/** 조작이나 UI에서 오는 점프 뗌을 처리한다 */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();

public:

	/** CameraBoom 하위 오브젝트를 돌려준다 **/
	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	/** FollowCamera 하위 오브젝트를 돌려준다 **/
	FORCEINLINE class UCameraComponent* GetFollowCamera() const { return FollowCamera; }

private:
	UPROPERTY()
	FknightAbilitySet_GrantedHandles DefaultAbilityHandles;

	bool bAbilitySystemInitialized = false;
	bool bIsDying = false;

	float AuraContamination = 0.f;
	bool bInsideContaminatingAura = false;
	bool bAuraContaminationDamaging = false;
};
