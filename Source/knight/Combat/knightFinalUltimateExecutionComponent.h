// 최후 궁극기 노심 찌르기·처형 연출
//
// 게임 모드가 승인한 상호작용(OnUltimateInteractionRequested)을 받아 나이트 쪽 연출을 재생하고, 상호작용 범위를 바닥에 표시한다.
//   1. 노심 찌르기(잔열 1~2회차): 옆면 컷 + 찌르기 몽타주 + 타격 순간 히트스톱·슬로모션. 끝나면 CoreStabReturnBlendTime 동안
//      플레이어 카메라로 돌아가고 게임 모드에 알린다.
//   2. 처형: 프로필(잔열·잔향·흑관·기본)의 MotionSteps·Impacts·Cuts를 시간표대로 재생한다.
//   3. 처형 여운: 시간표가 끝나면 게임 모드에 알려 보스를 쓰러뜨리고, 컷을 끊지 않고 여운 컷(Finale)으로 이어
//      쓰러지는 보스를 나이트 등 뒤에서 보여 준다. 여운 컷이 끝나면 쓰러진 보스를 바라보는 플레이어 카메라로 블렌드한다.
//   보스 반응: 처형은 피해를 주지 않아 평소 피격 반응이 없으므로, 프로필 BossReactions 시간표대로 보스에
//      방향별 덧셈 움찔(MonsterDefinition::HitFlinch를 평소보다 세게)과 피격 목소리를 건다. 마지막 일격은 BossPhysicsBone 아래(목·머리)를
//      물리로 쳐서 크게 꺾었다가 애니메이션으로 돌아온다(물리 애니메이션 모터로 원래 자세를 따라가게 한다).
//      처형이 끝나거나 취소되면 게임 모드에 알리기 전에 물리를 바로 돌려 놓는다(흑관 사망 래그돌과 겹치지 않게).
//   처형 자리: 프로필에 ExecutionSpotBone이 있으면 처형 대기 동안 그 부위 앞 한 자리에 바닥 표시를 띄우고, 그 원 안에서만
//      F를 받는다(게임 모드 GetAvailableUltimateInteraction이 GetExecutionSpot을 본다). 처형은 그 자리에서 바로 시작해
//      컷이 바뀌어도 순간이동이 거의 없다. 비우면 보스 주변 어디서든 F를 받고 가장 가까운 몸통에 붙는다.
//   가드 반격·힘겨루기: 프로필 BossMotions로 보스가 평소 공격 몽타주로 반격하고(HoldAtPosition에서 멈춰 누른다),
//      나이트는 MotionSteps의 가드 몽타주를 HoldAtPosition에서 멈춰 버틴다. Struggle 구간 동안 나이트가 밀렸다가 되찾고(KnightPushback),
//      떨리며(Tremble*), 멈춘 두 몽타주가 그 흐름대로 앞뒤로 흔들리고(MontageStrain), 칼과 보스 공격 부위가 맞물린 자리에서
//      불꽃이 튄다(Spark*). 끝나면 다음 스텝(밀쳐 내기·반격)과 Impacts의 슬로모션으로 마지막 일격을 잇는다.
//   투사체: 프로필 Projectiles로 보스 부위(입)와 나이트 칼날 사이를 날아가는 이펙트(던진 화염구, 칼에 튕겨 되돌아가는 화염구)를
//      시간표대로 띄운다. 도착점은 매 틱 다시 구해 움직이는 칼·머리를 따라가고, 도착 순간의 히트스톱·흔들림은 같은 시각의 Impacts로 건다.
//   그로기식 연출: 프로필 Approach*로 정한 구간 동안 게임 속도를 늦추고(화면 가장자리 당김·먹먹한 소리·색 빼기(흑백), 플레이어 카메라면 줌) 채찍처럼 풀며,
//      타격(Impacts)의 ImpactCueTag·ReleaseCueTag·bSlowMotionRamp·ZoomPunch*·ColorBurst*로 그로기 타격처럼 번개·멈춤·충격파·점점 빨라지는 슬로와
//      흑백에서 색이 터지는 화면을 낸다. 화면 색은 컷 카메라에도 걸리도록 나이트에 붙인 경계 없는 포스트 프로세스로 바꾼다.
//   기 모으기(차지): 프로필 Charge*로 돌진하기 전 칼을 뒤로 뺀 채 기를 모은다. 강공격 차지처럼 칼날에 이펙트를 감고(칼날 소켓 가운데·길이)
//      발밑 오라와 차지 소리를 내다가, 풀차지 순간 칼날 섬광·소리·흔들림을 내고, 해방과 함께 돌진하며, 칼이 닿는 순간 칼날 기운이 사라진다.
//   보스 몸 밑으로 통과하기: 스텝의 bWarpThroughBoss를 켜면 그 스텝을 시작할 때 보스 기준 통과 지점(WarpThroughPoint)을 지나
//      WarpThroughDistance만큼 더 간 자리를 워프 목표(AttackTarget)로 정해, 몽타주의 돌진이 보스 배 밑을 곧게 지나 등 뒤로 빠져나간다.
//      WarpThroughDistance가 0이면 그 지점에서 멈춘다(잔향 심장 꿰뚫기처럼 보스 기준으로 정한 자리까지 파고들 때).
//      bIgnoreBossCollision을 켠 스텝부터는 나이트 캡슐이 보스에 막히지 않고, 보스 몸의 밀어내기도 멈춰 길에서 밀려나지 않는다.
//      돌진으로 타격 자리에서 벗어난 뒤의 스텝은 bReturnToStrikeStand를 꺼서 지금 자리에서 이어 간다.
//   뒤늦은 폭발: Impacts의 EffectBossBone으로 나이트가 떠난 뒤 보스 몸의 뼈 자리에서 이펙트·큐를 터뜨린다.
//      터지기 전 정적은 프로필 Hush*로 만든다(슬로 때와 같은 색 빼기·먹먹한 소리를 정상 속도로 걸었다가 터지는 순간 바로 푼다).
// 조절(BP_Knight → FinalUltimateExecution): 보스별 프로필의 Finale(FinaleSeconds·FinaleShot·FinaleSlowMotion*),
//   처형 자리(ExecutionSpotBone·ExecutionSpotRadius), 보스 반응(BossReactions·BossHitVoice·BossFinalVoice·BossPhysicsBone),
//   그로기식 연출(Approach*, 컴포넌트 ApproachMuffledClasses 등), 기 모으기(Charge*),
//   보스 몸 밑으로 통과하기(스텝 bWarpThroughBoss·WarpThroughPoint·WarpThroughDistance·bIgnoreBossCollision·bReturnToStrikeStand), 정적(Hush*),
//   노심 찌르기 CoreStab* 값.
//   여운 컷 구도 스타일은 knightFinalUltimateCameraComponent.cpp ResolveCinematicCutStyle의 "_Finale".
// 확인: 출력 로그 LogknightCombat의 "final ultimate execution" 줄("execution spot"·"boss reaction"·"charge"·"warp through"·"hush"·finale 포함),
//   LogknightCamera의 "Exec_*_Finale" 컷. 콘솔 knight.FinalUltimate.BossReaction 0으로 보스 반응만 끈다(비교용).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "GameplayTagContainer.h"
#include "Camera/knightFinalUltimateCameraComponent.h"
#include "Monster/knightMonsterDiveEffects.h"
#include "Raid/knightRaidTypes.h"
#include "knightFinalUltimateExecutionComponent.generated.h"

class ULineBatchComponent;
class UNiagaraComponent;
class APawn;
class UAnimMontage;
class UNiagaraSystem;
class USoundBase;
class USoundClass;
class USoundMix;
class UAudioComponent;
class UMeshComponent;
class UPointLightComponent;
class UPostProcessComponent;
class USkeletalMeshComponent;
class UPhysicalAnimationComponent;
class UknightAbilitySystemComponent;
class UknightFinalUltimateCameraComponent;
class UknightMonsterPushOutComponent;

/** 처형 컷씬 안의 개별 카메라 컷. */
USTRUCT(BlueprintType)
struct FknightExecutionCut
{
	GENERATED_BODY()

	/** 처형 시작 후 이 컷으로 전환할 시점(게임 시간, 초). 0이면 시작과 동시에 사용. */
	UPROPERTY(EditAnywhere, Category="Cut", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 이 컷의 카메라 구도(BlendIn=0이면 이전 컷에서 즉시 하드컷 전환). */
	UPROPERTY(EditAnywhere, Category="Cut")
	FknightFinalUltimateShot Shot;
};

/** 처형 컷씬 안에서 순서대로 이어지는 나이트 동작 스텝(선제 연격 → 기합·차지 → 최후 일격). */
USTRUCT(BlueprintType)
struct FknightExecutionMotionStep
{
	GENERATED_BODY()

	/** 처형 시작 후 이 몽타주를 시작할 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 양손검(기본) 몽타주(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Motion")
	TObjectPtr<UAnimMontage> Montage2H;

	/** 한손검 자세 우선 몽타주(비어 있으면 Montage2H 사용). */
	UPROPERTY(EditAnywhere, Category="Motion")
	TObjectPtr<UAnimMontage> Montage1H;

	/** 재생 배속. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0.1, ClampMax=4))
	float PlayRate = 1.f;

	/** 몽타주를 이 위치(몽타주 초)부터 재생한다. 반격 몽타주의 예비 동작을 건너뛰고 바로 휘두를 때 쓴다. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, Units="s"))
	float StartPosition = 0.f;

	/** 한손검 몽타주를 쓸 때의 시작 위치(몽타주 초). 음수면 StartPosition을 쓴다(한손·양손 타격 시각을 맞출 때). */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(Units="s"))
	float StartPosition1H = -1.f;

	/** 몽타주가 이 위치(몽타주 초)에 닿으면 다음 스텝이 시작될 때까지 그 자세로 멈춘다(가드로 막고 버티는 자세). 음수면 멈추지 않는다. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(Units="s"))
	float HoldAtPosition = -1.f;

	/** 스텝 시작 시 나이트 방향을 보스 쪽으로 다시 맞춘다. */
	UPROPERTY(EditAnywhere, Category="Motion")
	bool bFaceBoss = true;

