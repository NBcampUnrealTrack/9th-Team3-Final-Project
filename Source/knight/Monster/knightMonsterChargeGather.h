#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "knightMonsterChargeGather.generated.h"

class UDecalComponent;
class UInstancedStaticMeshComponent;
class ULightComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;
class UPointLightComponent;
class UProceduralMeshComponent;
class USkeletalMeshComponent;
class USkyLightComponent;
class UStaticMesh;

/**
 * 몬스터가 힘을 모으는 연출 설정(흑관 궁극기 차지). 비율은 모두 "초당 개수"이고 진행률에 따라 처음 약 25%에서 100%로 늘어난다.
 * 사방에서 실제 사물이 끌려온다: 발밑 바닥(거꾸로 선 회오리) · 천장(떨어지다 멈추고 거꾸로 빨려 감) · 벽(수평으로 뜯겨 옴) · 주변 바위(부스러지며 줄지어 끌려옴).
 */
USTRUCT(BlueprintType)
struct KNIGHT_API FknightChargeGatherSettings
{
	GENERATED_BODY()

	/** 끌려오는 잔돌 메시(최대 4종)와 재질(없으면 메시 기본 재질). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris")
	TArray<TObjectPtr<UStaticMesh>> DebrisMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris")
	TObjectPtr<UMaterialInterface> DebrisMaterial;

	/** 잔돌 크기(메시 대비 배율). BigShare만큼은 BigScale로 크고 느리게 흔들리며 온다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris")
	FVector2D DebrisScale = FVector2D(0.1, 0.22);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris", meta=(ClampMin=0, ClampMax=1))
	float BigShare = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris")
	FVector2D BigScale = FVector2D(0.3, 0.5);

	/** 궤도 흔들림(출발 거리 대비). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris", meta=(ClampMin=0))
	float Turbulence = 0.07f;

	/** 흐름 박자: 처음(X) → 끝(Y)으로 빨라진다(이동 시간에 곱하는 배속). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Debris")
	FVector2D Tempo = FVector2D(0.7, 1.6);

	/** 흙먼지 덩이 재질(꼭짓점 색 = 먼지색·불투명도, M_Heukgwan_SwirlDust). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dust")
	TObjectPtr<UMaterialInterface> DustMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dust")
	FLinearColor DustColor = FLinearColor(0.32f, 0.26f, 0.2f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dust", meta=(ClampMin=0, ClampMax=1))
	float DustOpacity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dust")
	FVector2D DustSize = FVector2D(500.0, 1200.0);

	/** 발밑 바닥: 바닥을 쓸며 모였다가 나선을 그리며 가슴으로 빨려 오른다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin=0))
	float FloorPebbleRate = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin=0))
	float FloorPuffRate = 28.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	FVector2D FloorRadius = FVector2D(1500.0, 4500.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	FVector2D FloorTurns = FVector2D(0.9, 1.6);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	FVector2D FloorTravelTime = FVector2D(1.8, 2.6);

	/** 천장: 위에서 흙·잔돌이 떨어지다 멈추고(CeilingHangShare 동안) 거꾸로 빨려 간다. 천장을 못 찾으면 가슴 위 CeilingHeight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling", meta=(ClampMin=0))
	float CeilingPebbleRate = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling", meta=(ClampMin=0))
	float CeilingPuffRate = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling", meta=(ClampMin=0, Units="cm"))
	float CeilingHeight = 3500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling")
	FVector2D CeilingSpread = FVector2D(800.0, 3500.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling")
	FVector2D CeilingDrop = FVector2D(300.0, 800.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling", meta=(ClampMin=0.05, ClampMax=0.8))
	float CeilingHangShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling")
	FVector2D CeilingTravelTime = FVector2D(1.6, 2.2);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ceiling")
	FVector2D CeilingTurns = FVector2D(0.2, 0.5);

	/** 사방 벽: 동굴 벽에서 돌이 뜯겨 수평으로 날아온다. 뜯길 때 WallLiftEffect(local +X = 벽 법선). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall", meta=(ClampMin=0))
	float WallPebbleRate = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall", meta=(ClampMin=0, Units="cm"))
	float WallSearchDistance = 14000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall")
	FVector2D WallTravelTime = FVector2D(1.6, 2.4);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall")
	FVector2D WallTurns = FVector2D(0.25, 0.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall")
	TObjectPtr<UNiagaraSystem> WallLiftEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wall", meta=(ClampMin=0.01))
	float WallLiftScale = 1.6f;

	/** 주변 바위(결정·바위 생성 패턴의 바위): RockRadius 안의 바위마다 겉이 부스러지며 흙먼지·잔돌이 줄지어 끌려온다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rock", meta=(ClampMin=0, Units="cm"))
	float RockRadius = 9000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rock", meta=(ClampMin=0))
	float RockPuffRate = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rock", meta=(ClampMin=0))
	float RockChipRate = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rock")
	FVector2D RockTravelTime = FVector2D(1.4, 2.0);

	/**
	 * 바닥 안개: 궁극기 테두리(FogRadius)에서 생긴 어두운 연기가 바닥을 기어 가운데로 휘감겨 들다가(FogRiseStart까지) 가슴으로 감아 오른다.
	 * 엄폐물 뒤 안전지대(실제 엄폐 판정과 같은 계산)에 들어가면 옅어져 사라진다. 재질은 흙먼지와 같다(DustMaterial).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog", meta=(ClampMin=0))
	float FogPuffRate = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog", meta=(ClampMin=0, Units="cm"))
	float FogRadius = 5500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog")
	FVector2D FogTravelTime = FVector2D(3.0, 4.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog")
	FVector2D FogTurns = FVector2D(0.3, 0.6);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog")
	FVector2D FogSize = FVector2D(900.0, 1700.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog")
	FLinearColor FogColor = FLinearColor(0.05f, 0.04f, 0.07f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog", meta=(ClampMin=0, ClampMax=1))
	float FogOpacity = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fog", meta=(ClampMin=0.1, ClampMax=0.95))
	float FogRiseStart = 0.55f;

	/**
	 * 가슴 에너지: 빛을 먹는 검은 코어(가는 테두리, 진행률에 따라 CoreSize로 커짐) + 사방에서 흘러 드는 가는 에너지 실 + 박동마다 코어로 조여 드는 빛 고리.
	 * 코어는 몸에 가리지 않게 가슴에서 카메라 쪽으로 CoreForward만큼 앞에 둔다. 꼭짓점 색 R = 박동, A = 세기.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	TObjectPtr<UMaterialInterface> CoreMaterial;

	/** 코어 반지름(cm, 처음 → 끝). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	FVector2D CoreSize = FVector2D(60.0, 200.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(ClampMin=0, Units="cm"))
	float CoreForward = 350.f;

	/** 비우면 기존처럼 카메라 방향으로 CoreForward 이동한다. 지정하면 구체와 결정 아지랑이를 같은 월드 위치에 둔다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	FName CoreAnchorSocket = NAME_None;

	/** 코어 소켓 위 높이. 본 회전에 영향받지 않는 월드 Z 오프셋이다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(Units="cm"))
	float CoreAnchorHeight = 0.f;

	FVector ResolveCoreAnchor(const USkeletalMeshComponent& Mesh, FName GatherSocket) const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	TObjectPtr<UMaterialInterface> RingMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(ClampMin=0, Units="cm"))
	float RingRadius = 1000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(ClampMin=0.05, Units="s"))
	float RingTime = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	TObjectPtr<UMaterialInterface> ThreadMaterial;

	/** 초당 개수(처음 → 끝). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	FVector2D ThreadRate = FVector2D(4.0, 14.0);

	/** 실 띠의 화면 폭(픽셀). 카메라 거리에 맞춰 폭을 바꿔 늘 같은 굵기로 보인다(재질의 밝은 심은 이 폭의 약 1/3). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(ClampMin=0.5))
	float ThreadPixels = 3.5f;

	/** 실 하나의 길이(이동 경로 대비). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core", meta=(ClampMin=0.02, ClampMax=1))
	float ThreadLength = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	FVector2D ThreadRadius = FVector2D(1500.0, 4000.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Core")
	FVector2D ThreadTravelTime = FVector2D(0.9, 1.4);

	/** 몸 표면 불씨: 뼈 위치에서 피어올라 가슴으로 끌려간다(가산 재질, 꼭짓점 색 = 색·밝기). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember")
	TObjectPtr<UMaterialInterface> EmberMaterial;

	/** 초당 개수(처음 → 끝). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember")
	FVector2D EmberRate = FVector2D(40.0, 220.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember")
	FLinearColor EmberColor = FLinearColor(0.5f, 0.32f, 0.85f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember")
	FVector2D EmberSize = FVector2D(8.0, 20.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember")
	FVector2D EmberLife = FVector2D(1.0, 1.8);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember", meta=(ClampMin=0))
	float EmberRise = 180.f;

	/** 가슴으로 끌어당기는 가속(cm/s²). 진행률에 따라 최대 3배. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ember", meta=(ClampMin=0))
	float EmberPull = 900.f;

	/** 공기 수축: 가슴 둘레 공기가 굴절 파문으로 일렁이며 가슴 쪽으로 좁혀 든다(AirInterval 간격, 처음 → 끝). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Air")
	TObjectPtr<UMaterialInterface> AirMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Air", meta=(ClampMin=0, Units="cm"))
	float AirRadius = 2000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Air")
	FVector2D AirInterval = FVector2D(0.9, 0.3);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Air", meta=(ClampMin=0.05, Units="s"))
	float AirLife = 0.8f;

	/** 바닥 균열: 발밑으로 당겨지며 빛나는 균열 데칼(재질 파라미터 Progress, Fade). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Crack")
	TObjectPtr<UMaterialInterface> CrackMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Crack", meta=(ClampMin=0, Units="cm"))
	float CrackRadius = 4500.f;

	/** 몸 혈관: 몸 재질의 ChargeOrigin·ChargeRadius·ChargeGlow를 움직인다(재질에 ChargeGlow가 있는 칸만). 심장 박동처럼 깜빡이며 빨라진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Vein", meta=(ClampMin=0, Units="cm"))
	float VeinRadius = 3500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Vein", meta=(ClampMin=0))
	float VeinGlow = 1.f;

	/** 지정하면 약점 노출 동안만 이 소켓 주위에 혈관 빛을 낸다. 비우면 기존의 충전 진행률을 따른다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Vein")
	FName VeinSocket = NAME_None;

	/** 박동 빠르기(Hz, 처음 → 끝). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Vein")
	FVector2D HeartRate = FVector2D(0.9, 2.6);

	/** 가슴 빛(칸델라, 처음 → 끝). 가슴과 바닥 사이 CoreLightDrop(0 = 가슴, 1 = 바닥) 높이에 작은 반경으로 두어 회오리 밑동과 바닥만 비춘다(얇은 날개 막은 빛이 비쳐 쉽게 물든다). 그림자를 드리운다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light")
	FVector2D CoreLightIntensity = FVector2D(50.0, 600.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light")
	FLinearColor CoreLightColor = FLinearColor(0.4f, 0.12f, 1.f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light", meta=(ClampMin=0, Units="cm"))
	float CoreLightRadius = 1100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light", meta=(ClampMin=0, ClampMax=1))
	float CoreLightDrop = 0.92f;

	/** 빛 흡수: AbsorbRadius 안의 움직이는 라이트가 (1 - AbsorbAmount)배까지, 스카이 라이트가 (1 - SkyAbsorbAmount)배까지 어두워진다. 끝나면 되돌린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light", meta=(ClampMin=0, Units="cm"))
	float AbsorbRadius = 16000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light", meta=(ClampMin=0, ClampMax=1))
	float AbsorbAmount = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Light", meta=(ClampMin=0, ClampMax=1))
	float SkyAbsorbAmount = 0.5f;

	/** 방출(구간 끝) 뒤 남은 것이 빨려 들고 균열·혈관·조명이 돌아오는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Release", meta=(ClampMin=0.05, Units="s"))
	float ReleaseTime = 1.2f;

	/**
	 * 균열 아지랑이: 바위(SetRocks)의 오염 균열에서 가는 기운이 아지랑이처럼 피어올라(WispRise) 느리게 회오리치며 가슴으로 빨려 든다.
	 * SetFocusRock으로 정한 바위는 굵고 많게(WispRate), 나머지 바위는 가늘고 드물게(WispIdleRate, 바위 하나당) 나온다.
	 * 재질이 없으면 ThreadMaterial을 쓴다. 꼭짓점 색 = WispColor x 불투명도.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	TObjectPtr<UMaterialInterface> WispMaterial;

	/** 초점 바위의 초당 개수(기운이 막 빠지기 시작할 때 → 다 빠질 때). 0이면 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispRate = FVector2D(0.0, 0.0);

	/** 초점이 아닌 바위 하나당 초당 개수. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp", meta=(ClampMin=0))
	float WispIdleRate = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FLinearColor WispColor = FLinearColor(0.32f, 0.1f, 0.85f, 1.f);

	/** 화면 폭(픽셀): 초점 바위 / 나머지 바위. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispPixels = FVector2D(2.6, 1.3);

	/** 불투명도: 초점 바위 / 나머지 바위. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispOpacity = FVector2D(1.0, 0.35);

	/** 균열 시작점 둘레에서 흩어 나오는 반경. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp", meta=(ClampMin=0, Units="cm"))
	float WispSpread = 160.f;

	/** 먼저 곧게 피어오르는 높이(cm)와 그 구간이 이동 시간에서 차지하는 비율. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispRise = FVector2D(250.0, 500.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp", meta=(ClampMin=0.05, ClampMax=0.8))
	float WispRiseShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispTravelTime = FVector2D(2.6, 3.4);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp")
	FVector2D WispTurns = FVector2D(0.6, 1.0);

	/** 아지랑이 하나의 길이(이동 경로 대비). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp", meta=(ClampMin=0.02, ClampMax=1))
	float WispLength = 0.25f;

	/** 옆으로 일렁이는 정도(출발 거리 대비). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wisp", meta=(ClampMin=0))
	float WispWobble = 0.04f;
};

/**
 * 힘 모으기 연출 액터. 애님 노티파이(knightAnimNotifyState_ChargeGather)가 띄우고 매 틱 진행률(0 → 1)을 넘긴다.
 * 모든 흐름은 몸 소켓(가슴)을 기준으로 한 상대 궤도라서 몬스터가 떠서 움직여도 가슴으로 모인다.
 */
UCLASS(NotBlueprintable)
class KNIGHT_API AknightMonsterChargeGather : public AActor
{
	GENERATED_BODY()

public:
	AknightMonsterChargeGather();

