#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "knightParryTellSubsystem.generated.h"

class UMaterialBillboardComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UPointLightComponent;
class USoundBase;
class USceneComponent;
class UknightGameplayAbility_MonsterAttack;

/** 패링 예고를 띄울 부위 하나. */
struct FknightParryTellPart
{
	USceneComponent* Mesh = nullptr;
	FName Socket;
};

/** 공격이 매 프레임 알려 주는 다음 타격. SecondsToHit은 지금부터 그 타격까지 남은 몬스터 시간(초). */
struct FknightParryTellTarget
{
	TArray<FknightParryTellPart, TInlineAllocator<4>> Parts;
	float SecondsToHit = -1.f;
};

/** 패링 예고 연출 값. Project Settings > Knight Parry Tell. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Knight Parry Tell"))
class KNIGHT_API UknightParryTellConfig : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell")
	bool bEnabled = true;

	/** 타격 몇 초 전부터 부위가 달아오르기 시작할지. */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0.05, Units="s"))
	float LeadTime = 0.45f;

	/** 타격 몇 초 전부터 가장 밝게 깜빡일지. 플레이어의 퍼펙트 가드 판정 시간(0.2초)에 맞춘다. */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0.01, Units="s"))
	float WindowTime = 0.2f;

	/** 달아오르는 구간이 끝날 때(WindowTime 직전)의 밝기. 깜빡임 구간은 1. */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0, ClampMax=1))
	float RampPeak = 0.55f;

	/** 깜빡임 구간에 들어설 때 한 번 더 튀는 밝기(1에 더한다). */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0))
	float FlashBoost = 0.6f;

	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0, Units="Hz"))
	float FlickerRate = 14.f;

	/** 깜빡임 폭(0이면 깜빡이지 않는다). */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0, ClampMax=1))
	float FlickerDepth = 0.2f;

	/** 타격 뒤나 공격이 끊겼을 때 꺼지는 시간. */
	UPROPERTY(EditAnywhere, Config, Category="Parry Tell", meta=(ClampMin=0.01, Units="s"))
	float FadeOutTime = 0.12f;

	UPROPERTY(EditAnywhere, Config, Category="Light")
	FLinearColor Color = FLinearColor(1.f, 0.05f, 0.02f);

	/** 가장 밝을 때 부위를 비추는 점광원 세기(칸델라). 몸 표면이 붉게 달아오른 것처럼 보이게 한다. */
	UPROPERTY(EditAnywhere, Config, Category="Light", meta=(ClampMin=0))
	float LightIntensity = 40.f;

	UPROPERTY(EditAnywhere, Config, Category="Light", meta=(ClampMin=1, Units="cm"))
	float LightRadius = 140.f;

	/** 부위에 겹치는 빛 무리. Intensity·Push(스칼라)와 Color(벡터) 파라미터를 받는 반투명 머티리얼. */
	UPROPERTY(EditAnywhere, Config, Category="Glow")
	TSoftObjectPtr<UMaterialInterface> GlowMaterial;

	UPROPERTY(EditAnywhere, Config, Category="Glow", meta=(ClampMin=1, Units="cm"))
	float GlowSize = 70.f;

	UPROPERTY(EditAnywhere, Config, Category="Glow", meta=(ClampMin=0))
	float GlowIntensity = 4.f;

	/** 빛 무리와 줄기를 카메라 쪽으로 당겨 그리는 거리(빛 무리 크기 대비 비율). 부위 표면에 묻히지 않게 한다. */
	UPROPERTY(EditAnywhere, Config, Category="Glow", meta=(ClampMin=0))
	float PushRatio = 0.8f;

	/** 이 거리(크기 비율 적용) 안에 붙은 부위는 하나로 합친다. 머리·목·가슴처럼 붙은 부위의 빛이 겹쳐 번지지 않게 한다. */
	UPROPERTY(EditAnywhere, Config, Category="Glow", meta=(ClampMin=0, Units="cm"))
	float MergeDistance = 130.f;

	/** 판정 시간에 들어서는 순간 가로로 번쩍이는 줄기. 빛 무리와 같은 파라미터를 받는다. */
	UPROPERTY(EditAnywhere, Config, Category="Flare")
	TSoftObjectPtr<UMaterialInterface> FlareMaterial;

	UPROPERTY(EditAnywhere, Config, Category="Flare", meta=(ClampMin=1, Units="cm"))
	float FlareLength = 360.f;

	UPROPERTY(EditAnywhere, Config, Category="Flare", meta=(ClampMin=1, Units="cm"))
	float FlareThickness = 40.f;

	UPROPERTY(EditAnywhere, Config, Category="Flare", meta=(ClampMin=0))
	float FlareIntensity = 8.f;

	/** 줄기가 번쩍인 뒤 사라지는 시간. */
	UPROPERTY(EditAnywhere, Config, Category="Flare", meta=(ClampMin=0.01, Units="s"))
	float FlareTime = 0.1f;

	/**
	 * 번쩍인 뒤 타격까지 남겨 두는 줄기 밝기(0~1). 줄기는 깊이 판정을 끄고 그려서, 부위가 몸 뒤로 돌아가 빛 무리가 가려져도
	 * 판정 시간인 걸 읽을 수 있다.
	 */
	UPROPERTY(EditAnywhere, Config, Category="Flare", meta=(ClampMin=0, ClampMax=1))
	float FlareHold = 0.35f;

	/**
	 * 몬스터 몸에 덧씌우는 오버레이. 부위 둘레 피부가 안에서부터 달아오른다. HeatPos0~2(벡터, 월드 위치), Radius·Intensity(스칼라),
	 * Color(벡터) 파라미터를 받는다. 몸에 이미 다른 오버레이가 있으면 덮지 않는다.
	 */
	UPROPERTY(EditAnywhere, Config, Category="Heat")
	TSoftObjectPtr<UMaterialInterface> HeatMaterial;

	UPROPERTY(EditAnywhere, Config, Category="Heat", meta=(ClampMin=1, Units="cm"))
	float HeatRadius = 45.f;

	UPROPERTY(EditAnywhere, Config, Category="Heat", meta=(ClampMin=0))
	float HeatIntensity = 3.f;

	/** 판정 시간에 들어서는 순간 한 번 울리는 소리. */
	UPROPERTY(EditAnywhere, Config, Category="Sound")
	TSoftObjectPtr<USoundBase> WindowSound;

	/** 크기 기준 캡슐 반지름. 몬스터 캡슐이 이보다 크면 빛 반경과 빛 무리를 같은 비율로 키운다. */
	UPROPERTY(EditAnywhere, Config, Category="Glow", meta=(ClampMin=1, Units="cm"))
	float ReferenceCapsuleRadius = 90.f;
};