	/**
	 * 스텝을 시작할 때 처형 시작 때 정한 타격 자리에서 보스 반대쪽으로 이만큼 물러선 자리로 옮기고, 그 자리로 워프한다.
	 * 무너지며 나이트 쪽으로 다가온 보스 머리 위로 도약해 올라서지 않게 할 때 쓴다. 하드컷과 같은 시각에 두면 옮기는 순간이 보이지 않는다.
	 * 0이면 옮기지 않는다(보스 부위와 맞물린 힘겨루기 뒤에는 쓰지 않는다).
	 */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(ClampMin=0, Units="cm"))
	float StandBackDistance = 0.f;

	/**
	 * 스텝을 시작할 때 이전 스텝의 루트 모션으로 타격 자리에서 밀렸으면 타격 자리로 되돌린다.
	 * 끄면 지금 자리에서 그대로 이어 간다(밀쳐 낸 뒤·돌진해 지나간 뒤의 스텝).
	 */
	UPROPERTY(EditAnywhere, Category="Motion")
	bool bReturnToStrikeStand = true;

	/**
	 * 보스 몸 밑으로 통과하기: 스텝을 시작할 때 워프 목표(AttackTarget)를 보스 너머로 정한다. 지금 나이트 자리에서 WarpThroughPoint(보스 기준)를
	 * 지나는 곧은 길로 WarpThroughDistance만큼 더 간 자리가 목표다. 나이트는 그 길을 보고, 몽타주(모션 워핑 AttackTarget 창)의 돌진이 그 자리까지 간다.
	 * 끄면 타격 자리를 워프 목표로 둔다.
	 */
	UPROPERTY(EditAnywhere, Category="Motion|Warp")
	bool bWarpThroughBoss = false;

	/** 지나갈 지점(보스 액터 기준 cm, X = 앞, Y = 오른쪽). 뒷다리 사이처럼 몸이 빠져나갈 틈에 둔다. */
	UPROPERTY(EditAnywhere, Category="Motion|Warp", meta=(EditCondition="bWarpThroughBoss"))
	FVector2D WarpThroughPoint = FVector2D::ZeroVector;

	/** 지나갈 지점에서 같은 방향으로 더 가서 멈출 거리. 0이면 그 지점에서 멈춘다. */
	UPROPERTY(EditAnywhere, Category="Motion|Warp", meta=(ClampMin=0, Units="cm", EditCondition="bWarpThroughBoss"))
	float WarpThroughDistance = 600.f;

	/**
	 * 이 스텝부터 처형이 끝날 때까지 나이트 캡슐이 보스(캡슐)에 막히지 않게 하고, 보스 몸이 나이트를 밖으로 밀어내는
	 * 컴포넌트(UknightMonsterPushOutComponent)도 멈춘다. 큰 보스의 몸 밑으로 돌진할 때 켠다.
	 */
	UPROPERTY(EditAnywhere, Category="Motion|Warp")
	bool bIgnoreBossCollision = false;

	/** 몽타주가 비어 있을 때 현재 재생 중인 나이트 몽타주를 이 시간(초)으로 부드럽게 내려 기본 대기(Idle) 자세로 돌려놓는다. 음수면 건드리지 않는다. */
	UPROPERTY(EditAnywhere, Category="Motion", meta=(Units="s"))
	float StopBlendOut = -1.f;
};

/** 처형 중 보스가 재생하는 몽타주 한 개(가드에 막히는 반격 공격·밀쳐져 휘청임 등). */
USTRUCT(BlueprintType)
struct FknightExecutionBossMotion
{
	GENERATED_BODY()

	/** 처형 시작 후 이 몽타주를 시작할 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 보스 몽타주(비어 있으면 생략). 평소 공격 몽타주를 그대로 쓴다(처형 중에는 공격 능력이 없어 피해를 주지 않는다). */
	UPROPERTY(EditAnywhere, Category="Boss Motion")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0.1))
	float PlayRate = 1.f;

	/** 이 위치(몽타주 초)부터 재생한다. */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(ClampMin=0, Units="s"))
	float StartPosition = 0.f;

	/** 이 위치(몽타주 초)에 닿으면 다음 보스 몽타주가 시작될 때까지 멈춰 누른다(칼에 막힌 공격). 음수면 멈추지 않는다. */
	UPROPERTY(EditAnywhere, Category="Boss Motion", meta=(Units="s"))
	float HoldAtPosition = -1.f;

	/** 몽타주 루트 모션을 끄고 제자리에서 재생한다(돌진하는 공격이 나이트를 밀고 들어가지 않게). */
	UPROPERTY(EditAnywhere, Category="Boss Motion")
	bool bDisableRootMotion = true;

	/**
	 * 이 몽타주를 시작할 때 보스 몸을 나이트 쪽으로 돌려세운다.
	 * 쓰러진 자세에서 머리가 몸통 뒤에 놓인 보스(잔향)는 머리 앞 처형 자리의 나이트가 등 뒤에 있어,
	 * 서서 하는 몽타주를 그대로 재생하면 나이트에게 등을 보이며 일어선다. 컷이 바뀌는 시각에 두면 도는 순간이 보이지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Boss Motion")
	bool bFaceKnight = false;
};

/** 처형 중 보스의 공중 고도 전환 방식(UknightMonsterHoverComponent::SetAirborne). */
UENUM(BlueprintType)
enum class EknightExecutionAirborneMode : uint8
{
	Keep,
	Rise,
	Descend
};

/** 처형 중 보스의 수평 이동·공중 고도·돌진 이펙트 구간(이륙 후퇴 → 공중 날개 접기 → 고속 몸통박치기 돌진). */
USTRUCT(BlueprintType)
struct FknightExecutionBossMove
{
	GENERATED_BODY()

	/** 처형 시작 후 이 이동 구간을 시작할 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 이동 시간(게임 시간, 초). 0이면 즉시 적용. */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(ClampMin=0, Units="s"))
	float Duration = 0.f;

	/** 처형 시작 위치에서 나이트 반대쪽(뒤)으로 물러날 목표 거리(cm). 0이면 원래 자리, 양수면 뒤쪽 자리. */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(Units="cm"))
	float TargetBackDistance = 0.f;

	/** 이동 가감속 곡선(0 이하: 부드러운 SmoothStep, 1: 등속, 1 미만: 초반 폭발 가속, 1 초과: 후반 가속). */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(ClampMin=0, ClampMax=5))
	float EaseInExponent = 0.f;

	/** 이동 중 보스가 옆(나이트 쪽 기준 우측)으로 휘어 날아오는 선회 호 폭(cm). 0이면 직선, 값이 있으면 사인 호로 역동적인 급강하 궤적을 만든다. */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(ClampMin=-600, ClampMax=600, Units="cm"))
	float LateralArcOffset = 0.f;

	/** 이 구간 시작 시 보스 HoverComponent의 공중 고도를 올리거나 내린다. */
	UPROPERTY(EditAnywhere, Category="Boss Move")
	EknightExecutionAirborneMode AirborneMode = EknightExecutionAirborneMode::Keep;

	/** 공중 고도 전환 시간(초). 0 이하이면 Duration을 쓴다. */
	UPROPERTY(EditAnywhere, Category="Boss Move", meta=(ClampMin=0, Units="s"))
	float AirborneBlendSeconds = 0.f;

	/** 구간 시작·끝 시 보스 메시의 상하 기울기(Pitch, 도). 음수면 머리를 아래로 숙여 급강하하고, 양수면 기수를 들어 올린다. */
	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=-60, ClampMax=60, Units="deg"))
	float MeshPitchStart = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=-60, ClampMax=60, Units="deg"))
	float MeshPitchEnd = 0.f;

	/** 구간 시작·끝 시 보스 메시의 좌우 뱅크 기울기(Roll, 도). 급강하 중 역동적인 선회 기울기를 만든다. */
	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=-60, ClampMax=60, Units="deg"))
	float MeshRollStart = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=-60, ClampMax=60, Units="deg"))
	float MeshRollEnd = 0.f;

	/** 고속 돌진 중 공력 진동 세기(도)와 진동수(Hz). 0이면 끔. */
	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=0, ClampMax=15, Units="deg"))
	float MeshWobbleDegrees = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=0, ClampMax=60, Units="Hz"))
	float MeshWobbleFrequency = 20.f;

	/** 구간 전환 시 메시 기수·뱅크 각도가 목표 각도로 붙는 보간 속도(초당 보간 계수). */
	UPROPERTY(EditAnywhere, Category="Boss Move|Attitude", meta=(ClampMin=1, ClampMax=60))
	float MeshAttitudeBlendSpeed = 24.f;

	/** 구간 시작 시 프로필 DiveEffects의 날개 접기 예고(StartFold)를 켠다. */
	UPROPERTY(EditAnywhere, Category="Boss Move|DiveFX")
	bool bStartDiveFold = false;

	/** 구간 시작 시 프로필 DiveEffects의 고속 돌진 연출(StartDive: 소닉붐·압축 파면·바람 줄기·궤적·물보라)을 켠다. */
	UPROPERTY(EditAnywhere, Category="Boss Move|DiveFX")
	bool bStartDiveEffects = false;

	/** 구간이 끝날 때 프로필 DiveEffects를 정리한다(FinishDive). */
	UPROPERTY(EditAnywhere, Category="Boss Move|DiveFX")
	bool bFinishDiveEffectsOnEnd = false;

	/** 구간 시작 시 화면 왜곡 충격파(RoarShockwave) 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Boss Move|DiveFX", meta=(ClampMin=0, ClampMax=3))
	float LaunchScreenShockwave = 0.f;

	/** 켜면 이동 중 보스 몸을 나이트 쪽으로 바라보게 유지한다. */
	UPROPERTY(EditAnywhere, Category="Boss Move")
	bool bFaceKnight = true;
};

/** 가드로 막은 보스 공격과 칼이 맞물려 밀고 밀리는 힘겨루기 구간. */
USTRUCT(BlueprintType)
struct FknightExecutionStruggle
{
	GENERATED_BODY()

	/** 맞물리는 순간과 나이트가 밀쳐 내는 순간(처형 시작 기준 게임 시간, 초). 끝이 시작보다 작거나 같으면 힘겨루기가 없다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float EndTime = 0.f;

	/** 칼에 맞물리는 보스 부위(본·소켓 이름, 예: 입). 불꽃 위치와 나이트 자리를 이 부위 기준으로 잡는다. 비우면 칼 가운데에서 튀고 자리는 옮기지 않는다. */
	UPROPERTY(EditAnywhere, Category="Struggle")
	FName ContactBone;

