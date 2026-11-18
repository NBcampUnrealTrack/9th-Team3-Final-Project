#include "knightMontageEditLibrary.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "EditorReimportHandler.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"

bool UknightMontageEditLibrary::SetMontageAnimation(UAnimMontage* Montage, UAnimSequenceBase* Animation)
{
	if (!Montage || !Animation || Montage->SlotAnimTracks.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("SetMontageAnimation: 몽타주(슬롯 트랙 1개 이상)와 애니가 필요합니다."));
		return false;
	}
	Montage->Modify();
	// 섹션·노티파이는 시간과 함께 '그 시간에 재생되는 애니'를 기억한다. 애니를 바꾸기 전에 절대 시간을 적어 두었다가
	// 새 애니에 다시 이어 준다(그대로 두면 옛 애니를 계속 참조한다).
	TArray<float> SectionTimes;
	for (const FCompositeSection& Section : Montage->CompositeSections)
	{
		SectionTimes.Add(Section.GetTime());
	}
	TArray<TPair<float, float>> NotifyTimes;
	for (const FAnimNotifyEvent& Notify : Montage->Notifies)
	{
		NotifyTimes.Emplace(Notify.GetTime(), Notify.GetDuration());
	}

	// 구간을 새로 만들어(처음~끝, 배속 1, 1회) 첫 슬롯 트랙의 구간을 모두 바꾼다.
	FAnimSegment Segment;
	Segment.SetAnimReference(Animation, true);
	Segment.StartPos = 0.f;
	FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;
	Track.AnimSegments.Reset();
	Track.AnimSegments.Add(Segment);
	Montage->SetCompositeLength(Montage->CalculateSequenceLength());

	for (int32 Index = 0; Index < Montage->CompositeSections.Num(); ++Index)
	{
		Montage->CompositeSections[Index].Link(Montage, SectionTimes[Index]);
	}
	for (int32 Index = 0; Index < Montage->Notifies.Num(); ++Index)
	{
		FAnimNotifyEvent& Notify = Montage->Notifies[Index];
		const float Start = NotifyTimes[Index].Key;
		const float Duration = NotifyTimes[Index].Value;
		Notify.Link(Montage, Start);
		if (Duration > 0.f)
		{
			Notify.EndLink.Link(Montage, Start + Duration);
		}
	}
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
}

FString UknightMontageEditLibrary::DumpObjectProperties(UObject* Object)
{
	FString Out;
	if (!Object)
	{
		return Out;
	}
	for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
	{
		const FProperty* const Property = *It;
		if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient))
		{
			continue;
		}
		for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
		{
			FString Value;
			Property->ExportText_InContainer(Index, Value, Object, nullptr, Object, PPF_None);
			const FString Name = Property->ArrayDim > 1 ? FString::Printf(TEXT("%s[%d]"), *Property->GetName(), Index) : Property->GetName();
			// 값 안의 줄바꿈은 한 줄로(이름=값 한 줄 형식 유지)
			Out += Name + TEXT("=") + Value.Replace(TEXT("\n"), TEXT("\\n")).Replace(TEXT("\r"), TEXT("")) + TEXT("\n");
		}
	}
	return Out;
}

bool UknightMontageEditLibrary::ImportObjectProperty(UObject* Object, const FString& PropertyName, const FString& ValueText)
{
	if (!Object)
	{
		return false;
	}
	FString Name = PropertyName;
	int32 Index = 0;
	int32 Bracket = INDEX_NONE;
	if (Name.FindChar(TEXT('['), Bracket) && Name.EndsWith(TEXT("]")))
	{
		Index = FCString::Atoi(*Name.Mid(Bracket + 1, Name.Len() - Bracket - 2));
		Name.LeftInline(Bracket);
	}
	FProperty* const Property = Object->GetClass()->FindPropertyByName(FName(*Name));
	if (!Property || Index < 0 || Index >= Property->ArrayDim)
	{
		UE_LOG(LogTemp, Error, TEXT("ImportObjectProperty: %s에 칸 %s가 없습니다."), *GetNameSafe(Object), *PropertyName);
		return false;
	}
	Object->Modify();
	void* const ValuePtr = Property->ContainerPtrToValuePtr<void>(Object, Index);
	if (!Property->ImportText_Direct(*ValueText, ValuePtr, Object, PPF_None))
	{
		UE_LOG(LogTemp, Error, TEXT("ImportObjectProperty: %s.%s 값을 읽지 못했습니다: %s"), *GetNameSafe(Object), *PropertyName, *ValueText);
		return false;
	}
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	Object->PostEditChangeProperty(Event);
	Object->MarkPackageDirty();
	return true;
}

