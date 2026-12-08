#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "knightMonsterFXBuilder.generated.h"

class UMaterialInterface;
class UNiagaraEffectType;
class UNiagaraSystem;
class UStaticMesh;

/**
 * 몬스터 연출용 경량 Niagara 시스템을 만든다. 엔진의 FountainLightweight 템플릿을 복제해 모듈 값을 채우므로 같은 경로로
 * 다시 부르면 값만 갱신된다. 경량 이미터는 항상 로컬 공간이라 위치·속도는 붙는 컴포넌트의 스케일을 받고, 스프라이트 크기는 받지 않는다.
 */
UCLASS()
class KNIGHTEDITOR_API UknightMonsterFXBuilder : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Bounded continuous environment dust: fine grains + soft wisps. User parameters are driven by AKnightSandstorm. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSandstormDustSystem(const FString& PackagePath, UMaterialInterface* Material);

	/**
	 * 입에서 로컬 +X로 뻗는 불줄기. Reach(cm)는 불꽃이 닿는 거리, OwnerScale은 붙을 메시의 월드 스케일(잔열 8).
	 * 스프라이트 크기는 cm 그대로 쓴다. 이미터 네 개(뒤에서 앞 순서로 Smoke, Fire, Core, Embers)를 만들고, 머티리얼이 없는
	 * 레이어는 끈다. Fire는 불줄기 몸통, Core는 입 앞의 흰빛 심지, Smoke는 불줄기 끝에서 피어올라 쏘기가 끝난 뒤에도 남는
	 * 짙은 회갈색 연기, Embers는 흩날리는 불씨다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildBreathSystem(const FString& PackagePath, UMaterialInterface* FireMaterial, UMaterialInterface* CoreMaterial,
		UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Reach = 3000.f, float OwnerScale = 1.f);

	/**
	 * 브레스 열기 일렁임: BuildBreathSystem의 불줄기와 같은 궤적(로컬 +X, Reach)으로 흐르는 굴절 입자. 불 바로 둘레만 일렁이고,
	 * 화면에서 가까울수록 크게 보여 가까이서 세진다. 같은 소켓·시간에 브레스와 함께 붙인다. HazeMaterial은 굴절만 하는 머티리얼(색 없음).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildBreathHeatSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial, float Reach = 3000.f, float OwnerScale = 1.f);

	/**
	 * 바닥(균열·잔불)에서 피어오르는 열기 일렁임. Radius(cm) 안에서 생겨 Height(cm)쯤까지 오르며 사라진다.
	 * 월드에 스케일 1로 스폰하는 일회성으로, ActiveTime(초) 동안 생성하고 남은 입자가 사라지면 끝난다. HazeMaterial은 굴절만 하는 머티리얼.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildHeatRiseSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial, float Radius = 250.f, float Height = 600.f,
		float ActiveTime = 2.5f);

	/**
	 * 탈진한 몬스터의 가쁜 숨: 입(로컬 +X가 입 앞)에서 박자 있게 새어 나와 앞아래로 퍼지며 흩어지는 옅은 숨결. 탈진 동안 붙여 두는
	 * 계속 생성하는 시스템이다. OwnerScale은 붙을 메시의 월드 스케일, BreathRate는 초당 숨 횟수.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildExhaustBreathSystem(const FString& PackagePath, UMaterialInterface* WispMaterial, FLinearColor Tint, float OwnerScale = 1.f,
		float BreathRate = 1.4f);

	/**
	 * 브레스 예고: 입 안에서 달아오르는 빛, 콧김처럼 새어 나와 오르는 연기, 입가에서 튀는 작은 불씨. 브레스와 같은 머리 소켓
	 * 위치·방향(로컬 +X가 입 앞)에 붙여 준비 동작 동안 재생한다. OwnerScale은 붙을 메시의 월드 스케일.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildBreathChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* SmokeMaterial,
		UMaterialInterface* EmberMaterial, float OwnerScale = 1.f);

	/**
	 * 브레스가 바닥에 닿는 띠(로컬 +X가 앞, Length x Width cm)에서 짧게 솟는 불길과, 바닥에 투영해 5초쯤 남는 빛나는 잔열 자국.
	 * 몸에 붙이지 않고 바닥에 스폰하는 일회성 이펙트다(Knight Spawn Ground FX 노티파이). ActiveTime(초) 동안 생성하고,
	 * 남은 자국이 식어 사라지면 스스로 끝나므로 몬스터가 움직여도 자국은 제자리에 남는다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildBreathGroundSystem(const FString& PackagePath, UMaterialInterface* FlameMaterial, UMaterialInterface* ScorchMaterial,
		float Length = 1200.f, float Width = 600.f, float ActiveTime = 1.6f, UMaterialInterface* SmokeMaterial = nullptr,
		UMaterialInterface* EmberMaterial = nullptr);

	/**
	 * 바닥에서 솟구치는 불기둥 한 번과, 그 자리에 5초쯤 남는 빛나는 잔열 자국(데칼). 월드에 스폰하는 일회성이라 cm 그대로다.
	 * Height(cm)는 불길이 오르는 높이, Radius(cm)는 불기둥 밑동과 자국이 퍼지는 반지름. 머티리얼이 없는 레이어는 끈다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildFireEruptionSystem(const FString& PackagePath, UMaterialInterface* FireMaterial, UMaterialInterface* CoreMaterial,
		UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial, float Height = 1000.f, float Radius = 150.f);

	/**
	 * 검은 불길 브레스(흑관 흑염). 입에서 로컬 +X로 불덩이가 쏟아져 커지고 느려지며 말려 오른다. 몸통은 검은 반투명 불, 그 뒤에
	 * 조금 더 큰 불씨 빛(Rim)을 먼저 그리고, 몸통 위에는 불씨 색 불꽃(Inner)을, 입 가까이는 뜨거운 속(Core)을 얹는다. 불길 앞쪽은
	 * 불꽃 색이 주를 이루고 검은 몸통은 수명 뒤쪽(불길 끝)에서 짙어져 연기 꼬리가 된다. 그리는 순서는 뒤에서 앞으로 Smoke, Rim, Body, Inner, Core, Embers.
	 * OnceDuration(초)이 0보다 크면 그 시간만 생성하고 스스로 끝나는 짧은 묶음이 된다(Knight Breath Spray가 떼어 뿜을 때). Reach(cm)는 불덩이가 나가는 거리, OwnerScale은 붙을 메시의 월드 스케일.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBreathSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Reach = 2000.f, float OwnerScale = 1.f,
		float OnceDuration = 0.f);

	/**
	 * 흑염 화염 브레스(잔열 BuildBreathSystem과 같은 구성): 입에서 퍼지며 나가 크게 부풀고 위로 피어오르는 불길. 레이저처럼 곧게 뻗지 않게
	 * 퍼짐과 상승을 크게 두고, 밝은 심지(Core)는 입 앞 짧은 구간에만 둔다. 그리는 순서는 뒤에서 앞으로 Smoke, Fire, Inner, Core, Embers.
	 * FlameMaterial(검은 불 몸통)·InnerMaterial(보라 속불)은 Columns x Rows 플립북으로 수명 동안 한 번 재생한다.
	 * OnceDuration(초)이 0보다 크면 그 시간만 생성하고 끝나는 묶음이 된다(Knight Breath Spray). Reach(cm)는 불길이 닿는 거리, OwnerScale은 메시 월드 스케일.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkFlameStreamSystem(const FString& PackagePath, UMaterialInterface* FlameMaterial, UMaterialInterface* InnerMaterial,
		UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Reach = 3800.f, float OwnerScale = 1.f,
		float OnceDuration = 0.f, int32 Columns = 8, int32 Rows = 8);

	/**
	 * 이미 만든 시스템에서 이름이 LayerName인 레이어(이미터)의 스프라이트를 Columns x Rows 플립북 머티리얼로 바꾸고,
	 * 입자 수명 동안 플립북을 처음부터 끝까지 한 번 재생한다. 생성량·크기·속도·곡선 등 나머지 값은 그대로 둔다.
	 * ColorScale/AlphaScale은 그 레이어 색·알파 곡선 전체에, SizeScale은 처음 크기에 곱한다(1이면 그대로). 곱하는 값이라 같은 에셋에 두 번
	 * 부르면 두 번 곱해진다. 레이어를 찾아 바꿨으면 true.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static bool SetLayerFlipbook(UNiagaraSystem* System, FName LayerName, UMaterialInterface* Material, int32 Columns = 8, int32 Rows = 8,
		float ColorScale = 1.f, float AlphaScale = 1.f, float SizeScale = 1.f);

	/** 검은 불길 브레스 예고: 입 안에서 달아오르는 불씨 빛, 입가로 새어 오르는 검은 연기, 작은 불티. 로컬 +X가 입 앞이다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBreathChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* SmokeMaterial,
		UMaterialInterface* EmberMaterial, float OwnerScale = 1.f);

	/**
	 * 검은 불길이 땅에 닿은 자리(로컬 +X가 앞, Length x Width cm). RollTime(초) 동안 불덩이가 바닥을 따라 앞으로 쓸려 번지고, 그 띠에
	 * 낮은 검은 잔불(밑동만 불씨 빛)과 연기가 LingerTime(초) 동안 남는다. 그을음 데칼도 남긴다. 월드에 스케일 1로 스폰하는 일회성이다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBreathGroundSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* LingerMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial,
		float Length = 1500.f, float Width = 700.f, float RollTime = 0.7f, float LingerTime = 4.f, float SmokeAmount = 1.f);

	/**
	 * 검은 불덩이 투사체(흑관 3연발). 투사체 루트(스케일 1, 로컬 +X가 나는 방향)에 붙여 계속 재생한다. 경량 이미터는 투사체와 함께 움직이므로
	 * 입자를 뒤(-X)로 흘려 꼬리를 만든다. Radius(cm)는 판정 반지름에 맞춘 불덩이 크기.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkFireballSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Radius = 180.f);

	/**
	 * 검은 불덩이가 터지는 순간: 사방으로 터지는 검은 불, 불씨 빛, 불티, 피어오르는 그을음, 그을음 자국. 월드에 스케일 1로 스폰한다.
	 * SmokeAmount(0~1)는 그을음 연기와 검은 불 몸통의 양. 낮추면 불씨 빛이 더 드러난다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkFireballImpactSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial,
		float Radius = 400.f, float SmokeAmount = 1.f);

	/**
	 * 걸을 때 발이 땅을 딛는 순간의 작은 흙먼지(일회성). 발바닥 둘레에서 바닥을 따라 옆으로 밀려 나갔다가 멈추고 살짝 피어오르는
	 * 먼지와 잔 흙 알갱이. Radius(cm)는 발 크기에 맞춘 먼지 반지름, Tint는 흙 색. 바닥에 스케일 1로 스폰한다.
	 */
	/**
	 * 큰 날개가 아래로 내려친 바람이 땅에 부딪혀 바닥을 따라 사방으로 세게 쓸려 나가는 흙먼지(일회성): 낮게 깔려 밀려 나가는 먼지 막과
	 * 튀는 잔 흙. Radius(cm)는 바람이 땅을 때리는 둘레, Tint는 흙 색. 바닥에 스케일 1로 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildWingGustDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial,
		float Radius = 1200.f, FLinearColor Tint = FLinearColor(0.5f, 0.45f, 0.4f));

	/**
	 * 큰 날개가 내려치기 전 바람을 모으는 동안 둘레 바닥의 흙먼지가 가운데(몸 아래)로 빨려 드는 모습. Duration(초) 동안 계속 생기고 끝난다.
	 * Radius(cm)는 빨려 드는 바깥 둘레. 바닥에 스케일 1로 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildWingInhaleDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, float Radius = 1600.f,
		float Duration = 0.55f, FLinearColor Tint = FLinearColor(0.5f, 0.45f, 0.4f));

	/** 흑관 앞발의 입체적인 응집 또는 하강 첫 순간의 짧은 발산을 굽는다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildPawSlamEnergySystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
		UMaterialInterface* GlowMaterial, bool bRelease);

	/**
	 * 센 바람이 사람 몸에 부딪히는 순간: 몸 둘레에서 로컬 +X(바람이 부는 쪽)로 확 쓸려 가는 흙먼지와 잔 흙(일회성).
	 * Height(cm)는 몸 높이. 몸 가운데에 바람 방향으로 돌려 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildWindHitDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, float Height = 180.f,
		FLinearColor Tint = FLinearColor(0.5f, 0.45f, 0.4f));

	/**
	 * 큰 몸으로 달리는 발이 땅을 디딜 때 뒤로 차 내는 흙(일회성): 뒤(로컬 +X)와 위로 튀는 흙먼지, 포물선으로 떨어지는 흙덩이,
	 * ChunkMaterial이 있으면 속도 방향으로 늘인 잔돌. EmberMaterial이 있으면 위로 날리는 불씨(분노)를 더한다.
	 * Radius(cm)는 발바닥 크기. 발 아래 바닥에 스케일 1로, 로컬 +X가 달리는 반대쪽을 보게 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRunKickSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, UMaterialInterface* ChunkMaterial,
		UMaterialInterface* EmberMaterial, float Radius = 300.f, FLinearColor Tint = FLinearColor(0.55f, 0.5f, 0.42f));

	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildFootDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, float Radius = 250.f,
		FLinearColor Tint = FLinearColor(0.55f, 0.5f, 0.42f));

	/**
	 * 흑관 궁극기 모으기: 가슴에서 맥박처럼 달아오르는 불씨 빛, 몸을 감싸고 오르는 검은 불(계속 생성).
	 * SmokeMaterial·EmberMaterial을 넘기면 반지름 InflowRadius(cm) 둘레에서 가슴으로 빨려 드는 옅은 검은 연기 결과 가는 불씨 줄기를 더한다.
	 * 사방에서 끌려오는 잔돌·흙먼지·불씨는 차지 연출 액터(AknightMonsterChargeGather)가 그린다. 가슴 소켓에 붙이고 OwnerScale은 메시의 월드 스케일이다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkUltChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* BodyMaterial, float OwnerScale = 1.f,
		UMaterialInterface* SmokeMaterial = nullptr, UMaterialInterface* EmberMaterial = nullptr, float InflowRadius = 2500.f);

	/**
	 * 흑관 바위 던지기의 바위가 뭉치는 동안(계속 생성): 가운데를 감아 도는 검은 불꽃과 보랏빛 불 자락, 맥박처럼 달아오르는 가운데 빛.
	 * 휘몰아쳐 드는 돌멩이·바람결은 바위 액터가 직접 그린다. 월드에 스케일 1로 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockFormSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* GlowMaterial, float CoreRadius = 350.f);

	/** 흑관 바위 던지기의 바위가 조준하며 흔들리는 동안 겉에서 우수수 떨어지는 흙가루와 가끔 튀는 돌조각(계속 생성). 월드에 스케일 1로 스폰한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockShakeDebrisSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, FLinearColor DirtColor, float Radius = 220.f);

	/**
	 * 흑관 바위 던지기의 비행 궤적 한 토막: 바위 굵기의 관(로컬 X가 진행 방향) 안에서 흙가루·잔돌이 뒤로 흩날려 떨어지고 옅은 흙 안개가 남는다.
	 * 색 있는 선은 쓰지 않는다. 일회성이며 진행 방향으로 돌려 SegmentLength마다 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockTrailSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, UMaterialInterface* HazeMaterial,
		FLinearColor DirtColor, float SegmentLength = 450.f);

	/** 흑관 바위 던지기의 발사 순간: 진행 방향(로컬 +Z)과 수직인 평면으로 터져 나가는 가는 바람결 고리와 옅은 먼지 고리(일회성). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockLaunchBurstSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, UMaterialInterface* HazeMaterial,
		FLinearColor AirColor, float Radius = 260.f);

	/**
	 * 흑관 바위 던지기의 바위가 박힌 뒤 기운이 빠져나가는 모습(일회성): 바위 겉(반지름 Radius cm)에서 가늘고 긴 검은 연기 가닥이
	 * 감기며 피어오르고, 더 가는 보랏빛 가닥과 작은 불티가 섞인다. 가닥은 속도 방향으로 늘인 얇은 스프라이트다. 월드에 스케일 1로 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockReleaseSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* EmberMaterial, float Radius = 200.f);

	/**
	 * 흑관 바위 던지기의 바위가 땅에 박힐 때 흙: 날아온 방향(로컬 +X) 앞으로 부채꼴로 튀는 가는 흙 줄기와 포물선으로 떨어지는 자갈,
	 * 바닥에 눕혀 낮고 얇게 퍼지는 옅은 먼지 막(일회성). StrandMaterial은 파티클 색을 쓰는 선 머티리얼이다. 진행 방향으로 돌려 바닥에 스케일 1로 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockDustSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, UMaterialInterface* HazeMaterial,
		FLinearColor DustColor, float Scale = 1.f);

	/**
	 * 흑관 바위 던지기의 회오리가 동굴 벽을 뜯어낼 때: 벽면에서 흙 줄기가 흘러내리고 잔돌이 떨어지며 옅은 흙먼지가 피어난다(일회성).
	 * 로컬 +X = 벽에서 바깥(벽면 법선)으로 스폰한다. Radius는 부스러지는 자리 크기(cm).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockWallCrumbleSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, UMaterialInterface* HazeMaterial,
		FLinearColor DirtColor, float Radius = 120.f);

	/** 흑관 바위 던지기의 바위가 다 맞물리는 순간: 가운데에서 공처럼 터지는 흙 줄기·자갈·옅은 흙먼지와 검보라 불티(일회성, 스케일 1). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRockFormBurstSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial, UMaterialInterface* HazeMaterial,
		UMaterialInterface* GlowMaterial, FLinearColor DirtColor, float Radius = 250.f);

	/**
	 * 흑관 궁극기 피해 범위 경계의 불길 한 토막: 낮게 타오르는 검은 불과 불씨 빛, 튀어 오르는 불티.
	 * 경계 둘레를 PointCount곳으로 나눈 한 곳 분량이다(로컬 X = 둘레 방향, 길이 SegmentLength cm). Knight Ground Ring 노티파이가
	 * 둘레 지점마다 그 자리 바닥에 스케일 1로 놓고, 구간이 끝나면 멈춘다(멈출 때까지 계속 생성하는 루프).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkUltFieldSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* EmberMaterial, float SegmentLength = 785.f, int32 PointCount = 36);

	/**
	 * 흑관 순간이동(날갯짓 돌풍 뒤 물러나기)의 출발·도착 자리 연기: 솟구치는 검은 불 연기와 불씨 빛, 바닥을 따라 퍼지는 돌풍 고리와
	 * 흙먼지, 흩날리는 불티. 반지름 Radius(cm) 안에서 짧게 터지는 일회성이며 바닥에 스케일 1로 스폰한다. 몸(약 20 m)을 덮을 만큼 크게 둔다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBlinkSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Radius = 1500.f, float GroundHazeTime = 0.f);

	/**
	 * 흑관 순간이동 도착 연기 장막: 몸 높이 둘레(반지름 Radius cm)에 짙은 검보라 연기가 한 번에 피어 잠깐 머문 뒤 걷히고(Veil),
	 * 그 안에서 보랏빛이 비친다(Glow). 바깥으로 말려 나가는 잔연기(Wisps)와 불티(Embers)는 장식이다. 연기가 짙은 동안 몸이 맺히도록
	 * 처음 0.6초가량은 거의 불투명하게 둔다. 도착점 가슴 높이에 스케일 1로 스폰하는 일회성이다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBlinkVeilSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, UMaterialInterface* GlowMaterial,
		UMaterialInterface* EmberMaterial, float Radius = 900.f, FLinearColor SmokeTint = FLinearColor(0.45f, 0.3f, 0.62f));

	/**
	 * 흑관 순간이동 궤적 한 토막:진행 방향(로컬 X)으로 늘어진 가는 보랏빛 줄기, 옅은 검은 불 자락, 작은 불티.
	 * 길이 SegmentLength(cm) 관 안에서 짧게 터지는 일회성이며, 출발점에서 도착점까지 토막마다 진행 방향으로 돌려 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkBlinkTrailSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* EmberMaterial, float SegmentLength = 500.f);

	/**
	 * 흑관 궁극기 폭발: 섬광, 반지름 Radius(cm)까지 0.45초 안에 바닥을 내달리는 검은 불 충격파와 불티, 굴러가며 피어오르는 그을음,
	 * 가운데서 솟는 불기둥, 범위 안에 흩날리는 불티, 큰 그을음 자국(ScorchMaterial이 없으면 생략). 착지 자리 바닥에 스케일 1로 스폰하는 일회성이다.
	 * SpriteScale: 연기·불기둥·충격파 입자 크기 배율(작은 폭발에 쓸 때 줄인다).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkUltBlastSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial, UMaterialInterface* RimMaterial,
		UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial,
		float Radius = 4500.f, float SpriteScale = 1.f);

	/**
	 * 흑관 궁극기 방출 때 바닥을 쓸고 나가는 흙먼지 한 토막(부채꼴 SectorDegrees도): 밀려 나가며 부푸는 흙먼지 벽, 바닥에 눕힌 먼지 막,
	 * 낮게 튀는 흙 줄기와 자갈(일회성). 로컬 +X가 바깥쪽이며 중심 바닥에 스케일 1로 스폰한다(Knight Ult Shockwave 노티파이가 방향마다 놓는다).
	 * 입자는 끌림으로 느려져 User.Reach(cm) 안에서 멈춘다: 노티파이가 엄폐 바위가 있는 방향은 바위 앞까지로 줄여 넘긴다.
	 * WaveTime은 방출 충격파가 반경 끝에 닿는 시간(UltBlast와 같게). StrandMaterial은 입자 색을 쓰는 선 재질이다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDarkUltShockSectorSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial, UMaterialInterface* StrandMaterial,
		FLinearColor DustColor, float SectorDegrees = 7.5f, float WaveTime = 0.45f, float MaxReach = 5500.f);

	/**
	 * 불기둥이 솟기 직전 그 자리 바닥에서 새어 나오는 예고:바닥에 낮게 깔려 깜빡이는 열빛, 가늘게 오르는 연기, 위로 튀는 불씨(계속 생성).
	 * 바닥에 스케일 1로 스폰하고 타격 순간 끈다. Radius(cm)는 새어 나오는 바닥 범위의 반지름.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildFireWarningSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* SmokeMaterial,
		UMaterialInterface* EmberMaterial, float Radius = 120.f);

	/**
	 * 몬스터 부위가 맞았을 때 겉면에서 튀는 것(일회성, #830): 로컬 +Z(맞은 면 법선) 쪽 원뿔로 튀는 가는 빛줄기와,
	 * 포물선으로 떨어지는 작은 조각. 피는 쓰지 않는다. 단단한 곳은 주황 불꽃+금속 조각, 몸은 어두운 비늘 조각 위주,
	 * 결정은 보라 빛+결정 조각처럼 색과 개수만 바꿔 같은 함수로 만든다. GlowMaterial은 가산, ChipMaterial은 파티클 색을 쓰는 반투명이다.
	 * 맞은 지점에 법선을 +Z로 세워 월드 스케일 1(부위 데이터의 Scale)로 스폰한다.
	 * LingerCount가 0보다 크면 맞은 자리에 LingerLife초 남는 빛 알갱이를 더한다(순간 섬광에 묻혀도 어느 재질을 쳤는지 눈으로 따라갈 수 있게).
	 * 단단한 곳은 천천히 흘러내리는 불티, 결정은 깜빡이며(bTwinkle) 떠도는 보라 가루로 쓴다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildHitSurfaceSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* ChipMaterial,
		FLinearColor GlowColor, FLinearColor ChipColor, int32 GlowCount = 14, int32 ChipCount = 8, float Speed = 900.f, float ChipSize = 7.f,
		int32 LingerCount = 0, float LingerLife = 0.8f, bool bTwinkle = false);

	/**
	 * 피격 비늘 조각 메시(#830): 로컬 +Z로 볼록하게 휜 얇은 판, 뿌리(-X)가 두껍고 끝(+X)으로 얇아지며 가운데 낮은 용골이 있다.
	 * Shape 0 = 방패형, 1 = 뾰족형(길쭉), 2 = 깨진형(끝 모서리가 부서짐). 길이 Length cm. 삼각형 약 70개.
	 * 정점 색 R = 가장자리(1)~가운데(0), G = 아랫면(1)이라 머티리얼이 테두리 광택과 어두운 속살을 칠한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UStaticMesh* BuildScaleChipMesh(const FString& PackagePath, int32 Shape, float Length = 20.f);

	/**
	 * 몬스터 몸(비늘)이 맞았을 때 튀는 것(일회성, #830): 비늘 메시 Min~Max장이 맞은 면(로컬 +Z) 쪽으로 튀어 회전하며 떨어지고,
	 * 몸 색 먼지가 옅게 퍼진다. Meshes가 비어 있으면 먼지만 낸다(가죽 몸). ChipMaterial은 파티클 색(비늘 색)을 쓰는 불투명 머티리얼,
	 * DustMaterial은 파티클 색을 쓰는 반투명 먼지다. 그림자·충돌은 쓰지 않는다. 맞은 지점에 법선을 +Z로 세워 스폰한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildScaleChipSystem(const FString& PackagePath, const TArray<UStaticMesh*>& Meshes, UMaterialInterface* ChipMaterial,
		UMaterialInterface* DustMaterial, FLinearColor ScaleColor, FLinearColor DustColor, int32 MinCount = 2, int32 MaxCount = 4,
		float Speed = 700.f, float ChipScale = 1.f);

	/**
	 * 가드·패링 불가 공격 예고(#198)가 시작될 때 공격 부위에서 한 번 번쩍이는 섬광: 십자 빛(0.3초)과 사방으로 튀는 짧은 불티. 스스로 끝난다.
	 * 소켓에 절대 스케일 1로 붙인다. Size(cm)는 십자 빛 한 변.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildAttackWarningGlintSystem(const FString& PackagePath, UMaterialInterface* GlintMaterial, UMaterialInterface* SparkMaterial,
		float Size = 700.f);

	/** 예고 동안 공격 부위 주변에 아주 옅게 피어오르는 붉은 불씨(계속 생성). Radius(cm)는 불씨가 생기는 범위의 반지름(컴포넌트 스케일로 키운다). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildAttackWarningEmberSystem(const FString& PackagePath, UMaterialInterface* EmberMaterial, float Radius = 90.f);

	/** 불기둥 예고의 박자 한 번: 바닥에서 짧게 번쩍이는 열빛과 위로 튀어 오르는 불씨(월드에 스폰, 스스로 끝남). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildFireWarningBeatSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* EmberMaterial,
		float Radius = 120.f);

	/**
	 * 누운 몸이 바닥에 닿은 자리에 낮게 깔리는 흙먼지, 잔불, 불씨(계속 생성). 바닥에 두고 로컬 +X를 몸통 방향으로 돌려 쓴다.
	 * BodyExtent(cm, 반 크기)의 X는 몸통 길이, Y는 폭, Z는 생기는 높이다. 흙먼지는 모래 위에서도 보이게 재빛으로 어둡게 하고, 몸을 덮어 약점을 가리지 않게 낮게 둔다.
	 * GlowDecalMaterial이 있으면 몸 밑 바닥에 달아오른 균열 데칼을 겹쳐 계속 깔아, 몸이 바닥에 파묻힌 경계로 눈이 가지 않게 한다(흙먼지는 몸 그늘에서 잘 안 보인다).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDownContactSystem(const FString& PackagePath, UMaterialInterface* DustMaterial, UMaterialInterface* FireMaterial,
		UMaterialInterface* EmberMaterial, FVector BodyExtent = FVector(350.f, 120.f, 30.f), FLinearColor DustTint = FLinearColor(0.22f, 0.17f, 0.14f, 1.f),
		UMaterialInterface* GlowDecalMaterial = nullptr);

	/**
	 * 화상 입은 캐릭터 몸에 붙는 작은 불길, 연기, 불씨(계속 생성). 캡슐처럼 스케일 1이고 위가 +Z인 컴포넌트 중심에 붙이며,
	 * BodyExtent(cm, 반 크기) 상자 안에서 생긴다. FlameScale은 불길·연기 크기와 생성량 배율이다(가시처럼 가는 물체는 작게).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildBurnSystem(const FString& PackagePath, UMaterialInterface* FireMaterial, UMaterialInterface* SmokeMaterial,
		UMaterialInterface* EmberMaterial, FVector BodyExtent = FVector(60.f, 60.f, 120.f), float FlameScale = 1.f);

	/**
	 * 불붙은 몸이 굴러 지나간 바닥에 한 번 남기는 자국: 반지름 Radius(cm) 안의 그을음 데칼 한 장과 낮게 깔리는 작은 불꽃·불씨·연기(일회성).
	 * 바닥에 스케일 1로 놓는다. 공격 범위로 읽히지 않게 데칼은 Radius 안에만 둔다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildScorchMarkSystem(const FString& PackagePath, UMaterialInterface* FireMaterial, UMaterialInterface* SmokeMaterial,
		UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial, float Radius = 220.f);

	/**
	 * 흑관 분노 가루 오라 한 토막: 반지름 Radius(cm) 안 바닥에 낮게 깔리는 가루(몸 가까이는 짙고 바깥은 듬성듬성), 몸 둘레(BodyExtent, 반 크기)에서
	 * 흘러내리는 가루, 떠다니며 반짝이는 가루 알갱이를 Interval(초) 동안 생성하고, 바닥에 내려앉았다가 DecalLifeTime(초)쯤 뒤 사라지는
	 * 얼룩(데칼) DecalCount개를 놓는다. 오라 중심 바닥에 Interval마다 스케일 1로 스폰해 이어 놓는 일회성이다(붙이지 않는다).
	 * 반경을 바꾸면 스폰할 때 스케일로 맞춘다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDustAuraSystem(const FString& PackagePath, UMaterialInterface* DustMaterial, UMaterialInterface* GrainMaterial,
		UMaterialInterface* DecalMaterial, float Radius = 1100.f, float Interval = 0.5f, int32 DecalCount = 10, float DecalLifeTime = 3.f,
		FVector BodyExtent = FVector(450.f, 300.f, 300.f), FLinearColor DustTint = FLinearColor(0.3f, 0.22f, 0.42f),
		FLinearColor GrainTint = FLinearColor(0.5f, 0.32f, 0.85f));

	/**
	 * 가루 오라 안에 있는 캐릭터 몸에 달라붙는 가루와 알갱이. 캡슐처럼 스케일 1이고 위가 +Z인 컴포넌트 중심에 붙이며 BodyExtent(cm, 반 크기)
	 * 상자 안에서 생긴다. OnceDuration이 0이면 계속 생성하고, 0보다 크면 그 시간만 생성하는 일회성이다(피해가 들어가는 순간의 반짝임).
	 * RateScale은 생성량 배율.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildDustClingSystem(const FString& PackagePath, UMaterialInterface* DustMaterial, UMaterialInterface* GrainMaterial,
		FVector BodyExtent = FVector(45.f, 45.f, 95.f), FLinearColor DustTint = FLinearColor(0.3f, 0.22f, 0.42f),
		FLinearColor GrainTint = FLinearColor(0.5f, 0.32f, 0.85f), float OnceDuration = 0.f, float RateScale = 1.f);

	/** 바닥에서 옆으로 퍼지며 피어오르는 먼지 한 번(땅울림). 붙이지 않고 월드에 스폰하는 용도라 cm 그대로다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildGroundDustSystem(const FString& PackagePath, UMaterialInterface* Material, float Radius = 900.f);

	/**
	 * 몸 주변(BoxExtent 상자 겉면, 로컬 BoxCenter 중심)에서 로컬 -X로 흘러가는 가늘고 긴 바람 줄기. 돌진처럼 빠르게 달릴 때 붙여 둔다.
	 * 캡슐처럼 스케일 1인 컴포넌트에 붙이는 용도라 cm 그대로다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildWindStreakSystem(const FString& PackagePath, UMaterialInterface* Material, FVector BoxCenter, FVector BoxExtent,
		float Speed = 3500.f, float StreakLength = 450.f);

	/**
	 * 날아가는 음파(잔향 초음파): 로컬 +X로 볼록한 파면 메시 하나와, 파면 테두리에서 뒤로 벗겨져 흐르는 가는 바람결, 바람결을
	 * 따라 흩날리는 회색 연기 결. 투사체처럼 스케일 1인 컴포넌트에 붙여 함께 날아가므로 cm 그대로다.
	 * WaveRadius(cm)는 파면 테두리 반지름, Tint는 바람결·연기 색 배율(공명해방은 푸르게).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicWaveSystem(const FString& PackagePath, UStaticMesh* WaveMesh, UMaterialInterface* WaveMaterial,
		UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial, float WaveRadius = 180.f, FLinearColor Tint = FLinearColor::White);

	/** 바닥에 한 장의 파면 메시를 그린다. Radius(cm)와 Direction은 시스템 사용자 파라미터로 갱신한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildResonanceSurface(const FString& PackagePath, UStaticMesh* Mesh, UMaterialInterface* Material,
		float HalfExtent, float Lifetime);

	/**
	 * 음파가 부서지는 한 번(잔향 초음파 착탄). 로컬 +X가 음파가 날아온 방향이고, 월드에 스폰하는 일회성이라 cm 그대로다.
	 * 레이어: 빠르게 퍼지며 사라지는 파면 링(RingMaterial, RingGrow배까지 커짐), 바깥으로 튀는 휜 파편 줄기(ShardCount개),
	 * 뒤이어 사방으로 터지는 회색 돌풍(GustCount개), 맞은 순간의 짧은 섬광. 머티리얼이 없거나 개수가 0인 레이어는 끈다.
	 * bSideways면 파편과 돌풍이 위아래 대신 좌우로만 갈라진다(가드에 막혀 옆으로 흘러감).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicImpactSystem(const FString& PackagePath, UStaticMesh* WaveMesh, UMaterialInterface* RingMaterial,
		UMaterialInterface* ShardMaterial, UMaterialInterface* GustMaterial, UMaterialInterface* FlashMaterial, float Radius = 180.f,
		int32 ShardCount = 14, int32 GustCount = 10, float RingGrow = 2.6f, bool bSideways = false);

	/**
	 * 초음파 브레스 예고(잔향): 가슴에서 맥박처럼 밝아지는 옅은 빛과, 주위 Radius(cm)에서 가슴으로 빨려 드는 바람결·연기 결.
	 * 가슴 소켓에 스케일 1(절대 스케일)로 붙인다. Tint는 바람결·연기·빛의 색 배율(공명해방은 푸르게).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial, UMaterialInterface* StreakMaterial,
		UMaterialInterface* WispMaterial, float Radius = 600.f, FLinearColor Tint = FLinearColor::White);

	/**
	 * 초음파 브레스 예고 동안 가슴 아래 바닥에서 위(로컬 +Z)로 Height(cm)까지 빨려 오르는 먼지와 바람결, 바닥에서 잘게 튀는 알갱이.
	 * bWater면 먼지 대신 물안개, 알갱이 대신 물방울이다. 바닥(또는 수면)에 스케일 1로 붙이고, 실제 가슴 높이에 맞춰 Z로 늘인다.
	 * Radius(cm)는 빨려 드는 바닥 범위의 반지름, Tint는 먼지·물안개 색.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicInflowSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial,
		float Radius = 500.f, float Height = 1000.f, bool bWater = false, FLinearColor Tint = FLinearColor::White);

	/**
	 * 초음파 브레스 기둥을 따라 아래(로컬 -Z)로 쏟아지는 바람결과 연기 결. 위 끝(가슴)에 붙이고, 로컬 Length(cm) 아래가 바닥이 되도록
	 * 실제 기둥 높이에 맞춰 컴포넌트를 Z로 늘인다(가로 크기는 그대로). Radius(cm)는 기둥 아래 끝 반지름.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicPillarSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial,
		float Radius = 400.f, float Length = 1000.f, FLinearColor Tint = FLinearColor::White);

	/**
	 * 초음파 브레스 기둥이 바닥에 닿는 자리에서 바닥을 따라 바깥으로 퍼지는 바람결과 연기 결(계속 생성). 기둥 아래 끝에 스케일 1로 붙인다.
	 * bTrail이면 대신 지나간 자리에 남겨 두는 일회성 연기 한 번(월드에 스폰, 스스로 끝남)을 만든다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicGroundSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial,
		float Radius = 400.f, bool bTrail = false, FLinearColor Tint = FLinearColor::White);

	/**
	 * 초음파 브레스가 수면을 가르는 자리: 양옆(로컬 ±Y)으로 갈라져 솟았다 떨어지는 물보라 막과, 낮게 퍼지는 물안개(계속 생성).
	 * 수면 위 닿는 자리에 스케일 1로 붙이고, 로컬 +X가 지나가는 방향이다. Width(cm)는 갈라지는 폭의 절반.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildSonicWaterSpraySystem(const FString& PackagePath, UMaterialInterface* SprayMaterial, UMaterialInterface* MistMaterial,
		float Width = 400.f, FLinearColor Tint = FLinearColor::White);

	/**
	 * 물 위 회오리(용오름)의 입자: 밑동에서 바깥으로 튀었다 떨어지는 물보라 막과 물방울, 낮게 퍼지는 물안개, 기둥 안을 감아 오르는 물안개,
	 * 꼭대기에서 흩어지는 물안개, 밑동에서 세차게 치솟는 물줄기, 기둥 겉에서 내던져지는 물방울(계속 생성). 밑동(수면)에 스케일 1로 붙이고, 컴포넌트를 Z축으로 돌리면 입자가 함께 돈다.
	 * Radius(cm)는 판정 반지름, Height(cm)는 기둥 높이.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildTornadoSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial, UMaterialInterface* MistMaterial,
		float Radius = 300.f, float Height = 1200.f, FLinearColor Tint = FLinearColor::White);

	/** 회오리가 만들어지는 동안 밑동 수면: 도는 물보라 고리와 물방울, 바깥에서 빨려 드는 물안개(계속 생성). 수면에 스케일 1로 붙인다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildTornadoFormSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial, UMaterialInterface* MistMaterial,
		float Radius = 300.f, FLinearColor Tint = FLinearColor::White);

	/**
	 * 회오리 물 한 번(월드에 스폰, 스스로 끝남). bCollapse가 아니면 다 만들어지는 순간 밑동에서 크게 솟구치는 물,
	 * bCollapse면 사라질 때 기둥 높이에서 쏟아져 내리는 물. 밑동(수면)에 스폰한다.
	 * bSoftMist면 물안개가 고리로 퍼지지 않고 가운데부터 채워 퍼진다(바깥 테두리가 보이지 않음, 다이브 착수).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildTornadoBurstSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial, UMaterialInterface* MistMaterial,
		float Radius = 300.f, float Height = 1200.f, bool bCollapse = false, FLinearColor Tint = FLinearColor::White, bool bSoftMist = false);

	/** 위로 솟구치는 불꽃 한 번(가시 발사). 월드에 스폰하는 용도라 cm 그대로다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildFireBurstSystem(const FString& PackagePath, UMaterialInterface* Material, float Height = 800.f);

	/**
	 * 포효의 공기 파동(포효 구간 동안 붙여 두는 계속 생성 시스템). 흑관처럼 하늘로 포효하면 입 앞은 빈 하늘이라 굴절이 보이지 않으므로 두 가지로 나눈다.
	 * bGround가 아니면 입 소켓용: 머리 둘레로 부풀며 몸·날개 위에 겹치는 굴절 고리(AirMaterial, 카메라를 봄, 초당 RingRate개, 폭 Reach x 0.8까지)와
	 * 입에서 번지는 공기 일렁임(HazeMaterial). bGround면 발밑(메시 원점)용: 바닥에 눕혀 반지름 Reach까지 퍼지는 굴절 고리(바닥 무늬가 일렁임)와
	 * 바깥으로 밀려 나가는 낮은 흙먼지 자락(DustMaterial). OwnerScale은 붙을 메시의 월드 스케일. 재질이 없는 레이어는 끈다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildRoarWaveSystem(const FString& PackagePath, UMaterialInterface* AirMaterial, UMaterialInterface* HazeMaterial,
		UMaterialInterface* DustMaterial, float Reach = 2500.f, float OwnerScale = 1.f, float RingRate = 2.5f, bool bGround = false);

	/**
	 * 분노한 몸의 기운. 몸통 소켓 둘레 반지름 BodyRadius(cm)의 구 껍질에서 생기므로 소켓 축 방향과 상관없다.
	 * bBurst면 분노 진입 순간 바깥으로 한 번 터지는 검은 불·불티·공기 일렁임(일회성), 아니면 분노 동안 천천히 피어오르는 옅은 검은 불결·불티·열기(계속 생성).
	 * OwnerScale은 붙을 메시의 월드 스케일. 재질이 없는 레이어는 끈다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildEnrageBodySystem(const FString& PackagePath, UMaterialInterface* FlameMaterial, UMaterialInterface* EmberMaterial,
		UMaterialInterface* HazeMaterial, float BodyRadius = 450.f, float OwnerScale = 1.f, bool bBurst = false);

	/** 바닥을 따라 사방으로 퍼지는 짧은 줄기 한 번(착탄 충격파). 월드에 스폰하는 용도라 cm 그대로다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraSystem* BuildShockwaveSystem(const FString& PackagePath, UMaterialInterface* Material, float Radius = 500.f);

	/** 공용 Niagara EffectType을 생성·갱신한다(품질 0~3별 스폰 배율 설정). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UNiagaraEffectType* BuildMonsterEffectType(const FString& PackagePath, float LowScale = 1.f, float MediumScale = 1.f,
		float HighScale = 1.f, float EpicScale = 1.f);

	/** Niagara 시스템 내 지정 이미터(None이면 모든 활성 이미터)에 EffectType과 MinQualityLevel·품질별 스폰 배율을 적용한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static bool ConfigureEmitterScalability(UNiagaraSystem* System, UNiagaraEffectType* EffectType, FName EmitterName,
		int32 MinQualityLevel, float LowScale = 1.f, float MediumScale = 1.f, float HighScale = 1.f, float EpicScale = 1.f);

	/** Niagara 시스템의 첫 활성 이미터 스프라이트 렌더러 머티리얼을 반환한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static UMaterialInterface* GetFirstRendererMaterial(UNiagaraSystem* System);

	/** 헤드리스 검증용: 품질 0~3별 활성 이미터와 스폰 배율 요약을 문자열로 반환한다(호출 후 품질 오버라이드 원복). */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static FString DescribeSystemScalability(UNiagaraSystem* System);

	/** 기존 NS_Janyeol_BreathGround의 Scorch·GroundFlames는 유지한 채 GroundSmoke·GroundEmbers 보조 이미터를 추가·갱신한다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static bool AddBreathGroundContactLayers(UNiagaraSystem* System, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial);

	/** 기존 NS_Janyeol_BreathHeat의 입자 크기와 상승 확산 곡선을 불줄기 폭 안쪽으로 조인다. */
	UFUNCTION(BlueprintCallable, Category="Knight|FX")
	static bool TightenBreathHeatSystem(UNiagaraSystem* System);
};