	/** 맞물리는 순간 나이트가 ContactBone에서 떨어져 설 수평 거리. 0이면 자리를 옮기지 않는다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float ContactStandOff = 0.f;

	/** 맞물리기 전 이 시간 동안 그 자리로 미끄러진다(공격이 다가오는 만큼 받쳐 서는 발걸음). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float ApproachSeconds = 0.3f;

	/** 힘겨루기 동안 나이트가 밀려나는 최대 거리. PushPeakProgress에서 가장 깊고, 구간 끝에는 PushEndAmount만큼 되밀어 낸다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float KnightPushback = 25.f;

	/** 나이트가 가장 깊이 밀리는 시점(구간 비율). 그 뒤로는 되밀어 내며 EndTime의 밀쳐 내기로 이어진다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0.05, ClampMax=0.95))
	float PushPeakProgress = 0.65f;

	/** 밀릴 때의 감속 지수(1이면 일정한 속도, 클수록 처음에 크게 밀리고 정점 근처에서 버틴다). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=1, ClampMax=6))
	float PushEaseExponent = 1.6f;

	/** 구간 끝에서 되밀어 낸 정도(KnightPushback 배율). 음수면 처음 자리보다 앞으로 밀고 나간다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=-1, ClampMax=1))
	float PushEndAmount = -0.25f;

	/** 되밀기 가속 지수(1이면 일정한 속도, 클수록 끝에 몰아서 밀어 낸다). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=1, ClampMax=6))
	float PushReturnEaseExponent = 2.0f;

	/** 버티며 떨리는 크기와 빠르기. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="cm"))
	float TrembleDistance = 2.5f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="Hz"))
	float TrembleFrequency = 10.f;

	/** 멈춘 나이트·보스 몽타주를 밀고 밀리는 흐름에 맞춰 앞뒤로 흔드는 양(몽타주 초). 보스가 누를수록 두 몽타주가 앞으로 간다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, Units="s"))
	float MontageStrain = 0.05f;

	/** MontageStrain에 떨림을 섞는 비율(0이면 밀렸다 되찾는 큰 흐름만, 1이면 떨림도 같은 크기로). */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0, ClampMax=1))
	float MontageTremble = 0.35f;

	/** 떨림 크기 배율: 밀리기 전과 가장 깊이 밀렸을 때(그 사이는 밀린 정도대로). 밀릴수록 더 크게 떨며 버틴다. */
	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0))
	float TrembleScaleStart = 0.75f;

	UPROPERTY(EditAnywhere, Category="Struggle", meta=(ClampMin=0))
	float TrembleScalePeak = 1.3f;

	/** 맞물린 자리에서 SparkInterval마다 튀는 불꽃과 갈리는 소리(비어 있으면 생략), 그때마다 카메라 흔들림. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX")
	TObjectPtr<UNiagaraSystem> SparkEffect;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.01))
	float SparkEffectScale = 0.7f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX")
	TObjectPtr<USoundBase> SparkSound;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=2))
	float SparkVolume = 0.4f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.05, Units="s"))
	float SparkInterval = 0.3f;

	/** 구간 끝에서의 불꽃 간격 배율. SparkInterval에서 이 배율까지 점점 좁혀 밀쳐 내기 직전 긴장을 끌어올린다. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0.1, ClampMax=2))
	float SparkIntervalEndScale = 0.52f;

	/** 불꽃 간격과 크기를 무작위로 흔드는 비율(0이면 일정, 0.4면 ±40%). 같은 박자·크기로 튀면 깜빡이는 섬광처럼 보인다. */
	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=0.9))
	float SparkIntervalJitter = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=0.9))
	float SparkScaleJitter = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle|FX", meta=(ClampMin=0, ClampMax=2))
	float SparkShake = 0.18f;

	/** 힘겨루기 동안 보스 본체가 나이트 쪽으로 밀고 들어왔다 되밀리는 최대 거리(cm). 0이면 보스 위치는 고정한다. */
	UPROPERTY(EditAnywhere, Category="Struggle|Boss", meta=(ClampMin=0, Units="cm"))
	float BossPushDistance = 0.f;

	/** 힘겨루기 동안 보스 본체가 힘을 주며 떨리는 진폭(cm). */
	UPROPERTY(EditAnywhere, Category="Struggle|Boss", meta=(ClampMin=0, Units="cm"))
	float BossTrembleDistance = 0.f;

	/** 힘겨루기 동안 보스 메시가 밀어붙이며 숙이는 상하 기울기(도). 음수면 아래로 눌러 찍고 되밀릴 때 풀린다. */
	UPROPERTY(EditAnywhere, Category="Struggle|Boss", meta=(ClampMin=-30, ClampMax=30, Units="deg"))
	float BossPitchStrain = 0.f;

	/** 힘겨루기 동안 보스 메시가 날개·몸통을 좌우로 비틀며 몸부림치는 기울기(도)와 진동수(Hz). */
	UPROPERTY(EditAnywhere, Category="Struggle|Boss", meta=(ClampMin=0, ClampMax=30, Units="deg"))
	float BossRollThrash = 0.f;

	UPROPERTY(EditAnywhere, Category="Struggle|Boss", meta=(ClampMin=0, ClampMax=20, Units="Hz"))
	float BossThrashFrequency = 2.4f;
};

/** 처형 컷씬 안의 개별 타격·차지 연출 이벤트(예비 타격·차지 점화·최후 대폭발). */
USTRUCT(BlueprintType)
struct FknightExecutionImpactEvent
{
	GENERATED_BODY()

	/** 처형 시작 후 이 연출을 터뜨릴 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float TriggerTime = 0.f;

	/** 히트스톱 길이(초). 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float HitStop = 0.f;

	/** 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 1.f;

	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.f;

	/** 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 0.f;

	/** 흰 섬광 알파(0이면 끔)와 페이드 길이(초). */
	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0, ClampMax=1))
	float FlashAlpha = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact", meta=(ClampMin=0.05, Units="s"))
	float FlashDuration = 0.22f;

	/** 주 타격·차지 이펙트(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(ClampMin=0.01))
	float EffectScale = 1.5f;

	/** 보조 이펙트(지면 균열·물보라 등 2중 연출용, 비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<UNiagaraSystem> SecondaryEffect;

	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(ClampMin=0.01))
	float SecondaryEffectScale = 1.5f;

	/** 켜면 보스 타격 지점이 아니라 나이트 몸에서 이펙트를 띄운다(부스터 점화·차지용). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	bool bSpawnEffectOnPlayer = false;

	/**
	 * 켜면 칼날이 보스에 닿는 자리에서 이펙트를 띄운다. 힘겨루기 중에는 칼날과 맞물린 보스 부위(Struggle.ContactBone) 사이,
	 * 그 밖(강베기·반격 일섬)에는 칼날에 가장 가까운 보스 몸 표면(날이 파고드는 자리)이다. 끄면 타격 부위 표면 앞에서 띄운다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	bool bSpawnEffectAtBladeContact = false;

	/**
	 * 비우지 않으면 이 보스 뼈·소켓 자리에서 이펙트·소리·큐를 낸다(나이트가 떠난 뒤 갈라진 몸이 뒤늦게 터질 때).
	 * 멀리서 보이는 폭발이라 EffectScale·SecondaryEffectScale을 줄이지 않고 그대로 쓴다. 보조 이펙트는 그 뼈 바로 아래 바닥에 둔다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	FName EffectBossBone;

	/**
	 * 켜면 나이트의 칼끝 자리에서 이펙트·소리를 낸다(칼을 바닥이나 수면에 내리꽂을 때). 칼끝이 바닥 밑에 있으면 바닥 위로 올려 띄운다.
	 * EffectScale·SecondaryEffectScale을 줄이지 않고 그대로 쓴다. 보조 이펙트는 칼끝 바로 아래 바닥에 둔다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	bool bSpawnEffectAtBladeTip = false;

	/** 보조 이펙트를 바닥에서 띄우는 높이. 발이 잠기는 물 위에서는 바닥이 수면 아래라, 수면에 보이게 하려면 물 깊이만큼 올린다. */
	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(Units="cm"))
	float SecondaryEffectHeight = 0.f;

	/** 보조 이펙트를 이만큼 더 돌려 놓는다(이펙트 기준). 앞을 보고 세로로 서는 고리를 Pitch 90으로 눕히면 수면에 퍼지는 파문이 된다. */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	FRotator SecondaryEffectRotation = FRotator::ZeroRotator;

	/** 이 순간 재생할 효과음(비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Impact|FX")
	TObjectPtr<USoundBase> Sound;

	/** 효과음 크기 배율. */
	UPROPERTY(EditAnywhere, Category="Impact|FX", meta=(ClampMin=0))
	float SoundVolume = 1.f;

	/**
	 * 맞은 보스 몸이 나이트 반대쪽으로 밀리는 거리. 히트스톱 동안에는 BossShoveFreezeAmount만큼만 밀린 채 떨다가, 멈춤이 풀리는 순간
	 * BossShovePushSeconds 만에 끝까지 밀려나고 BossShoveReturnSeconds 동안 제자리로 돌아온다(모두 게임 시간). 0이면 밀지 않는다.
	 * 보스 액터가 아니라 메시만 옮기며, 컷이 바뀌면 바로 제자리로 돌린다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=0, Units="cm"))
	float BossShoveDistance = 0.f;

	/** 밀리는 동안 맞은 쪽(머리)이 들려 올라가는 각도. 음수면 바닥으로 눌린다. */
	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=-20, ClampMax=20, Units="deg"))
	float BossShoveLift = 0.f;

	/** 밀리는 동안 몸이 옆으로 돌아가는 각도. 양수면 위에서 볼 때 시계 방향이다. */
	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=-20, ClampMax=20, Units="deg"))
	float BossShoveTwist = 0.f;

	/** 히트스톱 동안 미리 밀려 있는 비율(0~1). */
	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=0, ClampMax=1))
	float BossShoveFreezeAmount = 0.2f;

	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=0.01, Units="s"))
	float BossShovePushSeconds = 0.06f;

	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=0.01, Units="s"))
	float BossShoveReturnSeconds = 0.30f;

	/** 히트스톱으로 화면이 멈춘 동안 보스 몸이 떨리는 폭과 빠르기. 멈춤이 풀리면 밀려나며 잦아든다. */
	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=0, Units="cm"))
	float BossShakeDistance = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Boss Shove", meta=(ClampMin=1, Units="Hz"))
	float BossShakeFrequency = 22.f;

	/**
	 * 타격 순간 처형 컷 카메라가 맞는 자리로 파고드는 거리·좁히는 시야각·기우는 각도. 히트스톱 동안 그대로 버티다가 CameraPunchReturnSeconds(실제 초)
	 * 동안 반동을 주며 돌아온다. 모두 0이면 없음.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|Camera Punch", meta=(Units="cm"))
	float CameraPunchDistance = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Camera Punch", meta=(Units="deg"))
	float CameraPunchFov = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Camera Punch", meta=(Units="deg"))
	float CameraPunchRoll = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Camera Punch", meta=(ClampMin=0.01, Units="s"))
	float CameraPunchReturnSeconds = 0.35f;

	/** 칼날이 닿은 자리에서 번쩍이는 조명의 세기(lm, 0이면 없음)·색·닿는 거리·꺼지는 시간(실제 초). 화면을 덮는 섬광과 달리 보스와 나이트를 실제로 비춘다. */
	UPROPERTY(EditAnywhere, Category="Impact|Light", meta=(ClampMin=0))
	float FlashLightIntensity = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Light")
	FLinearColor FlashLightColor = FLinearColor(1.f, 0.66f, 0.34f);

	UPROPERTY(EditAnywhere, Category="Impact|Light", meta=(ClampMin=10, Units="cm"))
	float FlashLightRadius = 1100.f;

	UPROPERTY(EditAnywhere, Category="Impact|Light", meta=(ClampMin=0.02, Units="s"))
	float FlashLightSeconds = 0.28f;

	/** 타격 순간 보스 쪽에서 실행할 게임플레이 큐(그로기 타격의 번개 GameplayCue.Hit.Groggy 등). 칼날이 닿는 자리에서 낸다. 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(Categories="GameplayCue"))
	FGameplayTag ImpactCueTag;

	/** 히트스톱이 풀리는 순간 보스 쪽에서 실행할 큐(그로기 풀림의 충격파·불꽃·강한 흔들림 GameplayCue.Hit.Groggy.Release 등). 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(Categories="GameplayCue"))
	FGameplayTag ReleaseCueTag;

	/**
	 * 켜면 슬로모션을 그로기 풀기처럼 건다: 히트스톱이 풀린 뒤 SlowMotionDilation에서 시작해 SlowMotionSeconds(실제 초) 동안
	 * 처음엔 천천히, 끝에 빨리 정상 속도로 돌아온다. 끄면 히트스톱과 함께 일정한 슬로를 SlowMotionSeconds 동안 건다.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|Groggy")
	bool bSlowMotionRamp = false;

	/** 타격 순간 화면을 한 번 더 당기는 줌 각도(도)와 시간(실제 초). 0이면 없음. 플레이어 카메라일 때만 보인다(처형 컷 카메라에는 줌을 걸지 않는다). */
	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(ClampMin=0, Units="deg"))
	float ZoomPunchDegrees = 0.f;

	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(ClampMin=0, Units="s"))
	float ZoomPunchSeconds = 0.05f;

	/**
	 * 타격 순간 화면 채도·대비를 이 값으로 터뜨렸다가 ColorBurstSeconds(실제 초) 동안 되돌린다. 흑백으로 가라앉은 슬로(프로필 ApproachSaturation) 뒤
	 * 맞는 순간 색이 터지게 할 때 쓴다. 둘 다 1이면 없음.
	 */
	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(ClampMin=0, ClampMax=3))
	float ColorBurstSaturation = 1.f;

	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(ClampMin=0, ClampMax=3))
	float ColorBurstContrast = 1.f;

	UPROPERTY(EditAnywhere, Category="Impact|Groggy", meta=(ClampMin=0, Units="s"))
	float ColorBurstSeconds = 0.35f;
};