int32 UknightMontageEditLibrary::RemoveNotifiesAt(UAnimMontage* Montage, UClass* NotifyClass, float Time, float Tolerance)
{
	if (!Montage || !NotifyClass)
	{
		return 0;
	}
	const int32 Removed = Montage->Notifies.RemoveAll([NotifyClass, Time, Tolerance](const FAnimNotifyEvent& Event)
	{
		const bool bClass = (Event.Notify && Event.Notify->IsA(NotifyClass)) || (Event.NotifyStateClass && Event.NotifyStateClass->IsA(NotifyClass));
		return bClass && FMath::Abs(Event.GetTriggerTime() - Time) <= Tolerance;
	});
	if (Removed > 0)
	{
		Montage->RefreshCacheData();
		Montage->MarkPackageDirty();
	}
	return Removed;
}

bool UknightMontageEditLibrary::SetNotifyStateRange(UAnimMontage* Montage, UAnimNotifyState* Instance, float Start, float Duration)
{
	if (!Montage || !Instance)
	{
		return false;
	}
	for (FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.NotifyStateClass != Instance)
		{
			continue;
		}
		const float End = FMath::Min(Start + Duration, Montage->GetPlayLength());
		Event.Link(Montage, Start);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Start));
		Event.SetDuration(End - Start);
		Event.EndLink.Link(Montage, End);
		Event.EndTriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(End));
		Montage->RefreshCacheData();
		Montage->MarkPackageDirty();
		return true;
	}
	return false;
}

bool UknightMontageEditLibrary::SetNotifyTime(UAnimMontage* Montage, UAnimNotify* Instance, float Time)
{
	if (!Montage || !Instance)
	{
		return false;
	}
	for (FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.Notify != Instance)
		{
			continue;
		}
		Event.Link(Montage, Time);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Time));
		Montage->RefreshCacheData();
		Montage->MarkPackageDirty();
		return true;
	}
	return false;
}

TArray<FString> UknightMontageEditLibrary::DescribeNotifies(UAnimMontage* Montage)
{
	TArray<FString> Lines;
	if (!Montage)
	{
		return Lines;
	}
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const UObject* const Object = Event.NotifyStateClass ? static_cast<const UObject*>(Event.NotifyStateClass) : static_cast<const UObject*>(Event.Notify);
		Lines.Add(FString::Printf(TEXT("%s %.3f %.3f %d %s"), Object ? *Object->GetClass()->GetName() : TEXT("None"), Event.GetTriggerTime(),
			Event.GetDuration(), Event.TrackIndex, Object ? *Object->GetName() : TEXT("")));
	}
	return Lines;
}