	/** 스폰 직후(FinishSpawning 전) 부른다. */
	void Initialize(USkeletalMeshComponent* InMesh, FName InSocket, const FknightChargeGatherSettings& InSettings);

	void SetProgress(float InProgress);
	void SetVeinCueActive(bool bActive) { bVeinCueActive = bActive; }

	/**
	 * 기운이 끌려 나올 바위를 직접 정한다. BeginPlay가 RockRadius 안에서 찾은 목록을 대신한다(결정 거두기: 아직 거두지 않은 결정만).
	 * 거둔 결정은 메시만 숨기고 액터는 남으므로, 거둘 때마다 다시 넘긴다.
	 */
	void SetRocks(const TArray<AActor*>& InRocks);

	/** 균열 아지랑이가 굵고 많이 나올 바위와 그 세기(0 → 1: WispRate.X → Y). nullptr이면 초점 없이 나머지 바위 비율만. */
	void SetFocusRock(AActor* InRock, float InStrength);

	/** 모으기가 끝났다(방출). 더 생기지 않고 남은 것이 빨려 든 뒤 정리된다. */
	void Release();

	/**
	 * 이 연출이 기록한 조명 원래 세기를 넘기고 더는 조명·몸 재질을 건드리지 않는다. 새 차지 연출이 시작될 때 앞 연출에 부른다.
	 * 앞 연출이 조명을 되돌리는 중에 새 연출이 지금 세기(어두워진 값)를 원래 세기로 기록하면 조명이 어두운 채로 남기 때문이다.
	 * 같은 라이트가 이미 들어 있으면 더 밝은 쪽을 남긴다(어둡게 하기만 하므로 가장 밝은 기록이 원래 값이다).
	 */
	void HandOverWorld(TMap<TWeakObjectPtr<ULightComponent>, float>& OutLights, TMap<TWeakObjectPtr<USkyLightComponent>, float>& OutSkies);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EKind : uint8
	{
		Pebble,
		Puff
	};

