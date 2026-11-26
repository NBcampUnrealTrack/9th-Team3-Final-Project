#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "knightMotionGalleryDirector.generated.h"

class APawn;
class UInputMappingContext;
class UknightGalleryLabelWidget;
class UknightInputConfig;
class UknightPartItemDefinition;
class UWidgetComponent;

/**
 * 모션 전시 맵 감독 (#538, 개발용 — 패키지에 들어가지 않는 Dev 맵에만 둔다).
 *
 * 사용법:
 *   1. 전시 맵(/Game/Knight/Dev/MotionGallery/L_MotionGallery)은 Tools/Editor/build_motion_gallery.py가 맵째로 만든다.
 *      줄 구성(어떤 동작을 어디에, 어떤 입력 순서로)은 그 스크립트의 ROWS를 고치고 다시 돌린다.
 *   2. 플레이(PIE)하면 동작마다 전시용 나이트(KnightClass, 보통 BP_Knight)를 생성해 AI 컨트롤러로 빙의시키고,
 *      Steps의 입력을 실제 키 입력과 같은 경로(ASC의 입력 태그 누름·뗌)로 넣어 반복한다.
 *      그래서 차지 이펙트·균열·슈퍼아머 빛남·히트 스톱·캔슬 창까지 게임과 똑같이 나온다.
 *      한 바퀴가 끝나면 LoopGap 뒤에(동작 몽타주가 그때도 재생 중이면 끝날 때까지, 최대 2초 더) 처음 자리·방향으로 되돌려 다시 시작한다.
 *   3. 나이트가 처음 선 자리 위에 설명판(한글 3줄)이 고정된다(자리는 고정, 방향은 카메라를 따라 돈다 — bBillboardLabels): 동작 이름 / 실제로 재생된 애니메이션(몽타주) 이름 / 눌러야 하는 키.
 *      키는 입력 설정(InputConfig)과 키 매핑(MappingContexts)에서 지금 할당된 키를 찾는다(플레이 중이면 플레이어가 바꾼 키).
 *      첫 줄 색: 초록 = 캔슬 창(다른 행동으로 넘어갈 수 있음), 빨강 = 슈퍼아머, 노랑 = 패링 판정, 하늘 = 공중.
 *   4. 전시 나이트와 그 나이트가 때리는 잔열에는 전시 표시(액터 태그, UknightCombatLibrary::IsShowcaseActor)를 붙인다.
 *      화면 흔들림·충격파·히트 스톱·그로기 연출을 내지 않는다(막기·패링 불꽃 같은 이펙트는 그대로).
 *      소리는 '고른 동작만 재생'일 때만 들린다(그 밖에는 소리 끔 표시 IsShowcaseMuted). 플레이어 소리는 그대로.
 *      플레이어가 치는 허수아비(PlayerDummyTag 태그가 붙은 몬스터)는 게임과 똑같이 느끼도록 표시를 붙이지 않는다.
 *   5. 에디터에서 플레이 없이 보기: 이 액터를 고르고 디테일 패널 Preview의 버튼.
 *      '모든 동작 재생 (소리 끔)' = 시뮬레이트로 전부. '고른 동작만 재생 (소리 켬)' = PreviewEntry 하나만, 카메라를 그 앞으로.
 *      재생 중에 눌러도 된다: 지금 재생을 멈추고 끝나는 대로 누른 버튼 것으로 다시 시작한다('재생 멈춤'을 먼저 누를 필요 없음).
 *   6. 맵의 몬스터(허수아비 잔열)는 AI를 멈추고(bFreezeMonsters) 체력을 계속 채운다(bRefillMonsterHealth).
 *   7. 플레이어 콤보 후보: 디테일 'Gallery|Player Combo'의 '플레이어 콤보'를 고르면 콘솔 knight.Player.ComboVariant가 바뀌어
 *      플레이어가 그 콤보로 친다(공격 GA의 bRandomMontagesShowcaseOnly가 켜진 공격만). 플레이 중에도 이 액터를 골라 바꾸면 된다.
 *      목록 이름(PlayerComboVariantNames)은 build_motion_gallery.py가 비교 줄과 같은 순서로 채운다. 플레이를 끝내면 -1(정해진 콤보)로 되돌린다.
 *
 * 이벤트 단계는 나이트 자신에게 게임플레이 이벤트를 보낸다(예: Event.PoiseBroken = 기절, Event.KnockedDown = 다운,
 * Event.ParrySucceeded = 패링 성공 → 반격 창). bFromTarget이면 가장 가까운 몬스터를 보낸 쪽(Instigator)으로 넣는다.
 */