bool UknightMontageEditLibrary::SetMaterialVectorDefault(UMaterial* Material, FName ParameterName, FLinearColor Value)
{
	if (!Material)
	{
		return false;
	}
	bool bChanged = false;
	for (UMaterialExpression* const Expression : Material->GetExpressions())
	{
		UMaterialExpressionVectorParameter* const Parameter = Cast<UMaterialExpressionVectorParameter>(Expression);
		if (Parameter && Parameter->ParameterName == ParameterName)
		{
			Parameter->Modify();
			Parameter->DefaultValue = Value;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		Material->PreEditChange(nullptr);
		Material->PostEditChange();
		Material->MarkPackageDirty();
	}
	return bChanged;
}

bool UknightMontageEditLibrary::SetMaterialScalarDefault(UMaterial* Material, FName ParameterName, float Value)
{
	if (!Material)
	{
		return false;
	}
	bool bChanged = false;
	for (UMaterialExpression* const Expression : Material->GetExpressions())
	{
		UMaterialExpressionScalarParameter* const Parameter = Cast<UMaterialExpressionScalarParameter>(Expression);
		if (Parameter && Parameter->ParameterName == ParameterName)
		{
			Parameter->Modify();
			Parameter->DefaultValue = Value;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		Material->PreEditChange(nullptr);
		Material->PostEditChange();
		Material->MarkPackageDirty();
	}
	return bChanged;
}

int32 UknightMontageEditLibrary::ReplaceNiagaraRendererMaterial(UNiagaraSystem* System, UMaterialInterface* From, UMaterialInterface* To)
{
	if (!System || !From || !To)
	{
		return 0;
	}
	int32 Count = 0;
	const auto ReplaceIn = [&Count, From, To](const TArray<UNiagaraRendererProperties*>& Renderers)
	{
		for (UNiagaraRendererProperties* const Renderer : Renderers)
		{
			if (UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				if (Sprite->Material == From)
				{
					Sprite->Modify();
					Sprite->Material = To;
					++Count;
				}
			}
			else if (UNiagaraRibbonRendererProperties* const Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
			{
				if (Ribbon->Material == From)
				{
					Ribbon->Modify();
					Ribbon->Material = To;
					++Count;
				}
			}
		}
	};
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		// 경량(Stateless) 이미터는 렌더러를 따로 가진다.
		if (UNiagaraStatelessEmitter* const Stateless = Handle.GetStatelessEmitter())
		{
			ReplaceIn(Stateless->GetRenderers());
		}
		if (const FVersionedNiagaraEmitterData* const Data = Handle.GetEmitterData())
		{
			ReplaceIn(Data->GetRenderers());
		}
	}
	if (Count > 0)
	{
		System->MarkPackageDirty();
	}
	return Count;
}

bool UknightMontageEditLibrary::AddSkeletonSocket(USkeleton* Skeleton, const FName SocketName, const FName BoneName, const FVector Location, const FRotator Rotation)
{
	if (!Skeleton || SocketName.IsNone() || Skeleton->GetReferenceSkeleton().FindBoneIndex(BoneName) == INDEX_NONE)
	{
		UE_LOG(LogTemp, Error, TEXT("AddSkeletonSocket: 스켈레톤과 그 안의 뼈 이름이 필요합니다(%s)."), *BoneName.ToString());
		return false;
	}
	Skeleton->Modify();
	USkeletalMeshSocket* Socket = Skeleton->FindSocket(SocketName);
	if (!Socket)
	{
		Socket = NewObject<USkeletalMeshSocket>(Skeleton);
		Socket->SocketName = SocketName;
		Skeleton->Sockets.Add(Socket);
	}
	Socket->BoneName = BoneName;
	Socket->RelativeLocation = Location;
	Socket->RelativeRotation = Rotation;
	Socket->RelativeScale = FVector::OneVector;
	Skeleton->MarkPackageDirty();
	return true;
}
int32 UknightMontageEditLibrary::ReimportAssets(const TArray<UObject*>& Assets)
{
	int32 Count = 0;
	for (UObject* const Asset : Assets)
	{
		// 원본 파일이 없으면 묻지 않고 건너뛴다. 알림 창도 띄우지 않는다(자동 실행용).
		if (Asset && FReimportManager::Instance()->Reimport(Asset, /*bAskForNewFileIfMissing*/ false, /*bShowNotification*/ false,
			/*PreferredReimportFile*/ TEXT(""), /*SpecifiedReimportHandler*/ nullptr, /*SourceFileIndex*/ INDEX_NONE,
			/*bForceNewFile*/ false, /*bAutomated*/ true))
		{
			++Count;
		}
	}
	return Count;
}

bool UknightMontageEditLibrary::BindAnimNodePinToVariable(UAnimBlueprint* AnimBlueprint, FName NodeName, FName PinName, FName VariableName, const FString& DefaultValue)
{
	if (!AnimBlueprint)
	{
		return false;
	}
	UEdGraph* Graph = nullptr;
	UEdGraphNode* Target = nullptr;
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Candidate : Graphs)
	{
		if (!Candidate)
		{
			continue;
		}
		for (UEdGraphNode* const Node : Candidate->Nodes)
		{
			if (Node && Node->GetFName() == NodeName)
			{
				Graph = Candidate;
				Target = Node;
			}
		}
	}
	UEdGraphPin* const Pin = Target ? Target->FindPin(PinName, EGPD_Input) : nullptr;
	if (!Pin)
	{
		UE_LOG(LogTemp, Warning, TEXT("BindAnimNodePinToVariable: %s의 %s 핀을 못 찾았습니다."), *NodeName.ToString(), *PinName.ToString());
		return false;
	}
	if (FBlueprintEditorUtils::FindNewVariableIndex(AnimBlueprint, VariableName) == INDEX_NONE)
	{
		FBlueprintEditorUtils::AddMemberVariable(AnimBlueprint, VariableName, Pin->PinType, DefaultValue);
	}
	// 변수 읽기 노드를 핀 왼쪽에 놓고 잇는다(원래 핀의 상수 값은 더 이상 쓰이지 않는다).
	FGraphNodeCreator<UK2Node_VariableGet> Creator(*Graph);
	UK2Node_VariableGet* const Getter = Creator.CreateNode();
	Getter->VariableReference.SetSelfMember(VariableName);
	Getter->NodePosX = Target->NodePosX - 320;
	Getter->NodePosY = Target->NodePosY + 160;
	Creator.Finalize();
	UEdGraphPin* const Out = Getter->GetValuePin();
	if (!Out)
	{
		return false;
	}
	Pin->BreakAllPinLinks();
	const bool bConnected = Graph->GetSchema()->TryCreateConnection(Out, Pin);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBlueprint);
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
	return bConnected;
}

bool UknightMontageEditLibrary::SetAnimNodePinDefault(UAnimBlueprint* AnimBlueprint, FName NodeName, FName PinName, const FString& Value, FString& OutOldValue)
{
	if (!AnimBlueprint)
	{
		return false;
	}
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Graph : Graphs)
	{
		if (!Graph)
		{
			continue;
		}
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (!Node || Node->GetFName() != NodeName)
			{
				continue;
			}
			UEdGraphPin* const Pin = Node->FindPin(PinName, EGPD_Input);
			if (!Pin || Pin->LinkedTo.Num() > 0)
			{
				UE_LOG(LogTemp, Warning, TEXT("SetAnimNodePinDefault: %s의 %s 핀이 없거나 다른 노드에 이어져 있습니다."), *NodeName.ToString(), *PinName.ToString());
				return false;
			}
			OutOldValue = Pin->GetDefaultAsString();
			Node->Modify();
			Graph->GetSchema()->TrySetDefaultValue(*Pin, Value);
			FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBlueprint);
			FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
			return Pin->GetDefaultAsString() == Value;
		}
	}
	return false;
}