	enum class EPath : uint8
	{
		Floor,
		Ceiling,
		Wall,
		Stream,
		Fog,
		Thread,
		Wisp
	};

	struct FMote
	{
		EKind Kind = EKind::Pebble;
		EPath Path = EPath::Floor;
		bool bActive = false;
		bool bShown = false;
		bool bBig = false;
		float Age = 0.f;
		float Duration = 1.f;
		/** 출발 자리(가슴 기준 상대 위치). */
		FVector Offset = FVector::ZeroVector;
		float Turns = 0.f;
		float Wobble = 0.f;
		float Phase = 0.f;
		float Drop = 0.f;
		float Scale = 1.f;
		float Opacity = 1.f;
		/** 안전지대에 들어가 옅어진 정도(0 → 1). */
		float Covered = 0.f;
		float SpinRate = 0.f;
		FVector SpinAxis = FVector::UpVector;
		FLinearColor Tint = FLinearColor::White;
	};

	struct FEmber
	{
		bool bActive = false;
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 1.f;
		float Size = 10.f;
	};

	struct FAirRing
	{
		bool bActive = false;
		float Age = 0.f;
	};

	struct FRing
	{
		bool bActive = false;
		float Age = 0.f;
	};

	struct FAbsorbedLight
	{
		TWeakObjectPtr<ULightComponent> Light;
		float Intensity = 0.f;
	};