UENUM(BlueprintType)
enum class EknightShowcaseStepType : uint8
{
	/** 입력을 눌렀다가 Duration(최소 0.05초) 뒤에 뗀다. */
	Tap,
	/** 입력을 누른 채로 두고 Duration만큼 기다린다(뗌은 Release 단계나 한 바퀴 끝에서). */
	Press,
	/** 누르고 있던 입력을 떼고 Duration만큼 기다린다. */
	Release,
	/** Duration만큼 기다린다. */
	Wait,
	/** 처음 방향 기준 MoveDirection(앞 X, 오른쪽 Y)으로 Duration 동안 움직인다. bRun이면 달리기. */
	Move,
	/** 나이트 자신에게 게임플레이 이벤트(Tag, Magnitude)를 보내고 Duration만큼 기다린다. */
	Event,
	/** 가장 가까운 몬스터 쪽으로 몸을 돌린다. */
	FaceTarget,
	/** bKeepMoving으로 이어 오던 이동·달리기를 멈춘다. */
	StopMove,
	/** 나이트에게 Tag(예: Window.Combo)가 붙을 때까지 기다린다(최대 Duration). 콤보 다음 타를 창이 열리는 순간 누를 때. */
	WaitForTag,
	/**
	 * 가장 가까운 몬스터가 공격한 쪽이 되어 나이트를 정면에서 한 대 친다(전투 판정 그대로: 가드면 막기 이펙트,
	 * 패링 판정이면 패링 불꽃·반격 창). 몬스터가 어디 있든 정면에서 막고, 반격도 정면으로 나간다(반격 대상을 비운다).
	 * Magnitude = 모션치(0이면 30). 그 뒤 Duration만큼 기다린다.
	 */
	HitFromTarget
};

/** 전시 동작의 입력 한 단계. */
USTRUCT(BlueprintType)
struct FknightShowcaseStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Step")
	EknightShowcaseStepType Type = EknightShowcaseStepType::Wait;

	/** 입력 태그(Tap·Press·Release) 또는 이벤트 태그(Event). */
	UPROPERTY(EditAnywhere, Category="Step")
	FGameplayTag Tag;

	/** 누르고 있는 시간(Tap) 또는 이 단계 뒤 기다리는 시간. 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Step", meta=(ClampMin=0, Units="s"))
	float Duration = 0.f;

	/** Move: 처음 방향 기준 방향(앞 X, 오른쪽 Y). */
	UPROPERTY(EditAnywhere, Category="Step")
	FVector2D MoveDirection = FVector2D(1.f, 0.f);

	/** Move: 달리기(Shift)로 움직인다. 대쉬공격처럼 달리는 중에만 나가는 동작에 쓴다. */
	UPROPERTY(EditAnywhere, Category="Step")
	bool bRun = false;

	/** Move: 다음 단계로 넘어가도 이동을 이어 간다(StopMove나 한 바퀴 끝까지). 달리면서 공격·구르기·가드 이동에 쓴다. */
	UPROPERTY(EditAnywhere, Category="Step")
	bool bKeepMoving = false;

	/** Event: 이벤트 세기(EventMagnitude). */
	UPROPERTY(EditAnywhere, Category="Step")
	float Magnitude = 0.f;

	/** Event: 가장 가까운 몬스터를 보낸 쪽(Instigator)으로 넣는다(패링 반격이 그 몬스터에게 돌진). */
	UPROPERTY(EditAnywhere, Category="Step")
	bool bFromTarget = false;
};

/** 전시 동작 하나(나이트 한 명). */
USTRUCT(BlueprintType)
struct FknightShowcaseEntry
{
	GENERATED_BODY()

	/** 설명판 첫 줄: 동작 이름(예: 양손 약공격 1~4타). 에디터 '고른 동작만 재생' 목록에도 쓴다. */
	UPROPERTY(EditAnywhere, Category="Showcase")
	FString Title;

	/**
	 * 설명판 셋째 줄(키). 비우면 Steps의 입력으로 자동으로 만든다(예: 마우스 왼쪽 ×4).
	 * {InputTag.Guard}처럼 입력 태그를 중괄호로 쓰면 지금 할당된 키 이름으로 바뀐다.
	 */
	UPROPERTY(EditAnywhere, Category="Showcase")
	FString KeyText;