/**
 * 패링할 수 있는 몬스터 공격의 타격 직전에 공격 부위(주먹, 앞발 등)를 붉게 달아오르게 한다. 타격 LeadTime 전부터 밝아지고,
 * 퍼펙트 가드 판정 시간(WindowTime)에 들어서면 한 번 번쩍인 뒤 깜빡이다 타격 순간 꺼진다.
 * 공격 어빌리티가 Start로 등록하고, 이후 매 프레임 어빌리티의 GetParryTell로 다음 타격까지 남은 시간과 부위를 읽는다.
 * 남은 시간은 몽타주 위치에서 다시 재므로 히트스톱·느린 재생·멈춤에도 박자가 어긋나지 않는다.
 */
UCLASS()
class KNIGHT_API UknightParryTellSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void Start(UknightGameplayAbility_MonsterAttack& Ability);
	void Stop(const UknightGameplayAbility_MonsterAttack& Ability);

	/** 패링 예고가 켜져 있는(밝기 0보다 큰) 부위 수. 테스트용. */
	int32 GetLitPartCount() const;

	/** 타격까지 남은 시간(초)으로 정한 밝기(0~1.6). 테스트와 연출 조정용. */
	static float GetLevel(const UknightParryTellConfig& Config, float SecondsToHit, float Time);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

private:
	struct FPart
	{
		TWeakObjectPtr<USceneComponent> Mesh;
		FName Socket;
		TWeakObjectPtr<UPointLightComponent> Light;
		TWeakObjectPtr<UMaterialBillboardComponent> Glow;
		TWeakObjectPtr<UMaterialInstanceDynamic> GlowMaterial;
		TWeakObjectPtr<UMaterialInstanceDynamic> FlareMaterial;
	};

	struct FEntry
	{
		TWeakObjectPtr<UknightGameplayAbility_MonsterAttack> Ability;
		TWeakObjectPtr<AActor> Owner;
		/** 공격이 마지막으로 알려 준 부위(합치기 전). 이게 바뀔 때만 부위를 다시 만든다. */
		TArray<TPair<TWeakObjectPtr<USceneComponent>, FName>> SourceParts;
		TArray<FPart> Parts;
		TWeakObjectPtr<UMeshComponent> HeatMesh;
		TWeakObjectPtr<UMaterialInstanceDynamic> HeatMaterial;
		float Level = 0.f;
		float Flare = 0.f;
		float Scale = 1.f;
		bool bStopping = false;
		/** 이번 타격의 판정 시간에 이미 들어섰는지. 소리와 줄기를 한 번만 낸다. */
		bool bWindowEntered = false;
	};

	void SyncParts(FEntry& Entry, const FknightParryTellTarget& Target, const UknightParryTellConfig& Config);
	void ApplyLevel(FEntry& Entry, const UknightParryTellConfig& Config) const;
	static void ApplyHeat(FEntry& Entry, const UknightParryTellConfig& Config);
	static void DestroyPart(FPart& Part);
	static void ReleaseEntry(FEntry& Entry);

	TArray<FEntry> Entries;
};