/** 처형 중 보스 부위와 나이트 칼날 사이를 날아가는 이펙트 한 발(보스가 던진 화염구, 칼에 튕겨 되돌아가는 화염구). */
USTRUCT(BlueprintType)
struct FknightExecutionProjectile
{
	GENERATED_BODY()

	/** 처형 시작 후 날아가기 시작하는 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	/** 출발점에서 도착점까지 날아가는 시간(게임 시간, 초). 도착 순간의 히트스톱·흔들림은 같은 시각의 Impacts로 건다. */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=0.05, Units="s"))
	float FlightSeconds = 0.4f;

	/** 도착한 뒤 도착점(움직이는 칼날·머리)에 붙어 있는 시간(칼에 막혀 버티는 화염구). 0이면 도착하자마자 사라진다. */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(ClampMin=0, Units="s"))
	float HoldSeconds = 0.f;

	/** 보스 쪽 끝 부위(본·소켓, 예: 입). bFromBlade를 끄면 출발점, 켜면 도착점이다. 없으면 처형 자리 부위(ExecutionSpotBone). */
	UPROPERTY(EditAnywhere, Category="Projectile")
	FName BossSocket;

	/** 켜면 나이트 칼날에서 보스 부위로(튕겨 낸 화염구), 끄면 보스 부위에서 칼날로(보스가 던진 화염구) 날아간다. */
	UPROPERTY(EditAnywhere, Category="Projectile")
	bool bFromBlade = false;

	/** 날아가는 길이 직선보다 위로 휘는 높이(중간 지점 기준). 0이면 직선. */
	UPROPERTY(EditAnywhere, Category="Projectile", meta=(Units="cm"))
	float ArcHeight = 0.f;

	/** 날아가는 이펙트(꼬리가 -X로 흐르는 투사체 이펙트는 나는 방향을 +X로 돌려 둔다). 비어 있으면 출발·도착 이펙트만 띄운다. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin=0.01))
	float EffectScale = 1.f;

	/** 출발 순간 출발점에서 터뜨리는 이펙트와 소리(칼에 튕겨 내는 섬광 등, 비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TObjectPtr<UNiagaraSystem> LaunchEffect;

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin=0.01))
	float LaunchEffectScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TObjectPtr<USoundBase> LaunchSound;

	/** 도착 순간 도착점에서 터뜨리는 이펙트와 소리(칼에 부딪힌 불꽃, 얼굴에서 터지는 폭발 등, 비어 있으면 생략). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TObjectPtr<UNiagaraSystem> ArrivalEffect;

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin=0.01))
	float ArrivalEffectScale = 1.f;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TObjectPtr<USoundBase> ArrivalSound;
};

/** 처형 중 보스 부위에 붙어 정한 시간 동안 타오르는 불빛 하나(입안에 차오르는 불, 상처에서 새어 나오는 불). 이펙트와 점 조명을 함께 움직인다. */
USTRUCT(BlueprintType)
struct FknightExecutionBossGlow
{
	GENERATED_BODY()

	/** 처형 시작 후 켜고 끄는 시점(게임 시간, 초). */
	UPROPERTY(EditAnywhere, Category="Boss Glow", meta=(ClampMin=0, Units="s"))
	float StartTime = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Glow", meta=(ClampMin=0, Units="s"))
	float EndTime = 0.f;

	/** 붙일 보스 부위(본·소켓). 없으면 처형 자리 부위(ExecutionSpotBone). */
	UPROPERTY(EditAnywhere, Category="Boss Glow")
	FName BossSocket;

	/** 부위에서 떨어진 자리(소켓 방향 기준 cm, 보스 배율은 곱하지 않는다). 입 소켓은 X가 입 밖이라 음수면 입안 쪽이다. */
	UPROPERTY(EditAnywhere, Category="Boss Glow", meta=(Units="cm"))
	FVector Offset = FVector::ZeroVector;

	/** 타오르는 이펙트(계속 도는 이펙트를 쓴다. 비우면 조명만). 켜질 때와 꺼질 때의 크기 사이를 부드럽게 잇는다. */
	UPROPERTY(EditAnywhere, Category="Boss Glow|FX")
	TObjectPtr<UNiagaraSystem> Effect;

	UPROPERTY(EditAnywhere, Category="Boss Glow|FX", meta=(ClampMin=0.01))
	float EffectScaleStart = 1.f;

	UPROPERTY(EditAnywhere, Category="Boss Glow|FX", meta=(ClampMin=0.01))
	float EffectScaleEnd = 1.f;

	/** 점 조명 색과 세기(lm, 켜질 때 → 꺼질 때), 닿는 거리. 둘 다 0이면 조명을 만들지 않는다. */
	UPROPERTY(EditAnywhere, Category="Boss Glow|Light")
	FLinearColor LightColor = FLinearColor(1.f, 0.45f, 0.15f);

	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=0))
	float LightIntensityStart = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=0))
	float LightIntensityEnd = 0.f;

	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=10, Units="cm"))
	float LightRadius = 800.f;

	/** 불빛이 일렁이는 비율(0이면 일정, 0.5면 절반까지 어두워진다)과 빠르기(Hz). */
	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=0, ClampMax=1))
	float FlickerAmount = 0.35f;

	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=0, Units="Hz"))
	float FlickerFrequency = 9.f;

	/** EndTime 뒤 조명이 사그라드는 시간. */
	UPROPERTY(EditAnywhere, Category="Boss Glow|Light", meta=(ClampMin=0, Units="s"))
	float FadeOutSeconds = 0.2f;
};

/** 처형 타격에 맞춘 보스 반응 한 번(덧셈 움찔·피격 목소리·목과 머리 물리 꺾임). */
USTRUCT(BlueprintType)
struct FknightExecutionBossReaction
{
	GENERATED_BODY()

	/** 처형 시작 후 반응 시점(게임 시간, 초). 보통 Impacts의 타격 시각과 같게 둔다. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0, Units="s"))
	float TriggerTime = 0.f;

	/** 보스 MonsterDefinition HitFlinch(나이트가 있는 쪽의 방향별 덧셈 피격)를 얹는 세기(0~1). 평소 전투는 0.06~0.15. 0이면 움찔 없음. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0, ClampMax=1))
	float FlinchStrength = 0.45f;

	/** 움찔 애니메이션을 재생하는 길이(애니메이션 시간, 초). 히트스톱 동안은 멈췄다가 이어진다. */
	UPROPERTY(EditAnywhere, Category="Reaction", meta=(ClampMin=0.1, Units="s"))
	float FlinchSeconds = 0.6f;

	/** 피격 목소리를 낸다(프로필 BossHitVoice, bFinalBlow면 BossFinalVoice 우선). */
	UPROPERTY(EditAnywhere, Category="Reaction")
	bool bVoice = true;

	/** 마지막 일격: 목소리로 BossFinalVoice를 쓴다(비어 있으면 BossHitVoice). */
	UPROPERTY(EditAnywhere, Category="Reaction")
	bool bFinalBlow = false;