	/** 감독 액터 기준 위치(cm)와 방향(도). */
	UPROPERTY(EditAnywhere, Category="Showcase")
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Showcase")
	float Yaw = 0.f;

	/** 한손 스탠스로 보여 준다(아니면 양손). 한 바퀴 시작마다 스탠스를 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Showcase")
	bool bOneHanded = false;

	/** 생성한 나이트에 붙일 액터 태그. 예: ShowcaseRandomIndex=1 = 무작위 몽타주(패링 반격 등) 대신 목록 1번째. */
	UPROPERTY(EditAnywhere, Category="Showcase")
	TArray<FName> SpawnTags;

	/** 한 바퀴 끝난 뒤 제자리로 돌리기 전 기다리는 시간(동작 몽타주가 더 길면 끝날 때까지). 바뀔 수 있는 값. */
	UPROPERTY(EditAnywhere, Category="Showcase", meta=(ClampMin=0, Units="s"))
	float LoopGap = 1.5f;

	UPROPERTY(EditAnywhere, Category="Showcase")
	TArray<FknightShowcaseStep> Steps;
};

/** 묶음 간판(예: 공격 — 대쉬 공격). 감독 기준 위치에 큰 글자 한 줄. */
USTRUCT(BlueprintType)
struct FknightShowcaseSign
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Sign")
	FString Text;

	UPROPERTY(EditAnywhere, Category="Sign")
	FVector Offset = FVector::ZeroVector;
};

UCLASS(meta=(DisplayName="Knight Motion Gallery Director"))
class KNIGHTDEV_API AknightMotionGalleryDirector : public AActor
{
	GENERATED_BODY()

public:
	AknightMotionGalleryDirector();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** '플레이어 콤보' 고르기 목록: 맨 앞 '정해진 콤보', 그 뒤 PlayerComboVariantNames를 '번호: 이름'으로. */
	UFUNCTION()
	TArray<FString> GetPlayerComboOptions() const;

#if WITH_EDITOR
	/** 시뮬레이트로 모든 동작을 돌린다(전시 나이트 소리는 끔). 재생 중이면 멈추고 다시 시작한다. */
	UFUNCTION(CallInEditor, Category="Gallery|Preview", meta=(DisplayName="모든 동작 재생 (소리 끔)"))
	void PlayAllPreview();

	/** PreviewEntry 하나만 소리와 함께 돌리고, 카메라를 그 앞으로 옮긴다. 재생 중이면 멈추고 다시 시작한다. */
	UFUNCTION(CallInEditor, Category="Gallery|Preview", meta=(DisplayName="고른 동작만 재생 (소리 켬)"))
	void PlaySelectedPreview();

	UFUNCTION(CallInEditor, Category="Gallery|Preview", meta=(DisplayName="재생 멈춤"))
	void StopPreview();

private:
	/** 미리보기 시작. 재생 중이면 멈추고 끝난 뒤 시작한다. 카메라 값이 있으면 시작 직전에 뷰포트 카메라를 옮긴다. */
	static void StartPreviewSession(int32 SoloEntry, const FVector* CameraLocation, const FRotator* CameraRotation);
	static void LaunchPendingPreview();
	/** '재생 멈춤'은 기다리던 시작도 취소한다. */
	static void CancelPendingPreview();
public:

	/** PreviewEntry 고르기 목록(Entries의 Title). */
	UFUNCTION()
	TArray<FString> GetEntryTitles() const;
#endif

protected:
#if WITH_EDITORONLY_DATA
	/** '고른 동작만 재생'으로 볼 동작. */
	UPROPERTY(EditAnywhere, Category="Gallery|Preview", meta=(GetOptions="GetEntryTitles"))
	FString PreviewEntry;

	/**
	 * '고른 동작만 재생' 카메라 자리와 보는 곳(나이트 처음 자리 기준: X = 나이트 앞, Y = 오른쪽, Z = 위, cm).
	 * 나이트는 앞으로 최대 12m 나가므로 옆(오른쪽)에서 길 가운데를 본다. 그 나이트의 설명판은 카메라 쪽으로 돌린다. 바뀔 수 있는 값.
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Preview")
	FVector PreviewCameraOffset = FVector(450.f, 1250.f, 330.f);

	UPROPERTY(EditAnywhere, Category="Gallery|Preview")
	FVector PreviewLookOffset = FVector(450.f, 0.f, 170.f);
#endif

	/** 전시용 나이트 클래스(BP_Knight). */
	UPROPERTY(EditAnywhere, Category="Gallery")
	TSubclassOf<APawn> KnightClass;

