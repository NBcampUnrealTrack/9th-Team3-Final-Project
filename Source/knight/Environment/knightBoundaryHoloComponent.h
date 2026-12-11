#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "knightBoundaryHoloComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UknightBoundaryWarningWidget;
struct FHitResult;

/** WallNormal points out of the wall, toward the Knight (flat). */
DECLARE_MULTICAST_DELEGATE_OneParam(FKnightBoundaryTouched, const FVector& /*WallNormal*/);

/**
 * 투명 벽(BlockingVolume)에 막히면 닿은 자리에 홀로그램 격자를 띄워 "여기가 경계"임을 보여 준다. 연출 전용이다.
 *
 * 쓰는 법: 나이트(AknightCharacter)가 기본으로 가진다. 맵에 따로 놓을 것은 없다.
 * - 캡슐이 BlockingVolume(또는 HoloTag 태그가 붙은 액터)에 막히면, 닿은 점에 벽 방향으로 판(PlaneMesh)을 놓는다.
 * - 격자는 닿은 점에서 원형으로 RevealTime 동안 퍼지고, 계속 밀고 있으면 유지된다.
 *   마지막으로 막힌 뒤 HoldTime이 지나면 FadeTime 동안 사라진다.
 * - 격자 무늬는 벽에 고정된 월드 좌표로 그려서, 벽을 따라 미끄러져도 판만 따라오고 무늬는 벽에 붙어 있다.
 * - 바닥·천장처럼 거의 수평인 면(법선 Z가 MaxNormalZ 초과)은 무시한다. 볼륨에 NoHoloTag 태그를 달면 그 볼륨은 무시한다.
 * - 직접 조종하는 나이트에서만 보인다.
 * - 새로 퍼질 때마다 화면 가장자리 경고(벽 쪽)와 "작전 구역 경계" 문구(같은 벽은 CaptionCooldown 동안 한 번),
 *   게임패드면 짧은 진동을 같이 낸다. 진동은 컨트롤러 진동 설정을 따른다.
 */
UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightBoundaryHoloComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightBoundaryHoloComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** First touch and every new spread (another wall, or far along the same one). */
	FKnightBoundaryTouched OnBoundaryTouched;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 끄면 아무것도 하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo")
	bool bEnabled = true;

	/** 홀로그램 머티리얼. 파라미터 Contact·WallRight·Radius·Reveal·Fade를 매 프레임 넣는다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo")
	TObjectPtr<UMaterialInterface> HoloMaterial;

	/** 격자를 그릴 판. +Z를 바라보는 100x100 평면. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo")
	TObjectPtr<UStaticMesh> PlaneMesh;

	/** 격자가 퍼지는 최대 반지름. 판 크기도 이 값으로 정한다. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=50, Units="Centimeters"))
	float Radius = 450.f;

	/** 닿은 점에서 Radius까지 퍼지는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0.05, Units="Seconds"))
	float RevealTime = 0.25f;

	/** 마지막으로 막힌 뒤 완전히 보이는 채로 남는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0, Units="Seconds"))
	float HoldTime = 0.8f;

	/** 그 뒤 사라지는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0.05, Units="Seconds"))
	float FadeTime = 0.8f;

	/** 머티리얼 Intensity(격자 밝기). 바뀔 수 있는 값. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0))
	float Intensity = 1.6f;

	/** 새로 퍼질 때 처음 FlashTime 동안 밝기를 FlashScale배로 올렸다가 내린다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0, Units="Seconds"))
	float FlashTime = 0.15f;

	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=1))
	float FlashScale = 2.f;

	/** 화면 가장자리 경고와 문구를 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo|Screen")
	bool bScreenWarning = true;

	/** 같은 벽(법선이 거의 같은 면)에서는 이 시간 안에 문구를 다시 띄우지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo|Screen", meta=(ClampMin=0, Units="Seconds"))
	float CaptionCooldown = 3.f;

	/** 게임패드 진동 세기와 길이. 0이면 진동하지 않는다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo|Screen", meta=(ClampMin=0, ClampMax=1))
	float RumbleStrength = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo|Screen", meta=(ClampMin=0, Units="Seconds"))
	float RumbleTime = 0.1f;

	/** 판이 닿은 점을 따라가는 빠르기(벽을 따라 미끄러질 때). */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0))
	float FollowSpeed = 12.f;

	/** 법선 Z가 이보다 크면(바닥·천장에 가까운 면) 무시한다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo", meta=(ClampMin=0, ClampMax=1))
	float MaxNormalZ = 0.5f;

	/** BlockingVolume이 아니어도 이 태그가 붙은 액터에 막히면 띄운다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo")
	FName HoloTag = TEXT("BoundaryHolo");

	/** 이 태그가 붙은 볼륨은 무시한다. */
	UPROPERTY(EditDefaultsOnly, Category="Boundary Holo")
	FName NoHoloTag = TEXT("NoBoundaryHolo");

private:
	UFUNCTION()
	void HandleCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	bool IsBoundary(const AActor* Actor) const;
	void EnsurePlane();
	void UpdatePlane();
	void Hide();
	/** New spread: screen edge, caption (with cooldown), rumble. */
	void WarnScreen(bool bNewContact);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Plane;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlaneMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UknightBoundaryWarningWidget> Warning;

	FVector CaptionNormal = FVector::ZeroVector;
	double CaptionTime = -100.;

	FVector Contact = FVector::ZeroVector;
	FVector TargetContact = FVector::ZeroVector;
	FVector WallNormal = FVector::ForwardVector;
	float Age = 0.f;
	double LastHitTime = 0.;
	bool bActive = false;
};