	/** 프로필 BossPhysicsBone 아래 바디(목·머리)를 나이트→부위 방향으로 치는 속도(cm/s). 0이면 물리 반응 없음. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0, Units="cm/s"))
	float PhysicsKick = 0.f;

	/** 치는 방향의 위아래 성분(-1 내리찍기 ~ 1 올려치기, 수평 방향에 더한 뒤 정규화). */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=-1, ClampMax=1))
	float PhysicsKickUp = 0.f;

	/** 물리 포즈를 섞는 최대 세기(0~1). PhysicsSeconds의 앞 25%는 그대로, 뒤로는 애니메이션으로 부드럽게 돌아온다. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0, ClampMax=1))
	float PhysicsBlend = 0.75f;

	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0.05, Units="s"))
	float PhysicsSeconds = 0.7f;

	/** 물리 바디가 애니메이션 자세로 돌아가려는 회전 힘(물리 애니메이션 OrientationStrength). 낮을수록 축 처진다. */
	UPROPERTY(EditAnywhere, Category="Reaction|Physics", meta=(ClampMin=0))
	float PhysicsSpring = 600.f;
};

/** 보스 한 마리의 처형 컷씬 프로필(잔열·잔향·흑관·기본). */
USTRUCT(BlueprintType)
struct FknightFinalExecutionProfile
{
	GENERATED_BODY()

	/**
	 * 처형 자리 기준 부위(본 이름). 보스 중심에서 이 부위 쪽 바깥, 부위 표면 앞 한 자리에서만 F를 받고 그 자리에서 처형한다.
	 * 그 자리가 몸에 막히거나 뒤쪽(처형 컷 카메라 자리)이 벽에 막히면 부위 둘레로 30°씩(최대 120°) 돌려 트인 쪽을 고른다.
	 * 본에 피직스 바디가 없으면 가장 가까운 부모 본의 바디 표면을 쓴다. 비우면 보스 주변 어디서든 F를 받는다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Spot")
	FName ExecutionSpotBone;

	/** 처형 자리 반경. 이 원 안에 서야 F 안내가 뜨고 처형할 수 있다. */
	UPROPERTY(EditAnywhere, Category="Execution|Spot", meta=(ClampMin=40, Units="cm"))
	float ExecutionSpotRadius = 140.f;

	/**
	 * 슬로(그로기 예측 슬로와 같은 연출): 이 처형 시각(초)부터 게임 속도를 ApproachSlowSpeed로 늦추고,
	 * ApproachWhipTime에 정상 속도로 채찍처럼 푼다. 음수면 쓰지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(Units="s"))
	float ApproachSlowStartTime = -1.f;

	/** 슬로 속도(게임 전체 속도, 1 = 정상). */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0.05, ClampMax=1))
	float ApproachSlowSpeed = 0.4f;

	/** 슬로로 들어가는 시간(실제 초, 처음 빠르고 끝에 부드럽게). */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="s"))
	float ApproachSlowEnterSeconds = 0.1f;

	/** 정상 속도로 풀기 시작하는 처형 시각(초). */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="s"))
	float ApproachWhipTime = 0.8f;

	/** 정상 속도로 풀리는 시간(실제 초). */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="s"))
	float ApproachWhipSeconds = 0.06f;

	/**
	 * 슬로 동안 화면을 당기는 줌 각도(도)와 들어가는 시간·돌아오는 시간(실제 초). 0이면 줌 없음.
	 * 플레이어 카메라일 때만 보인다(처형 컷 카메라에는 줌을 걸지 않는다).
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="deg"))
	float ApproachZoomDegrees = 0.f;

	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="s"))
	float ApproachZoomEnterSeconds = 0.45f;

	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, Units="s"))
	float ApproachZoomReturnSeconds = 0.18f;

	/** 슬로를 시작할 때 화면 가장자리를 타격 자리 쪽으로 빨아들이는 연출(나이트 그로기 피드백 컴포넌트의 방사형 당김)을 낸다. */
	UPROPERTY(EditAnywhere, Category="Execution|Approach")
	bool bApproachRadialPull = false;

	/** 슬로 동안 소리를 먹먹하게 한다(컴포넌트 ApproachMuffledClasses). 정상 속도로 풀릴 때 돌아와 타격음이 크게 들린다. */
	UPROPERTY(EditAnywhere, Category="Execution|Approach")
	bool bApproachMuffleAudio = false;

	/**
	 * 슬로 동안 화면 채도(1 = 그대로, 0 = 흑백)와 대비(1 = 그대로). 그로기 예측 슬로처럼 색을 빼서 집중시키고,
	 * 정상 속도로 풀리며(ApproachWhipSeconds) 돌아온다. 컷 카메라에도 걸린다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, ClampMax=2))
	float ApproachSaturation = 1.f;

	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=0, ClampMax=2))
	float ApproachContrast = 1.f;

	/** 슬로 동안 화면 가장자리 어둡기(비네트 세기). 음수면 바꾸지 않는다. */
	UPROPERTY(EditAnywhere, Category="Execution|Approach", meta=(ClampMin=-1, ClampMax=1))
	float ApproachVignetteIntensity = -1.f;

	/**
	 * 정적: 이 처형 시각(초)부터 HushEndTime까지 게임 속도는 그대로 두고 슬로 때와 같은 색 빼기(ApproachSaturation·ApproachContrast·ApproachVignetteIntensity)와
	 * 먹먹한 소리(bApproachMuffleAudio)를 건다. 베고 지나간 뒤 폭발이 터지기 전 숨죽이는 순간에 쓴다. 음수면 쓰지 않는다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Hush", meta=(Units="s"))
	float HushStartTime = -1.f;

	/** 색과 소리를 한 번에 되돌리는 처형 시각(초). 폭발 타격(Impacts)과 같은 시각에 두면 터지는 순간 색이 살아난다. */
	UPROPERTY(EditAnywhere, Category="Execution|Hush", meta=(ClampMin=0, Units="s"))
	float HushEndTime = 0.f;

	/** 색이 빠지는 시간(실제 초). */
	UPROPERTY(EditAnywhere, Category="Execution|Hush", meta=(ClampMin=0, Units="s"))
	float HushEnterSeconds = 0.3f;

	/**
	 * 기 모으기(차지): 이 처형 시각(초)부터 칼날에 차지 이펙트(ChargeSwordEffect)를 감고, 발밑에 오라(ChargeAuraEffect)를 띄우며,
	 * 차지 시작 소리와 반복 소리를 낸다. 음수면 기 모으기를 쓰지 않는다.
	 * 아래 풀차지·해방·끝 시각은 앞 단계보다 이르면 앞 단계와 같은 시각에 일어난다.
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(Units="s"))
	float ChargeStartTime = -1.f;

	/** 풀차지 순간(처형 시각, 초): 칼날 가운데서 ChargeFullEffects를 한 번 터뜨리고 ChargeFullSound·흔들림(ChargeFullShake)을 내며 ChargeFullSwordEffect를 더 감는다. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0, Units="s"))
	float ChargeFullTime = 0.f;

	/** 해방(처형 시각, 초): 발밑 오라와 반복 소리를 끄고 해방 소리(ChargeReleaseSound)를 낸다. 돌진하기 시작하는 순간. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0, Units="s"))
	float ChargeReleaseTime = 0.f;

	/** 칼날 차지 이펙트를 끄는 시각(처형 시각, 초). 칼이 보스에 닿아 있는 동안 두면 모은 기운이 몸을 가르며 지나간다. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0, Units="s"))
	float ChargeEndTime = 0.f;

	/** 기를 모으는 동안 칼날에 감기는 이펙트. 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<UNiagaraSystem> ChargeSwordEffect;

	/**
	 * ChargeSwordEffect를 칼날 가운데에 칼날 방향으로 붙이고 길이(User.SwordLength)를 칼날 길이에 맞출지(끄면 칼 손잡이에 붙인다).
	 * 입자가 칼끝 쪽으로 날아오르는 이펙트(NS_Sword_Scifi 등)는 끈다(강공격 차지와 같은 기준).
	 */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	bool bChargeSwordEffectOnBlade = true;

	/** 풀차지 순간부터 칼날 차지 이펙트를 끌 때까지 칼에 더 감기는 이펙트. 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<UNiagaraSystem> ChargeFullSwordEffect;

	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	bool bChargeFullSwordEffectOnBlade = false;

	/** 칼날 가운데에 붙인 이펙트 길이 = 칼날 길이 x 이 값. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0.1))
	float ChargeSwordLengthScale = 1.f;

	/** 기를 모으는 동안 나이트 발밑에 붙는 오라와 크기. 해방 순간 꺼진다. 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<UNiagaraSystem> ChargeAuraEffect;

	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0.1))
	float ChargeAuraScale = 1.f;

	/** 풀차지 순간 칼날 가운데서 한 번 터지는 이펙트들(섬광·굴절 등)과 크기. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TArray<TObjectPtr<UNiagaraSystem>> ChargeFullEffects;

	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0.1))
	float ChargeFullEffectScale = 1.f;

	/** 풀차지 순간 카메라 흔들림 세기. 0이면 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0, ClampMax=2))
	float ChargeFullShake = 0.f;

	/** 기 모으기 시작 소리·반복 소리(해방 때 ChargeLoopFadeSeconds 동안 줄어든다)·풀차지 소리·해방 소리. 비우면 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<USoundBase> ChargeStartSound;

	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<USoundBase> ChargeLoopSound;

	UPROPERTY(EditAnywhere, Category="Execution|Charge", meta=(ClampMin=0, Units="s"))
	float ChargeLoopFadeSeconds = 0.15f;

	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<USoundBase> ChargeFullSound;

	UPROPERTY(EditAnywhere, Category="Execution|Charge")
	TObjectPtr<USoundBase> ChargeReleaseSound;

	/** 전체 처형 컷씬 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.3, Units="s"))
	float Duration = 2.4f;

	/** 단일 임팩트 폴백 시점(Impacts 목록이 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float ImpactDelay = 0.85f;

	/** 단일 임팩트 폴백 히트스톱(초). 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float HitStop = 0.14f;

	/** 단일 임팩트 폴백 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, ClampMax=1))
	float SlowMotionDilation = 0.35f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, Units="s"))
	float SlowMotionSeconds = 0.45f;

	/** 단일 임팩트 폴백 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=2))
	float ShakeIntensity = 1.0f;

	/** 단일 임팩트 폴백 흰 섬광 알파(0이면 끔)와 페이드 길이(초). */
	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0, ClampMax=1))
	float FlashAlpha = 0.55f;

	UPROPERTY(EditAnywhere, Category="Execution", meta=(ClampMin=0.05, Units="s"))
	float FlashDuration = 0.35f;

	/** 단일 몽타주 폴백(MotionSteps가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage2H;

	/** 단일 몽타주 1H 폴백(MotionSteps가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TObjectPtr<UAnimMontage> Montage1H;

	UPROPERTY(EditAnywhere, Category="Execution|Animation", meta=(ClampMin=0.1))
	float MontagePlayRate = 1.f;

	/** 순서대로 이어지는 연계 처형 동작 목록(비어 있으면 위 단일 Montage2H/1H 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Animation")
	TArray<FknightExecutionMotionStep> MotionSteps;

	/** 단일 임팩트 폴백 이펙트와 효과음(Impacts가 비어 있을 때만 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	UPROPERTY(EditAnywhere, Category="Execution|FX", meta=(ClampMin=0.01))
	float ImpactEffectScale = 1.5f;

	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TObjectPtr<USoundBase> ImpactSound;

	/** 순서대로 발동되는 멀티 임팩트·차지 연출 목록(비어 있으면 위 단일 ImpactDelay/FX 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TArray<FknightExecutionImpactEvent> Impacts;

	/** 순서대로 전환되는 멀티컷 카메라 목록(비어 있으면 기본 ExecutionShot 사용). */
	UPROPERTY(EditAnywhere, Category="Execution|Camera")
	TArray<FknightExecutionCut> Cuts;

	/** 처형 타격에 맞춘 보스 반응 시간표(비어 있으면 반응 없음). */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TArray<FknightExecutionBossReaction> BossReactions;

	/** 처형 중 보스가 재생하는 몽타주 시간표(가드에 막히는 반격·밀쳐져 휘청임). 비어 있으면 보스는 처형 대기 자세 그대로다. */
	UPROPERTY(EditAnywhere, Category="Execution|Struggle")
	TArray<FknightExecutionBossMotion> BossMotions;

	/** 처형 중 보스의 수평 이동·공중 고도·돌진 이펙트 시간표(비어 있으면 보스 액터를 옮기지 않는다). */
	UPROPERTY(EditAnywhere, Category="Execution|Struggle")
	TArray<FknightExecutionBossMove> BossMoves;

	/** BossMoves에서 송곳 다이브 연출(bStartDiveFold·bStartDiveEffects)을 켤 때 사용하는 이펙트 묶음. */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	FknightMonsterDiveEffects DiveEffects;

	/** 보스 부위와 나이트 칼날 사이를 날아가는 이펙트 시간표(던진 화염구·튕겨 낸 화염구). 비어 있으면 없다. */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TArray<FknightExecutionProjectile> Projectiles;

	/** 보스 부위에 붙어 타오르는 불빛 시간표(입안에 차오르는 불·상처에서 새는 불). 비어 있으면 없다. */
	UPROPERTY(EditAnywhere, Category="Execution|FX")
	TArray<FknightExecutionBossGlow> BossGlows;

	/** 가드로 막은 보스 공격과 밀고 밀리는 힘겨루기 구간(EndTime이 StartTime보다 크면 켜진다). */
	UPROPERTY(EditAnywhere, Category="Execution|Struggle")
	FknightExecutionStruggle Struggle;

	/** 보스 피격 목소리(맞은 부위에서 재생). 비어 있으면 목소리 없음. */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TObjectPtr<USoundBase> BossHitVoice;

	/** 마지막 일격 목소리(비어 있으면 BossHitVoice). */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	TObjectPtr<USoundBase> BossFinalVoice;

	/** 물리로 꺾을 사슬의 맨 위 뼈(그 아래 피직스 바디가 모두 움직인다). 비우면 물리 반응을 끈다. */
	UPROPERTY(EditAnywhere, Category="Execution|Boss Reaction")
	FName BossPhysicsBone;

	/** 처형 시간표가 끝난 뒤 쓰러지는 보스를 보여 주는 여운 컷 길이(게임 시간, 초). 0이면 여운 없이 플레이어 카메라로 돌아간다. */
	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0, Units="s"))
	float FinaleSeconds = 2.4f;

	/** 여운 컷 구도. Yaw 부호로 나이트의 어느 쪽 뒤에서 볼지, BlendOut으로 플레이어 카메라로 돌아가는 시간을 정한다. */
	UPROPERTY(EditAnywhere, Category="Execution|Finale")
	FknightFinalUltimateShot FinaleShot;

	/** 여운 컷이 시작될 때(보스가 쓰러지기 시작할 때) 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0.05, ClampMax=1))
	float FinaleSlowMotionDilation = 0.6f;

	UPROPERTY(EditAnywhere, Category="Execution|Finale", meta=(ClampMin=0, Units="s"))
	float FinaleSlowMotionSeconds = 0.5f;
};

/** 날아가는 중인 처형 투사체(코드 전용). */
struct FknightActiveExecutionProjectile
{
	TWeakObjectPtr<UNiagaraComponent> Component;
	/** 출발 순간에 정한 출발점. 도착점은 매 틱 다시 구한다. */
	FVector Start = FVector::ZeroVector;
	FVector LastEnd = FVector::ZeroVector;
	int32 Index = INDEX_NONE;
	bool bArrived = false;
};

