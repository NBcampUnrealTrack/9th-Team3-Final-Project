#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "knightMonsterRecipeLibrary.generated.h"

class AknightMonsterCharacterBase;
class UAnimBlueprint;
class UAnimMontage;
class UAnimSequence;
class UBlendSpace;
class UPhysicsAsset;
class USkeletalMesh;
class USoundAttenuation;
class USoundBase;
class USoundClass;
class USoundCue;
class USoundWave;
class UknightMonsterRecipe;

/**
 * 몬스터 레시피(UknightMonsterRecipe)로 에셋 세트를 만드는 도구. 레시피 에셋의 Build 버튼이 부르고,
 * 헤드리스 확인을 위해 Python에서도 부를 수 있다(unreal.knightMonsterRecipeLibrary).
 */
class UStateTree;

UCLASS()
class KNIGHTEDITOR_API UknightMonsterRecipeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 레시피의 에셋 세트를 만들거나 고친다. 검사에서 오류가 나면 아무것도 만들지 않고 false. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool BuildMonsterRecipe(UknightMonsterRecipe* Recipe);

	/** 문제 목록을 돌려준다. "오류:"로 시작하는 항목이 있으면 Build할 수 없다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static TArray<FString> ValidateMonsterRecipe(const UknightMonsterRecipe* Recipe);

	/**
	 * 공용 에셋(/Game/Knight/Creatures/Shared)이 없으면 잔열 에셋을 바탕으로 만든다. StateTree와 AI 컨트롤러는
	 * 몬스터 기반 클래스를 컨텍스트로 쓰도록 바꾸고, 거리 값은 몬스터 DA를 읽도록 바인딩한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool CreateSharedMonsterAssets();

	/** 이미 있는 몬스터 Blueprint에서 값을 읽어 레시피를 만든다(잔열 재생성 비교용). 같은 이름이 있으면 덮어쓴다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static UknightMonsterRecipe* CreateRecipeFromMonster(TSubclassOf<AknightMonsterCharacterBase> MonsterClass, const FString& RecipePackagePath,
		FName MonsterName, const FString& OutputFolder);

	/**
	 * StateTree에서 StateName 상태의 Knight Face Target 태스크의 옆·뒤 공격 건너뛰기(bSkipForSideAttacks, SideAttackTags)를
	 * 바꾸고 컴파일한다(저장은 호출한 쪽). 원거리 상태의 조준(Aim)은 SideAttackTags를 Ability.Attack.Ranged로 둔다.
	 * 상태나 태스크가 없으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetFaceTargetSideAttacks(UStateTree* StateTree, FName StateName, bool bSkip, const FGameplayTagContainer& SideAttackTags);

	/**
	 * 몬스터 StateTree의 공격 사이 상태(Recover)를 Combat 아래에 다시 만들고 컴파일한다(저장은 호출한 쪽). 예전 Rest 상태는 지운다.
	 *   Recover ─ Retreat: 확률(몬스터 정의 RecoverRetreatChance)과 Ability.Move.Retreat 어빌리티를 쓸 수 있으면 물러난다
	 *           ├ Turn:    타깃이 TurnAngle 이상 옆·뒤에 있으면 돌아본다(옆·뒤 공격을 쓸 수 있으면 돌지 않고 바로 공격으로)
	 *           └ Hold:    몬스터 정의의 AttackRestTime 동안 서서 천천히 노려본다
	 * Strike·Breath는 공격 Task 안에서 쉬지 않고(bRestAfterAttack 끔) 성공하면 Recover로 간다.
	 * Combat·Strike·React 상태나 Knight Monster Target 평가기가 없으면 false.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetupRecoverState(UStateTree* StateTree, float TurnAngle = 100.f);

	/**
	 * 공용 StateTree의 Combat 아래, Chase 앞에 간 보기 상태(Spacing)를 만들거나 다시 만든다.
	 * 쓸 수 있는 공격(Ability.Attack)이 하나도 없고, 타깃이 SpacingMaxDistance 안이고, Ability.Move.Strafe 어빌리티를 쓸 수 있으면
	 * 그 어빌리티(옆걸음, 탐색 비행)로 둘레를 돈 뒤 Combat으로 돌아간다. 공격 쿨다운 동안 서 있지 않게 한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetupSpacingState(UStateTree* StateTree);

	/**
	 * 공용 StateTree의 Combat 맨 앞에 플레이어 상태 반응(Punish)을 만들거나 다시 만든다. 자식은 위에서부터 Repair, Flee, Guard.
	 * 각각 평가기의 bPunishRepair·bPunishFlee·bPunishGuard가 참이고 Ability.Punish.* 공격을 쓸 수 있으면 몸을 돌린 뒤 그 공격을 쓰고 Recover로 간다.
	 * Recover의 Turn·Hold, Spacing, Chase에는 bPunishAny로 Punish에 끼어드는 전이를 단다. 공격 중과 물러나기 중에는 끊지 않는다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetupPunishState(UStateTree* StateTree);

	/**
	 * 애님 Blueprint에 Knight Look At 노드를 넣거나(없으면 컴포넌트 공간 → 로컬 공간 변환 바로 앞) 값을 고친 뒤 컴파일한다.
	 * Bones는 목뿌리 → 머리 순서, Weights는 같은 길이(합 1 권장). 저장은 부른 쪽이 한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetupLookAt(UAnimBlueprint* AnimBlueprint, const TArray<FName>& Bones, const TArray<float>& Weights,
		float MaxYaw = 60.f, float MaxPitch = 25.f, bool bDisableWhenAirborne = true);

	/**
	 * 애님 Blueprint를 다른 골격의 메시로 옮긴다(복제한 ABP에 새 메시를 입힐 때). 대상 골격·미리보기 메시·Blendspace Player의 이동
	 * 블렌드스페이스를 바꾸고, Knight Leg Placement의 발·골반 뼈를 새 이름으로 바꾼 뒤 컴파일한다. 시선 뼈는 SetupLookAt으로 바꾼다.
	 * 저장은 부른 쪽이 한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool RetargetAnimBlueprint(UAnimBlueprint* AnimBlueprint, USkeletalMesh* Mesh, UBlendSpace* Locomotion,
		const TArray<FName>& FootBones, FName PelvisBone);

	/**
	 * 시퀀스마다 섹션 하나인 몽타주를 만들거나 고친다(돌진의 Start, Loop, Stop처럼). 섹션은 순서대로 이어지고,
	 * LoopSection은 자기 자신으로 이어져 어빌리티가 다음 섹션을 정할 때까지 반복한다. 노티파이는 남긴다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static UAnimMontage* BuildSectionMontage(const FString& PackagePath, const TArray<UAnimSequence*>& Sequences, const TArray<FName>& SectionNames, FName LoopSection);

	/**
	 * 블렌드스페이스의 샘플 검사와 블렌드 구간 데이터를 다시 만든다. Python에서 샘플이나 축을 바꾸면 이 계산이 돌지 않아
	 * 런타임이 옛 구간으로 섞으므로, 바꾼 뒤 부른다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool ResampleBlendSpace(UBlendSpace* BlendSpace);

	/**
	 * 애님 BP의 Knight Leg Placement 노드 값 하나를 바꾸고 다시 컴파일한다. ValueText는 내보내기 글 형식(예: "True", "30.0").
	 * 노드 값은 그래프 상수라 Python으로 바로 못 바꿔서 둔다. 바꾸기 전 값을 OutOldValue로 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetLegPlacementValue(UAnimBlueprint* AnimBlueprint, const FString& PropertyName, const FString& ValueText, FString& OutOldValue);

	/**
	 * 몽타주 첫 슬롯의 SegmentIndex번 구간이 시퀀스의 StartTime~EndTime(초)만 재생하게 자르고, 뒤 구간과 섹션 위치를 다시 맞춘다.
	 * 애니 앞뒤의 필요 없는 동작을 원본을 고치지 않고 뺄 때 쓴다. 섹션은 BuildSectionMontage처럼 구간마다 하나라고 본다.
	 * 노티파이 위치는 그대로이므로 자른 뒤 다시 놓는다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetMontageSegmentRange(UAnimMontage* Montage, int32 SegmentIndex, float StartTime, float EndTime);

	/**
	 * 몽타주 첫 슬롯의 SegmentIndex번 구간을 Sequence 전체로 바꾸고, 뒤 구간과 섹션 위치를 다시 맞춘다(SetMontageSegmentRange와 같음).
	 * 노티파이는 몽타주 시간 그대로 남는다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetMontageSegmentSequence(UAnimMontage* Montage, int32 SegmentIndex, UAnimSequenceBase* Sequence);

	/**
	 * 몽타주 첫 슬롯 끝에 Sequence의 StartTime~EndTime 구간을 하나 더 붙인다(섹션은 그대로, 몽타주가 그만큼 길어진다).
	 * 한 애니에서 떨어진 두 구간을 이어 붙일 때 쓴다. 노티파이는 몽타주 시간 그대로 남는다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool AddMontageSegment(UAnimMontage* Montage, UAnimSequenceBase* Sequence, float StartTime, float EndTime);

	/**
	 * 몽타주에서 Sound를 재생하는 PlaySound 노티파이를 모두 Time(몽타주 시간)으로 옮긴다. 애니를 바꿔 소리가 동작과 어긋났을 때 쓴다.
	 * 옮긴 개수를 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static int32 SetMontageSoundTime(UAnimMontage* Montage, const USoundBase* Sound, float Time);

	/**
	 * 애님 Blueprint의 Slot 노드 바로 뒤에 Knight Hit Flinch 노드(맞을 때 덧셈 움찔)를 끼우고 컴파일한다. 이미 있으면 아무것도 하지 않는다.
	 * 공용 ABP_Monster_Base에 넣어 두면 레시피로 새로 만드는 몬스터는 따라온다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool AddHitFlinchNode(UAnimBlueprint* AnimBlueprint);

	/**
	 * Waves를 번갈아(이미 나온 것은 빼고 무작위로) 재생하는 SoundCue를 PackagePath(/Game/...)에 만든다. 같은 소리가 연달아 나지 않는다.
	 * bModulate면 Random 뒤에 Modulator를 붙여 재생마다 음높이·음량을 조금씩 흔든다(전투 효과음용, UI·음성·BGM에는 쓰지 않는다).
	 * 이미 있으면 노드를 새로 짠다(Cue 자체 볼륨·피치 배율은 그대로 둔다). 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static USoundCue* CreateRandomSoundCue(const FString& PackagePath, const TArray<USoundWave*>& Waves, USoundClass* SoundClass, USoundAttenuation* Attenuation,
		bool bModulate = false, float PitchMin = 0.95f, float PitchMax = 1.05f, float VolumeMin = 0.92f, float VolumeMax = 1.f);

	/** SoundCue 노드 트리를 한 줄 문자열로 돌려준다(노드 종류와 웨이브 이름). 기존 Cue를 다시 짜기 전에 무엇이 들어 있는지 확인할 때 쓴다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString DescribeSoundCue(const USoundCue* Cue);

	/**
	 * Cue를 "DelayMin~DelayMax초 쉬고 → 지금 소리"를 끝없이 되풀이하는 반복 Cue로 감싼다(Looping → Delay → 기존 첫 노드).
	 * 가끔 나는 한 번짜리 소리(콧김)를 몬스터 LoopSounds(반복 사운드만 받음)에 넣을 때 쓴다. 이미 감싼 Cue면 간격만 바꾼다. 예전 구조(Looping → Concatenator(Delay, 소리))는 쉬지 않고 이어 붙으므로 고쳐 짠다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetSoundCueRepeatDelay(USoundCue* Cue, float DelayMin, float DelayMax);

	/**
	 * 몽타주의 Start~End(몽타주 시간)에 재생 속도(Knight Play Rate) 노티파이를 넣는다. 같은 구간에 이미 있으면 속도만 바꾼다.
	 * 예비 동작을 늘이거나 도약 직전에 멈칫하게 할 때 쓴다. 어빌리티가 몽타주 위치로 재는 타이밍은 그대로다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetMontagePlayRateWindow(UAnimMontage* Montage, float Start, float End, float PlayRate);

	/**
	 * Source 몽타주에서 시작 시간이 SourceStart~SourceEnd(Source 몽타주 시간)인 노티파이를 복제해 Target의 TargetStart부터 같은 간격으로 넣는다.
	 * 노티파이 상태는 길이를 유지하되 Target 끝을 넘으면 자른다. 트랙은 이름으로 찾거나 만든다. OnlyClass가 있으면 그 클래스 노티파이만 복사한다.
	 * 단독 공격 몽타주들을 이어 붙인 연계 공격을 만들 때, 이미 맞춘 판정·소리·속도 구간을 그대로 옮기려고 쓴다. 복사한 개수를 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static int32 CopyMontageNotifies(const UAnimMontage* Source, float SourceStart, float SourceEnd, UAnimMontage* Target, float TargetStart,
		TSubclassOf<UObject> OnlyClass = nullptr);

	/**
	 * 몽타주에서 OnlyClass 노티파이 상태 중 시작 시간이 OldStart(몽타주 시간, 0.01초 안)인 것을 NewStart~NewEnd로 옮긴다.
	 * 판정 구간(Knight Melee Trace)을 실제 동작에 맞춰 당기거나 미룰 때 쓴다. 옮겼으면 true. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool MoveMontageNotifyState(UAnimMontage* Montage, TSubclassOf<UAnimNotifyState> OnlyClass, float OldStart, float NewStart, float NewEnd);

	/**
	 * Animation의 Start~End(초) 구간 모든 뼈 트랙을 앞뒤 WindowFrames 이동 평균으로 다듬는다(위치·회전·크기). 구간 양 끝 BlendFrames 동안은
	 * 원본과 섞어 이음매가 튀지 않게 한다. 원본 애니메이션의 프레임 단위 잔떨림이 큰 몬스터 크기(흑관 x12)에서 몸 떨림으로 보일 때 쓴다.
	 * 팀원 에셋은 복제한 뒤 복제본에 쓴다. 바꾼 트랙 수를 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static int32 SmoothAnimationTracks(UAnimSequence* Animation, float Start, float End, int32 WindowFrames = 3, int32 BlendFrames = 6);

	/** 몽타주의 노티파이를 모두 지운다(트랙은 남긴다). 애니를 통째로 바꾼 뒤 CopyMontageNotifies로 다시 채우기 전에 쓴다. 저장은 호출한 쪽. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static int32 ClearMontageNotifies(UAnimMontage* Montage);

	/**
	 * 단일 구간 몽타주의 앞 CutTime초(몽타주 시간)를 잘라 내고 노티파이를 같은 만큼 앞으로 당긴다. 잘린 구간에서 시작하는 노티파이는 지우고,
	 * 잘린 지점에 걸친 노티파이 상태(재생 속도 구간 등)는 남은 부분만 0초부터 남긴다. 구간 재생 속도는 1이라고 본다.
	 * 애니 앞쪽 동작을 빼면서 이미 맞춰 둔 소리·속도 구간을 그대로 유지할 때 쓴다. 잘라 낸 길이를 돌려준다(실패하면 0). 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static float TrimMontageStart(UAnimMontage* Montage, float CutTime);

	/**
	 * Object의 UPROPERTY PropertyName 값을 언리얼 텍스트 형식으로 돌려준다(없으면 빈 문자열). 파이썬에 노출되지 않는 타입
	 * (예: TArray<FFloatInterval>)을 읽을 때 쓴다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString GetPropertyText(const UObject* Object, FName PropertyName);

	/** GetPropertyText의 반대. 텍스트 형식 값을 넣는다. 성공하면 true. 저장은 호출한 쪽. */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static bool SetPropertyText(UObject* Object, FName PropertyName, const FString& Text);

	/**
	 * 피격용 피직스 에셋을 만들거나 다시 만들고 메시에 연결한다. CapsuleBones·BoxBones의 뼈마다 바디 하나를 만들고, 그 뼈와
	 * 목록에 없는 자식 뼈(발가락, 귀 등)에 붙은 정점에 맞춰 크기를 잡는다. 날개 막처럼 넓적한 곳은 BoxBones에 넣는다.
	 * 바디는 모두 Kinematic(애니메이션을 따라감)이고 제약은 만들지 않는다. 기존 바디는 지운다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static UPhysicsAsset* CreateMonsterPhysicsAsset(USkeletalMesh* Mesh, const FString& PackagePath, const TArray<FName>& CapsuleBones,
		const TArray<FName>& BoxBones);

	/**
	 * 피직스 에셋 바디가 메시 외형에 얼마나 맞는지 기준 자세에서 잰다. 값은 게임 cm(메시 단위 × MeshScale).
	 * - 빈틈: 바디 밖으로 Tolerance보다 나온 정점(맞아야 할 곳이 안 맞음). 바디별, 그리고 바디 없는 뼈별로 모은다.
	 * - 돌출: 다른 바디 안에 묻히지 않은 바디 표면 표본 중 가장 가까운 정점의 법선 바깥으로 Tolerance보다 나온 것(허공 타격, 밀어내기 거리).
	 * CsvPath가 있으면 바디별 표를 쓴다. 반환값은 요약 문자열.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString MeasurePhysicsAssetFit(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset, float MeshScale, float Tolerance, const FString& CsvPath);

	/**
	 * HiddenBone을 숨겼을 때(부위 파괴) 남는 잘린 끝을 재려고 기준 자세 정점을 CSV로 쓴다. 열: x, y, z(단면 틀, 원점 = 숨긴 뼈 관절,
	 * X = 잘려 나간 쪽, Y = 옆, Z = 위, 메시 단위), w(숨긴 뼈와 그 자식 뼈에 걸린 가중치 합, 0~1). 단면 틀은 부위 컴포넌트의 마개 틀과 같다.
	 * 숨긴 뼈의 정점은 관절이 아니라 메시 원점 쪽으로 끌려가므로(엔진이 부모 행렬에 배율 0을 곱함), w가 처음 0보다 커지는 고리가 남는 끝이다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString ExportHiddenBoneStumpVertices(USkeletalMesh* Mesh, FName HiddenBone, const FString& CsvPath);

	/**
	 * 피격용 피직스 에셋 바디를 메시 외형에 다시 맞춘다. AddCapsuleBones·AddBoxBones에 있고 바디가 없는 뼈는 바디를 새로 만든다.
	 * 바디마다 그 뼈와 바디 없는 자식 뼈에 주로 붙은 정점을 모아 주축(PCA)으로 캡슐 또는 상자를 잡는다. 주축을 따라 MaxSegments 토막까지
	 * 나눠 보고 부피가 15% 넘게 줄면 토막마다 모양을 하나씩 둔다(넓적한 발, 뿔 달린 머리, 삼각형 날개 막).
	 * - 캡슐 반경: 축에서 정점까지 거리의 RadiusPercentile 백분위수(전체를 감싸는 상자 맞춤보다 가시·발톱 끝에 덜 부푼다).
	 * - 길이·상자 크기: 축마다 양끝 LengthTrim 비율의 정점을 뺀 범위. 상자 두께는 MinBoxThickness 이상.
	 * 상자였던 바디는 상자로, 나머지는 캡슐로 맞춘다. 정점이 8개 미만인 바디는 그대로 둔다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString RefitMonsterPhysicsAsset(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset, const TArray<FName>& AddCapsuleBones,
		const TArray<FName>& AddBoxBones, float RadiusPercentile = 0.85f, float LengthTrim = 0.02f, float MinBoxThickness = 2.f, int32 MaxSegments = 3);

	/**
	 * 레시피 없이 만든 애님 Blueprint(흑관)에 Knight Wing Clearance 노드를 넣고 날개를 채운다. 노드가 없으면 Knight Leg Placement 노드
	 * 바로 뒤에 끼운다. Wings는 날개마다 "어깨뼈:끝뼈1,끝뼈2,..." 형식이다. 컴파일까지 하고 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString SetupWingClearance(UAnimBlueprint* AnimBlueprint, const TArray<FString>& Wings, float Clearance = 30.f);

	/**
	 * 애님 Blueprint의 Knight Leg Placement 노드에서, 발 고정으로 끌린 발 쪽으로 어깨뼈가 나눠 도는 비율과 최대 각도,
	 * 어깨 관절이 몸 안쪽으로 들어올 수 있는 최소 폭 비율(MinShoulderWidth)을 정한다.
	 * 컴파일까지 하고 저장은 호출한 쪽. 어깨뼈를 쓸 수 있는 다리(어깨뼈가 이 다리만의 뼈) 이름을 돌려준다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Monster Recipe")
	static FString SetupLegShoulderFollow(UAnimBlueprint* AnimBlueprint, float ShoulderFollow, float MaxShoulderAngle = 25.f, float MinShoulderWidth = 0.f);
};