	static constexpr int32 PebbleCapacity = 200;
	static constexpr int32 PuffCapacity = 440;
	static constexpr int32 ThreadCapacity = 20;
	static constexpr int32 ThreadPoints = 12;
	static constexpr int32 RingCapacity = 4;
	static constexpr int32 EmberCapacity = 260;
	static constexpr int32 AirCapacity = 6;
	static constexpr int32 WispCapacity = 48;
	static constexpr int32 WispPoints = 16;

	FVector GetCore() const;
	float GetRamp() const;
	float GetTempo() const;
	/** 출발 자리에서 가슴까지의 길(S = 0 → 1)에서 가슴 기준 상대 위치. */
	FVector GetOffset(const FMote& Mote, float S) const;
	void RefreshSurfaces(const FVector& Core);
	void SpawnMotes(float DeltaSeconds, const FVector& Core);
	FMote* SpawnMote(EKind Kind, EPath Path, const FVector& Offset, const FVector2D& TravelTime, const FVector2D& Turns);
	void UpdateMotes(float DeltaSeconds, const FVector& Core, const FVector& Camera);
	void UpdateEmbers(float DeltaSeconds, const FVector& Core, const FVector& Camera);
	void UpdateAir(float DeltaSeconds, const FVector& Core, const FVector& Camera);
	void UpdateBody(float DeltaSeconds, const FVector& Core);
	/** 검은 코어·박동 고리·에너지 실. CorePoint는 가슴에서 카메라 쪽으로 당긴 코어 자리. */
	void UpdateCore(float DeltaSeconds, const FVector& CorePoint, const FVector& Camera);
	void UpdateLights(const FVector& Core);
	/** 균열 아지랑이를 만들고 그린다. */
	void UpdateWisps(float DeltaSeconds, const FVector& Core, const FVector& Camera);
	/** 화면 1픽셀이 거리 1 cm에서 차지하는 월드 크기(가로 시야각 기준). */
	float GetPixelPerCm() const;
	void RestoreWorld();