/** 켜져 있는 처형 불빛(코드 전용). */
struct FknightActiveExecutionGlow
{
	TWeakObjectPtr<UNiagaraComponent> Effect;
	TWeakObjectPtr<UPointLightComponent> Light;
	int32 Index = INDEX_NONE;
	bool bEffectStopped = false;
};

/** 타격 순간 켜졌다 꺼지는 조명(코드 전용). */
struct FknightActiveExecutionFlash
{
	TWeakObjectPtr<UPointLightComponent> Light;
	double StartRealTime = 0.0;
	float Intensity = 0.f;
	float Seconds = 0.f;
};

/** 처형 자리 계산 결과(코드 전용). */
struct FknightExecutionSpot
{
	/** 칠 부위의 표면 점. */
	FVector Contact = FVector::ZeroVector;
	/** 부위에서 나이트 쪽으로 향하는 수평 방향. */
	FVector Outward = FVector::ForwardVector;
	/** 바닥 표시·F 판정 중심(나이트 캡슐 중심 높이). 보스 캡슐·몸과 겹쳐 걸어 들어갈 수 없으면 바깥으로 밀려 있다. */
	FVector Marker = FVector::ZeroVector;
	FName Bone;
	/** F 판정 반경. 0이면 이 보스에는 처형 자리가 없다. */
	float Radius = 0.f;
};

UCLASS(ClassGroup=(Knight), meta=(BlueprintSpawnableComponent))
class KNIGHT_API UknightFinalUltimateExecutionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UknightFinalUltimateExecutionComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	bool IsSequenceActive() const { return SequenceMode != EknightUltimateInteraction::None; }
	bool IsRangeMarkerVisible() const { return bRangeMarkerVisible; }

	/** 이 보스의 처형 자리(바닥 표시·F 판정 중심과 반경). 프로필에 처형 자리가 없거나 설 바닥을 못 찾으면 false. */
	bool GetExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player, FVector& OutLocation, float& OutRadius) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 노심 찌르기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> CoreStabMarkerEffect;

	/** 처형 대기 바닥 표시 이펙트(비어 있으면 공통 바닥선을 사용한다). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction")
	TObjectPtr<UNiagaraSystem> ExecutionMarkerEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Interaction", meta=(ClampMin=0.01))
	float MarkerEffectScale = 1.f;

	/** 잔열 1~2회차 노심 찌르기 연출 길이. 끝나고 조작을 복원한 뒤 게임 모드에 요청 ID를 전달한다. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1, Units="s"))
	float CoreStabDuration = 1.0f;

	/** 찌르기 시작 후 검이 노심에 박히는 시점(히트스톱·슬로모션·섬광·흔들림·이펙트·사운드 타이밍). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabImpactDelay = 0.45f;

	/** 검이 박히는 순간 짧은 멈칫(히트스톱). 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabHitStop = 0.08f;

	/** 검이 박히는 순간 짧은 슬로모션 배율(1이면 끔)과 실제 지속 시간(초). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.05, ClampMax=1))
	float CoreStabSlowMotionDilation = 0.55f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabSlowMotionSeconds = 0.18f;

	/** 검이 박히는 순간 카메라 흔들림 세기. 0이면 생략. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=2))
	float CoreStabShake = 0.55f;

	/** 검이 박히는 순간 짧은 섬광 알파(0이면 끔). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=1))
	float CoreStabFlashAlpha = 0.28f;

	/** ConfirmCoreStab 직후 밀려남 초반까지 무적을 유지하는 여유 시간. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, Units="s"))
	float CoreStabInvulnerableGrace = 0.5f;

	/** 찌르기 컷이 끝나고 플레이어 카메라로 돌아가는 시간. 바로 밀려남을 피해야 하므로 짧게 둔다(0이면 즉시). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0, ClampMax=1, Units="s"))
	float CoreStabReturnBlendTime = 0.25f;

	/** 잔열 노심 찌르기 옆면 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	FknightFinalUltimateShot CoreStabShot;

	/** 잔열 노심 찌르기 양손검(기본) 몽타주(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage;

	/** 잔열 노심 찌르기 한손검 자세 우선 몽타주(비어 있으면 CoreStabMontage 사용). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UAnimMontage> CoreStabMontage1H;

	/**
	 * 찌르기 컷에서 플레이어 동작을 바꾸지 않는다(잔열은 노심을 강하게 친 공격이 컷을 연다). 켜면 찌르기 몽타주·잔열 앞 정렬·멈춤을 건너뛰고
	 * 휘두르던 공격 애니메이션이 그대로 이어지며, 카메라·슬로모션·충격만 더한다. 끄면 예전처럼 찌르기 동작으로 맞춘다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Final Ultimate|Core Stab")
	bool bCoreStabKeepsPlayerAttack = true;

	/**
	 * 처형 프로필 bApproachMuffleAudio가 켜진 슬로 동안 먹먹하게(로패스 + 조금 작게) 할 사운드 클래스.
	 * 정상 속도로 풀릴 때 바로 돌아와 타격음이 크게 들린다. 비우면 소리 연출 없음(예: SC_Knight_BGM).
	 */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Approach")
	TArray<TObjectPtr<USoundClass>> ApproachMuffledClasses;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Approach", meta=(ClampMin=100, ClampMax=20000, Units="Hz"))
	float ApproachLowPassFrequency = 1200.f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Approach", meta=(ClampMin=0, ClampMax=1))
	float ApproachVolumeScale = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.1))
	float CoreStabMontagePlayRate = 1.f;

	/** 잔열 노심 찌르기 임팩트 이펙트와 효과음(비어 있으면 생략). */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<UNiagaraSystem> CoreStabImpactEffect;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab", meta=(ClampMin=0.01))
	float CoreStabImpactEffectScale = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Core Stab")
	TObjectPtr<USoundBase> CoreStabImpactSound;

	/** 잔열 3회차 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanyeolExecution;

	/** 잔향 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile JanhyangExecution;

	/** 흑관 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile HeukgwanExecution;

	/** 위 세 보스에 해당하지 않을 때 쓰는 기본 처형 컷씬 프로필. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Profiles")
	FknightFinalExecutionProfile DefaultExecution;

	/** 프로필의 Cuts가 비어 있을 때 대신 쓰는 기본 처형 컷 구도. */
	UPROPERTY(EditDefaultsOnly, Category="Final Ultimate Execution|Execution")
	FknightFinalUltimateShot ExecutionShot;

