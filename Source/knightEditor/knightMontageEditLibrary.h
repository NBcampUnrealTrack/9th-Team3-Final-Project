#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "knightMontageEditLibrary.generated.h"

class UAnimMontage;
class UMaterial;
class UMaterialInterface;
class UNiagaraSystem;
class UAnimSequenceBase;
class USkeleton;
class UAnimBlueprint;

/**
 * 몽타주 편집 도구(에디터 전용). Python에서 부른다(unreal.knightMontageEditLibrary). 저장은 호출한 쪽.
 *
 * 몽타주를 복제해 애니만 바꿔 새 공격을 만들 때 쓴다. MCP·Python으로는 몽타주 길이(SequenceLength)를 바꿀 수 없어서,
 * 길이가 다른 애니로 바꾸면 몽타주가 예전 길이에서 끝나 버렸다.
 */
UCLASS()
class KNIGHTEDITOR_API UknightMontageEditLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Montage의 첫 슬롯 트랙을 Animation 한 구간(처음부터 끝까지, 배속 1)으로 바꾸고 몽타주 길이를 그 애니 길이에 맞춘다.
	 * 슬롯 이름과 섹션·노티파이 시간은 그대로 두고, 그것들이 기억하는 애니만 새 애니로 다시 잇는다
	 * (노티파이 시간을 새 애니에 맞춰 옮기는 것은 호출한 쪽). 실패하면 false.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static bool SetMontageAnimation(UAnimMontage* Montage, UAnimSequenceBase* Animation);

	/**
	 * 객체의 모든 칸(Transient 제외)을 '이름=값' 한 줄씩 글로 뽑는다. 값은 언리얼 텍스트 형식(ExportText).
	 * 에셋 병합 때 세 버전의 BP 값을 비교하려고 만들었다(Python dir()은 EditDefaultsOnly 칸을 보여 주지 않는다).
	 * 고정 크기 배열 칸은 '이름[번호]'로 나눈다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static FString DumpObjectProperties(UObject* Object);

	/**
	 * DumpObjectProperties 형식의 값 글로 칸 하나를 바꾼다(PropertyName은 '이름' 또는 '이름[번호]'). 실패하면 false.
	 * 저장·BP 컴파일은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static bool ImportObjectProperty(UObject* Object, const FString& PropertyName, const FString& ValueText);

	/**
	 * 몽타주에서 NotifyClass(노티파이 또는 노티파이 상태) 중 시작 시각이 Time(±Tolerance초)인 것을 지운다. 지운 개수를 돌려준다.
	 * 같은 종류가 여러 개인 몽타주에서 하나만 바꿀 때 쓴다(Python에서는 노티파이 배열을 직접 고칠 수 없다). 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static int32 RemoveNotifiesAt(UAnimMontage* Montage, UClass* NotifyClass, float Time, float Tolerance = 0.01f);

	/**
	 * 몽타주의 노티파이 상태(Instance) 구간을 Start부터 Duration초로 다시 잇는다. 찾았으면 true. 저장은 호출한 쪽.
	 * AnimationLibrary.add_animation_notify_state_event는 몽타주에서 시작을 Start + Duration에 잇는다. 추가한 뒤 이 함수로 바로잡는다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static bool SetNotifyStateRange(UAnimMontage* Montage, UAnimNotifyState* Instance, float Start, float Duration);

	/** 몽타주의 노티파이(Instance, 한 번 실행하는 것)를 Time으로 옮긴다. 찾았으면 true. 저장은 호출한 쪽. */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static bool SetNotifyTime(UAnimMontage* Montage, UAnimNotify* Instance, float Time);

	/** 노티파이마다 "클래스 시작 길이 트랙" 한 줄. 내보낸 텍스트의 LinkValue는 시작 시각이 아니라서 실제 시각은 이것으로 읽는다. */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static TArray<FString> DescribeNotifies(UAnimMontage* Montage);

	/**
	 * 머티리얼의 벡터 파라미터 노드 기본값을 바꾼다(Python에서는 노드에 닿을 수 없다). 바꾼 노드가 있으면 true. 저장은 호출한 쪽.
	 * 색 톤을 한꺼번에 바꿀 때 쓴다. 재컴파일까지 한다.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static bool SetMaterialVectorDefault(UMaterial* Material, FName ParameterName, FLinearColor Value);

	/** 위와 같고 스칼라 파라미터용. */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static bool SetMaterialScalarDefault(UMaterial* Material, FName ParameterName, float Value);

	/**
	 * 나이아가라 이펙트의 스프라이트·리본 렌더러 중 From 머티리얼을 쓰는 것을 To로 바꾼다. 바꾼 렌더러 개수를 돌려준다.
	 * Python에서는 이미터 안의 렌더러에 닿을 수 없어서 만들었다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static int32 ReplaceNiagaraRendererMaterial(UNiagaraSystem* System, UMaterialInterface* From, UMaterialInterface* To);

	/**
	 * Skeleton에 소켓을 추가한다(이미 있으면 위치·회전만 바꾼다). Location·Rotation은 Bone 공간(메시 스케일 적용 전 값).
	 * Python에서는 USkeletalMeshSocket의 SocketName·BoneName이 읽기 전용이라 직접 만들 수 없다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static bool AddSkeletonSocket(USkeleton* Skeleton, FName SocketName, FName BoneName, FVector Location, FRotator Rotation);

	/**
	 * 에셋을 원본 파일에서 다시 가져온다(에디터 메뉴의 Reimport와 같음). 소리의 볼륨·사운드 클래스 같은 설정은 그대로 둔다.
	 * Python의 AssetImportTask로 덮어쓰면 설정이 초기화되어서 만들었다. 다시 가져온 개수를 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static int32 ReimportAssets(const TArray<UObject*>& Assets);

	/**
	 * 애니 BP 그래프의 노드(NodeName, 예: AnimGraphNode_TwoBoneIK_0)의 입력 핀(PinName)을 같은 이름의 새 BP 변수에 잇는다.
	 * 변수는 핀과 같은 형식, 기본값은 DefaultValue(내보내기 글 형식, 비우면 핀의 지금 값)로 만들고 다시 컴파일한다. 성공하면 true. 저장은 호출한 쪽.
	 * 핀 값이 그래프 상수라 파이썬으로 못 바꿔서 만들었다(모션 전시 맵의 양손 쥐기 비교용 복제 ABP에 쓴다).
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static bool BindAnimNodePinToVariable(UAnimBlueprint* AnimBlueprint, FName NodeName, FName PinName, FName VariableName, const FString& DefaultValue);

	/**
	 * 애니 BP 그래프 노드의 입력 핀 기본값(상수)을 바꾸고 다시 컴파일한다. Value는 핀 기본값 글 형식(벡터는 "X,Y,Z").
	 * 바꾸기 전 값을 OutOldValue로 돌려준다. 성공하면 true. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static bool SetAnimNodePinDefault(UAnimBlueprint* AnimBlueprint, FName NodeName, FName PinName, const FString& Value, FString& OutOldValue);

	/**
	 * 몽타주 첫 슬롯을 Sequences[i]의 Starts[i]~Ends[i] 구간들로 다시 짠다(골격은 첫 시퀀스의 것으로 바꾼다). 몬스터 몸을 다른 골격으로
	 * 바꾸면서 몽타주 이름(어빌리티·코드가 찾는 이름)과 노티파이 설정은 남길 때 쓴다. Sections[i]가 None이 아니면 그 구간 시작에 섹션을
	 * 열고, None이면 앞 섹션이 이어진다. LoopSection은 자기 자신으로 이어진다. 노티파이 시간은 그대로이니 RetimeMontageNotifies로 옮긴다.
	 * 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static bool RebuildMontageClips(UAnimMontage* Montage, const TArray<UAnimSequenceBase*>& Sequences, const TArray<float>& Starts,
		const TArray<float>& Ends, const TArray<FName>& Sections, FName LoopSection);

	/**
	 * 모든 노티파이의 시작·끝 시각을 OldTimes → NewTimes 꺾은선으로 옮긴다(키 사이는 비례, 바깥은 기울기 1, 몽타주 길이로 자른다).
	 * 예: 옛 타격 0.37~0.50초를 새 애니의 1.10~1.30초로. 판정·잔상·소리·튜토리얼 멈춤 지점이 같은 동작 순간에 남는다.
	 * 키가 없으면 시각은 그대로 두고 몽타주에 다시 잇기만 한다. 옮긴 개수를 돌려준다. 저장은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static int32 RetimeMontageNotifies(UAnimMontage* Montage, const TArray<float>& OldTimes, const TArray<float>& NewTimes);

	/** 몽타주에서 NotifyClass(또는 그 자식) 노티파이·노티파이 상태를 모두 지운다. 지운 개수를 돌려준다. 저장은 호출한 쪽. */
	UFUNCTION(BlueprintCallable, Category="Knight|Montage")
	static int32 RemoveNotifiesOfClass(UAnimMontage* Montage, UClass* NotifyClass);

	/**
	 * Object의 이름(FName) 칸 중 값이 Names의 키인 것을 값으로 바꾼다. 구조체·배열 안까지 본다. 몽타주면 노티파이 객체들도 본다.
	 * 골격을 바꿀 때 판정 소켓·조준 뼈·락온 소켓 같은 뼈 이름을 한꺼번에 옮기려고 만들었다. 바꾼 칸 수를 돌려준다. 저장·BP 컴파일은 호출한 쪽.
	 */
	UFUNCTION(BlueprintCallable, Category="Knight|Editor")
	static int32 RemapNameProperties(UObject* Object, const TMap<FName, FName>& Names);
};