	UPROPERTY(EditAnywhere, Category="Gallery")
	TArray<FknightShowcaseEntry> Entries;

	UPROPERTY(EditAnywhere, Category="Gallery")
	TArray<FknightShowcaseSign> Signs;

	/** 키 이름 찾기: 입력 태그 → 입력 액션(InputConfig) → 키(MappingContexts). */
	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	TObjectPtr<UknightInputConfig> InputConfig;

	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	TArray<TObjectPtr<UInputMappingContext>> MappingContexts;

	/** 설명판 글꼴(한글이 되는 폰트, 예: F_Knight_PlexKR). */
	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	TObjectPtr<UObject> LabelFont;

	/** 설명판 높이(cm, 나이트가 처음 선 자리 기준)·크기 배율·보는 방향(감독 기준, 180 = 플레이어 시작 자리 쪽). */
	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	float LabelHeight = 290.f;

	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	float LabelScale = 0.35f;

	/** 설명판·간판 방향(감독 기준 도). 빌보드(bBillboardLabels)를 끄면 이 방향으로 고정된다. */
	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	float LabelYaw = 180.f;

	/**
	 * 켜면 설명판·간판이 매 틱 지금 카메라 쪽으로 돈다(좌우만, 위아래로는 기울지 않는다).
	 * 카메라 = 플레이(PIE)면 플레이어 카메라, 시뮬레이트(에디터 버튼)면 에디터 뷰포트 카메라.
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Label")
	bool bBillboardLabels = true;

	/** 맵의 몬스터 AI를 멈춰 허수아비로 둔다. */
	UPROPERTY(EditAnywhere, Category="Gallery|Dummy")
	bool bFreezeMonsters = true;

	/** 몬스터 체력을 계속 채워 죽지 않게 한다(피격 반응은 그대로). */
	UPROPERTY(EditAnywhere, Category="Gallery|Dummy")
	bool bRefillMonsterHealth = true;

	/**
	 * 밀어내기 시험용 몬스터(액터 태그 GalleryPushTest)가 차례로 되풀이할 동작. 몽타주의 첫 애니메이션만 재생한다
	 * (몽타주 노티파이의 판정·소리·이펙트 없이 몸만 움직인다). 동작마다 처음 자리로 되돌린 뒤 재생한다.
	 * 플레이어가 몸 옆에 서 있으면 몸이 덮치면서 밀려난다(밀어내기 설정은 몬스터의 PushOut 컴포넌트).
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Push Test")
	TArray<TObjectPtr<class UAnimMontage>> PushTestMontages;

	/** 한 동작이 끝난 뒤 다음 동작까지 쉬는 시간. */
	UPROPERTY(EditAnywhere, Category="Gallery|Push Test", meta=(ClampMin=0, Units="s"))
	float PushTestRest = 1.5f;