private:
	UFUNCTION()
	void HandleInteractionRequested(AknightMonsterCharacterBase* Monster, int32 Round, EknightUltimateInteraction Interaction, FGuid RequestId);

	UFUNCTION()
	void HandleRaidPhaseChanged(EknightRaidPhase OldPhase, EknightRaidPhase NewPhase);

	void UpdateRangeMarker(APawn* Player);
	void HideRangeMarker();
	void StartCoreStabSequence(AknightMonsterCharacterBase& Monster, APawn& Player, int32 Round);
	void StartExecutionSequence(AknightMonsterCharacterBase& Monster, APawn& Player);
	void AdvanceExecutionTimeline(double Elapsed, float DeltaTime);
	void AdvanceExecutionMotion(double Elapsed);
	void AdvanceExecutionImpacts(double Elapsed);
	void AdvanceExecutionCut(double Elapsed);
	void AdvanceBossReactions(double Elapsed);
	void AdvanceBossMotions(double Elapsed);
	/** 처형 중 보스 위치 이동·공중 고도·돌진 이펙트를 시간표대로 진행한다. */
	void AdvanceBossMoves(double Elapsed, float DeltaTime);
	/** 진행 중인 보스 이동·돌진 이펙트를 정리하고, 필요하면 공중 고도를 바닥으로 되돌린다. */
	void StopBossMoves(bool bRestoreAirborne);
	/** 힘겨루기 구간의 나이트 자리·몽타주 흔들림·불꽃. 구간 밖에서는 흔들림을 0으로 둔다. */
	void AdvanceStruggle(double Elapsed);
	/** 멈춰 둔 나이트·보스 몽타주를 HoldAtPosition(+힘겨루기 흔들림)에 붙잡는다. */
	void UpdateMontageHolds();
	/** 멈춰 둔 몽타주를 풀고(취소된 때) 나이트·보스가 그 자세로 굳지 않게 한다. */
	void ReleaseMontageHolds(bool bStopMontages);
	/** 칼날이 보스에 닿는 자리(힘겨루기 중에는 맞물린 Struggle.ContactBone과 날 사이, 그 밖에는 날에 가장 가까운 보스 몸 표면). 칼을 못 찾으면 false. */
	bool GetBladeContactPoint(FVector& OutPoint) const;
	/** 칼 메시(태그 Weapon)의 날 시작·끝(weapon_start·weapon_end 소켓, 없으면 메시 바운드 가운데). 칼을 못 찾으면 false. */
	bool GetBladeSegment(FVector& OutStart, FVector& OutEnd) const;
	/**
	 * 그로기를 닮은 처형 속도·화면 연출: 슬로(프로필 Approach*)와 줌·방사형 당김·먹먹한 소리,
	 * 타격 뒤 히트스톱이 풀리는 순간의 풀림 큐와 점점 빨라지는 슬로(Impacts bSlowMotionRamp)를 매 틱 진행한다.
	 */
	void UpdateExecutionPresentation(double Elapsed);
	/** 처형 타격의 그로기식 연출(타격 큐·줌 당김·풀림 예약)을 건다. */
	void TriggerGroggyStyleImpact(const FknightExecutionImpactEvent& Event);
	/** 슬로·정적의 흑백(ApproachGrade 0~1)과 타격 색 터짐을 화면 포스트 프로세스에 건다. */
	void UpdateExecutionGrade(float ApproachGrade, double Now);
	/** 슬로·줌·소리·풀림 예약과 기 모으기 이펙트·소리를 모두 정리한다(처형 끝·취소). */
	void StopExecutionPresentation();
	void SetApproachAudio(bool bMuffled);
	/** 보스 쪽에서 게임플레이 큐를 실행한다(칼날이 닿는 자리, 나이트 쪽을 향함). */
	void ExecuteBossCue(const FGameplayTag& CueTag, const FVector& Location) const;
	/** 지금 칼날이 닿는 자리(없으면 타격 지점). */
	FVector GetPresentationFocus() const;
	/** 기 모으기(프로필 Charge*)를 시간표대로 켜고(시작·풀차지) 끈다(해방·끝). */
	void UpdateExecutionCharge(double Elapsed);
	/** 기 모으기 이펙트를 바로 끄고 반복 소리를 멈춘다(처형 끝·취소). */
	void StopExecutionCharge();
	/** 나이트 칼 메시(태그 Weapon)와 칼날 가운데·칼날 방향(+Z)·칼날 길이(칼 메시 기준). 칼날 소켓이 없으면 false(메시는 돌려준다). */
	bool GetBladeAttach(UMeshComponent*& OutWeapon, FVector& OutCenter, FRotator& OutRotation, float& OutLength) const;
	/** 칼에 이펙트를 붙인다(칼날 가운데·길이 또는 손잡이). */
	UNiagaraComponent* SpawnBladeEffect(UNiagaraSystem* System, bool bOnBlade, float LengthScale) const;
	/** 보스 몸이 나이트를 밖으로 밀어내는 컴포넌트를 멈추거나 되돌린다. 멈추지 않으면 배 밑을 지나는 도중 옆으로 밀려난다. */
	void SetBossPushOutSuspended(bool bSuspend);
	/** 나이트가 보스 몸(캡슐·밀어내기)에 막히지 않게 하거나 되돌린다. */
	void SetIgnoreBossCollision(bool bIgnore);
	/** 칼날 가운데. 칼을 못 찾으면 false. */
	bool GetBladeMidpoint(FVector& OutPoint) const;
	/** 투사체의 보스 쪽 끝(BossSocket, 없으면 처형 자리 부위, 그것도 없으면 보스 중심). */
	FVector GetProjectileBossPoint(const AknightMonsterCharacterBase& Monster, FName Socket) const;
	/** 투사체를 시간표대로 띄우고, 날아가는 투사체를 움직이는 칼·머리 쪽으로 옮긴다. */
	void AdvanceExecutionProjectiles(double Elapsed);
	/** 남은 투사체를 끈다(꼬리 입자는 마저 사라진다). */
	void StopExecutionProjectiles();
	/** 타격의 무게(보스 밀림·떨림, 컷 카메라 파고들기, 맞은 자리 조명)를 건다. */
	void TriggerImpactWeight(int32 ImpactIndex, double Elapsed);
	/** 보스 메시에 더해 둔 밀림을 뺀다. 매 틱 시간표를 진행하기 전에 불러, 다른 연출이 원래 자리를 기준으로 계산하게 한다. */
	void RemoveBossShove();
	/** 지금 시각의 밀림·떨림을 보스 메시에 더한다. 끝났으면 정리한다. */
	void ApplyBossShove(double Elapsed);
	/** 밀림을 바로 끝내고 보스 메시를 제자리로 돌린다(컷 전환·처형 끝·취소). */
	void StopBossShove();
	/** 타격 조명을 사그라뜨린다. bStop이면 모두 끈다. */
	void UpdateImpactFlashes(bool bStop);
	/** 불빛을 시간표대로 켜고, 켜진 불빛을 움직이는 보스 부위에 붙여 두고 세기·크기를 잇는다. */
	void AdvanceBossGlows(double Elapsed);
	/** 남은 불빛을 끈다(처형 끝·취소). 이펙트의 남은 입자는 마저 사라진다. */
	void StopBossGlows();
	void PlayBossReaction(AknightMonsterCharacterBase& Monster, const APawn& Player, const FknightExecutionBossReaction& Reaction, int32 Index);
	void StartBossPhysicsKick(AknightMonsterCharacterBase& Monster, const APawn& Player, const FknightExecutionBossReaction& Reaction, FName Bone);
	void UpdateBossPhysicsKick();
	/** 물리 꺾임을 바로 끊고 보스 메시의 충돌·물리 설정을 원래대로 돌린다. */
	void StopBossPhysicsKick();
	void TriggerImpactFeedback(float HitStop, float SlowDilation, float SlowSeconds, float Shake, float FlashAlpha, float FlashDuration,
		UNiagaraSystem* Effect, float EffectScale, UNiagaraSystem* SecondaryEffect, float SecondaryEffectScale, bool bOnPlayer,
		USoundBase* Sound, const TCHAR* Label, bool bAtBladeContact = false, FName BossBone = NAME_None,
		float SecondaryHeight = 0.f, const FRotator& SecondaryRotation = FRotator::ZeroRotator, bool bAtBladeTip = false,
		float SoundVolume = 1.f);
	void HandleSequenceImpact();
	void FinishSequence();
	/** 연출 상태를 정리한다. ShotBlendOut이 0 이상이면 그 시간 동안 플레이어 카메라로 돌아가고, 음수면 컷을 그대로 둔다(여운 컷이 이어받을 때). */
	void CancelSequence(const TCHAR* Reason, float ShotBlendOut = 0.f);
	/** 처형이 끝난 직후 쓰러지는 보스를 보여 주는 여운 컷. 받아들여지지 않았으면 여운 없이 돌아간다. */
	void PlayExecutionFinale(AknightMonsterCharacterBase* Monster, APawn* Player, const FknightFinalExecutionProfile& Profile,
		FName ProfileName, bool bAccepted);

	void ApplyPlayerProtection(bool bInvulnerable, bool bBlockInput);
	void ClearPlayerProtection();
	void ClearInvulnerableLater();

	const FknightFinalExecutionProfile& SelectExecutionProfile(const AknightMonsterCharacterBase& Monster, FName& OutProfileName) const;
	bool IsPlayerTwoHanded(const APawn& Player) const;
	void EnsureWeaponInHand(APawn& Player) const;
	UAnimMontage* SelectStanceMontage(const APawn& Player, UAnimMontage* Montage2H, UAnimMontage* Montage1H) const;
	void AlignPlayerToStrikeSurface(AknightMonsterCharacterBase& Monster, APawn& Player, bool bCoreStab);
	bool ResolveExecutionSpot(const AknightMonsterCharacterBase& Monster, const APawn& Player, FknightExecutionSpot& OutSpot) const;
	/** 부위 표면에서 바깥으로 StandOff만큼 떨어진, 벽을 넘지 않는 바닥 위 나이트 위치. 바닥을 못 찾으면 bOutGrounded가 false. */
	FVector ResolveGroundedStand(const AknightMonsterCharacterBase& Monster, const APawn& Player, const FVector& Contact,
		const FVector& OutwardDir, float StandOff, float ReferenceZ, bool* bOutGrounded = nullptr) const;
	void UpdateExecutionWarpTarget(APawn& Player, const FVector& TargetLocation, const FRotator& TargetRotation) const;
	void ClearExecutionWarpTarget(APawn* Player) const;
	void SpawnImpactFX(const AknightMonsterCharacterBase& Monster, const APawn& Player, UNiagaraSystem* Effect, float Scale,
		UNiagaraSystem* SecondaryEffect, float SecondaryScale, bool bOnPlayer, USoundBase* Sound, bool bAtBladeContact = false,
		FName BossBone = NAME_None, float SecondaryHeight = 0.f, const FRotator& SecondaryRotation = FRotator::ZeroRotator, bool bAtBladeTip = false,
		float SoundVolume = 1.f) const;
	void PlayCameraFlash(const APawn& Player, float Alpha, float Duration) const;
	void FaceBoss(APawn& Player, const AknightMonsterCharacterBase& Monster) const;
	void PlayMontageSafe(APawn& Player, UAnimMontage* Montage, float PlayRate, float StartPosition = 0.f) const;
	void StopCurrentMotionMontage(APawn& Player, float BlendOut) const;

	UknightAbilitySystemComponent* GetOwnerASC() const;
	UknightFinalUltimateCameraComponent* GetUltimateCamera() const;

	UPROPERTY(Transient)
	TObjectPtr<ULineBatchComponent> RangeLines;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RangeEffect;
	FVector MarkerCenter = FVector::ZeroVector;
	EknightUltimateInteraction MarkerKind = EknightUltimateInteraction::None;
	bool bRangeMarkerVisible = false;

	TWeakObjectPtr<AknightMonsterCharacterBase> SequenceBoss;
	TWeakObjectPtr<APawn> SequencePlayer;
	EknightUltimateInteraction SequenceMode = EknightUltimateInteraction::None;
	FGuid SequenceRequestId;
	int32 SequenceStabRound = 0;
	double SequenceStartTime = 0.0;
	double SequenceEndTime = 0.0;
	const FknightFinalExecutionProfile* ActiveExecutionProfile = nullptr;
	FName ActiveExecutionProfileName;
	int32 ActiveCutIndex = INDEX_NONE;
	int32 ActiveMotionStepIndex = INDEX_NONE;
	TArray<bool> TriggeredImpactFlags;
	TArray<bool> TriggeredBossReactionFlags;

	/** 가드 반격·힘겨루기 상태. 멈춘 몽타주는 재생 속도 0으로 두고 매 틱 위치를 붙잡는다. */
	int32 ActiveBossMotionIndex = INDEX_NONE;
	TWeakObjectPtr<UAnimMontage> ActiveMotionMontage;
	TWeakObjectPtr<UAnimMontage> ActiveBossMontage;
	float MotionHoldPosition = -1.f;
	float BossHoldPosition = -1.f;
	bool bMotionHolding = false;
	bool bBossMotionHolding = false;
	/** 힘겨루기 흐름 값(보스가 누를수록 +). 멈춘 몽타주 위치에 MontageStrain을 곱해 더한다. */
	float StrugglePress = 0.f;
	FVector StruggleAnchor = FVector::ZeroVector;
	FVector StruggleOutward = FVector::ZeroVector;
	FVector StruggleApproachFrom = FVector::ZeroVector;
	bool bStruggleApproaching = false;
	bool bStruggleAnchored = false;
	bool bStruggleFinished = false;
	double NextStruggleSparkTime = 0.0;
	FVector StruggleBossAnchor = FVector::ZeroVector;
	FVector StruggleContactAnchor = FVector::ZeroVector;
	FQuat StruggleBossBaseMeshQuat = FQuat::Identity;
	bool bStruggleBossTiltModified = false;

	/** 처형 중 보스 위치 이동·공중 고도·돌진 이펙트 상태. */
	int32 ActiveBossMoveIndex = INDEX_NONE;
	FVector BossStartLocation = FVector::ZeroVector;
	FVector BossBackDirection = FVector::ZeroVector;
	float CurrentBossBackDistance = 0.f;
	float MoveStartBackDistance = 0.f;
	float MoveEndBackDistance = 0.f;
	float MoveStartTime = 0.f;
	float MoveDuration = 0.f;
	bool bBossMoveFinished = false;
	bool bBossAirborneModified = false;
	bool bDiveEffectsActive = false;
	FQuat BossBaseMeshRelativeQuat = FQuat::Identity;
	bool bBossMeshTiltModified = false;
	float CurrentBossMeshPitch = 0.f;
	float CurrentBossMeshRoll = 0.f;
	FknightMonsterDiveEffects RuntimeDiveEffects;

	/** 처형 투사체 상태. 이펙트 컴포넌트는 월드가 가지므로 약한 참조로 둔다. */
	TArray<FknightActiveExecutionProjectile> ActiveProjectiles;
	TArray<bool> TriggeredProjectileFlags;

	/** 처형 불빛 상태. 이펙트와 조명 컴포넌트는 월드·보스가 가지므로 약한 참조로 둔다. */
	TArray<FknightActiveExecutionGlow> ActiveBossGlows;
	TArray<bool> TriggeredGlowFlags;

	/** 타격에 밀리고 떠는 보스 메시 상태. 메시에 더한 양(부모 기준)을 기억해 두고 다음 틱에 빼고 다시 더한다. */
	TWeakObjectPtr<USkeletalMeshComponent> ShoveMesh;
	int32 ShoveImpactIndex = INDEX_NONE;
	double ShoveStartElapsed = 0.0;
	FVector ShoveDirection = FVector::ZeroVector;
	FVector ShoveLiftAxis = FVector::ZeroVector;
	FVector AppliedShoveOffset = FVector::ZeroVector;
	FQuat AppliedShoveRotation = FQuat::Identity;
	bool bShoveActive = false;
	bool bShoveApplied = false;

	/** 켜져 있는 타격 조명. 조명 컴포넌트는 보스가 가지므로 약한 참조로 둔다. */
	TArray<FknightActiveExecutionFlash> ActiveImpactFlashes;

	/** 마지막 일격 물리 꺾임 상태. 물리 애니메이션 컴포넌트는 보스에 잠깐 붙였다가 끝나면 없앤다. */
	TWeakObjectPtr<USkeletalMeshComponent> KickMesh;
	UPROPERTY(Transient)
	TObjectPtr<UPhysicalAnimationComponent> KickPhysicalAnimation;
	FName KickBone;
	double KickStartTime = 0.0;
	float KickSeconds = 0.f;
	float KickBlend = 0.f;
	TEnumAsByte<ECollisionEnabled::Type> KickOldCollision = ECollisionEnabled::NoCollision;
	TEnumAsByte<ECollisionResponse> KickOldPawnResponse = ECR_Ignore;
	bool bKickActive = false;

	FVector StrikeSurfacePoint = FVector::ZeroVector;
	FVector StrikeStandLocation = FVector::ZeroVector;
	bool bHasStrikeSurface = false;

	/** 처형 자리는 처형 대기 중인 보스·자세(한손·양손)마다 한 번 계산해 두어 바닥 표시와 실제 처형 위치가 같게 한다. */
	mutable FknightExecutionSpot CachedExecutionSpot;
	mutable TWeakObjectPtr<const AknightMonsterCharacterBase> CachedExecutionSpotBoss;
	mutable bool bCachedExecutionSpotTwoHanded = false;

	/** 슬로 진행 상태(실제 시각 기준). */
	bool bApproachStarted = false;
	bool bApproachWhipStarted = false;
	bool bApproachDone = false;
	double ApproachStartRealTime = 0.0;
	double ApproachWhipRealTime = 0.0;
	/** 슬로 줌(또는 타격 당김 줌)을 켜 두었는지. 히트스톱이 풀릴 때 돌려 놓는다. */
	bool bApproachZoomActive = false;
	bool bApproachRadialPullActive = false;
	/** 히트스톱이 풀리는 순간에 낼 풀림 큐와 점점 빨라지는 슬로(실제 시각). */
	bool bGroggyReleasePending = false;
	double GroggyReleaseRealTime = 0.0;
	FGameplayTag GroggyReleaseCue;
	FVector GroggyReleaseLocation = FVector::ZeroVector;
	float GroggyReleaseRampFrom = 1.f;
	float GroggyReleaseRampSeconds = 0.f;
	bool bGroggyRampActive = false;
	double GroggyRampStartRealTime = 0.0;
	float GroggyRampFrom = 1.f;
	float GroggyRampSeconds = 0.f;
	UPROPERTY(Transient)
	TObjectPtr<USoundMix> ApproachSoundMix;
	bool bApproachAudioPushed = false;
	/** 화면 색(흑백·색 터짐)을 거는 경계 없는 포스트 프로세스. 처음 쓸 때 나이트에 만든다. */
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> ExecutionGradePP;
	bool bColorBurstActive = false;
	double ColorBurstStartRealTime = 0.0;
	float ColorBurstSaturation = 1.f;
	float ColorBurstContrast = 1.f;
	float ColorBurstSeconds = 0.f;

	/** 정적 진행 상태(실제 시각 기준). */
	bool bHushStarted = false;
	bool bHushDone = false;
	double HushStartRealTime = 0.0;

	/** 보스 몸 밑으로 통과하는 동안 끈 충돌과 멈춰 둔 보스 밀어내기 컴포넌트(원래 켜져 있던 것만). */
	bool bIgnoringBossCollision = false;
	TWeakObjectPtr<AActor> IgnoredCollisionBoss;
	TWeakObjectPtr<UknightMonsterPushOutComponent> SuspendedPushOut;

	/** 기 모으기 진행 단계(시작·풀차지·해방·끝)와 켜 둔 이펙트·반복 소리. */
	bool bChargeStarted = false;
	bool bChargeFullDone = false;
	bool bChargeReleased = false;
	bool bChargeEnded = false;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ChargeSwordFX;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ChargeFullSwordFX;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ChargeAuraFX;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> ChargeLoopAudio;

	FTimerHandle ImpactTimer;
	FTimerHandle SequenceTimer;
	FTimerHandle InvulnerableGraceTimer;

	bool bInvulnerableApplied = false;
	bool bInputBlockedApplied = false;
};
