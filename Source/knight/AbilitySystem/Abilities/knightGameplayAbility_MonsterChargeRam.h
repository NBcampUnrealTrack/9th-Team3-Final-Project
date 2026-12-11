#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"
#include "knightGameplayAbility_MonsterChargeRam.generated.h"

class UAbilityTask_ApplyRootMotionConstantForce;
class UAbilityTask_WaitDelay;
class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * 뿔을 겨누고 발을 구른 뒤 곧게 돌진하는 공격(황소 돌진).
 *
 * 몽타주 구간: 발 구르기(Paw, 반복) → 돌진(Dash, 반복, 판정 노티파이) → 부딪힘(Impact) 또는 급정거(Brake).
 * 1. 발 구르기: PawSeconds 동안 타깃 쪽으로 몸을 돌리며 고개를 숙여 뿔을 겨눈다(돌진 방향 예고).
 * 2. 돌진: 시작할 때 방향을 한 번 정하고 꺾지 않는다. 타깃 거리 + OvershootDistance만큼 DashSpeed로 달린다(달리기 애니를 빠르게 재생).
 * 3. 돌진 중 판정에 닿으면 바로 Impact(들이받아 올리기), 끝까지 못 맞히면 지나쳐서 Brake(급정거)로 멈춘다.
 * 판정, 가드, 패링은 부모(근접 공격)와 같다.
 *
 * 피해야 할 돌진임을 알리는 연출: 판정이 켜지는 돌진 시작 순간 뿔(HornSockets)이 붉게 번쩍였다가 HornFlashTime 동안 꺼지고,
 * 돌진하는 동안 몸에 바람막(DashShell, DashEffect)이 붙는다. 튜토리얼 분노 첫 공격이면 맞기 RollLessonLead초 전에 구르기 안내를 띄운다.
 */
UCLASS()
class KNIGHT_API UknightGameplayAbility_MonsterChargeRam : public UknightGameplayAbility_MonsterMeleeAttack
{
	GENERATED_BODY()

public:
	virtual bool PredictGuardContact(const ACharacter& Defender) const override;
	virtual float GetRollLessonDuration() const override { return bRollLesson ? RollLessonLead : -1.f; }
	/** 돌진을 시작할 때 잰 거리로 예측한 부딪힘까지 남은 시간. 가까이서 돌진하면 RollLessonLead보다 짧다. */
	virtual float GetRollLessonSecondsToImpact() const override;
	/** 발 구르기를 마치고 달리는 중인가(부딪힘·급정거 전까지). */
	bool IsDashing() const { return bDashing; }
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName DashSection = TEXT("Dash");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName ImpactSection = TEXT("Impact");

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge")
	FName BrakeSection = TEXT("Brake");