	/**
	 * 플레이어 콤보 후보 이름. 0번째부터 공격 GA 무작위 목록(전시 나이트의 ShowcaseRandomIndex)의 같은 번째와 맞는다.
	 * build_motion_gallery.py가 비교 줄과 같은 순서로 채운다.
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Player Combo")
	TArray<FString> PlayerComboVariantNames;

	/**
	 * 플레이어가 칠 콤보. 고르면 바로 콘솔 knight.Player.ComboVariant를 그 번호로 바꾼다('정해진 콤보' = -1).
	 * 플레이 시작 때도 이 값을 넣고, 플레이가 끝나면 -1로 되돌린다(다른 맵에 남지 않게).
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Player Combo", meta=(DisplayName="플레이어 콤보", GetOptions="GetPlayerComboOptions"))
	FString PlayerComboVariant;

	/**
	 * 플레이어 시작 장비: 플레이를 시작하면(0.3초 뒤) 플레이어 나이트에게만 입힌다. '(기본)'이면 기본 장비 그대로.
	 * 칸마다 그 부위 파츠만 '표시 이름 (에셋 이름)'으로 고를 수 있다(워크벤치·정비소처럼 부위별 목록).
	 * 전시 나이트는 바꾸지 않는다. 적재 한도를 넘으면 그 파츠는 입지 않는다(경고).
	 * build_motion_gallery.py로 맵을 다시 만들면 감독을 새로 놓으므로 다시 골라야 한다.
	 */
	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="무기", GetOptions="GetPlayerStartWeaponOptions"))
	FString PlayerStartWeapon;

	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="머리", GetOptions="GetPlayerStartHeadOptions"))
	FString PlayerStartHead;

	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="몸", GetOptions="GetPlayerStartTorsoOptions"))
	FString PlayerStartTorso;

	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="팔", GetOptions="GetPlayerStartArmsOptions"))
	FString PlayerStartArms;

	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="다리", GetOptions="GetPlayerStartLegsOptions"))
	FString PlayerStartLegs;

	/** 켜면 플레이어가 양손 자세로 시작한다(장비를 입힌 뒤 자세 바꾸기 입력을 한 번 누른다). */
	UPROPERTY(EditAnywhere, Category="Gallery|Player Start", meta=(DisplayName="양손 자세로 시작"))
	bool bPlayerStartTwoHanded = false;

	/** 플레이어 시작 장비 칸의 고르기 목록: '(기본)' + 그 부위 파츠의 '표시 이름 (에셋 이름)'. */
	UFUNCTION()
	TArray<FString> GetPlayerStartWeaponOptions() const;
	UFUNCTION()
	TArray<FString> GetPlayerStartHeadOptions() const;
	UFUNCTION()
	TArray<FString> GetPlayerStartTorsoOptions() const;
	UFUNCTION()
	TArray<FString> GetPlayerStartArmsOptions() const;
	UFUNCTION()
	TArray<FString> GetPlayerStartLegsOptions() const;