	FknightChargeGatherSettings Settings;
	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	FName Socket;

	float Progress = 0.f;
	bool bVeinCueActive = false;
	float SinceProgress = 0.f;
	bool bReleased = false;
	float ReleaseAge = 0.f;
	float HeartPhase = 0.f;
	float Pulse = 0.f;
	float SwirlDirection = 1.f;

	TArray<FMote> Pebbles;
	TArray<FMote> Puffs;
	TArray<FEmber> Embers;
	TArray<FAirRing> AirRings;
	TArray<FMote> Threads;
	TArray<FMote> Wisps;
	TWeakObjectPtr<AActor> FocusRock;
	float FocusStrength = 0.f;
	float FocusWispAccum = 0.f;
	float IdleWispAccum = 0.f;
	TArray<FRing> Rings;
	FVector FogCenter = FVector::ZeroVector;
	float ThreadAccum = 0.f;
	float FogAccum = 0.f;
	bool bBeat = false;
	int32 NextPebble = 0;
	int32 NextPuff = 0;
	int32 NextEmber = 0;
	float FloorPebbleAccum = 0.f;
	float FloorPuffAccum = 0.f;
	float CeilingPebbleAccum = 0.f;
	float CeilingPuffAccum = 0.f;
	float WallAccum = 0.f;
	float RockPuffAccum = 0.f;
	float RockChipAccum = 0.f;
	float EmberAccum = 0.f;
	float AirAccum = 0.f;

	float FloorZ = 0.f;
	bool bHasFloor = false;
	float CeilingZ = 0.f;
	float SurfaceAge = 0.f;
	TArray<TWeakObjectPtr<AActor>> Rocks;
	TArray<FName> EmberBones;

	TArray<FAbsorbedLight> AbsorbedLights;
	TArray<TPair<TWeakObjectPtr<USkyLightComponent>, float>> AbsorbedSkies;
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> BodyMaterials;
	TArray<TArray<FTransform>> PrevTransforms;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> PebbleMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Quads;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Crack;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CrackMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> CoreLight;

	int32 PuffSection = INDEX_NONE;
	int32 EmberSection = INDEX_NONE;
	int32 AirSection = INDEX_NONE;
	int32 CoreSection = INDEX_NONE;
	int32 RingSection = INDEX_NONE;
	int32 ThreadSection = INDEX_NONE;
	int32 WispSection = INDEX_NONE;
};