	/** 발 구르기(겨누기) 시간. 몽타주 첫 구간(Paw)이 반복되는 동안이다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="s"))
	float PawSeconds = 1.5f;

	/** 발 구르는 동안 타깃 쪽으로 도는 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="deg"))
	float PawTurnRate = 200.f;

	/** 뿔을 겨눌 때 고개를 숙이는 각도(Look At 노드 pitch, 음수가 아래). 0이면 고개를 건드리지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(Units="deg"))
	float HeadDownPitch = -25.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=1, Units="cm/s"))
	float DashSpeed = 1300.f;

	/** 돌진하는 동안 몽타주(달리기) 재생 속도. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0.1))
	float DashPlayRate = 1.7f;

	/** 타깃 너머로 더 달리는 거리. 피하면 지나쳐 간다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float OvershootDistance = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float MinDashDistance = 400.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float MaxDashDistance = 1500.f;

	/** 부딪힌 뒤 더 밀고 들어가는 거리와 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float ImpactPushDistance = 60.f;

	/** 급정거하며 미끄러지는 거리와 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0, Units="cm"))
	float BrakeDistance = 180.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge", meta=(ClampMin=0.01, Units="s"))
	float BrakeTime = 0.4f;

	/** 돌진을 시작하는(판정이 켜지는) 순간 붉게 번쩍일 소켓(뿔 끝). 비우면 뿔 빛이 없다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	TArray<FName> HornSockets;

	/** 뿔에 겹치는 빛 무리. Intensity·Push(스칼라)와 Color(벡터) 파라미터를 받는다(M_Monster_ParryGlow). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	TObjectPtr<UMaterialInterface> HornGlowMaterial;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	FLinearColor HornColor = FLinearColor(1.f, 0.05f, 0.02f);

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=1, Units="cm"))
	float HornGlowSize = 90.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=0))
	float HornGlowIntensity = 6.f;

	/** 가장 밝을 때 점광원 세기(칸델라)와 반경. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=0))
	float HornLightIntensity = 60.f;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=1, Units="cm"))
	float HornLightRadius = 180.f;

	/** 번쩍인 뒤 꺼지기까지의 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=0.05, Units="s"))
	float HornFlashTime = 0.35f;

	/** 돌진하는 동안 몸에 붙이는 바람막(몸을 감싸는 바람). 돌진 방향으로 놓인다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	TObjectPtr<UNiagaraSystem> DashEffect;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	FName DashEffectSocket;

	/** 소켓 기준 위치(cm, 몸 스케일을 받지 않는다)와 크기. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	FVector DashEffectOffset = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=0.01))
	float DashEffectScale = 1.f;

	/**
	 * 돌진하는 동안 몸을 감싸는 바람막 메쉬(타원 구)와 머티리얼(Intensity·Color 파라미터). DashEffectSocket에 붙고 돌진 방향을 본다.
	 * 둘 중 하나라도 비면 만들지 않는다.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	TObjectPtr<UStaticMesh> DashShellMesh;

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	TObjectPtr<UMaterialInterface> DashShellMaterial;

	/** 바람막 크기(메쉬 배율, 몸 스케일을 받지 않는다). X가 돌진 방향. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell")
	FVector DashShellScale = FVector(4.f, 2.6f, 2.6f);

	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tell", meta=(ClampMin=0))
	float DashShellIntensity = 1.5f;

	/** 튜토리얼 분노 첫 공격으로 구르기를 가르친다(GetRollLessonDuration). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tutorial")
	bool bRollLesson = false;

	/** 돌진이 타깃에 닿기 몇 초 전에 구르기 안내를 띄울지. 가까워서 달리는 시간이 이보다 짧으면 돌진 시작에 남은 시간으로 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tutorial", meta=(EditCondition="bRollLesson", ClampMin=0.1, Units="s"))
	float RollLessonLead = 0.6f;

	/** 타깃 몸통 앞 몇 cm에서 부딪힌다고 볼지(구르기 안내 시점 계산용). */
	UPROPERTY(EditDefaultsOnly, Category="Attack|Charge|Tutorial", meta=(EditCondition="bRollLesson", ClampMin=0, Units="cm"))
	float RollLessonContactDistance = 250.f;

	virtual void HandleMeleeHit(FGameplayEventData Payload) override;

private:
	void EnableEvadePassThrough(AActor* Target);
	void ClearEvadePassThrough();

	UFUNCTION()
	void UpdatePaw(int32 ActionNumber);

	UFUNCTION()
	void StartDash();

	UFUNCTION()
	void HandleContact(FGameplayEventData Payload);

	UFUNCTION()
	void StartBrake();

	void JumpToSection(FName Section, float Rate) const;
	UAbilityTask_ApplyRootMotionConstantForce* ApplyForce(FName Name, float Distance, float Duration);
	void SetHeadDown(bool bDown) const;

	UFUNCTION()
	void NotifyRollLesson();

	UFUNCTION()
	void UpdateHornFlash(int32 ActionNumber);

	/** 뿔 빛을 만들고(없으면) 밝기(0~1)를 맞춘다. 0이면 지운다. */
	void SetHornLevel(float Level);
	void StopDashEffect();

	struct FHornPart
	{
		TWeakObjectPtr<UPointLightComponent> Light;
		TWeakObjectPtr<UMaterialBillboardComponent> Glow;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
	};
	TArray<FHornPart> HornParts;
	TWeakObjectPtr<UNiagaraComponent> DashEffectComponent;
	TWeakObjectPtr<UStaticMeshComponent> DashShellComponent;
	float HornFlashElapsed = 0.f;

	FVector ChargeDirection = FVector::ForwardVector;
	bool bDashing = false;
	bool bFinished = false;
	bool bRollLessonSent = false;
	double RollLessonImpactAt = 0.;

	TSet<TWeakObjectPtr<AActor>> EvadedTargets;
	TArray<TWeakObjectPtr<AActor>> IgnoredPassThroughActors;
	struct FSavedBlockerCollision
	{
		TWeakObjectPtr<class UPrimitiveComponent> Component;
		ECollisionEnabled::Type Enabled = ECollisionEnabled::QueryOnly;
	};
	TArray<FSavedBlockerCollision> SavedBlockers;
	TEnumAsByte<ECollisionResponse> SavedCapsulePawnResponse = ECR_Block;
	bool bEvadePassThroughActive = false;

	UPROPERTY()
	TObjectPtr<UAbilityTask_ApplyRootMotionConstantForce> DashForce;

	UPROPERTY()
	TObjectPtr<UAbilityTask_WaitDelay> DashTimer;
};