private:
	/** 플레이어 시작 장비·자세를 플레이어 나이트에게 적용한다(BeginPlay 0.3초 뒤). */
	void ApplyPlayerStart();
	/** 자세 바꾸기 입력을 뗀다(누른 뒤 잠깐 있다가). */
	void ReleasePlayerStanceInput();
	/** PlayerComboVariant → 무작위 목록 번호(정해진 콤보·못 찾음 = -1). */
	int32 GetPlayerComboVariantIndex() const;
	/** 콘솔 knight.Player.ComboVariant를 Index로(콘솔에서 넣은 것과 같은 우선순위). */
	static void ApplyPlayerComboVariant(int32 Index);

	enum class EPhase : uint8 { Starting, Stance, Steps, Gap };

	/** 생성한 전시 나이트 하나의 진행 상태. */
	struct FRunner
	{
		int32 EntryIndex = INDEX_NONE;
		TWeakObjectPtr<APawn> Pawn;
		TWeakObjectPtr<UknightGalleryLabelWidget> Label;
		FTransform Start;
		EPhase Phase = EPhase::Starting;
		int32 StepIndex = INDEX_NONE;
		double PhaseEndTime = 0.0;
		/** Tap 단계의 뗄 시각과 입력. 0이면 없음. */
		double TapReleaseTime = 0.0;
		FGameplayTag TapTag;
		TArray<FGameplayTag> HeldTags;
		bool bMoving = false;
		bool bKeepMoving = false;
		FVector MoveWorldDirection = FVector::ZeroVector;
		/** 이번 바퀴에 재생된 몽타주 이름(순서대로)과, 설명판에 보이는 지난 바퀴 목록. */
		TWeakObjectPtr<const UObject> LastMontage;
		TArray<FString> LoopMontages;
		TArray<FString> ShownMontages;
		FString KeyLine;
		/** 한 바퀴(단계)가 끝난 시각. 동작(몽타주)이 길면 LoopGap 뒤에도 끝날 때까지 기다리는 기준. */
		double GapStartTime = 0.0;
	};

	void SpawnRunners();
	/** 설명판 하나를 감독에 붙여 WorldLocation에 고정한다(나이트를 따라가지 않음). */
	UknightGalleryLabelWidget* MakeBoard(const FVector& WorldLocation, float WorldYaw, int32 LineCount, int32 TitleSize, int32 LineSize);
	/** bBillboardLabels: 모든 판을 지금 카메라 쪽으로 돌린다. */
	void FaceBoardsToCamera();
	/** 지금 화면을 그리는 카메라 위치(플레이어 카메라, 시뮬레이트면 에디터 뷰포트). 못 찾으면 false. */
	bool GetViewLocation(FVector& OutLocation) const;
	void TickRunner(FRunner& Runner, float DeltaSeconds, double Now);
	void BeginStep(FRunner& Runner, const FknightShowcaseStep& Step, double Now);
	/** 단계가 끝날 때: 이어 가지 않는 이동이면 멈춘다(bForce면 이어 가는 이동도). */
	void EndCurrentStep(FRunner& Runner, bool bForce = false);
	void ReleaseAll(FRunner& Runner);
	void ResetToStart(FRunner& Runner);
	void UpdateLabel(FRunner& Runner) const;
	/** 입력 태그 → 지금 할당된 키 이름(한글). 못 찾으면 태그 끝 이름. */
	FString GetKeyName(const FGameplayTag& InputTag) const;
	/** 설명판 셋째 줄(키). */
	FString BuildKeyLine(const FknightShowcaseEntry& Entry) const;
	/** 전시 표시(흔들림·히트 스톱 끔)와, 고른 동작만 재생이 아니면 소리 끔 표시를 붙인다. */
	void AddShowcaseTags(AActor& Actor) const;
	/**
	 * 나이트 태그로 모습을 바꾼다(비교 전시용). build_motion_gallery.py가 SpawnTags에 넣는다.
	 * - ShowcaseAnimClass=<애니 BP 클래스 경로>: 본체 메시의 애니 BP를 바꾼다(복제한 시험용 ABP).
	 * - ShowcaseAnimVector=<변수 이름>=X,Y,Z: 그 애니 BP의 벡터 변수 값을 넣는다(예: 양손 왼손 위치).
	 * - ShowcaseEquip=<파츠 정의 경로>: 그 파츠(무기 등)를 입힌다.
	 * - ShowcaseWeaponMesh=<스태틱 메시 경로>: 오른손(weapon_r)에 붙은 무기 메시를 이것으로 바꾼다(손잡이를 고친 시험 메시).
	 */
	void ApplyShowcaseSetupTags(APawn& Pawn) const;
	/**
	 * 나이트 태그로 어빌리티를 바꿔 끼운다(적용 전·후 비교 전시용). 어빌리티를 받은 뒤(Starting 단계) 한 번 부른다.
	 * - ShowcaseAbility=<바꿀 어빌리티 클래스 이름>><새 어빌리티 클래스 경로>
	 *   예) ShowcaseAbility=GA_Knight_RunAttack_C>/Game/Knight/Abilities/Compare/GA_Knight_RunAttack_RateFix.GA_Knight_RunAttack_RateFix_C
	 *   같은 레벨·입력 태그(동적 태그)를 그대로 옮겨 새 클래스로 다시 준다.
	 */
	void SwapShowcaseAbilities(APawn& Pawn) const;
	/** 가장 가까운 살아 있는 몬스터(플레이어용 허수아비는 뺀다). */
	AActor* FindNearestMonster(const FVector& From) const;
	void TickMonsters();
	/** 밀어내기 시험용 몬스터에게 다음 동작을 시킨다. */
	void TickPushTest();

	/** 밀어내기 시험용 몬스터의 액터 태그(build_motion_gallery.py가 붙인다). 전시 나이트의 대상으로 고르지 않는다. */
	inline static const FName PushTestTag = TEXT("GalleryPushTest");
	TMap<TWeakObjectPtr<AActor>, FTransform> PushTestStarts;
	double PushTestNextTime = 0.0;
	int32 PushTestIndex = 0;

	/** 플레이어가 치는 허수아비 잔열의 액터 태그(build_motion_gallery.py가 붙인다). 전시 표시를 붙이지 않고 대상으로 고르지도 않는다. */
	inline static const FName PlayerDummyTag = TEXT("GalleryPlayerDummy");

	TArray<FRunner> Runners;
	/** 만든 설명판·간판(빌보드로 돌린다). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidgetComponent>> Boards;
	/** 에디터 '고른 동작만 재생'일 때 그 동작 번호(아니면 INDEX_NONE = 전부). */
	int32 SoloEntryIndex = INDEX_NONE;
	FTimerHandle SpawnTimer;
	FTimerHandle MonsterTimer;
	FTimerHandle PlayerStartTimer;
};
