#include "knightMonsterRecipeLibrary.h"

#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterAreaAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterDeath.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterMeleeAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterReaction.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Attributes/knightMonsterAttributeSet.h"
#include "AbilitySystem/knightAbilitySet.h"
#include "AI/knightBossAIController.h"
#include "AI/knightMonsterStateTreeNodes.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "System/knightGameplayTags.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify_PlaySound.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/BlendSpace.h"
#include "Animation/knightAnimNode_LegPlacement.h"
#include "Animation/knightAnimNode_LookAt.h"
#include "Animation/knightAnimNode_WingClearance.h"
#include "Animation/knightAnimNotifyState_MeleeTrace.h"
#include "Animation/knightAnimNotifyState_PlayRate.h"
#include "Tutorial/knightAnimNotify_TutorialPausePoint.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "EdGraph/EdGraph.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "FileHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffect.h"
#include "GameplayEffectComponents/AdditionalEffectsGameplayEffectComponent.h"
#include "IAssetTools.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/MessageLog.h"
#include "MeshUtilitiesCommon.h"
#include "MeshUtilitiesEngine.h"
#include "Misc/PackageName.h"
#include "Monster/knightMonsterBodyBlockerComponent.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "Monster/knightMonsterDefinition.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterDiveAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterGlideAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterFlybyAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterRushAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterTornadoAttack.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_MonsterProjectileAttack.h"
#include "Monster/knightMonsterAirTurnComponent.h"
#include "Monster/knightMonsterHoverComponent.h"
#include "Monster/knightMonsterPartData.h"
#include "Monster/knightMonsterPushOutComponent.h"
#include "PhysicsAssetUtils.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeConcatenator.h"
#include "Sound/SoundNodeDelay.h"
#include "Sound/SoundNodeLooping.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Misc/FileHelper.h"
#include "Algo/Sort.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "knightEditor.h"
#include "knightFootLockLibrary.h"
#include "knightMonsterRecipe.h"

#define LOCTEXT_NAMESPACE "knightMonsterRecipe"

namespace knightRecipe
{
	// 공용 에셋. 몬스터별 차이는 레시피와 몬스터 DA에만 둔다.
	const TCHAR* const SharedRoot = TEXT("/Game/Knight/Creatures/Shared");
	const TCHAR* const SharedStateTree = TEXT("/Game/Knight/Creatures/Shared/AI/ST_Monster_Default");
	const TCHAR* const SharedController = TEXT("/Game/Knight/Creatures/Shared/AI/BP_MonsterAIController");
	const TCHAR* const SharedAnimBlueprint = TEXT("/Game/Knight/Creatures/Shared/Animations/ABP_Monster_Base");
	const TCHAR* const SharedEnrage = TEXT("/Game/Knight/Creatures/Shared/Effects/GE_Monster_Enrage");
	const TCHAR* const SharedExhaust = TEXT("/Game/Knight/Creatures/Shared/Effects/GE_Monster_Exhaust");
	const TCHAR* const SharedRageReset = TEXT("/Game/Knight/Creatures/Shared/Effects/GE_Monster_RageReset");
	const TCHAR* const SharedStaminaRestore = TEXT("/Game/Knight/Creatures/Shared/Effects/GE_Monster_StaminaRestore");

	// 공용 에셋을 처음 만들 때 바탕으로 쓰는 잔열 에셋.
	const TCHAR* const SourceRoot = TEXT("/Game/Knight/Creatures/Janyeol");

	const FName MessageLogName = TEXT("knightMonsterRecipe");

	/** Build 결과. 끝나면 출력 로그와 메시지 로그(에디터)에 남긴다. */
	struct FLog
	{
		TArray<FString> Errors;
		TArray<FString> Warnings;
		TArray<FString> Infos;

		void Error(const FString& Message) { Errors.Add(Message); }
		void Warning(const FString& Message) { Warnings.Add(Message); }
		void Info(const FString& Message) { Infos.Add(Message); }

		void Flush(const FString& Title) const
		{
			UE_LOG(LogknightEditor, Display, TEXT("RECIPE| %s: %d error(s), %d warning(s)"), *Title, Errors.Num(), Warnings.Num());
			for (const FString& Message : Errors) { UE_LOG(LogknightEditor, Error, TEXT("RECIPE|   오류: %s"), *Message); }
			for (const FString& Message : Warnings) { UE_LOG(LogknightEditor, Warning, TEXT("RECIPE|   경고: %s"), *Message); }
			for (const FString& Message : Infos) { UE_LOG(LogknightEditor, Display, TEXT("RECIPE|   %s"), *Message); }

			if (GIsEditor && !IsRunningCommandlet())
			{
				FMessageLog Log(MessageLogName);
				Log.NewPage(FText::FromString(Title));
				for (const FString& Message : Errors) { Log.Error(FText::FromString(Message)); }
				for (const FString& Message : Warnings) { Log.Warning(FText::FromString(Message)); }
				for (const FString& Message : Infos) { Log.Info(FText::FromString(Message)); }
				Log.Notify(FText::FromString(Title), EMessageSeverity::Info, true);
			}
		}
	};

	FGameplayTag Tag(const TCHAR* Name)
	{
		return FGameplayTag::RequestGameplayTag(FName(Name));
	}

	FString ObjectPath(const FString& PackagePath)
	{
		return PackagePath + TEXT(".") + FPackageName::GetShortName(PackagePath);
	}

	template<typename T>
	T* LoadAsset(const FString& PackagePath)
	{
		if (!FPackageName::DoesPackageExist(PackagePath) && !FindPackage(nullptr, *PackagePath))
		{
			return nullptr;
		}
		return LoadObject<T>(nullptr, *ObjectPath(PackagePath));
	}

	UClass* LoadBlueprintClass(const FString& PackagePath)
	{
		const UBlueprint* const Blueprint = LoadAsset<UBlueprint>(PackagePath);
		return Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
	}

	// 리플렉션으로 값을 쓴다. 게임 클래스의 protected 프로퍼티(어빌리티 설정 등)를 에디터 모듈에서 채우기 위한 것.

	template<typename T>
	T* ValuePtr(const UStruct* Type, void* Container, FName Name, FLog* Log)
	{
		FProperty* const Property = FindFProperty<FProperty>(Type, Name);
		if (!Property || Property->GetElementSize() != sizeof(T))
		{
			if (Log)
			{
				Log->Error(FString::Printf(TEXT("%s에 %s 프로퍼티가 없거나 형식이 다릅니다. 레시피 생성기를 확인하세요."), *Type->GetName(), *Name.ToString()));
			}
			return nullptr;
		}
		return Property->ContainerPtrToValuePtr<T>(Container);
	}

	template<typename T>
	void SetValue(UObject* Object, FName Name, const T& Value, FLog& Log)
	{
		if (T* const Ptr = ValuePtr<T>(Object->GetClass(), Object, Name, &Log))
		{
			*Ptr = Value;
		}
	}

	template<typename T>
	bool GetValue(const UObject* Object, FName Name, T& OutValue)
	{
		if (const T* const Ptr = ValuePtr<T>(Object->GetClass(), const_cast<UObject*>(Object), Name, nullptr))
		{
			OutValue = *Ptr;
			return true;
		}
		return false;
	}

	void SetBool(UObject* Object, FName Name, bool bValue, FLog& Log)
	{
		if (FBoolProperty* const Property = FindFProperty<FBoolProperty>(Object->GetClass(), Name))
		{
			Property->SetPropertyValue_InContainer(Object, bValue);
			return;
		}
		Log.Error(FString::Printf(TEXT("%s에 %s 프로퍼티가 없습니다."), *Object->GetClass()->GetName(), *Name.ToString()));
	}

	bool GetBool(const UObject* Object, FName Name)
	{
		const FBoolProperty* const Property = FindFProperty<FBoolProperty>(Object->GetClass(), Name);
		return Property && Property->GetPropertyValue_InContainer(Object);
	}

	void SetObject(UObject* Object, FName Name, UObject* Value, FLog& Log)
	{
		if (FObjectPropertyBase* const Property = FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name))
		{
			Property->SetObjectPropertyValue_InContainer(Object, Value);
			return;
		}
		Log.Error(FString::Printf(TEXT("%s에 %s 프로퍼티가 없습니다."), *Object->GetClass()->GetName(), *Name.ToString()));
	}

	template<typename T = UObject>
	T* GetObject(const UObject* Object, FName Name)
	{
		const FObjectPropertyBase* const Property = Object ? FindFProperty<FObjectPropertyBase>(Object->GetClass(), Name) : nullptr;
		return Property ? Cast<T>(Property->GetObjectPropertyValue_InContainer(Object)) : nullptr;
	}

	/** 만들거나 고친 패키지. Build가 끝날 때 한꺼번에 저장한다. */
	struct FContext
	{
		const UknightMonsterRecipe* Recipe = nullptr;
		FLog Log;
		FString Root;
		FString Prefix;
		TSet<UPackage*> Touched;

		FString Path(const TCHAR* Folder, const FString& Name) const
		{
			return Folder && *Folder ? Root / Folder / Name : Root / Name;
		}

		void Touch(UObject* Object)
		{
			Object->MarkPackageDirty();
			Touched.Add(Object->GetPackage());
		}
	};

	template<typename T>
	T* FindOrCreateAsset(const FString& PackagePath, bool& bOutCreated)
	{
		if (T* const Existing = LoadAsset<T>(PackagePath))
		{
			bOutCreated = false;
			return Existing;
		}
		UPackage* const Package = CreatePackage(*PackagePath);
		T* const Asset = NewObject<T>(Package, *FPackageName::GetShortName(PackagePath), RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Asset);
		bOutCreated = true;
		return Asset;
	}

	UBlueprint* FindOrCreateBlueprint(FContext& Context, const FString& PackagePath, UClass* ParentClass)
	{
		if (UBlueprint* const Existing = LoadAsset<UBlueprint>(PackagePath))
		{
			if (Existing->ParentClass != ParentClass)
			{
				Context.Log.Warning(FString::Printf(TEXT("%s의 부모 클래스가 %s입니다(레시피는 %s). 부모는 바꾸지 않습니다."), *PackagePath,
					*GetNameSafe(Existing->ParentClass), *GetNameSafe(ParentClass)));
			}
			return Existing;
		}
		UPackage* const Package = CreatePackage(*PackagePath);
		UBlueprint* const Blueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, Package, *FPackageName::GetShortName(PackagePath), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		FAssetRegistryModule::AssetCreated(Blueprint);
		Context.Log.Info(FString::Printf(TEXT("만듦 %s"), *PackagePath));
		return Blueprint;
	}

	UObject* DuplicateAsset(const FString& SourcePackage, const FString& TargetPackage)
	{
		UObject* const Source = LoadAsset<UObject>(SourcePackage);
		if (!Source)
		{
			return nullptr;
		}
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		return AssetTools.DuplicateAsset(FPackageName::GetShortName(TargetPackage), FPackageName::GetLongPackagePath(TargetPackage), Source);
	}

	bool SavePackages(const TSet<UPackage*>& Packages)
	{
		TArray<UPackage*> List = Packages.Array();
		return List.IsEmpty() || UEditorLoadingAndSavingUtils::SavePackages(List, false);
	}

	UObject* GetCDO(const UBlueprint* Blueprint)
	{
		return Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
	}

	bool HasBoneOrSocket(const USkeletalMesh* Mesh, FName Name)
	{
		return Mesh && (Mesh->GetRefSkeleton().FindBoneIndex(Name) != INDEX_NONE || Mesh->FindSocket(Name) != nullptr);
	}
}

using namespace knightRecipe;

////////////////////////////////////////////////////////////////////
// 몽타주

namespace knightRecipe
{
	int32 FindOrAddNotifyTrack(UAnimMontage* Montage, FName TrackName)
	{
		const int32 Existing = Montage->AnimNotifyTracks.IndexOfByPredicate([TrackName](const FAnimNotifyTrack& Track) { return Track.TrackName == TrackName; });
		if (Existing != INDEX_NONE)
		{
			return Existing;
		}
		return Montage->AnimNotifyTracks.Add(FAnimNotifyTrack(TrackName, FLinearColor::White));
	}

	void AddNotifyState(UAnimMontage* Montage, UAnimNotifyState* NotifyState, float Start, float End, int32 TrackIndex)
	{
		FAnimNotifyEvent& Event = Montage->Notifies.AddDefaulted_GetRef();
		Event.NotifyName = FName(*NotifyState->GetNotifyName());
		Event.NotifyStateClass = NotifyState;
		Event.Link(Montage, Start);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Start));
		Event.SetDuration(End - Start);
		Event.EndLink.Link(Montage, End);
		Event.EndTriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(End));
		Event.TrackIndex = TrackIndex;
		Event.Guid = FGuid::NewGuid();
	}

	/**
	 * 시퀀스들을 DefaultSlot에 이어 붙인 몽타주를 만들거나 고친다. 판정(Knight Melee Trace)과 재생 속도(Knight Play Rate)
	 * 노티파이는 레시피 것으로 바꾸고, 그 밖의 노티파이(사운드 등)는 남긴다. bLoopLast면 마지막 시퀀스가 Loop 섹션이 된다.
	 */
	UAnimMontage* BuildMontage(FContext& Context, const FString& Name, TConstArrayView<UAnimSequence*> Sequences, bool bLoopLast, bool bAutoBlendOut,
		TConstArrayView<FknightRecipePlayRateWindow> PlayRates = {}, TConstArrayView<FknightRecipeHitWindow> Hits = {})
	{
		if (Sequences.IsEmpty() || !Sequences[0])
		{
			return nullptr;
		}
		const FString PackagePath = Context.Path(TEXT("Montages"), Name);
		bool bCreated = false;
		UAnimMontage* const Montage = FindOrCreateAsset<UAnimMontage>(PackagePath, bCreated);
		Montage->Modify();
		if (Montage->GetSkeleton() != Sequences[0]->GetSkeleton())
		{
			Montage->SetSkeleton(Sequences[0]->GetSkeleton());
		}
		if (Montage->SlotAnimTracks.IsEmpty())
		{
			Montage->SlotAnimTracks.AddDefaulted();
		}

		FSlotAnimationTrack& SlotTrack = Montage->SlotAnimTracks[0];
		SlotTrack.SlotName = FAnimSlotGroup::DefaultSlotName;
		SlotTrack.AnimTrack.AnimSegments.Reset();
		float Length = 0.f;
		for (UAnimSequence* const Sequence : Sequences)
		{
			FAnimSegment Segment;
			Segment.SetAnimReference(Sequence, true);
			Segment.StartPos = Length;
			SlotTrack.AnimTrack.AnimSegments.Add(Segment);
			Length += Sequence->GetPlayLength();
		}
		Montage->SetCompositeLength(Length);

		Montage->CompositeSections.Reset();
		FCompositeSection DefaultSection;
		DefaultSection.SectionName = TEXT("Default");
		DefaultSection.Link(Montage, 0.f);
		const bool bLoop = bLoopLast && Sequences.Num() > 1;
		if (bLoop)
		{
			DefaultSection.NextSectionName = TEXT("Loop");
		}
		Montage->CompositeSections.Add(DefaultSection);
		if (bLoop)
		{
			FCompositeSection LoopSection;
			LoopSection.SectionName = TEXT("Loop");
			LoopSection.Link(Montage, Length - Sequences.Last()->GetPlayLength());
			LoopSection.NextSectionName = TEXT("Loop");
			Montage->CompositeSections.Add(LoopSection);
		}
		Montage->bEnableAutoBlendOut = bAutoBlendOut;

		Montage->Notifies.RemoveAll([](const FAnimNotifyEvent& Event)
		{
			return Event.NotifyStateClass && (Event.NotifyStateClass->IsA<UknightAnimNotifyState_MeleeTrace>() || Event.NotifyStateClass->IsA<UknightAnimNotifyState_PlayRate>());
		});
		for (int32 Index = 0; Index < Hits.Num(); ++Index)
		{
			const FknightRecipeHitWindow& Hit = Hits[Index];
			UknightAnimNotifyState_MeleeTrace* const Trace = NewObject<UknightAnimNotifyState_MeleeTrace>(Montage, NAME_None, RF_Transactional);
			SetValue(Trace, TEXT("TraceParams"), Hit.Trace, Context.Log);
			AddNotifyState(Montage, Trace, Hit.Start, Hit.End, FindOrAddNotifyTrack(Montage, *FString::Printf(TEXT("Hit%d"), Index + 1)));
		}
		for (const FknightRecipePlayRateWindow& Window : PlayRates)
		{
			UknightAnimNotifyState_PlayRate* const PlayRate = NewObject<UknightAnimNotifyState_PlayRate>(Montage, NAME_None, RF_Transactional);
			SetValue<float>(PlayRate, TEXT("PlayRate"), Window.PlayRate, Context.Log);
			AddNotifyState(Montage, PlayRate, Window.Start, Window.End, FindOrAddNotifyTrack(Montage, TEXT("PlayRate")));
		}
		Montage->SortNotifies();
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		Context.Touch(Montage);
		if (bCreated)
		{
			Context.Log.Info(FString::Printf(TEXT("만듦 %s"), *PackagePath));
		}
		return Montage;
	}

	UAnimMontage* BuildMontage(FContext& Context, const FString& Name, UAnimSequence* Sequence, bool bAutoBlendOut = true)
	{
		return Sequence ? BuildMontage(Context, Name, TArray<UAnimSequence*>{ Sequence }, false, bAutoBlendOut) : nullptr;
	}

	/** 시퀀스의 Start ~ End(초) 구간만 재생하는 몽타주. End가 0이거나 길이를 넘으면 끝까지. */
	UAnimMontage* BuildRangeMontage(FContext& Context, const FString& Name, UAnimSequence* Sequence, float Start, float End)
	{
		UAnimMontage* const Montage = BuildMontage(Context, Name, Sequence);
		if (!Montage)
		{
			return nullptr;
		}
		const float Length = Sequence->GetPlayLength();
		const float RangeEnd = End > 0.f ? FMath::Min(End, Length) : Length;
		const float RangeStart = FMath::Clamp(Start, 0.f, RangeEnd);
		FAnimSegment& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
		Segment.AnimStartTime = RangeStart;
		Segment.AnimEndTime = RangeEnd;
		Montage->SetCompositeLength(RangeEnd - RangeStart);
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		return Montage;
	}

	/**
	 * 몽타주에 재생 속도 구간(시퀀스 시간 기준, Offset을 빼서 몽타주 시간으로 옮김)을 더하고, 구간을 반영한 실제 재생 시간을 돌려준다.
	 * BuildMontage가 PlayRate 노티파이를 지운 뒤에 부른다.
	 */
	float AddPlayRateWindows(FContext& Context, UAnimMontage* Montage, TConstArrayView<FknightRecipePlayRateWindow> Windows, float Offset)
	{
		const float Length = Montage->GetPlayLength();
		float RealTime = Length;
		for (const FknightRecipePlayRateWindow& Window : Windows)
		{
			const float Start = FMath::Clamp(Window.Start - Offset, 0.f, Length);
			const float End = FMath::Clamp(Window.End - Offset, Start, Length);
			if (End <= Start || Window.PlayRate <= 0.f)
			{
				continue;
			}
			UknightAnimNotifyState_PlayRate* const PlayRate = NewObject<UknightAnimNotifyState_PlayRate>(Montage, NAME_None, RF_Transactional);
			SetValue<float>(PlayRate, TEXT("PlayRate"), Window.PlayRate, Context.Log);
			AddNotifyState(Montage, PlayRate, Start, End, FindOrAddNotifyTrack(Montage, TEXT("PlayRate")));
			RealTime += (End - Start) / Window.PlayRate - (End - Start);
		}
		if (!Windows.IsEmpty())
		{
			Montage->SortNotifies();
			Montage->RefreshCacheData();
			Montage->PostEditChange();
		}
		return RealTime;
	}
}

////////////////////////////////////////////////////////////////////
// 어빌리티

namespace knightRecipe
{
	TSubclassOf<UGameplayAbility> BuildAttackAbility(FContext& Context, const FknightRecipeAttack& Attack)
	{
		const FString Name = FString::Printf(TEXT("%s_%s"), *Context.Prefix, *Attack.Name.ToString());
		TArray<UAnimSequence*> Sequences{ Attack.Animation.Get() };
		for (UAnimSequence* const Follow : Attack.FollowAnimations)
		{
			if (Follow)
			{
				Sequences.Add(Follow);
			}
		}
		UAnimMontage* const Montage = BuildMontage(Context, TEXT("AM_") + Name, Sequences, false, true, Attack.PlayRateWindows,
			Attack.Type == EknightRecipeAttackType::Melee ? TConstArrayView<FknightRecipeHitWindow>(Attack.HitWindows) : TConstArrayView<FknightRecipeHitWindow>());
		if (Montage && Attack.BlendOutTime >= 0.f)
		{
			Montage->BlendOut.SetBlendTime(Attack.BlendOutTime);
		}
		if (Montage)
		{
			// 튜토리얼 일시정지 지점도 판정처럼 레시피 것으로 바꾼다.
			Montage->Notifies.RemoveAll([](const FAnimNotifyEvent& Event)
			{
				return Event.Notify && Event.Notify->IsA<UknightAnimNotify_TutorialPausePoint>();
			});
			for (const FknightRecipePausePoint& Pause : Attack.PausePoints)
			{
				UknightAnimNotify_TutorialPausePoint* const Notify = NewObject<UknightAnimNotify_TutorialPausePoint>(Montage, NAME_None, RF_Transactional);
				Notify->Point = Pause.Point;
				FAnimNotifyEvent& Event = Montage->Notifies.AddDefaulted_GetRef();
				Event.NotifyName = FName(*Notify->GetNotifyName());
				Event.Notify = Notify;
				Event.Link(Montage, Pause.Time);
				Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Pause.Time));
				Event.TrackIndex = FindOrAddNotifyTrack(Montage, TEXT("Tutorial"));
				Event.Guid = FGuid::NewGuid();
			}
			Montage->SortNotifies();
			Montage->RefreshCacheData();
		}

		UClass* const Parent = Attack.Type == EknightRecipeAttackType::Melee ? UknightGameplayAbility_MonsterMeleeAttack::StaticClass()
			: UknightGameplayAbility_MonsterAreaAttack::StaticClass();
		UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(TEXT("Abilities"), TEXT("GA_") + Name), Parent);
		UObject* const CDO = GetCDO(Blueprint);
		FLog& Log = Context.Log;

		// 공중 턴이 있는 몬스터는 턴 태그로 지상·공중 공격을 나눈다.
		FknightMonsterAttackSelection Selection = Attack.Selection;
		if (Context.Recipe->AirGroundTurnTime > 0.f)
		{
			(Attack.bAirAttack ? Selection.RequiredOwnerTags : Selection.BlockedOwnerTags).AddTag(Tag(TEXT("State.Monster.Airborne")));
		}
		SetValue(CDO, TEXT("Selection"), Selection, Log);
		SetValue(CDO, TEXT("HitParams"), Attack.HitParams, Log);
		SetObject(CDO, TEXT("Montage"), Montage, Log);
		SetValue<float>(CDO, TEXT("StartTurnYaw"), Attack.StartTurnYaw, Log);
		SetValue<bool>(CDO, TEXT("bStartTurnToTarget"), Attack.bStartTurnToTarget, Log);
		SetValue<float>(CDO, TEXT("StartTurnRate"), Attack.StartTurnRate, Log);
		SetValue<float>(CDO, TEXT("StartTurnMaxTime"), Attack.StartTurnMaxTime, Log);
		if (Attack.Type == EknightRecipeAttackType::Area)
		{
			SetValue<float>(CDO, TEXT("WindupTime"), Attack.WindupTime, Log);
			SetValue<float>(CDO, TEXT("ActiveTime"), Attack.ActiveTime, Log);
			SetValue<float>(CDO, TEXT("RecoveryTime"), Attack.RecoveryTime, Log);
			SetValue(CDO, TEXT("AreaOffset"), Attack.AreaOffset, Log);
			SetValue<float>(CDO, TEXT("AreaRadius"), Attack.AreaRadius, Log);
			SetValue(CDO, TEXT("TelegraphCue"), Attack.TelegraphCue, Log);
			SetValue<float>(CDO, TEXT("LungeMaxDistance"), Attack.LungeMaxDistance, Log);
			SetValue<float>(CDO, TEXT("LungeStartTime"), Attack.LungeStartTime, Log);
			SetValue<float>(CDO, TEXT("LungeEndTime"), Attack.LungeEndTime, Log);
		}
		else
		{
			SetValue<float>(CDO, TEXT("LungeMaxDistance"), Attack.LungeMaxDistance, Log);
			SetValue<float>(CDO, TEXT("LungeReach"), Attack.LungeReach, Log);
			SetValue<float>(CDO, TEXT("LungeStartTime"), Attack.LungeStartTime, Log);
			SetValue<float>(CDO, TEXT("LungeEndTime"), Attack.LungeEndTime, Log);
			SetValue<float>(CDO, TEXT("RecoilDistance"), Attack.RecoilDistance, Log);
			SetValue<float>(CDO, TEXT("RecoilStartTime"), Attack.RecoilStartTime, Log);
			SetValue<float>(CDO, TEXT("RecoilEndTime"), Attack.RecoilEndTime, Log);
		}

		FGameplayTagContainer AbilityTags(Tag(TEXT("Ability.Attack")));
		if (Attack.bRanged)
		{
			AbilityTags.AddTag(Tag(TEXT("Ability.Attack.Ranged")));
		}
		SetValue(CDO, TEXT("AbilityTags"), AbilityTags, Log);

		// 부위가 부서져 고를 수 없게 된 공격은 다른 경로로도 발동하지 않게 한다.
		FGameplayTagContainer Blocked;
		Blocked.AddTag(Tag(TEXT("State.Dead")));
		Blocked.AddTag(Tag(TEXT("State.HitReact")));
		Blocked.AppendTags(Selection.BlockedOwnerTags);
		SetValue(CDO, TEXT("ActivationBlockedTags"), Blocked, Log);

		Context.Touch(Blueprint);
		return Blueprint->GeneratedClass.Get();
	}

	struct FReactionSettings
	{
		FString Name;
		FGameplayTag StateTag;
		float HoldTime = 0.f;
		float RecoverTime = 0.f;
		UAnimMontage* HoldMontage = nullptr;
		UAnimMontage* RecoverMontage = nullptr;
		FGameplayTagContainer RecoverTags;
		bool bRestorePoise = false;
		float MaxPoiseGrowth = 0.25f;
		bool bCancelOtherReactions = false;
		FGameplayTag TriggerTag;
		EGameplayAbilityTriggerSource::Type TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
		/**
		 * 경직 반응(패링·부위 파괴)은 State.Monster.NoFlinch 동안 시작하지 않는다(다이브가 패링을 직접 처리).
		 * 포효·이륙·착지(SuperArmor)와 다운 중에도 시작하지 않는다. 서 있는 경직 몽타주가 그 몽타주를 덮기 때문이다.
		 */
		bool bFlinch = false;
		bool bReplayIfInterrupted = false;
	};

	TSubclassOf<UGameplayAbility> BuildReactionAbility(FContext& Context, const FReactionSettings& Settings)
	{
		UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(TEXT("Abilities"), FString::Printf(TEXT("GA_%s_%s"), *Context.Prefix, *Settings.Name)),
			UknightGameplayAbility_MonsterReaction::StaticClass());
		UObject* const CDO = GetCDO(Blueprint);
		FLog& Log = Context.Log;

		SetValue(CDO, TEXT("StateTag"), Settings.StateTag, Log);
		SetValue<float>(CDO, TEXT("HoldTime"), Settings.HoldTime, Log);
		SetValue<float>(CDO, TEXT("RecoverTime"), Settings.RecoverTime, Log);
		SetObject(CDO, TEXT("HoldMontage"), Settings.HoldMontage, Log);
		SetObject(CDO, TEXT("RecoverMontage"), Settings.RecoverMontage, Log);
		SetValue(CDO, TEXT("RecoverTags"), Settings.RecoverTags, Log);
		SetBool(CDO, TEXT("bRestorePoise"), Settings.bRestorePoise, Log);
		SetValue<float>(CDO, TEXT("MaxPoiseGrowth"), Settings.MaxPoiseGrowth, Log);
		SetBool(CDO, TEXT("bCancelOtherReactions"), Settings.bCancelOtherReactions, Log);
		SetBool(CDO, TEXT("bReplayIfInterrupted"), Settings.bReplayIfInterrupted, Log);
		FGameplayTagContainer Blocked(Tag(TEXT("State.Dead")));
		if (Settings.bFlinch)
		{
			Blocked.AddTag(Tag(TEXT("State.Monster.NoFlinch")));
			Blocked.AddTag(Tag(TEXT("State.SuperArmor")));
			Blocked.AddTag(Tag(TEXT("State.HitReact.Knockdown")));
		}
		SetValue(CDO, TEXT("ActivationBlockedTags"), Blocked, Log);

		FAbilityTriggerData Trigger;
		Trigger.TriggerTag = Settings.TriggerTag;
		Trigger.TriggerSource = Settings.TriggerSource;
		SetValue(CDO, TEXT("AbilityTriggers"), TArray<FAbilityTriggerData>{ Trigger }, Log);

		Context.Touch(Blueprint);
		return Blueprint->GeneratedClass.Get();
	}

	void BuildReactionAbilities(FContext& Context, TArray<TSubclassOf<UGameplayAbility>>& OutAbilities)
	{
		const FknightRecipeReactions& Reactions = Context.Recipe->Reactions;
		const FString& Prefix = Context.Prefix;

		UAnimMontage* const Hit = Reactions.Hit
			? BuildMontage(Context, FString::Printf(TEXT("AM_%s_Hit"), *Prefix), TArray<UAnimSequence*>{ Reactions.Hit.Get() }, false, true, Reactions.HitPlayRateWindows)
			: nullptr;
		if (Hit)
		{
			// 속도 구간이 있으면 몽타주 길이가 아니라 실제로 재생되는 시간만큼 버틴다.
			float HitRealTime = Hit->GetPlayLength();
			for (const FknightRecipePlayRateWindow& Window : Reactions.HitPlayRateWindows)
			{
				const float Span = FMath::Clamp(Window.End, 0.f, Hit->GetPlayLength()) - FMath::Clamp(Window.Start, 0.f, Hit->GetPlayLength());
				if (Span > 0.f && Window.PlayRate > 0.f)
				{
					HitRealTime += Span / Window.PlayRate - Span;
				}
			}
			const float StaggerTime = Reactions.StaggerTime > 0.f ? Reactions.StaggerTime : HitRealTime;
			FReactionSettings Parried;
			Parried.Name = TEXT("Parried");
			Parried.StateTag = Tag(TEXT("State.HitReact.Stagger"));
			Parried.HoldTime = StaggerTime;
			Parried.HoldMontage = Hit;
			Parried.TriggerTag = Tag(TEXT("Event.Parried"));
			Parried.bFlinch = true;
			OutAbilities.Add(BuildReactionAbility(Context, Parried));

			FReactionSettings BreakFlinch = Parried;
			BreakFlinch.Name = TEXT("BreakFlinch");
			BreakFlinch.TriggerTag = Tag(TEXT("Event.PartBroken"));
			OutAbilities.Add(BuildReactionAbility(Context, BreakFlinch));
		}

		if (Reactions.DownStart)
		{
			TArray<UAnimSequence*> DownSequences{ Reactions.DownStart.Get() };
			if (Reactions.DownLoop)
			{
				DownSequences.Add(Reactions.DownLoop.Get());
			}
			FReactionSettings Down;
			Down.Name = TEXT("Down");
			Down.StateTag = Tag(TEXT("State.HitReact.Knockdown"));
			Down.HoldTime = Reactions.DownTime;
			Down.HoldMontage = BuildMontage(Context, FString::Printf(TEXT("AM_%s_Down"), *Prefix), DownSequences, true, true, Reactions.DownPlayRateWindows);
			Down.RecoverMontage = BuildRangeMontage(Context, FString::Printf(TEXT("AM_%s_GetUp"), *Prefix), Reactions.GetUp, Reactions.GetUpStartTime, 0.f);
			// 일어나기 속도 구간은 GetUp 시퀀스 시간 기준이라 잘라 낸 앞부분만큼 당겨 넣는다.
			Down.RecoverTime = Down.RecoverMontage
				? AddPlayRateWindows(Context, Down.RecoverMontage, Reactions.GetUpPlayRateWindows, Reactions.GetUpStartTime) : 1.f;
			// 일어나는 동안에만 노출되는 약점(잔향 가슴)의 ExposedTags가 읽는다.
			Down.RecoverTags.AddTag(Tag(TEXT("State.Monster.GettingUp")));
			Down.bRestorePoise = true;
			Down.MaxPoiseGrowth = Reactions.MaxPoiseGrowth;
			// 패링으로 Poise가 깨지면 패리 경직과 같은 프레임에 켜지므로 다운이 이어받는다.
			Down.bCancelOtherReactions = true;
			Down.TriggerTag = Tag(TEXT("Event.PoiseBroken"));
			OutAbilities.Add(BuildReactionAbility(Context, Down));
		}

		if (Reactions.ExhaustStart)
		{
			TArray<UAnimSequence*> ExhaustSequences{ Reactions.ExhaustStart.Get() };
			if (Reactions.ExhaustLoop)
			{
				ExhaustSequences.Add(Reactions.ExhaustLoop.Get());
			}
			FReactionSettings Exhaust;
			Exhaust.Name = TEXT("Exhaust");
			// 탈진 태그는 GE가 붙이므로 따로 상태 태그를 걸지 않는다. Reacting만으로 행동을 멈춘다.
			Exhaust.StateTag = FGameplayTag();
			// 탈진도 같은 시작 애니(주저앉기)를 쓰면 다운과 같은 속도 구간을 넣는다.
			Exhaust.HoldMontage = BuildMontage(Context, FString::Printf(TEXT("AM_%s_Exhaust"), *Prefix), ExhaustSequences, true, true,
				Reactions.ExhaustStart == Reactions.DownStart ? TConstArrayView<FknightRecipePlayRateWindow>(Reactions.DownPlayRateWindows) : TConstArrayView<FknightRecipePlayRateWindow>());
			Exhaust.RecoverMontage = BuildMontage(Context, FString::Printf(TEXT("AM_%s_ExhaustEnd"), *Prefix), Reactions.ExhaustEnd);
			// 일어서기가 GetUp과 같은 애니면 같은 속도 구간을 넣는다.
			Exhaust.RecoverTime = Exhaust.RecoverMontage
				? AddPlayRateWindows(Context, Exhaust.RecoverMontage,
					Reactions.ExhaustEnd == Reactions.GetUp ? TConstArrayView<FknightRecipePlayRateWindow>(Reactions.GetUpPlayRateWindows) : TConstArrayView<FknightRecipePlayRateWindow>(), 0.f)
				: 0.5f;
			// 일어서기가 탈진 시간 안에 끝나게 유지 시간을 그만큼 줄인다.
			Exhaust.HoldTime = FMath::Max(Context.Recipe->ExhaustDuration - Exhaust.RecoverTime, Reactions.ExhaustStart->GetPlayLength());
			Exhaust.TriggerTag = Tag(TEXT("State.Monster.Exhausted"));
			Exhaust.TriggerSource = EGameplayAbilityTriggerSource::OwnedTagAdded;
			OutAbilities.Add(BuildReactionAbility(Context, Exhaust));
		}

		if (UAnimMontage* const Roar = BuildMontage(Context, FString::Printf(TEXT("AM_%s_Roar"), *Prefix), Reactions.EngageRoar))
		{
			FReactionSettings Engage;
			Engage.Name = TEXT("EngageRoar");
			Engage.StateTag = Tag(TEXT("State.SuperArmor"));
			Roar->RateScale = Reactions.RoarPlayRate;
			Engage.HoldTime = Roar->GetPlayLength() / Reactions.RoarPlayRate;
			Engage.HoldMontage = Roar;
			Engage.TriggerTag = Tag(TEXT("Event.Monster.Engaged"));
			OutAbilities.Add(BuildReactionAbility(Context, Engage));
		}

		if (UAnimMontage* const EnrageStart = BuildMontage(Context, FString::Printf(TEXT("AM_%s_EnrageStart"), *Prefix), Reactions.EnrageRoar))
		{
			FReactionSettings Enrage;
			Enrage.Name = TEXT("EnrageRoar");
			Enrage.StateTag = Tag(TEXT("State.SuperArmor"));
			const float EnrageRate = Reactions.EnrageRoarPlayRate > 0.f ? Reactions.EnrageRoarPlayRate : Reactions.RoarPlayRate;
			EnrageStart->RateScale = EnrageRate;
			Enrage.HoldTime = EnrageStart->GetPlayLength() / EnrageRate;
			Enrage.HoldMontage = EnrageStart;
			Enrage.TriggerTag = Tag(TEXT("State.Monster.Enraged"));
			Enrage.TriggerSource = EGameplayAbilityTriggerSource::OwnedTagAdded;
			// 태그 트리거는 한 번뿐이라, 다운 중에 분노하거나 다운에 끊기면 기상 뒤에 다시 포효한다.
			Enrage.bReplayIfInterrupted = true;
			OutAbilities.Add(BuildReactionAbility(Context, Enrage));
		}

		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		if (Recipe.AirGroundTurnTime > 0.f)
		{
			// 이륙·착지 중에는 맞아도 경직하지 않는다. 메시 높이는 공중 턴 컴포넌트가 같은 시간 동안 옮긴다.
			if (UAnimMontage* const TakeOff = BuildRangeMontage(Context, FString::Printf(TEXT("AM_%s_TakeOff"), *Prefix), Recipe.TakeOff, Recipe.TakeOffStart, Recipe.TakeOffEnd))
			{
				TakeOff->BlendOut.SetBlendTime(Recipe.TakeOffBlendOut);
				FReactionSettings Settings;
				Settings.Name = TEXT("TakeOff");
				Settings.StateTag = Tag(TEXT("State.SuperArmor"));
				Settings.HoldTime = TakeOff->GetPlayLength();
				Settings.HoldMontage = TakeOff;
				Settings.TriggerTag = Tag(TEXT("Event.Monster.TakeOff"));
				OutAbilities.Add(BuildReactionAbility(Context, Settings));
			}
			if (UAnimMontage* const Landing = BuildRangeMontage(Context, FString::Printf(TEXT("AM_%s_Land"), *Prefix), Recipe.Landing, Recipe.LandingStart, Recipe.LandingEnd))
			{
				FReactionSettings Settings;
				Settings.Name = TEXT("Land");
				Settings.StateTag = Tag(TEXT("State.SuperArmor"));
				Settings.HoldTime = Landing->GetPlayLength();
				Settings.HoldMontage = Landing;
				Settings.TriggerTag = Tag(TEXT("Event.Monster.Land"));
				OutAbilities.Add(BuildReactionAbility(Context, Settings));
			}
		}

		if (UAnimMontage* const Death = BuildMontage(Context, FString::Printf(TEXT("AM_%s_Death"), *Prefix), Reactions.Death, false))
		{
			UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(TEXT("Abilities"), FString::Printf(TEXT("GA_%s_Death"), *Prefix)),
				UknightGameplayAbility_MonsterDeath::StaticClass());
			SetObject(GetCDO(Blueprint), TEXT("DeathMontage"), Death, Context.Log);
			Context.Touch(Blueprint);
			OutAbilities.Add(Blueprint->GeneratedClass.Get());
		}
	}
}

////////////////////////////////////////////////////////////////////
// 효과, 데이터

namespace knightRecipe
{
	FGameplayAttribute Attribute(UClass* AttributeSetClass, const TCHAR* Name)
	{
		return FGameplayAttribute(FindFProperty<FProperty>(AttributeSetClass, Name));
	}

	TSubclassOf<UGameplayEffect> BuildInitEffect(FContext& Context)
	{
		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(TEXT("Effects"), FString::Printf(TEXT("GE_%s_Init"), *Context.Prefix)),
			UGameplayEffect::StaticClass());
		UGameplayEffect* const Effect = CastChecked<UGameplayEffect>(GetCDO(Blueprint));

		UClass* const Core = UknightCoreAttributeSet::StaticClass();
		UClass* const Monster = UknightMonsterAttributeSet::StaticClass();
		Effect->Modifiers.Reset();
		auto Override = [Effect](const FGameplayAttribute& Attribute, float Value)
		{
			FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
			Modifier.Attribute = Attribute;
			Modifier.ModifierOp = EGameplayModOp::Override;
			Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Value));
		};
		Override(Attribute(Core, TEXT("MaxHealth")), Recipe.MaxHealth);
		Override(Attribute(Core, TEXT("Health")), Recipe.MaxHealth);
		if (Recipe.AttackPower > 0.f)
		{
			Override(Attribute(Core, TEXT("AttackPower")), Recipe.AttackPower);
		}
		if (Recipe.MaxPoise > 0.f)
		{
			Override(Attribute(Core, TEXT("MaxPoise")), Recipe.MaxPoise);
			Override(Attribute(Core, TEXT("Poise")), Recipe.MaxPoise);
		}
		if (!FMath::IsNearlyEqual(Recipe.PoiseDamageTakenMultiplier, 1.f))
		{
			Override(Attribute(Core, TEXT("PoiseDamageTakenMultiplier")), Recipe.PoiseDamageTakenMultiplier);
		}
		if (Recipe.MaxRage > 0.f)
		{
			Override(Attribute(Monster, TEXT("MaxRage")), Recipe.MaxRage);
		}
		if (Recipe.MaxStamina > 0.f)
		{
			Override(Attribute(Monster, TEXT("MaxStamina")), Recipe.MaxStamina);
			Override(Attribute(Monster, TEXT("Stamina")), Recipe.MaxStamina);
		}
		Context.Touch(Blueprint);
		return Blueprint->GeneratedClass.Get();
	}

	/** 공용 분노·탈진 효과의 자식. 지속 시간만 몬스터별로 다르다. */
	TSubclassOf<UGameplayEffect> BuildTimedEffect(FContext& Context, const TCHAR* Suffix, const TCHAR* SharedPath, float Duration)
	{
		UClass* const Parent = LoadBlueprintClass(SharedPath);
		if (!Parent)
		{
			Context.Log.Error(FString::Printf(TEXT("공용 효과 %s가 없습니다."), SharedPath));
			return nullptr;
		}
		UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(TEXT("Effects"), FString::Printf(TEXT("GE_%s_%s"), *Context.Prefix, Suffix)), Parent);
		UGameplayEffect* const Effect = CastChecked<UGameplayEffect>(GetCDO(Blueprint));
		Effect->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Duration));
		Context.Touch(Blueprint);
		return Blueprint->GeneratedClass.Get();
	}

	UknightMonsterPartData* BuildPartData(FContext& Context)
	{
		bool bCreated = false;
		const FString PackagePath = Context.Path(TEXT("Data"), FString::Printf(TEXT("DA_%s_Parts"), *Context.Prefix));
		UknightMonsterPartData* const PartData = FindOrCreateAsset<UknightMonsterPartData>(PackagePath, bCreated);
		PartData->Modify();
		PartData->Parts = Context.Recipe->Parts;
		Context.Touch(PartData);
		return PartData;
	}

	/** 레시피가 만든 어빌리티(GA_<몬스터>_*)는 새 목록으로 바꾸고, 손으로 넣은 다른 항목은 남긴다. */
	UknightAbilitySet* BuildAbilitySet(FContext& Context, const TArray<TSubclassOf<UGameplayAbility>>& Abilities, TSubclassOf<UGameplayEffect> InitEffect)
	{
		bool bCreated = false;
		UknightAbilitySet* const AbilitySet = FindOrCreateAsset<UknightAbilitySet>(Context.Path(TEXT("Data"), FString::Printf(TEXT("AS_%s"), *Context.Prefix)), bCreated);
		AbilitySet->Modify();
		const FString OwnedPrefix = Context.Path(TEXT("Abilities"), FString::Printf(TEXT("GA_%s_"), *Context.Prefix));

		if (TArray<FknightAbilitySet_GameplayAbility>* const Granted = ValuePtr<TArray<FknightAbilitySet_GameplayAbility>>(UknightAbilitySet::StaticClass(), AbilitySet,
			TEXT("GrantedGameplayAbilities"), &Context.Log))
		{
			Granted->RemoveAll([&OwnedPrefix](const FknightAbilitySet_GameplayAbility& Entry)
			{
				return !Entry.Ability || Entry.Ability->GetPackage()->GetName().StartsWith(OwnedPrefix);
			});
			for (const TSubclassOf<UGameplayAbility>& Ability : Abilities)
			{
				if (Ability)
				{
					FknightAbilitySet_GameplayAbility& Entry = Granted->AddDefaulted_GetRef();
					Entry.Ability = TSubclassOf<UknightGameplayAbility>(Ability.Get());
				}
			}
		}
		if (TArray<FknightAbilitySet_GameplayEffect>* const Effects = ValuePtr<TArray<FknightAbilitySet_GameplayEffect>>(UknightAbilitySet::StaticClass(), AbilitySet,
			TEXT("GrantedGameplayEffects"), &Context.Log))
		{
			Effects->RemoveAll([InitEffect](const FknightAbilitySet_GameplayEffect& Entry) { return !Entry.GameplayEffect || Entry.GameplayEffect == InitEffect; });
			FknightAbilitySet_GameplayEffect& Entry = Effects->AddDefaulted_GetRef();
			Entry.GameplayEffect = InitEffect;
		}
		Context.Touch(AbilitySet);
		return AbilitySet;
	}

	UknightMonsterDefinition* BuildDefinition(FContext& Context, UknightAbilitySet* AbilitySet, UknightMonsterPartData* PartData,
		TSubclassOf<UGameplayEffect> Enrage, TSubclassOf<UGameplayEffect> Exhaust)
	{
		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		bool bCreated = false;
		UknightMonsterDefinition* const Definition = FindOrCreateAsset<UknightMonsterDefinition>(Context.Path(TEXT("Data"), TEXT("DA_") + Context.Prefix), bCreated);
		Definition->Modify();
		Definition->DisplayName = Recipe.DisplayName;
		Definition->AbilitySets.AddUnique(AbilitySet);
		Definition->PartData = PartData;
		Definition->EnrageEffect = Enrage;
		Definition->ExhaustEffect = Exhaust;
		Definition->RageFullDamageRatio = Recipe.RageFullDamageRatio;
		Definition->ParriedPoiseDamageRatio = Recipe.ParriedPoiseDamageRatio;
		Definition->ParriedPoiseBlockedTags = Recipe.ParriedPoiseBlockedTags;
		Definition->bEnrageAfterPoiseBreak = Recipe.bEnrageAfterPoiseBreak;
		Definition->bPoiseBreakEndsEnrage = Recipe.bPoiseBreakEndsEnrage;
		Definition->EnragedParriedPoiseDamageRatio = Recipe.EnragedParriedPoiseDamageRatio;
		Definition->EnrageOpenerGiveUpTime = Recipe.EnrageOpenerGiveUpTime;
		Definition->TargetRadius = Recipe.TargetRadius;
		Definition->FallbackLockOnSocket = Recipe.FallbackLockOnSocket;
		Definition->LockOnCameraOffset = Recipe.LockOnCameraOffset;
		Definition->LockOnCameraRiseThreshold = Recipe.LockOnCameraRiseThreshold;
		Definition->LockOnRangeScale = Recipe.LockOnRangeScale;
		Definition->LockOnLoseSightGraceTime = Recipe.LockOnLoseSightGraceTime;
		Definition->ChaseStopDistance = Recipe.ChaseStopDistance;
		Definition->AirChaseStopDistance = Recipe.AirChaseStopDistance;
		Definition->bAvoidRepeatingLastAttack = Recipe.bAvoidRepeatingLastAttack;
		Definition->RangedMinDistance = Recipe.RangedMinDistance;
		Definition->RangedMaxDistance = Recipe.RangedMaxDistance;
		Context.Touch(Definition);
		return Definition;
	}
}

////////////////////////////////////////////////////////////////////
// 애님 Blueprint, 몬스터 Blueprint

namespace knightRecipe
{
	/** 공용 ABP_Monster_Base를 복사한 뒤 스켈레톤, 블렌드스페이스, 발 뼈만 레시피 값으로 바꾼다. */
	const FName WingClearanceNodeClass = TEXT("AnimGraphNode_knightWingClearance");

	/**
	 * Knight Leg Placement 노드 출력 바로 뒤에 Knight Wing Clearance 노드를 끼운다. 공용 애님 Blueprint에는 이 노드가 없어서
	 * 날짐승 레시피에서만 넣는다. 그래프 노드 클래스는 knightAnimGraph 모듈에 있어 이름으로 찾는다.
	 */
	UEdGraphNode* InsertWingClearanceNode(UEdGraphNode* LegGraphNode)
	{
		UClass* const WingClass = FindObject<UClass>(nullptr, TEXT("/Script/knightAnimGraph.AnimGraphNode_knightWingClearance"));
		UEdGraphPin* const LegOut = LegGraphNode ? LegGraphNode->FindPin(TEXT("Pose"), EGPD_Output) : nullptr;
		if (!WingClass || !LegOut)
		{
			return nullptr;
		}
		UEdGraph* const Graph = LegGraphNode->GetGraph();
		Graph->Modify();
		UEdGraphNode* const WingNode = NewObject<UEdGraphNode>(Graph, WingClass, NAME_None, RF_Transactional);
		Graph->AddNode(WingNode, false, false);
		WingNode->CreateNewGuid();
		WingNode->PostPlacedNewNode();
		WingNode->AllocateDefaultPins();
		WingNode->NodePosX = LegGraphNode->NodePosX + 320;
		WingNode->NodePosY = LegGraphNode->NodePosY;

		UEdGraphPin* const WingIn = WingNode->FindPin(TEXT("ComponentPose"), EGPD_Input);
		UEdGraphPin* const WingOut = WingNode->FindPin(TEXT("Pose"), EGPD_Output);
		if (!WingIn || !WingOut)
		{
			Graph->RemoveNode(WingNode);
			return nullptr;
		}
		const TArray<UEdGraphPin*> Targets = LegOut->LinkedTo;
		LegOut->BreakAllPinLinks();
		LegOut->MakeLinkTo(WingIn);
		for (UEdGraphPin* const Target : Targets)
		{
			WingOut->MakeLinkTo(Target);
		}
		return WingNode;
	}

	UAnimBlueprint* BuildAnimBlueprint(FContext& Context)
	{
		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		const FString PackagePath = Context.Path(TEXT("Animations"), TEXT("ABP_") + Context.Prefix);
		UAnimBlueprint* AnimBlueprint = LoadAsset<UAnimBlueprint>(PackagePath);
		if (!AnimBlueprint)
		{
			AnimBlueprint = Cast<UAnimBlueprint>(DuplicateAsset(SharedAnimBlueprint, PackagePath));
			if (!AnimBlueprint)
			{
				Context.Log.Error(FString::Printf(TEXT("공용 애님 Blueprint %s를 복사하지 못했습니다."), SharedAnimBlueprint));
				return nullptr;
			}
			Context.Log.Info(FString::Printf(TEXT("만듦 %s"), *PackagePath));
		}
		AnimBlueprint->Modify();
		AnimBlueprint->TargetSkeleton = Recipe.Mesh->GetSkeleton();
		AnimBlueprint->SetPreviewMesh(Recipe.Mesh);

		bool bFoundBlendSpace = false;
		bool bFoundLegs = false;
		UEdGraphNode* LegGraphNode = nullptr;
		UEdGraphNode* WingGraphNode = nullptr;
		TArray<UEdGraph*> Graphs;
		AnimBlueprint->GetAllGraphs(Graphs);
		for (UEdGraph* const Graph : Graphs)
		{
			for (UEdGraphNode* const Node : Graph->Nodes)
			{
				if (UAnimGraphNode_BlendSpacePlayer* const BlendSpacePlayer = Cast<UAnimGraphNode_BlendSpacePlayer>(Node))
				{
					BlendSpacePlayer->Modify();
					BlendSpacePlayer->SetAnimationAsset(Recipe.Locomotion);
					bFoundBlendSpace = true;
				}
				else if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_knightLegPlacement"))
				{
					// 그래프 노드 클래스는 내보내지 않으므로 런타임 노드(Node 프로퍼티)를 리플렉션으로 고친다.
					if (FAnimNode_knightLegPlacement* const LegNode = ValuePtr<FAnimNode_knightLegPlacement>(Node->GetClass(), Node, TEXT("Node"), &Context.Log))
					{
						Node->Modify();
						LegNode->Legs.Reset();
						for (const FName FootBone : Recipe.FootBones)
						{
							FknightLegPlacementLeg& Leg = LegNode->Legs.AddDefaulted_GetRef();
							Leg.FootBone.BoneName = FootBone;
						}
						LegNode->PelvisBone.BoneName = Recipe.PelvisBone;
						bFoundLegs = true;
						LegGraphNode = Node;
					}
				}
				else if (Node && Node->GetClass()->GetFName() == WingClearanceNodeClass)
				{
					WingGraphNode = Node;
				}
			}
		}
		if (!Recipe.HoverWings.IsEmpty() || !Recipe.HoverTailRootBone.IsNone())
		{
			if (!WingGraphNode)
			{
				WingGraphNode = InsertWingClearanceNode(LegGraphNode);
				if (WingGraphNode)
				{
					Context.Log.Info(FString::Printf(TEXT("%s에 Knight Wing Clearance 노드를 넣었습니다."), *PackagePath));
				}
				else
				{
					Context.Log.Error(FString::Printf(TEXT("%s에 Knight Wing Clearance 노드를 넣지 못했습니다(Knight Leg Placement 노드 뒤에 넣습니다)."), *PackagePath));
				}
			}
			if (FAnimNode_knightWingClearance* const WingNode = WingGraphNode
				? ValuePtr<FAnimNode_knightWingClearance>(WingGraphNode->GetClass(), WingGraphNode, TEXT("Node"), &Context.Log) : nullptr)
			{
				WingGraphNode->Modify();
				WingNode->Wings.Reset();
				for (const FknightRecipeWing& RecipeWing : Recipe.HoverWings)
				{
					FknightWingClearanceWing& Wing = WingNode->Wings.AddDefaulted_GetRef();
					Wing.RootBone.BoneName = RecipeWing.RootBone;
					for (const FName Tip : RecipeWing.TipBones)
					{
						Wing.TipBones.AddDefaulted_GetRef().BoneName = Tip;
					}
				}
				WingNode->Clearance = Recipe.HoverWingClearance;
				WingNode->TailRootBone.BoneName = Recipe.HoverTailRootBone;
				WingNode->TailTipBone.BoneName = Recipe.HoverTailTipBone;
				WingNode->TailTipOffset = Recipe.HoverTailTipOffset;
				WingNode->TailTipClearance = Recipe.HoverTailTipClearance;
				WingNode->TailClearance = Recipe.HoverTailClearance;
			}
		}
		else if (WingGraphNode)
		{
			if (FAnimNode_knightWingClearance* const WingNode = ValuePtr<FAnimNode_knightWingClearance>(WingGraphNode->GetClass(), WingGraphNode, TEXT("Node"), &Context.Log))
			{
				WingGraphNode->Modify();
				WingNode->Wings.Reset();
				WingNode->TailRootBone.BoneName = NAME_None;
				WingNode->TailTipBone.BoneName = NAME_None;
			}
		}
		if (!bFoundBlendSpace)
		{
			Context.Log.Error(FString::Printf(TEXT("%s에 Blendspace Player 노드가 없습니다."), *PackagePath));
		}
		if (!bFoundLegs && !Recipe.FootBones.IsEmpty())
		{
			Context.Log.Warning(FString::Printf(TEXT("%s에 Knight Leg Placement 노드가 없어 발 뼈를 넣지 못했습니다."), *PackagePath));
		}

		FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		if (AnimBlueprint->Status == BS_Error)
		{
			Context.Log.Error(FString::Printf(TEXT("%s 컴파일 오류. 애님 Blueprint를 열어 확인하세요."), *PackagePath));
		}
		Context.Touch(AnimBlueprint);
		return AnimBlueprint;
	}

	/** Locomotion 샘플 애니메이션마다 발 고정용 접지 커브를 다시 굽는다. */
	void BuildFootLockCurves(FContext& Context)
	{
		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		if (!Recipe.bBakeFootLockCurves || Recipe.FootBones.IsEmpty() || !Recipe.Locomotion)
		{
			return;
		}
		TSet<UAnimSequence*> Sequences;
		for (const FBlendSample& Sample : Recipe.Locomotion->GetBlendSamples())
		{
			if (UAnimSequence* const Sequence = Cast<UAnimSequence>(Sample.Animation.Get()))
			{
				Sequences.Add(Sequence);
			}
		}
		for (UAnimSequence* const Sequence : Sequences)
		{
			if (UknightFootLockLibrary::BakeFootLockCurves(Sequence, Recipe.FootBones, 0.1f, 0.1f, Recipe.FootLockSpeedRatio, !Sequence->bEnableRootMotion) > 0)
			{
				Context.Touch(Sequence);
			}
			else
			{
				Context.Log.Warning(FString::Printf(TEXT("%s에 접지 커브를 굽지 못했습니다. 발 뼈 이름을 확인하세요."), *Sequence->GetName()));
			}
		}
		Context.Log.Info(FString::Printf(TEXT("이동 애니메이션 %d개에 접지 커브를 구웠습니다."), Sequences.Num()));
	}

	UBlueprint* BuildMonsterBlueprint(FContext& Context, UknightMonsterDefinition* Definition, UAnimBlueprint* AnimBlueprint)
	{
		const UknightMonsterRecipe& Recipe = *Context.Recipe;
		UBlueprint* const Blueprint = FindOrCreateBlueprint(Context, Context.Path(nullptr, TEXT("BP_") + Context.Prefix), AknightMonsterCharacterBase::StaticClass());
		Blueprint->Modify();

		// 몸 아래 차단 상자는 Blueprint 컴포넌트다(캡슐에 붙인다).
		USimpleConstructionScript* const Construction = Blueprint->SimpleConstructionScript;
		USCS_Node* BlockerNode = Construction ? Construction->FindSCSNode(TEXT("BodyBlocker")) : nullptr;
		if (Construction && !Recipe.BodyBlockerExtent.IsNearlyZero())
		{
			if (!BlockerNode)
			{
				BlockerNode = Construction->CreateNode(UknightMonsterBodyBlockerComponent::StaticClass(), TEXT("BodyBlocker"));
				BlockerNode->bIsParentComponentNative = true;
				BlockerNode->ParentComponentOrVariableName = ACharacter::CapsuleComponentName;
				Construction->AddNode(BlockerNode);
				FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			}
			if (UBoxComponent* const Box = Cast<UBoxComponent>(BlockerNode->ComponentTemplate))
			{
				Box->Modify();
				Box->SetBoxExtent(Recipe.BodyBlockerExtent, false);
				Box->SetRelativeLocation_Direct(Recipe.BodyBlockerOffset);
			}
		}
		else if (BlockerNode)
		{
			Context.Log.Warning(TEXT("레시피의 BodyBlockerExtent가 0이지만 BP에 BodyBlocker 컴포넌트가 있습니다. 컴포넌트는 그대로 둡니다."));
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);

		AknightMonsterCharacterBase* const CDO = CastChecked<AknightMonsterCharacterBase>(GetCDO(Blueprint));
		CDO->Modify();
		SetObject(CDO, TEXT("MonsterDefinition"), Definition, Context.Log);
		if (UClass* const Controller = LoadBlueprintClass(SharedController))
		{
			CDO->AIControllerClass = Controller;
		}
		else
		{
			Context.Log.Error(FString::Printf(TEXT("공용 AI 컨트롤러 %s가 없습니다."), SharedController));
		}

		USkeletalMeshComponent* const Mesh = CDO->GetMesh();
		Mesh->Modify();
		Mesh->SetSkeletalMeshAsset(Recipe.Mesh);
		Mesh->AnimClass = AnimBlueprint ? AnimBlueprint->GeneratedClass.Get() : nullptr;
		Mesh->SetRelativeLocation_Direct(FVector(0.f, 0.f, -Recipe.CapsuleHalfHeight));
		Mesh->SetRelativeRotation_Direct(FRotator(0.f, Recipe.MeshYaw, 0.f));
		Mesh->SetRelativeScale3D_Direct(FVector(Recipe.MeshScale));

		CDO->GetCapsuleComponent()->Modify();
		CDO->GetCapsuleComponent()->SetCapsuleSize(Recipe.CapsuleRadius, Recipe.CapsuleHalfHeight, false);
		CDO->GetCharacterMovement()->Modify();
		CDO->GetCharacterMovement()->MaxWalkSpeed = Recipe.MaxWalkSpeed;

		if (UknightMonsterPushOutComponent* const PushOut = GetObject<UknightMonsterPushOutComponent>(CDO, TEXT("PushOut")))
		{
			PushOut->Modify();
			if (Recipe.PushOutBodyAxisHalfLength > 0.f)
			{
				SetValue<float>(PushOut, TEXT("BodyAxisHalfLength"), Recipe.PushOutBodyAxisHalfLength, Context.Log);
			}
			SetBool(PushOut, TEXT("bPushOutOfMesh"), Recipe.bPushOutOfMesh, Context.Log);
			SetValue<TArray<FName>>(PushOut, TEXT("PassThroughBones"), Recipe.PushOutPassThroughBones, Context.Log);
		}
		if (UknightMonsterHoverComponent* const Hover = GetObject<UknightMonsterHoverComponent>(CDO, TEXT("Hover")))
		{
			Hover->Modify();
			SetValue<float>(Hover, TEXT("HoverDrop"), Recipe.HoverDrop, Context.Log);
			SetValue<TArray<FName>>(Hover, TEXT("FootBones"), Recipe.HoverFootBones, Context.Log);
			SetValue<float>(Hover, TEXT("FootGroundHeight"), Recipe.HoverFootHeight, Context.Log);
			SetValue<TArray<FName>>(Hover, TEXT("BodyBones"), Recipe.HoverBodyBones, Context.Log);
			SetValue<float>(Hover, TEXT("BodyClearance"), Recipe.HoverBodyClearance, Context.Log);
			SetValue<float>(Hover, TEXT("AirLift"), Recipe.AirGroundTurnTime > 0.f ? Recipe.AirLift : 0.f, Context.Log);
			SetValue<float>(Hover, TEXT("AirCeiling"), Recipe.AirGroundTurnTime > 0.f ? Recipe.AirCeiling : 0.f, Context.Log);
			SetValue<FName>(Hover, TEXT("AirCeilingBone"), Recipe.AirCeilingBone, Context.Log);
		}
		if (UknightMonsterAirTurnComponent* const AirTurn = GetObject<UknightMonsterAirTurnComponent>(CDO, TEXT("AirTurn")))
		{
			AirTurn->Modify();
			auto RangeLength = [](const UAnimSequence* Sequence, float Start, float End, float Fallback)
			{
				if (!Sequence)
				{
					return Fallback;
				}
				const float RangeEnd = End > 0.f ? FMath::Min(End, Sequence->GetPlayLength()) : Sequence->GetPlayLength();
				return FMath::Max(0.f, RangeEnd - FMath::Max(0.f, Start));
			};
			SetValue<float>(AirTurn, TEXT("GroundTurnTime"), Recipe.AirGroundTurnTime, Context.Log);
			SetValue<int32>(AirTurn, TEXT("AirAttacksPerTurn"), Recipe.AirAttacksPerTurn, Context.Log);
			SetValue<float>(AirTurn, TEXT("AirTurnMaxTime"), Recipe.AirTurnMaxTime, Context.Log);
			SetValue<float>(AirTurn, TEXT("AirKeepDistance"), Recipe.AirKeepDistance, Context.Log);
			SetValue<float>(AirTurn, TEXT("TakeOffBlendTime"), RangeLength(Recipe.TakeOff, Recipe.TakeOffStart, Recipe.TakeOffEnd, 1.f), Context.Log);
			SetValue<float>(AirTurn, TEXT("LandBlendTime"), RangeLength(Recipe.Landing, Recipe.LandingStart, Recipe.LandingEnd, 1.5f), Context.Log);
		}
		Context.Touch(Blueprint);
		return Blueprint;
	}
}

////////////////////////////////////////////////////////////////////
// 검사, Build

TArray<FString> UknightMonsterRecipeLibrary::ValidateMonsterRecipe(const UknightMonsterRecipe* Recipe)
{
	TArray<FString> Problems;
	auto Error = [&Problems](const FString& Message) { Problems.Add(TEXT("오류: ") + Message); };
	auto Warning = [&Problems](const FString& Message) { Problems.Add(TEXT("경고: ") + Message); };
	if (!Recipe)
	{
		Error(TEXT("레시피가 없습니다."));
		return Problems;
	}

	const FString Name = Recipe->MonsterName.ToString();
	if (Recipe->MonsterName.IsNone() || Name.Contains(TEXT(" ")) || !FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS INVALID_LONGPACKAGE_CHARACTERS))
	{
		Error(TEXT("MonsterName이 비었거나 에셋 이름에 쓸 수 없는 글자가 있습니다."));
	}
	if (Recipe->DisplayName.IsEmpty())
	{
		Warning(TEXT("DisplayName이 비어 있습니다(락온 이름표에 표시)."));
	}
	const FString OutputPath = Recipe->GetOutputPath();
	if (!OutputPath.StartsWith(TEXT("/Game/")))
	{
		Error(FString::Printf(TEXT("OutputFolder(%s)가 /Game 아래가 아닙니다."), *OutputPath));
	}
	for (const TCHAR* Shared : { SharedStateTree, SharedController, SharedAnimBlueprint, SharedEnrage, SharedExhaust })
	{
		if (!FPackageName::DoesPackageExist(Shared))
		{
			Error(FString::Printf(TEXT("공용 에셋 %s가 없습니다. CreateSharedMonsterAssets를 먼저 실행하세요."), Shared));
		}
	}

	const USkeletalMesh* const Mesh = Recipe->Mesh;
	const USkeleton* const Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
	if (!Skeleton)
	{
		Error(TEXT("Mesh가 없거나 스켈레톤이 없습니다."));
	}
	else if (!Mesh->GetPhysicsAsset())
	{
		Warning(TEXT("Mesh에 피직스 에셋이 없어 공격이 맞지 않습니다. CreateMonsterPhysicsAsset으로 만드세요."));
	}
	auto CheckSequence = [&](const UAnimationAsset* Sequence, const FString& Label, bool bRequired)
	{
		if (!Sequence)
		{
			if (bRequired)
			{
				Error(Label + TEXT(": 애니메이션이 없습니다."));
			}
			return;
		}
		if (Skeleton && Sequence->GetSkeleton() != Skeleton)
		{
			Error(FString::Printf(TEXT("%s: %s의 스켈레톤이 메시와 다릅니다."), *Label, *Sequence->GetName()));
		}
	};
	CheckSequence(Recipe->Locomotion, TEXT("Locomotion"), true);
	for (const FName Bone : Recipe->FootBones)
	{
		if (Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("FootBones: %s 뼈가 메시에 없습니다."), *Bone.ToString()));
		}
	}
	if (Recipe->HoverDrop > 0.f && Recipe->HoverFootBones.IsEmpty())
	{
		Error(TEXT("HoverDrop을 쓰려면 HoverFootBones가 필요합니다."));
	}
	for (const FName Bone : Recipe->HoverFootBones)
	{
		if (Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("HoverFootBones: %s 뼈가 메시에 없습니다."), *Bone.ToString()));
		}
	}
	for (const FName Bone : Recipe->PushOutPassThroughBones)
	{
		if (Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("PushOutPassThroughBones: %s 뼈가 메시에 없습니다."), *Bone.ToString()));
		}
	}
	for (const FName Bone : Recipe->HoverBodyBones)
	{
		if (Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("HoverBodyBones: %s 뼈가 메시에 없습니다."), *Bone.ToString()));
		}
	}
	if (!Recipe->HoverTailRootBone.IsNone() && Mesh)
	{
		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		const int32 TailRoot = RefSkeleton.FindBoneIndex(Recipe->HoverTailRootBone);
		const int32 TailTip = RefSkeleton.FindBoneIndex(Recipe->HoverTailTipBone);
		if (TailRoot == INDEX_NONE || TailTip == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("HoverTailRootBone/HoverTailTipBone: %s, %s 중 메시에 없는 뼈가 있습니다."), *Recipe->HoverTailRootBone.ToString(), *Recipe->HoverTailTipBone.ToString()));
		}
		else if (TailRoot == TailTip || RefSkeleton.GetDepthBetweenBones(TailTip, TailRoot) == INDEX_NONE)
		{
			Error(FString::Printf(TEXT("HoverTailTipBone: %s는 %s의 자손이어야 합니다."), *Recipe->HoverTailTipBone.ToString(), *Recipe->HoverTailRootBone.ToString()));
		}
	}
	if (!Recipe->FootBones.IsEmpty() && Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Recipe->PelvisBone) == INDEX_NONE)
	{
		Error(FString::Printf(TEXT("PelvisBone: %s 뼈가 메시에 없습니다."), *Recipe->PelvisBone.ToString()));
	}

	TSet<FGameplayTag> PartTags;
	for (const FknightMonsterPartDefinition& Part : Recipe->Parts)
	{
		const FString Label = FString::Printf(TEXT("부위 %s"), *Part.PartTag.ToString());
		if (!Part.PartTag.IsValid())
		{
			Error(TEXT("PartTag가 비어 있는 부위가 있습니다."));
			continue;
		}
		bool bDuplicate = false;
		PartTags.Add(Part.PartTag, &bDuplicate);
		if (bDuplicate)
		{
			Error(Label + TEXT(": 같은 PartTag가 두 번 있습니다."));
		}
		if (Part.DisplayName.IsEmpty())
		{
			Warning(Label + TEXT(": DisplayName이 비어 있습니다(락온 부위 이름)."));
		}
		for (const FName Bone : Part.Bones)
		{
			if (Mesh && Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
			{
				Warning(FString::Printf(TEXT("%s: %s 뼈가 메시에 없습니다."), *Label, *Bone.ToString()));
			}
		}
		if (!Part.LockOnSocket.IsNone() && Mesh && !HasBoneOrSocket(Mesh, Part.LockOnSocket))
		{
			Warning(FString::Printf(TEXT("%s: 락온 소켓 %s가 메시에 없습니다."), *Label, *Part.LockOnSocket.ToString()));
		}
	}
	if (Recipe->Parts.IsEmpty())
	{
		Warning(TEXT("부위가 없습니다. 부위가 없으면 락온은 FallbackLockOnSocket 한 곳만 씁니다."));
	}

	TSet<FName> AttackNames;
	bool bHasRanged = false;
	for (const FknightRecipeAttack& Attack : Recipe->Attacks)
	{
		const FString Label = FString::Printf(TEXT("공격 %s"), *Attack.Name.ToString());
		if (Attack.Name.IsNone() || Attack.Name.ToString().Contains(TEXT(" ")))
		{
			Error(TEXT("Name이 비었거나 공백이 있는 공격이 있습니다."));
		}
		bool bDuplicate = false;
		AttackNames.Add(Attack.Name, &bDuplicate);
		if (bDuplicate)
		{
			Error(Label + TEXT(": 같은 이름이 두 번 있습니다."));
		}
		for (const TCHAR* Reserved : { TEXT("Parried"), TEXT("BreakFlinch"), TEXT("Down"), TEXT("Exhaust"), TEXT("EngageRoar"), TEXT("EnrageRoar"), TEXT("Death") })
		{
			if (Attack.Name == Reserved)
			{
				Error(Label + TEXT(": 반응 어빌리티 이름과 겹칩니다."));
			}
		}
		CheckSequence(Attack.Animation, Label, true);
		float Length = Attack.Animation ? Attack.Animation->GetPlayLength() : 0.f;
		for (const UAnimSequence* const Follow : Attack.FollowAnimations)
		{
			CheckSequence(Follow, Label, false);
			Length += Follow ? Follow->GetPlayLength() : 0.f;
		}
		auto CheckWindow = [&](float Start, float End, const TCHAR* Kind)
		{
			if (End <= Start)
			{
				Error(FString::Printf(TEXT("%s: %s 구간의 끝(%.2f)이 시작(%.2f)보다 빠릅니다."), *Label, Kind, End, Start));
			}
			else if (Attack.Animation && End > Length + KINDA_SMALL_NUMBER)
			{
				Error(FString::Printf(TEXT("%s: %s 구간(%.2f)이 애니메이션 길이(%.2f)를 넘습니다."), *Label, Kind, End, Length));
			}
		};
		for (const FknightRecipePlayRateWindow& Window : Attack.PlayRateWindows)
		{
			CheckWindow(Window.Start, Window.End, TEXT("재생 속도"));
		}
		if (Attack.Type == EknightRecipeAttackType::Melee)
		{
			if (Attack.HitWindows.IsEmpty())
			{
				Warning(Label + TEXT(": 판정 구간(HitWindows)이 없어 맞지 않는 공격이 됩니다."));
			}
			for (const FknightRecipeHitWindow& Hit : Attack.HitWindows)
			{
				CheckWindow(Hit.Start, Hit.End, TEXT("판정"));
				for (const FName Socket : { Hit.Trace.StartSocket, Hit.Trace.EndSocket })
				{
					if (Hit.Trace.MeshComponentTag.IsNone() && Mesh && !HasBoneOrSocket(Mesh, Socket))
					{
						Warning(FString::Printf(TEXT("%s: 판정 소켓 %s가 메시에 없습니다."), *Label, *Socket.ToString()));
					}
				}
			}
		}
		else if (Attack.Animation && Attack.WindupTime + Attack.ActiveTime > Length + KINDA_SMALL_NUMBER && Attack.PlayRateWindows.IsEmpty())
		{
			Warning(FString::Printf(TEXT("%s: 예고+판정 시간(%.2f)이 애니메이션 길이(%.2f)보다 깁니다."), *Label, Attack.WindupTime + Attack.ActiveTime, Length));
		}
		const FknightMonsterAttackSelection& Selection = Attack.Selection;
		if (Selection.MinRange > Selection.MaxRange)
		{
			Error(Label + TEXT(": MinRange가 MaxRange보다 큽니다."));
		}
		if (Selection.MinAngle > Selection.MaxAngle)
		{
			Error(Label + TEXT(": MinAngle이 MaxAngle보다 큽니다."));
		}
		if (!Attack.HitParams.DamageEffect)
		{
			Error(Label + TEXT(": HitParams.DamageEffect가 비어 있습니다."));
		}
		bHasRanged |= Attack.bRanged;
	}
	if (Recipe->Attacks.IsEmpty())
	{
		Warning(TEXT("공격이 없습니다."));
	}
	if (bHasRanged && Recipe->RangedMaxDistance <= Recipe->RangedMinDistance)
	{
		Error(TEXT("원거리 공격이 있는데 RangedMaxDistance가 RangedMinDistance보다 작습니다."));
	}
	if (!Recipe->EnrageOpenerAttack.IsNone() && !AttackNames.Contains(Recipe->EnrageOpenerAttack))
	{
		Error(FString::Printf(TEXT("EnrageOpenerAttack %s가 공격 목록에 없습니다."), *Recipe->EnrageOpenerAttack.ToString()));
	}

	const FknightRecipeReactions& Reactions = Recipe->Reactions;
	CheckSequence(Reactions.Hit, TEXT("반응 Hit"), false);
	CheckSequence(Reactions.DownStart, TEXT("반응 DownStart"), false);
	CheckSequence(Reactions.DownLoop, TEXT("반응 DownLoop"), false);
	CheckSequence(Reactions.GetUp, TEXT("반응 GetUp"), false);
	CheckSequence(Reactions.ExhaustStart, TEXT("반응 ExhaustStart"), false);
	CheckSequence(Reactions.ExhaustLoop, TEXT("반응 ExhaustLoop"), false);
	CheckSequence(Reactions.ExhaustEnd, TEXT("반응 ExhaustEnd"), false);
	CheckSequence(Reactions.EngageRoar, TEXT("반응 EngageRoar"), false);
	CheckSequence(Reactions.EnrageRoar, TEXT("반응 EnrageRoar"), false);
	CheckSequence(Reactions.Death, TEXT("반응 Death"), false);
	if (!Reactions.Death)
	{
		Warning(TEXT("Death 애니메이션이 없어 사망 연출 없이 현재 포즈로 남습니다."));
	}
	if (!Reactions.Hit)
	{
		Warning(TEXT("Hit 애니메이션이 없어 퍼펙트 가드·부위 파괴 경직을 만들지 않습니다."));
	}
	if (!Reactions.DownStart)
	{
		Warning(TEXT("DownStart 애니메이션이 없어 다운을 만들지 않습니다(경직도가 깨져도 반응 없음)."));
	}
	else if (!Reactions.GetUp)
	{
		Warning(TEXT("GetUp 애니메이션이 없어 다운 후 1초 뒤 바로 일어납니다."));
	}
	return Problems;
}

bool UknightMonsterRecipeLibrary::BuildMonsterRecipe(UknightMonsterRecipe* Recipe)
{
	FContext Context;
	Context.Recipe = Recipe;
	const FString Title = FString::Printf(TEXT("몬스터 레시피 Build: %s"), Recipe ? *Recipe->MonsterName.ToString() : TEXT("(없음)"));

	for (const FString& Problem : ValidateMonsterRecipe(Recipe))
	{
		if (Problem.StartsWith(TEXT("오류: ")))
		{
			Context.Log.Error(Problem.RightChop(4));
		}
		else
		{
			Context.Log.Warning(Problem.RightChop(4));
		}
	}
	if (!Context.Log.Errors.IsEmpty())
	{
		Context.Log.Flush(Title + TEXT(" (검사 실패, 만들지 않음)"));
		return false;
	}

	Context.Root = Recipe->GetOutputPath();
	Context.Prefix = Recipe->MonsterName.ToString();

	TArray<TSubclassOf<UGameplayAbility>> Abilities;
	for (const FknightRecipeAttack& Attack : Recipe->Attacks)
	{
		Abilities.Add(BuildAttackAbility(Context, Attack));
	}
	BuildReactionAbilities(Context, Abilities);
	Abilities.Append(Recipe->ExtraAbilities);

	const TSubclassOf<UGameplayEffect> InitEffect = BuildInitEffect(Context);
	const TSubclassOf<UGameplayEffect> Enrage = BuildTimedEffect(Context, TEXT("Enrage"), SharedEnrage, Recipe->EnrageDuration);
	const TSubclassOf<UGameplayEffect> Exhaust = BuildTimedEffect(Context, TEXT("Exhaust"), SharedExhaust, Recipe->ExhaustDuration);
	UknightMonsterPartData* const PartData = BuildPartData(Context);
	UknightAbilitySet* const AbilitySet = BuildAbilitySet(Context, Abilities, InitEffect);
	UknightMonsterDefinition* const Definition = BuildDefinition(Context, AbilitySet, PartData, Enrage, Exhaust);
	// 분노 시작 공격: Attacks와 같은 순서로 만든 GA 중 이름이 같은 것.
	Definition->EnrageOpenerAttack = nullptr;
	for (int32 Index = 0; Index < Recipe->Attacks.Num(); ++Index)
	{
		if (!Recipe->EnrageOpenerAttack.IsNone() && Recipe->Attacks[Index].Name == Recipe->EnrageOpenerAttack && Abilities.IsValidIndex(Index))
		{
			Definition->EnrageOpenerAttack = TSubclassOf<UknightGameplayAbility_MonsterAttack>(Abilities[Index].Get());
		}
	}
	UAnimBlueprint* const AnimBlueprint = BuildAnimBlueprint(Context);
	BuildFootLockCurves(Context);
	BuildMonsterBlueprint(Context, Definition, AnimBlueprint);

	if (!SavePackages(Context.Touched))
	{
		Context.Log.Error(TEXT("저장하지 못한 에셋이 있습니다."));
	}
	Context.Log.Info(FString::Printf(TEXT("%s 아래 에셋 %d개를 만들거나 고쳤습니다."), *Context.Root, Context.Touched.Num()));
	Context.Log.Flush(Title);
	return Context.Log.Errors.IsEmpty();
}

////////////////////////////////////////////////////////////////////
// 공용 에셋

namespace knightRecipe
{
	/** 공용 효과의 OnCompleteAlways(분노 끝 → 분노 초기화)를 공용 효과로 바꾼다. */
	void RetargetCompleteEffect(FLog& Log, const TCHAR* EffectPath, const TCHAR* CompletePath, TSet<UPackage*>& Touched)
	{
		UGameplayEffect* const Effect = Cast<UGameplayEffect>(GetCDO(LoadAsset<UBlueprint>(EffectPath)));
		UClass* const Complete = LoadBlueprintClass(CompletePath);
		const UAdditionalEffectsGameplayEffectComponent* const Additional = Effect ? Effect->FindComponent<UAdditionalEffectsGameplayEffectComponent>() : nullptr;
		if (!Additional || !Complete)
		{
			Log.Error(FString::Printf(TEXT("%s의 종료 효과를 바꾸지 못했습니다."), EffectPath));
			return;
		}
		UAdditionalEffectsGameplayEffectComponent* const Mutable = const_cast<UAdditionalEffectsGameplayEffectComponent*>(Additional);
		Mutable->Modify();
		Mutable->OnCompleteAlways = { TSubclassOf<UGameplayEffect>(Complete) };
		Effect->MarkPackageDirty();
		Touched.Add(Effect->GetPackage());
	}

	/** 잔열 StateTree를 복사해 몬스터 기반 클래스를 컨텍스트로 쓰고, 거리 값을 Knight Monster Target 출력에 바인딩한다. */
	void SetupSharedStateTree(FLog& Log, UStateTree* StateTree)
	{
		UStateTreeEditorData* const EditorData = Cast<UStateTreeEditorData>(StateTree->EditorData);
		UStateTreeAIComponentSchema* const Schema = EditorData ? Cast<UStateTreeAIComponentSchema>(EditorData->Schema) : nullptr;
		if (!Schema)
		{
			Log.Error(TEXT("공용 StateTree의 스키마를 찾지 못했습니다."));
			return;
		}
		EditorData->Modify();
		Schema->Modify();
		SetObject(Schema, TEXT("AIControllerClass"), AknightBossAIController::StaticClass(), Log);
		SetObject(Schema, TEXT("ContextActorClass"), AknightMonsterCharacterBase::StaticClass(), Log);
		Schema->PostLoad();

		if (EditorData->Evaluators.IsEmpty())
		{
			Log.Error(TEXT("공용 StateTree에 Knight Monster Target 평가기가 없습니다."));
			return;
		}
		const FGuid EvaluatorID = EditorData->Evaluators[0].ID;

		auto FindState = [EditorData](FName Name) -> UStateTreeState*
		{
			TArray<UStateTreeState*> Pending(EditorData->SubTrees);
			while (!Pending.IsEmpty())
			{
				UStateTreeState* const State = Pending.Pop();
				if (State->Name == Name)
				{
					return State;
				}
				Pending.Append(State->Children);
			}
			return nullptr;
		};
		auto Bind = [&](const FGuid& TargetID, FName TargetProperty, FName SourceProperty)
		{
			const FPropertyBindingPath Target(TargetID, TargetProperty);
			EditorData->EditorBindings.RemoveBindings(Target);
			EditorData->EditorBindings.AddBinding(FPropertyBindingPath(EvaluatorID, SourceProperty), Target);
		};

		const UStateTreeState* const Chase = FindState(TEXT("Chase"));
		if (Chase && !Chase->Tasks.IsEmpty())
		{
			Bind(Chase->Tasks[0].ID, TEXT("AcceptableRadius"), TEXT("ChaseStopDistance"));
		}
		else
		{
			Log.Error(TEXT("공용 StateTree에 Chase 상태의 Move To 태스크가 없습니다."));
		}

		// Ranged 진입 조건: [1] 거리 >= 최소, [2] 거리 <= 최대 (잔열 StateTree 순서).
		const UStateTreeState* const Ranged = FindState(TEXT("Ranged"));
		int32 BoundRanged = 0;
		if (Ranged)
		{
			for (const FStateTreeEditorNode& Condition : Ranged->EnterConditions)
			{
				if (Condition.Node.GetScriptStruct() && Condition.Node.GetScriptStruct()->GetName() == TEXT("StateTreeCompareFloatCondition"))
				{
					Bind(Condition.ID, TEXT("Right"), BoundRanged == 0 ? TEXT("RangedMinDistance") : TEXT("RangedMaxDistance"));
					++BoundRanged;
				}
			}
		}
		if (BoundRanged != 2)
		{
			Log.Error(TEXT("공용 StateTree의 Ranged 상태에서 거리 조건 2개를 찾지 못했습니다."));
		}
		if (!UknightMonsterRecipeLibrary::SetFaceTargetSideAttacks(StateTree, TEXT("Aim"), true, FGameplayTagContainer(Tag(TEXT("Ability.Attack.Ranged")))))
		{
			Log.Error(TEXT("공용 StateTree의 Aim 상태에서 Knight Face Target을 찾지 못했습니다."));
		}
		if (!UknightMonsterRecipeLibrary::SetupRecoverState(StateTree))
		{
			Log.Error(TEXT("공용 StateTree에 공격 사이 상태(Recover)를 만들지 못했습니다."));
		}
		if (!UknightMonsterRecipeLibrary::SetupSpacingState(StateTree))
		{
			Log.Error(TEXT("공용 StateTree에 간 보기 상태(Spacing)를 만들지 못했습니다."));
		}
		if (!UknightMonsterRecipeLibrary::SetupPunishState(StateTree))
		{
			Log.Error(TEXT("공용 StateTree에 플레이어 상태 반응(Punish)을 만들지 못했습니다."));
		}

		FStateTreeCompilerLog CompilerLog;
		if (!UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog))
		{
			Log.Error(TEXT("공용 StateTree 컴파일 실패. 에디터에서 열어 확인하세요."));
		}
		StateTree->MarkPackageDirty();
	}
}

bool UknightMonsterRecipeLibrary::SetFaceTargetSideAttacks(UStateTree* StateTree, FName StateName, bool bSkip, const FGameplayTagContainer& SideAttackTags)
{
	UStateTreeEditorData* const EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData)
	{
		return false;
	}
	TArray<UStateTreeState*> Pending(EditorData->SubTrees);
	while (!Pending.IsEmpty())
	{
		UStateTreeState* const State = Pending.Pop();
		Pending.Append(State->Children);
		if (State->Name != StateName)
		{
			continue;
		}
		for (FStateTreeEditorNode& Task : State->Tasks)
		{
			const UScriptStruct* const InstanceStruct = Task.Instance.GetScriptStruct();
			const FBoolProperty* const SkipProperty = InstanceStruct ? FindFProperty<FBoolProperty>(InstanceStruct, TEXT("bSkipForSideAttacks")) : nullptr;
			const FStructProperty* const TagsProperty = InstanceStruct ? FindFProperty<FStructProperty>(InstanceStruct, TEXT("SideAttackTags")) : nullptr;
			if (!SkipProperty || !TagsProperty || TagsProperty->Struct != FGameplayTagContainer::StaticStruct())
			{
				continue;
			}
			State->Modify();
			SkipProperty->SetPropertyValue_InContainer(Task.Instance.GetMutableMemory(), bSkip);
			*TagsProperty->ContainerPtrToValuePtr<FGameplayTagContainer>(Task.Instance.GetMutableMemory()) = SideAttackTags;
			FStateTreeCompilerLog CompilerLog;
			const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog);
			StateTree->MarkPackageDirty();
			return bCompiled;
		}
	}
	return false;
}

namespace knightRecipePunish
{
	UStateTreeState* FindState(UStateTreeEditorData* EditorData, FName Name)
	{
		TArray<UStateTreeState*> Pending(EditorData->SubTrees);
		while (!Pending.IsEmpty())
		{
			UStateTreeState* const State = Pending.Pop();
			if (State->Name == Name)
			{
				return State;
			}
			Pending.Append(State->Children);
		}
		return nullptr;
	}

	// Punish와 다른 상태 사이의 전이를 지금 트리에 맞게 다시 잇는다. Punish가 없으면 아무것도 안 한다.
	// Recover·Spacing을 따로 다시 만들면 그 상태가 새 ID로 바뀌어, 거기 달린 끼어들기 전이와 Strike → Recover 전이가 끊긴다.
	// 그래서 세 Setup 함수가 모두 끝에서 부른다.
	void Relink(UStateTreeEditorData* EditorData)
	{
		UStateTreeState* const Punish = FindState(EditorData, TEXT("Punish"));
		if (!Punish)
		{
			return;
		}
		const FGuid EvaluatorID = EditorData->Evaluators[0].ID;

		if (UStateTreeState* const Recover = FindState(EditorData, TEXT("Recover")))
		{
			for (UStateTreeState* const Group : Punish->Children)
			{
				if (!Group)
				{
					continue;
				}
				for (UStateTreeState* const Strike : Group->Children)
				{
					if (!Strike || !Strike->Name.ToString().EndsWith(TEXT("Strike")))
					{
						continue;
					}
					for (FStateTreeTransition& Transition : Strike->Transitions)
					{
						if (Transition.Trigger == EStateTreeTransitionTrigger::OnStateSucceeded)
						{
							Strike->Modify();
							Transition.State = Recover->GetLinkToState();
						}
					}
				}
			}
		}

		// 노려보기·돌아보기·간 보기·추격 중에도 바로 끼어든다. 고를 응징 공격이 없으면(쿨다운) Punish 선택이 실패해 원래 상태를 이어 간다.
		// 물러나기(Retreat)에는 달지 않는다. 뒷걸음이 시작되자마자 끊겨 몽타주가 튄다. 물러난 뒤 Combat에서 다시 본다.
		for (const TCHAR* Name : { TEXT("Recover"), TEXT("Retreat"), TEXT("Turn"), TEXT("Hold"), TEXT("Spacing"), TEXT("Chase") })
		{
			UStateTreeState* const State = FindState(EditorData, Name);
			if (!State)
			{
				continue;
			}
			State->Modify();
			State->Transitions.RemoveAll([](const FStateTreeTransition& Transition) { return Transition.State.Name == TEXT("Punish"); });
			if (State->Name == TEXT("Recover") || State->Name == TEXT("Retreat"))
			{
				continue;
			}
			FStateTreeTransition& Transition = State->AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, Punish);
			TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Condition = Transition.AddConditionWithOuter<FStateTreeCompareBoolCondition>(State);
			Condition.GetInstanceData().bRight = true;
			const FPropertyBindingPath Target(Condition.ID, TEXT("bLeft"));
			EditorData->EditorBindings.RemoveBindings(Target);
			EditorData->EditorBindings.AddBinding(FPropertyBindingPath(EvaluatorID, TEXT("bPunishAny")), Target);
		}
	}
}

bool UknightMonsterRecipeLibrary::SetupRecoverState(UStateTree* StateTree, float TurnAngle)
{
	UStateTreeEditorData* const EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->Evaluators.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("SetupRecoverState: %s has no editor data or Knight Monster Target evaluator."), *GetNameSafe(StateTree));
		return false;
	}
	const FGuid EvaluatorID = EditorData->Evaluators[0].ID;

	auto FindState = [EditorData](FName Name) -> UStateTreeState*
	{
		TArray<UStateTreeState*> Pending(EditorData->SubTrees);
		while (!Pending.IsEmpty())
		{
			UStateTreeState* const State = Pending.Pop();
			if (State->Name == Name)
			{
				return State;
			}
			Pending.Append(State->Children);
		}
		return nullptr;
	};
	auto Bind = [&](const FGuid& TargetID, FName TargetProperty, FName SourceProperty)
	{
		const FPropertyBindingPath Target(TargetID, TargetProperty);
		EditorData->EditorBindings.RemoveBindings(Target);
		EditorData->EditorBindings.AddBinding(FPropertyBindingPath(EvaluatorID, SourceProperty), Target);
	};

	UStateTreeState* const Combat = FindState(TEXT("Combat"));
	UStateTreeState* const Strike = FindState(TEXT("Strike"));
	UStateTreeState* const React = FindState(TEXT("React"));
	UStateTreeState* const Breath = FindState(TEXT("Breath"));
	if (!Combat || !Strike || !React)
	{
		UE_LOG(LogTemp, Error, TEXT("SetupRecoverState: %s is missing Combat, Strike or React."), *GetNameSafe(StateTree));
		return false;
	}
	EditorData->Modify();
	Combat->Modify();

	// 다시 만들 때 예전 Rest·Recover는 지운다(남은 바인딩은 아래 RemoveInvalidBindings가 정리한다).
	Combat->Children.RemoveAll([](const UStateTreeState* Child) { return Child && (Child->Name == TEXT("Rest") || Child->Name == TEXT("Recover")); });

	UStateTreeState& Recover = Combat->AddChildState(TEXT("Recover"));
	Recover.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	{
		// 쉬는 동안 반응이 시작되면(다운, 경직) 바로 React로.
		FStateTreeTransition& ToReact = Recover.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, React);
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Reacting = ToReact.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Recover);
		Reacting.GetInstanceData().bRight = true;
		Bind(Reacting.ID, TEXT("bLeft"), TEXT("bIsReacting"));
	}

	const FGameplayTagContainer RetreatTags(knightGameplayTags::Ability_Move_Retreat);
	{
		UStateTreeState& Retreat = Recover.AddChildState(TEXT("Retreat"));
		TStateTreeEditorNode<FStateTreeRandomCondition>& Chance = Retreat.AddEnterCondition<FStateTreeRandomCondition>();
		Bind(Chance.ID, TEXT("Threshold"), TEXT("RecoverRetreatChance"));
		TStateTreeEditorNode<FknightStateTreeCanUseAbilityCondition>& CanRetreat = Retreat.AddEnterCondition<FknightStateTreeCanUseAbilityCondition>();
		CanRetreat.GetInstanceData().AbilityTags = RetreatTags;
		CanRetreat.GetInstanceData().bIgnoreAngle = false;
		Bind(CanRetreat.ID, TEXT("Target"), TEXT("Target"));

		TStateTreeEditorNode<FknightStateTreeActivateAbilityTask>& Move = Retreat.AddTask<FknightStateTreeActivateAbilityTask>();
		Move.GetInstanceData().AbilityTags = RetreatTags;
		Move.GetInstanceData().RetryDelay = 0.f;
		Move.GetInstanceData().MaxStopWaitTime = 0.f;
		Move.GetInstanceData().bRestAfterAttack = false;
		Bind(Move.ID, TEXT("Target"), TEXT("Target"));
		Retreat.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, Combat);
	}
	{
		UStateTreeState& Turn = Recover.AddChildState(TEXT("Turn"));
		TStateTreeEditorNode<FStateTreeCompareFloatCondition>& Behind = Turn.AddEnterCondition<FStateTreeCompareFloatCondition>(UE::StateTree::EComparisonOperator::GreaterOrEqual);
		Behind.GetInstanceData().Right = TurnAngle;
		Bind(Behind.ID, TEXT("Left"), TEXT("AbsAngleToTarget"));

		TStateTreeEditorNode<FknightStateTreeFaceTargetTask>& Face = Turn.AddTask<FknightStateTreeFaceTargetTask>();
		Face.GetInstanceData().TurnRate = 120.f;
		Face.GetInstanceData().MaxTime = 1.5f;
		Face.GetInstanceData().bSkipForSideAttacks = true;
		Bind(Face.ID, TEXT("Target"), TEXT("Target"));
		Turn.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, Combat);
	}
	{
		UStateTreeState& Hold = Recover.AddChildState(TEXT("Hold"));
		TStateTreeEditorNode<FknightStateTreeRestTask>& Rest = Hold.AddTask<FknightStateTreeRestTask>();
		Bind(Rest.ID, TEXT("Target"), TEXT("Target"));
		Hold.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, Combat);
	}

	// 공격 Task 안에서 쉬지 않고, 끝나면 Recover로. 고를 공격이 없어 실패하면 원래 전이(Combat, Chase)를 그대로 쓴다.
	auto RouteToRecover = [&](UStateTreeState& State)
	{
		State.Modify();
		for (FStateTreeEditorNode& Task : State.Tasks)
		{
			if (FknightActivateAbilityTaskInstanceData* const Data = Task.Instance.GetMutablePtr<FknightActivateAbilityTaskInstanceData>())
			{
				Data->bRestAfterAttack = false;
			}
		}
		const bool bHadFailedTransition = State.Transitions.ContainsByPredicate([](const FStateTreeTransition& Transition)
		{
			return Transition.Trigger == EStateTreeTransitionTrigger::OnStateFailed;
		});
		State.Transitions.RemoveAll([](const FStateTreeTransition& Transition)
		{
			return Transition.Trigger == EStateTreeTransitionTrigger::OnStateCompleted || Transition.Trigger == EStateTreeTransitionTrigger::OnStateSucceeded;
		});
		State.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::GotoState, &Recover);
		if (!bHadFailedTransition)
		{
			State.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, Combat);
		}
	};
	RouteToRecover(*Strike);
	if (Breath)
	{
		RouteToRecover(*Breath);
	}
	knightRecipePunish::Relink(EditorData);

	EditorData->ReparentStates();
	EditorData->RemoveInvalidBindings();
	FStateTreeCompilerLog CompilerLog;
	const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog);
	StateTree->MarkPackageDirty();
	UE_LOG(LogTemp, Display, TEXT("SetupRecoverState: %s %s."), *GetNameSafe(StateTree), bCompiled ? TEXT("compiled") : TEXT("FAILED to compile"));
	return bCompiled;
}

bool UknightMonsterRecipeLibrary::SetupSpacingState(UStateTree* StateTree)
{
	UStateTreeEditorData* const EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->Evaluators.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("SetupSpacingState: %s has no editor data or Knight Monster Target evaluator."), *GetNameSafe(StateTree));
		return false;
	}
	const FGuid EvaluatorID = EditorData->Evaluators[0].ID;
	auto Bind = [&](const FGuid& TargetID, FName TargetProperty, FName SourceProperty)
	{
		const FPropertyBindingPath Target(TargetID, TargetProperty);
		EditorData->EditorBindings.RemoveBindings(Target);
		EditorData->EditorBindings.AddBinding(FPropertyBindingPath(EvaluatorID, SourceProperty), Target);
	};

	UStateTreeState* Combat = nullptr;
	UStateTreeState* React = nullptr;
	TArray<UStateTreeState*> Pending(EditorData->SubTrees);
	while (!Pending.IsEmpty())
	{
		UStateTreeState* const State = Pending.Pop();
		Combat = State->Name == TEXT("Combat") ? State : Combat;
		React = State->Name == TEXT("React") ? State : React;
		Pending.Append(State->Children);
	}
	if (!Combat || !React)
	{
		UE_LOG(LogTemp, Error, TEXT("SetupSpacingState: %s is missing Combat or React."), *GetNameSafe(StateTree));
		return false;
	}
	EditorData->Modify();
	Combat->Modify();
	Combat->Children.RemoveAll([](const UStateTreeState* Child) { return Child && Child->Name == TEXT("Spacing"); });

	UStateTreeState& Spacing = Combat->AddChildState(TEXT("Spacing"));
	{
		FStateTreeTransition& ToReact = Spacing.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, React);
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Reacting = ToReact.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Spacing);
		Reacting.GetInstanceData().bRight = true;
		Bind(Reacting.ID, TEXT("bLeft"), TEXT("bIsReacting"));
	}

	// 멀면 둘레를 돌지 말고 Chase로 다가간다.
	TStateTreeEditorNode<FStateTreeCompareFloatCondition>& Near = Spacing.AddEnterCondition<FStateTreeCompareFloatCondition>(UE::StateTree::EComparisonOperator::LessOrEqual);
	Bind(Near.ID, TEXT("Left"), TEXT("Distance"));
	Bind(Near.ID, TEXT("Right"), TEXT("SpacingMaxDistance"));

	// 쓸 수 있는 공격이 하나라도 있으면 간 보지 않고 공격한다. 몸을 돌리면 되는 공격도 있는 것으로 친다(Attack의 Face가 돌린다).
	TStateTreeEditorNode<FknightStateTreeCanUseAbilityCondition>& NoAttack = Spacing.AddEnterCondition<FknightStateTreeCanUseAbilityCondition>();
	NoAttack.GetInstanceData().AbilityTags = FGameplayTagContainer(knightGameplayTags::Ability_Attack);
	NoAttack.GetInstanceData().bIgnoreAngle = true;
	NoAttack.GetInstanceData().bInvert = true;
	Bind(NoAttack.ID, TEXT("Target"), TEXT("Target"));

	const FGameplayTagContainer StrafeTags(knightGameplayTags::Ability_Move_Strafe);
	TStateTreeEditorNode<FknightStateTreeCanUseAbilityCondition>& CanStrafe = Spacing.AddEnterCondition<FknightStateTreeCanUseAbilityCondition>();
	CanStrafe.GetInstanceData().AbilityTags = StrafeTags;
	CanStrafe.GetInstanceData().bIgnoreAngle = false;
	Bind(CanStrafe.ID, TEXT("Target"), TEXT("Target"));

	TStateTreeEditorNode<FknightStateTreeActivateAbilityTask>& Move = Spacing.AddTask<FknightStateTreeActivateAbilityTask>();
	Move.GetInstanceData().AbilityTags = StrafeTags;
	Move.GetInstanceData().RetryDelay = 0.f;
	Move.GetInstanceData().bRestAfterAttack = false;
	Bind(Move.ID, TEXT("Target"), TEXT("Target"));
	Spacing.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, Combat);

	// Combat은 자식을 위에서부터 고른다. Chase는 조건 없이 항상 들어가므로 그 앞에 둔다.
	UStateTreeState* const Added = Combat->Children.Pop();
	const int32 ChaseIndex = Combat->Children.IndexOfByPredicate([](const UStateTreeState* Child) { return Child && Child->Name == TEXT("Chase"); });
	Combat->Children.Insert(Added, ChaseIndex == INDEX_NONE ? 0 : ChaseIndex);
	knightRecipePunish::Relink(EditorData);

	EditorData->ReparentStates();
	EditorData->RemoveInvalidBindings();
	FStateTreeCompilerLog CompilerLog;
	const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog);
	StateTree->MarkPackageDirty();
	UE_LOG(LogTemp, Display, TEXT("SetupSpacingState: %s %s (Spacing at %d)."), *GetNameSafe(StateTree), bCompiled ? TEXT("compiled") : TEXT("FAILED to compile"),
		Combat->Children.IndexOfByKey(Added));
	return bCompiled;
}

bool UknightMonsterRecipeLibrary::SetupPunishState(UStateTree* StateTree)
{
	UStateTreeEditorData* const EditorData = StateTree ? Cast<UStateTreeEditorData>(StateTree->EditorData) : nullptr;
	if (!EditorData || EditorData->Evaluators.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("SetupPunishState: %s has no editor data or Knight Monster Target evaluator."), *GetNameSafe(StateTree));
		return false;
	}
	const FGuid EvaluatorID = EditorData->Evaluators[0].ID;
	auto Bind = [&](const FGuid& TargetID, FName TargetProperty, FName SourceProperty)
	{
		const FPropertyBindingPath Target(TargetID, TargetProperty);
		EditorData->EditorBindings.RemoveBindings(Target);
		EditorData->EditorBindings.AddBinding(FPropertyBindingPath(EvaluatorID, SourceProperty), Target);
	};
	auto FindState = [EditorData](FName Name) -> UStateTreeState*
	{
		TArray<UStateTreeState*> Pending(EditorData->SubTrees);
		while (!Pending.IsEmpty())
		{
			UStateTreeState* const State = Pending.Pop();
			if (State->Name == Name)
			{
				return State;
			}
			Pending.Append(State->Children);
		}
		return nullptr;
	};
	auto AddBoolTransition = [&](UStateTreeState& From, UStateTreeState* To, FName Source)
	{
		FStateTreeTransition& Transition = From.AddTransition(EStateTreeTransitionTrigger::OnTick, EStateTreeTransitionType::GotoState, To);
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Condition = Transition.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&From);
		Condition.GetInstanceData().bRight = true;
		Bind(Condition.ID, TEXT("bLeft"), Source);
		return &Transition;
	};

	UStateTreeState* const Combat = FindState(TEXT("Combat"));
	UStateTreeState* const React = FindState(TEXT("React"));
	UStateTreeState* const Recover = FindState(TEXT("Recover"));
	if (!Combat || !React || !Recover)
	{
		UE_LOG(LogTemp, Error, TEXT("SetupPunishState: %s is missing Combat, React or Recover (run SetupRecoverState first)."), *GetNameSafe(StateTree));
		return false;
	}
	EditorData->Modify();
	Combat->Modify();
	Combat->Children.RemoveAll([](const UStateTreeState* Child) { return Child && Child->Name == TEXT("Punish"); });

	UStateTreeState& Punish = Combat->AddChildState(TEXT("Punish"));
	Punish.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	AddBoolTransition(Punish, React, TEXT("bIsReacting"));

	struct FPunishCase
	{
		const TCHAR* Name;
		FName Condition;
		FGameplayTag Tag;
	};
	const FPunishCase Cases[] = {
		{ TEXT("PunishRepair"), TEXT("bPunishRepair"), knightGameplayTags::Ability_Punish_Repair },
		{ TEXT("PunishFlee"), TEXT("bPunishFlee"), knightGameplayTags::Ability_Punish_Flee },
		{ TEXT("PunishGuard"), TEXT("bPunishGuard"), knightGameplayTags::Ability_Punish_Guard },
	};
	for (const FPunishCase& Case : Cases)
	{
		const FGameplayTagContainer Tags(Case.Tag);
		UStateTreeState& Group = Punish.AddChildState(Case.Name);
		Group.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& When = Group.AddEnterCondition<FStateTreeCompareBoolCondition>();
		When.GetInstanceData().bRight = true;
		Bind(When.ID, TEXT("bLeft"), Case.Condition);
		// 몸을 돌리면 쓸 수 있는 공격도 있는 것으로 친다(아래 Face가 돌린다).
		TStateTreeEditorNode<FknightStateTreeCanUseAbilityCondition>& CanUse = Group.AddEnterCondition<FknightStateTreeCanUseAbilityCondition>();
		CanUse.GetInstanceData().AbilityTags = Tags;
		CanUse.GetInstanceData().bIgnoreAngle = true;
		Bind(CanUse.ID, TEXT("Target"), TEXT("Target"));

		UStateTreeState& Face = Group.AddChildState(*FString::Printf(TEXT("%sFace"), Case.Name));
		UStateTreeState& Strike = Group.AddChildState(*FString::Printf(TEXT("%sStrike"), Case.Name));
		{
			TStateTreeEditorNode<FknightStateTreeFaceTargetTask>& Turn = Face.AddTask<FknightStateTreeFaceTargetTask>();
			Turn.GetInstanceData().TurnRate = 120.f;
			Turn.GetInstanceData().MaxTime = 1.f;
			Turn.GetInstanceData().bSkipForSideAttacks = true;
			Turn.GetInstanceData().SideAttackTags = Tags;
			Bind(Turn.ID, TEXT("Target"), TEXT("Target"));
			Face.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Strike);
		}
		{
			TStateTreeEditorNode<FknightStateTreeActivateAbilityTask>& Attack = Strike.AddTask<FknightStateTreeActivateAbilityTask>();
			Attack.GetInstanceData().AbilityTags = Tags;
			Attack.GetInstanceData().RetryDelay = 0.f;
			Attack.GetInstanceData().MaxStopWaitTime = 0.f;
			Attack.GetInstanceData().bRestAfterAttack = false;
			Bind(Attack.ID, TEXT("Target"), TEXT("Target"));
			Strike.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::GotoState, Recover);
			Strike.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, Combat);
		}
	}

	// Combat은 자식을 위에서부터 고른다. 맨 앞에 둬서 다른 판단보다 먼저 본다.
	UStateTreeState* const Added = Combat->Children.Pop();
	Combat->Children.Insert(Added, 0);
	knightRecipePunish::Relink(EditorData);

	EditorData->ReparentStates();
	EditorData->RemoveInvalidBindings();
	FStateTreeCompilerLog CompilerLog;
	const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog);
	StateTree->MarkPackageDirty();
	UE_LOG(LogTemp, Display, TEXT("SetupPunishState: %s %s."), *GetNameSafe(StateTree), bCompiled ? TEXT("compiled") : TEXT("FAILED to compile"));
	return bCompiled;
}

bool UknightMonsterRecipeLibrary::RetargetAnimBlueprint(UAnimBlueprint* AnimBlueprint, USkeletalMesh* Mesh, UBlendSpace* Locomotion,
	const TArray<FName>& FootBones, FName PelvisBone)
{
	if (!AnimBlueprint || !Mesh || !Mesh->GetSkeleton() || !Locomotion || Locomotion->GetSkeleton() != Mesh->GetSkeleton())
	{
		UE_LOG(LogTemp, Error, TEXT("RetargetAnimBlueprint: %s needs a mesh and a locomotion blend space on the same skeleton."), *GetNameSafe(AnimBlueprint));
		return false;
	}
	AnimBlueprint->Modify();
	AnimBlueprint->TargetSkeleton = Mesh->GetSkeleton();
	AnimBlueprint->SetPreviewMesh(Mesh);
	bool bFoundBlendSpace = false;
	bool bFoundLegs = FootBones.IsEmpty();
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Graph : Graphs)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (UAnimGraphNode_BlendSpacePlayer* const BlendSpacePlayer = Cast<UAnimGraphNode_BlendSpacePlayer>(Node))
			{
				BlendSpacePlayer->Modify();
				BlendSpacePlayer->SetAnimationAsset(Locomotion);
				bFoundBlendSpace = true;
			}
			else if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_knightLegPlacement") && !FootBones.IsEmpty())
			{
				if (FAnimNode_knightLegPlacement* const LegNode = knightRecipe::ValuePtr<FAnimNode_knightLegPlacement>(Node->GetClass(), Node, TEXT("Node"), nullptr))
				{
					Node->Modify();
					// Keep each leg's tuning; only the bone names change with the skeleton.
					LegNode->Legs.SetNum(FootBones.Num());
					for (int32 Index = 0; Index < FootBones.Num(); ++Index)
					{
						LegNode->Legs[Index].FootBone.BoneName = FootBones[Index];
					}
					LegNode->PelvisBone.BoneName = PelvisBone;
					bFoundLegs = true;
				}
			}
		}
	}
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	AnimBlueprint->MarkPackageDirty();
	const bool bOk = bFoundBlendSpace && bFoundLegs && AnimBlueprint->Status != BS_Error;
	UE_LOG(LogTemp, Display, TEXT("RetargetAnimBlueprint: %s blendspace=%d legs=%d compiled=%d"), *GetNameSafe(AnimBlueprint),
		bFoundBlendSpace, bFoundLegs, AnimBlueprint->Status != BS_Error);
	return bOk;
}

bool UknightMonsterRecipeLibrary::SetupLookAt(UAnimBlueprint* AnimBlueprint, const TArray<FName>& Bones, const TArray<float>& Weights,
	float MaxYaw, float MaxPitch, bool bDisableWhenAirborne)
{
	UClass* const LookAtClass = FindObject<UClass>(nullptr, TEXT("/Script/knightAnimGraph.AnimGraphNode_knightLookAt"));
	if (!AnimBlueprint || !LookAtClass || Bones.IsEmpty() || Bones.Num() != Weights.Num())
	{
		UE_LOG(LogTemp, Error, TEXT("SetupLookAt: %s needs an anim blueprint and matching Bones/Weights."), *GetNameSafe(AnimBlueprint));
		return false;
	}
	UEdGraphNode* LookAtNode = nullptr;
	UEdGraphNode* ToLocalNode = nullptr;
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Graph : Graphs)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (Node && Node->GetClass() == LookAtClass)
			{
				LookAtNode = Node;
			}
			else if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_ComponentToLocalSpace"))
			{
				ToLocalNode = Node;
			}
		}
	}
	if (!LookAtNode)
	{
		// 컴포넌트 공간 노드들(발 배치, 날개) 뒤, 로컬 공간으로 돌아가기 바로 앞에 끼운다.
		UEdGraphPin* const ToLocalIn = ToLocalNode ? ToLocalNode->FindPin(TEXT("ComponentPose"), EGPD_Input) : nullptr;
		if (!ToLocalIn || ToLocalIn->LinkedTo.Num() != 1)
		{
			UE_LOG(LogTemp, Error, TEXT("SetupLookAt: %s has no Component To Local node with one input link."), *GetNameSafe(AnimBlueprint));
			return false;
		}
		UEdGraphPin* const Source = ToLocalIn->LinkedTo[0];
		UEdGraph* const Graph = ToLocalNode->GetGraph();
		Graph->Modify();
		LookAtNode = NewObject<UEdGraphNode>(Graph, LookAtClass, NAME_None, RF_Transactional);
		Graph->AddNode(LookAtNode, false, false);
		LookAtNode->CreateNewGuid();
		LookAtNode->PostPlacedNewNode();
		LookAtNode->AllocateDefaultPins();
		LookAtNode->NodePosX = ToLocalNode->NodePosX - 40;
		LookAtNode->NodePosY = ToLocalNode->NodePosY + 220;
		UEdGraphPin* const LookIn = LookAtNode->FindPin(TEXT("ComponentPose"), EGPD_Input);
		UEdGraphPin* const LookOut = LookAtNode->FindPin(TEXT("Pose"), EGPD_Output);
		if (!LookIn || !LookOut)
		{
			Graph->RemoveNode(LookAtNode);
			return false;
		}
		ToLocalIn->BreakAllPinLinks();
		Source->MakeLinkTo(LookIn);
		LookOut->MakeLinkTo(ToLocalIn);
	}
	FAnimNode_knightLookAt* const Node = knightRecipe::ValuePtr<FAnimNode_knightLookAt>(LookAtNode->GetClass(), LookAtNode, TEXT("Node"), nullptr);
	if (!Node)
	{
		return false;
	}
	LookAtNode->Modify();
	Node->Bones.Reset();
	for (int32 Index = 0; Index < Bones.Num(); ++Index)
	{
		FknightLookAtBone& Entry = Node->Bones.AddDefaulted_GetRef();
		Entry.Bone.BoneName = Bones[Index];
		Entry.Weight = Weights[Index];
	}
	Node->MaxYaw = MaxYaw;
	Node->MaxPitch = MaxPitch;
	Node->bDisableWhenAirborne = bDisableWhenAirborne;

	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	AnimBlueprint->MarkPackageDirty();
	const bool bCompiled = AnimBlueprint->Status != BS_Error;
	UE_LOG(LogTemp, Display, TEXT("SetupLookAt: %s %s."), *GetNameSafe(AnimBlueprint), bCompiled ? TEXT("compiled") : TEXT("FAILED to compile"));
	return bCompiled;
}

bool UknightMonsterRecipeLibrary::CreateSharedMonsterAssets()
{
	FLog Log;
	TSet<UPackage*> Touched;
	auto Copy = [&](const TCHAR* SourceName, const TCHAR* TargetPath) -> UObject*
	{
		if (FPackageName::DoesPackageExist(TargetPath))
		{
			return nullptr;
		}
		UObject* const Copied = DuplicateAsset(FString(SourceRoot) / SourceName, TargetPath);
		if (!Copied)
		{
			Log.Error(FString::Printf(TEXT("%s를 복사하지 못했습니다."), SourceName));
			return nullptr;
		}
		Touched.Add(Copied->GetPackage());
		Log.Info(FString::Printf(TEXT("만듦 %s"), TargetPath));
		return Copied;
	};

	Copy(TEXT("Effects/GE_Janyeol_RageReset"), SharedRageReset);
	Copy(TEXT("Effects/GE_Janyeol_StaminaRestore"), SharedStaminaRestore);
	if (Copy(TEXT("Effects/GE_Janyeol_Enrage"), SharedEnrage))
	{
		RetargetCompleteEffect(Log, SharedEnrage, SharedRageReset, Touched);
	}
	if (Copy(TEXT("Effects/GE_Janyeol_Exhaust"), SharedExhaust))
	{
		RetargetCompleteEffect(Log, SharedExhaust, SharedStaminaRestore, Touched);
	}
	Copy(TEXT("Animations/ABP_Janyeol"), SharedAnimBlueprint);
	if (UStateTree* const StateTree = Cast<UStateTree>(Copy(TEXT("AI/ST_Janyeol"), SharedStateTree)))
	{
		SetupSharedStateTree(Log, StateTree);
	}
	if (UBlueprint* const Controller = Cast<UBlueprint>(Copy(TEXT("AI/BP_JanyeolAIController"), SharedController)))
	{
		const AknightBossAIController* const CDO = Cast<AknightBossAIController>(GetCDO(Controller));
		UStateTreeAIComponent* const StateTreeAI = CDO ? CDO->GetStateTreeComponent() : nullptr;
		FStateTreeReference* const Reference = StateTreeAI ? ValuePtr<FStateTreeReference>(StateTreeAI->GetClass(), StateTreeAI, TEXT("StateTreeRef"), &Log) : nullptr;
		if (Reference)
		{
			StateTreeAI->Modify();
			Reference->SetStateTree(LoadAsset<UStateTree>(SharedStateTree));
			Controller->MarkPackageDirty();
		}
	}

	if (!SavePackages(Touched))
	{
		Log.Error(TEXT("저장하지 못한 공용 에셋이 있습니다."));
	}
	Log.Flush(TEXT("몬스터 공용 에셋"));
	return Log.Errors.IsEmpty();
}

////////////////////////////////////////////////////////////////////
// 기존 몬스터 → 레시피

namespace knightRecipe
{
	UAnimSequence* SegmentSequence(const UAnimMontage* Montage, int32 Index)
	{
		if (!Montage || Montage->SlotAnimTracks.IsEmpty() || !Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsValidIndex(Index))
		{
			return nullptr;
		}
		return Cast<UAnimSequence>(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[Index].GetAnimReference());
	}

	void ReadMontageWindows(const UAnimMontage* Montage, FknightRecipeAttack& Attack)
	{
		if (!Montage)
		{
			return;
		}
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			const float Start = Event.GetTime();
			const float End = Start + Event.GetDuration();
			if (const UknightAnimNotifyState_MeleeTrace* const Trace = Cast<UknightAnimNotifyState_MeleeTrace>(Event.NotifyStateClass))
			{
				FknightRecipeHitWindow& Window = Attack.HitWindows.AddDefaulted_GetRef();
				Window.Start = Start;
				Window.End = End;
				GetValue(Trace, TEXT("TraceParams"), Window.Trace);
			}
			else if (const UknightAnimNotifyState_PlayRate* const PlayRate = Cast<UknightAnimNotifyState_PlayRate>(Event.NotifyStateClass))
			{
				FknightRecipePlayRateWindow& Window = Attack.PlayRateWindows.AddDefaulted_GetRef();
				Window.Start = Start;
				Window.End = End;
				GetValue(PlayRate, TEXT("PlayRate"), Window.PlayRate);
			}
		}
		Attack.HitWindows.Sort([](const FknightRecipeHitWindow& A, const FknightRecipeHitWindow& B) { return A.Start < B.Start; });
		Attack.PlayRateWindows.Sort([](const FknightRecipePlayRateWindow& A, const FknightRecipePlayRateWindow& B) { return A.Start < B.Start; });
	}

	float StaticMagnitude(const FGameplayEffectModifierMagnitude& Magnitude)
	{
		float Value = 0.f;
		Magnitude.GetStaticMagnitudeIfPossible(1.f, Value);
		return Value;
	}
}

UknightMonsterRecipe* UknightMonsterRecipeLibrary::CreateRecipeFromMonster(TSubclassOf<AknightMonsterCharacterBase> MonsterClass, const FString& RecipePackagePath,
	FName MonsterName, const FString& OutputFolder)
{
	FLog Log;
	const AknightMonsterCharacterBase* const Monster = MonsterClass ? MonsterClass->GetDefaultObject<AknightMonsterCharacterBase>() : nullptr;
	const UknightMonsterDefinition* const Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	if (!Definition)
	{
		Log.Error(TEXT("몬스터 클래스나 몬스터 DA가 없습니다."));
		Log.Flush(TEXT("레시피 가져오기"));
		return nullptr;
	}

	bool bCreated = false;
	UknightMonsterRecipe* const Recipe = FindOrCreateAsset<UknightMonsterRecipe>(RecipePackagePath, bCreated);
	Recipe->Modify();
	Recipe->MonsterName = MonsterName;
	Recipe->OutputFolder.Path = OutputFolder;
	Recipe->DisplayName = Definition->DisplayName;

	const USkeletalMeshComponent* const Mesh = Monster->GetMesh();
	Recipe->Mesh = Mesh->GetSkeletalMeshAsset();
	Recipe->MeshScale = Mesh->GetRelativeScale3D().X;
	Recipe->MeshYaw = Mesh->GetRelativeRotation().Yaw;
	Recipe->CapsuleRadius = Monster->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
	Recipe->CapsuleHalfHeight = Monster->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	Recipe->MaxWalkSpeed = Monster->GetCharacterMovement()->MaxWalkSpeed;
	if (const UknightMonsterPushOutComponent* const PushOut = GetObject<UknightMonsterPushOutComponent>(Monster, TEXT("PushOut")))
	{
		GetValue(PushOut, TEXT("BodyAxisHalfLength"), Recipe->PushOutBodyAxisHalfLength);
		Recipe->bPushOutOfMesh = GetBool(PushOut, TEXT("bPushOutOfMesh"));
		GetValue(PushOut, TEXT("PassThroughBones"), Recipe->PushOutPassThroughBones);
	}
	if (const UknightMonsterHoverComponent* const Hover = GetObject<UknightMonsterHoverComponent>(Monster, TEXT("Hover")))
	{
		GetValue(Hover, TEXT("HoverDrop"), Recipe->HoverDrop);
		GetValue(Hover, TEXT("FootBones"), Recipe->HoverFootBones);
		GetValue(Hover, TEXT("FootGroundHeight"), Recipe->HoverFootHeight);
		GetValue(Hover, TEXT("BodyBones"), Recipe->HoverBodyBones);
		GetValue(Hover, TEXT("BodyClearance"), Recipe->HoverBodyClearance);
		GetValue(Hover, TEXT("AirLift"), Recipe->AirLift);
		GetValue(Hover, TEXT("AirCeiling"), Recipe->AirCeiling);
		GetValue(Hover, TEXT("AirCeilingBone"), Recipe->AirCeilingBone);
	}
	if (const UknightMonsterAirTurnComponent* const AirTurn = GetObject<UknightMonsterAirTurnComponent>(Monster, TEXT("AirTurn")))
	{
		GetValue(AirTurn, TEXT("GroundTurnTime"), Recipe->AirGroundTurnTime);
		GetValue(AirTurn, TEXT("AirAttacksPerTurn"), Recipe->AirAttacksPerTurn);
		GetValue(AirTurn, TEXT("AirTurnMaxTime"), Recipe->AirTurnMaxTime);
		GetValue(AirTurn, TEXT("AirKeepDistance"), Recipe->AirKeepDistance);
	}
	if (const UBlueprint* const MonsterBlueprint = Cast<UBlueprint>(MonsterClass->ClassGeneratedBy))
	{
		const USCS_Node* const Blocker = MonsterBlueprint->SimpleConstructionScript ? MonsterBlueprint->SimpleConstructionScript->FindSCSNode(TEXT("BodyBlocker")) : nullptr;
		if (const UBoxComponent* const Box = Blocker ? Cast<UBoxComponent>(Blocker->ComponentTemplate) : nullptr)
		{
			Recipe->BodyBlockerExtent = Box->GetUnscaledBoxExtent();
			Recipe->BodyBlockerOffset = Box->GetRelativeLocation();
		}
	}

	if (const UAnimBlueprint* const AnimBlueprint = Mesh->AnimClass ? Cast<UAnimBlueprint>(Mesh->AnimClass->ClassGeneratedBy) : nullptr)
	{
		TArray<UEdGraph*> Graphs;
		AnimBlueprint->GetAllGraphs(Graphs);
		for (const UEdGraph* const Graph : Graphs)
		{
			for (UEdGraphNode* const Node : Graph->Nodes)
			{
				if (const UAnimGraphNode_BlendSpacePlayer* const BlendSpacePlayer = Cast<UAnimGraphNode_BlendSpacePlayer>(Node))
				{
					Recipe->Locomotion = Cast<UBlendSpace>(BlendSpacePlayer->GetAnimationAsset());
				}
				else if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_knightLegPlacement"))
				{
					if (const FAnimNode_knightLegPlacement* const LegNode = ValuePtr<FAnimNode_knightLegPlacement>(Node->GetClass(), Node, TEXT("Node"), &Log))
					{
						Recipe->FootBones.Reset();
						for (const FknightLegPlacementLeg& Leg : LegNode->Legs)
						{
							Recipe->FootBones.Add(Leg.FootBone.BoneName);
						}
						Recipe->PelvisBone = LegNode->PelvisBone.BoneName;
					}
				}
			}
		}
	}

	Recipe->RageFullDamageRatio = Definition->RageFullDamageRatio;
	Recipe->ParriedPoiseDamageRatio = Definition->ParriedPoiseDamageRatio;
	Recipe->ParriedPoiseBlockedTags = Definition->ParriedPoiseBlockedTags;
	Recipe->bEnrageAfterPoiseBreak = Definition->bEnrageAfterPoiseBreak;
	Recipe->bPoiseBreakEndsEnrage = Definition->bPoiseBreakEndsEnrage;
	Recipe->EnragedParriedPoiseDamageRatio = Definition->EnragedParriedPoiseDamageRatio;
	Recipe->EnrageOpenerGiveUpTime = Definition->EnrageOpenerGiveUpTime;
	if (Definition->EnrageOpenerAttack)
	{
		FString OpenerName = Definition->EnrageOpenerAttack->GetName();
		OpenerName.RemoveFromEnd(TEXT("_C"));
		OpenerName.RemoveFromStart(TEXT("GA_") + MonsterName.ToString() + TEXT("_"));
		Recipe->EnrageOpenerAttack = *OpenerName;
	}
	Recipe->TargetRadius = Definition->TargetRadius;
	Recipe->FallbackLockOnSocket = Definition->FallbackLockOnSocket;
	Recipe->LockOnCameraOffset = Definition->LockOnCameraOffset;
	Recipe->LockOnCameraRiseThreshold = Definition->LockOnCameraRiseThreshold;
	Recipe->LockOnRangeScale = Definition->LockOnRangeScale;
	Recipe->LockOnLoseSightGraceTime = Definition->LockOnLoseSightGraceTime;
	Recipe->ChaseStopDistance = Definition->ChaseStopDistance;
	Recipe->AirChaseStopDistance = Definition->AirChaseStopDistance;
	Recipe->bAvoidRepeatingLastAttack = Definition->bAvoidRepeatingLastAttack;
	Recipe->RangedMinDistance = Definition->RangedMinDistance;
	Recipe->RangedMaxDistance = Definition->RangedMaxDistance;
	Recipe->Parts = Definition->PartData ? Definition->PartData->Parts : TArray<FknightMonsterPartDefinition>();
	if (const UGameplayEffect* const Enrage = Definition->EnrageEffect ? Definition->EnrageEffect->GetDefaultObject<UGameplayEffect>() : nullptr)
	{
		Recipe->EnrageDuration = StaticMagnitude(Enrage->DurationMagnitude);
	}
	if (const UGameplayEffect* const Exhaust = Definition->ExhaustEffect ? Definition->ExhaustEffect->GetDefaultObject<UGameplayEffect>() : nullptr)
	{
		Recipe->ExhaustDuration = StaticMagnitude(Exhaust->DurationMagnitude);
	}

	Recipe->Attacks.Reset();
	Recipe->Reactions = FknightRecipeReactions();
	const FString AbilityPrefix = TEXT("GA_") + MonsterName.ToString() + TEXT("_");
	for (const UknightAbilitySet* const AbilitySet : Definition->AbilitySets)
	{
		TArray<FknightAbilitySet_GameplayAbility> Granted;
		TArray<FknightAbilitySet_GameplayEffect> Effects;
		GetValue(AbilitySet, TEXT("GrantedGameplayAbilities"), Granted);
		GetValue(AbilitySet, TEXT("GrantedGameplayEffects"), Effects);

		for (const FknightAbilitySet_GameplayEffect& Entry : Effects)
		{
			const UGameplayEffect* const Effect = Entry.GameplayEffect ? Entry.GameplayEffect->GetDefaultObject<UGameplayEffect>() : nullptr;
			for (const FGameplayModifierInfo& Modifier : Effect ? Effect->Modifiers : TArray<FGameplayModifierInfo>())
			{
				const FString Attribute = Modifier.Attribute.GetName();
				const float Value = StaticMagnitude(Modifier.ModifierMagnitude);
				if (Attribute == TEXT("MaxHealth")) { Recipe->MaxHealth = Value; }
				else if (Attribute == TEXT("AttackPower")) { Recipe->AttackPower = Value; }
				else if (Attribute == TEXT("MaxPoise")) { Recipe->MaxPoise = Value; }
				else if (Attribute == TEXT("PoiseDamageTakenMultiplier")) { Recipe->PoiseDamageTakenMultiplier = Value; }
				else if (Attribute == TEXT("MaxRage")) { Recipe->MaxRage = Value; }
				else if (Attribute == TEXT("MaxStamina")) { Recipe->MaxStamina = Value; }
			}
		}

		for (const FknightAbilitySet_GameplayAbility& Entry : Granted)
		{
			const UGameplayAbility* const CDO = Entry.Ability ? Entry.Ability->GetDefaultObject<UGameplayAbility>() : nullptr;
			if (!CDO)
			{
				continue;
			}
			FString ShortName = Entry.Ability->GetName();
			ShortName.RemoveFromEnd(TEXT("_C"));
			ShortName.RemoveFromStart(AbilityPrefix);

			// 레시피 항목(근접·범위 공격)으로 만들 수 없는 전용 공격은 추가 어빌리티로 그대로 둔다.
			if (CDO->IsA<UknightGameplayAbility_MonsterDiveAttack>() || CDO->IsA<UknightGameplayAbility_MonsterProjectileAttack>()
				|| CDO->IsA<UknightGameplayAbility_MonsterGlideAttack>()
				|| CDO->IsA<UknightGameplayAbility_MonsterTornadoAttack>() || CDO->IsA<UknightGameplayAbility_MonsterRushAttack>()
				|| CDO->IsA<UknightGameplayAbility_MonsterFlybyAttack>())
			{
				Recipe->ExtraAbilities.Add(Entry.Ability.Get());
				continue;
			}
			if (CDO->IsA<UknightGameplayAbility_MonsterAttack>())
			{
				FknightRecipeAttack& Attack = Recipe->Attacks.AddDefaulted_GetRef();
				Attack.Name = *ShortName;
				Attack.Type = CDO->IsA<UknightGameplayAbility_MonsterAreaAttack>() ? EknightRecipeAttackType::Area : EknightRecipeAttackType::Melee;
				FGameplayTagContainer AbilityTags;
				GetValue(CDO, TEXT("AbilityTags"), AbilityTags);
				Attack.bRanged = AbilityTags.HasTagExact(Tag(TEXT("Ability.Attack.Ranged")));
				const UAnimMontage* const Montage = GetObject<UAnimMontage>(CDO, TEXT("Montage"));
				Attack.Animation = SegmentSequence(Montage, 0);
				ReadMontageWindows(Montage, Attack);
				GetValue(CDO, TEXT("Selection"), Attack.Selection);
				// 공중 턴 태그는 Build가 bAirAttack으로 넣는 값이라 레시피에는 bAirAttack으로만 남긴다.
				const FGameplayTag AirborneTag = Tag(TEXT("State.Monster.Airborne"));
				Attack.bAirAttack = Attack.Selection.RequiredOwnerTags.HasTagExact(AirborneTag);
				Attack.Selection.RequiredOwnerTags.RemoveTag(AirborneTag);
				Attack.Selection.BlockedOwnerTags.RemoveTag(AirborneTag);
				GetValue(CDO, TEXT("HitParams"), Attack.HitParams);
				GetValue(CDO, TEXT("StartTurnYaw"), Attack.StartTurnYaw);
				GetValue(CDO, TEXT("bStartTurnToTarget"), Attack.bStartTurnToTarget);
				GetValue(CDO, TEXT("StartTurnRate"), Attack.StartTurnRate);
				GetValue(CDO, TEXT("StartTurnMaxTime"), Attack.StartTurnMaxTime);
				if (Attack.Type == EknightRecipeAttackType::Area)
				{
					Attack.HitWindows.Reset();
					GetValue(CDO, TEXT("WindupTime"), Attack.WindupTime);
					GetValue(CDO, TEXT("ActiveTime"), Attack.ActiveTime);
					GetValue(CDO, TEXT("RecoveryTime"), Attack.RecoveryTime);
					GetValue(CDO, TEXT("AreaOffset"), Attack.AreaOffset);
					GetValue(CDO, TEXT("AreaRadius"), Attack.AreaRadius);
					GetValue(CDO, TEXT("TelegraphCue"), Attack.TelegraphCue);
					GetValue(CDO, TEXT("LungeMaxDistance"), Attack.LungeMaxDistance);
					GetValue(CDO, TEXT("LungeStartTime"), Attack.LungeStartTime);
					GetValue(CDO, TEXT("LungeEndTime"), Attack.LungeEndTime);
				}
				else
				{
					GetValue(CDO, TEXT("LungeMaxDistance"), Attack.LungeMaxDistance);
					GetValue(CDO, TEXT("LungeReach"), Attack.LungeReach);
					GetValue(CDO, TEXT("LungeStartTime"), Attack.LungeStartTime);
					GetValue(CDO, TEXT("LungeEndTime"), Attack.LungeEndTime);
				}
			}
			else if (CDO->IsA<UknightGameplayAbility_MonsterDeath>())
			{
				Recipe->Reactions.Death = SegmentSequence(GetObject<UAnimMontage>(CDO, TEXT("DeathMontage")), 0);
			}
			else if (CDO->IsA<UknightGameplayAbility_MonsterReaction>())
			{
				TArray<FAbilityTriggerData> Triggers;
				GetValue(CDO, TEXT("AbilityTriggers"), Triggers);
				const FGameplayTag Trigger = Triggers.IsEmpty() ? FGameplayTag() : Triggers[0].TriggerTag;
				const UAnimMontage* const Hold = GetObject<UAnimMontage>(CDO, TEXT("HoldMontage"));
				float HoldTime = 0.f;
				GetValue(CDO, TEXT("HoldTime"), HoldTime);
				FknightRecipeReactions& Reactions = Recipe->Reactions;
				if (Trigger == Tag(TEXT("Event.Parried")) || Trigger == Tag(TEXT("Event.PartBroken")))
				{
					Reactions.Hit = SegmentSequence(Hold, 0);
					Reactions.StaggerTime = HoldTime;
				}
				else if (Trigger == Tag(TEXT("Event.PoiseBroken")))
				{
					Reactions.DownStart = SegmentSequence(Hold, 0);
					Reactions.DownLoop = SegmentSequence(Hold, 1);
					const UAnimMontage* const Recover = GetObject<UAnimMontage>(CDO, TEXT("RecoverMontage"));
					Reactions.GetUp = SegmentSequence(Recover, 0);
					Reactions.GetUpStartTime = Recover && !Recover->SlotAnimTracks.IsEmpty() && !Recover->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty()
						? Recover->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimStartTime : 0.f;
					Reactions.DownTime = HoldTime;
					GetValue(CDO, TEXT("MaxPoiseGrowth"), Reactions.MaxPoiseGrowth);
				}
				else if (Trigger == Tag(TEXT("State.Monster.Exhausted")))
				{
					Reactions.ExhaustStart = SegmentSequence(Hold, 0);
					Reactions.ExhaustLoop = SegmentSequence(Hold, 1);
					Reactions.ExhaustEnd = SegmentSequence(GetObject<UAnimMontage>(CDO, TEXT("RecoverMontage")), 0);
				}
				else if (Trigger == Tag(TEXT("Event.Monster.Engaged")))
				{
					Reactions.EngageRoar = SegmentSequence(Hold, 0);
				}
				else if (Trigger == Tag(TEXT("State.Monster.Enraged")))
				{
					Reactions.EnrageRoar = SegmentSequence(Hold, 0);
				}
				else if (Trigger == Tag(TEXT("Event.Monster.TakeOff")) || Trigger == Tag(TEXT("Event.Monster.Land")))
				{
					const bool bTakeOff = Trigger == Tag(TEXT("Event.Monster.TakeOff"));
					const FAnimSegment* const Segment = Hold && !Hold->SlotAnimTracks.IsEmpty() && !Hold->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty()
						? &Hold->SlotAnimTracks[0].AnimTrack.AnimSegments[0] : nullptr;
					(bTakeOff ? Recipe->TakeOff : Recipe->Landing) = SegmentSequence(Hold, 0);
					(bTakeOff ? Recipe->TakeOffStart : Recipe->LandingStart) = Segment ? Segment->AnimStartTime : 0.f;
					(bTakeOff ? Recipe->TakeOffEnd : Recipe->LandingEnd) = Segment ? Segment->AnimEndTime : 0.f;
					if (bTakeOff && Hold)
					{
						Recipe->TakeOffBlendOut = Hold->BlendOut.GetBlendTime();
					}
				}
				else
				{
					Log.Warning(FString::Printf(TEXT("%s: 레시피가 모르는 반응(%s)이라 가져오지 않았습니다."), *ShortName, *Trigger.ToString()));
				}
			}
			else
			{
				Log.Warning(FString::Printf(TEXT("%s: 레시피가 지원하지 않는 어빌리티라 가져오지 않았습니다."), *ShortName));
			}
		}
	}
	Recipe->Attacks.Sort([](const FknightRecipeAttack& A, const FknightRecipeAttack& B) { return A.Name.LexicalLess(B.Name); });

	Recipe->MarkPackageDirty();
	SavePackages({ Recipe->GetPackage() });
	Log.Info(FString::Printf(TEXT("%s: 공격 %d개, 부위 %d개"), *RecipePackagePath, Recipe->Attacks.Num(), Recipe->Parts.Num()));
	Log.Flush(TEXT("레시피 가져오기"));
	return Recipe;
}

UAnimMontage* UknightMonsterRecipeLibrary::BuildSectionMontage(const FString& PackagePath, const TArray<UAnimSequence*>& Sequences,
	const TArray<FName>& SectionNames, FName LoopSection)
{
	if (Sequences.IsEmpty() || Sequences.Num() != SectionNames.Num() || Sequences.Contains(nullptr))
	{
		UE_LOG(LogTemp, Error, TEXT("BuildSectionMontage %s: 시퀀스와 섹션 이름의 개수가 같아야 합니다."), *PackagePath);
		return nullptr;
	}
	bool bCreated = false;
	UAnimMontage* const Montage = knightRecipe::FindOrCreateAsset<UAnimMontage>(PackagePath, bCreated);
	Montage->Modify();
	Montage->SetSkeleton(Sequences[0]->GetSkeleton());
	if (Montage->SlotAnimTracks.IsEmpty())
	{
		Montage->SlotAnimTracks.AddDefaulted();
	}
	FSlotAnimationTrack& SlotTrack = Montage->SlotAnimTracks[0];
	SlotTrack.SlotName = FAnimSlotGroup::DefaultSlotName;
	SlotTrack.AnimTrack.AnimSegments.Reset();
	Montage->CompositeSections.Reset();

	float Length = 0.f;
	for (int32 Index = 0; Index < Sequences.Num(); ++Index)
	{
		FAnimSegment Segment;
		Segment.SetAnimReference(Sequences[Index], true);
		Segment.StartPos = Length;
		SlotTrack.AnimTrack.AnimSegments.Add(Segment);

		FCompositeSection Section;
		Section.SectionName = SectionNames[Index];
		Section.Link(Montage, Length);
		Section.NextSectionName = SectionNames[Index] == LoopSection ? LoopSection
			: SectionNames.IsValidIndex(Index + 1) ? SectionNames[Index + 1] : NAME_None;
		Montage->CompositeSections.Add(Section);
		Length += Sequences[Index]->GetPlayLength();
	}
	Montage->SetCompositeLength(Length);
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return Montage;
}

bool UknightMonsterRecipeLibrary::ResampleBlendSpace(UBlendSpace* BlendSpace)
{
	if (!BlendSpace)
	{
		return false;
	}
	BlendSpace->Modify();
	BlendSpace->ValidateSampleData();
	BlendSpace->ResampleData();
	BlendSpace->MarkPackageDirty();
	return true;
}

bool UknightMonsterRecipeLibrary::SetLegPlacementValue(UAnimBlueprint* AnimBlueprint, const FString& PropertyName, const FString& ValueText, FString& OutOldValue)
{
	if (!AnimBlueprint)
	{
		return false;
	}
	const FProperty* const Property = FAnimNode_knightLegPlacement::StaticStruct()->FindPropertyByName(FName(*PropertyName));
	if (!Property)
	{
		UE_LOG(LogTemp, Error, TEXT("SetLegPlacementValue: Knight Leg Placement에 %s가 없습니다."), *PropertyName);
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
			if (!Node || Node->GetClass()->GetFName() != TEXT("AnimGraphNode_knightLegPlacement"))
			{
				continue;
			}
			FAnimNode_knightLegPlacement* const LegNode = knightRecipe::ValuePtr<FAnimNode_knightLegPlacement>(Node->GetClass(), Node, TEXT("Node"), nullptr);
			if (!LegNode)
			{
				return false;
			}
			void* const ValuePtr = Property->ContainerPtrToValuePtr<void>(LegNode);
			OutOldValue.Reset();
			Property->ExportText_Direct(OutOldValue, ValuePtr, ValuePtr, nullptr, PPF_None);
			AnimBlueprint->Modify();
			Node->Modify();
			if (!Property->ImportText_Direct(*ValueText, ValuePtr, nullptr, PPF_None))
			{
				UE_LOG(LogTemp, Error, TEXT("SetLegPlacementValue: %s 값을 읽지 못했습니다: %s"), *PropertyName, *ValueText);
				return false;
			}
			FBlueprintEditorUtils::MarkBlueprintAsModified(AnimBlueprint);
			FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			return true;
		}
	}
	UE_LOG(LogTemp, Error, TEXT("SetLegPlacementValue: %s에 Knight Leg Placement 노드가 없습니다."), *AnimBlueprint->GetName());
	return false;
}

bool UknightMonsterRecipeLibrary::SetMontageSegmentRange(UAnimMontage* Montage, int32 SegmentIndex, float StartTime, float EndTime)
{
	if (!Montage || Montage->SlotAnimTracks.IsEmpty())
	{
		return false;
	}
	TArray<FAnimSegment>& Segments = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments;
	const UAnimSequenceBase* const Sequence = Segments.IsValidIndex(SegmentIndex) ? Segments[SegmentIndex].GetAnimReference().Get() : nullptr;
	if (!Sequence || StartTime < 0.f || EndTime > Sequence->GetPlayLength() + UE_KINDA_SMALL_NUMBER || StartTime >= EndTime)
	{
		UE_LOG(LogTemp, Error, TEXT("SetMontageSegmentRange %s: 구간 %d의 범위 %.3f~%.3f가 잘못됐습니다."), *GetNameSafe(Montage), SegmentIndex, StartTime, EndTime);
		return false;
	}
	Montage->Modify();
	Segments[SegmentIndex].AnimStartTime = StartTime;
	Segments[SegmentIndex].AnimEndTime = EndTime;

	float Position = 0.f;
	for (FAnimSegment& Segment : Segments)
	{
		Segment.StartPos = Position;
		Position += Segment.GetLength();
	}
	if (Montage->CompositeSections.Num() == Segments.Num())
	{
		for (int32 Index = 0; Index < Segments.Num(); ++Index)
		{
			Montage->CompositeSections[Index].Link(Montage, Segments[Index].StartPos);
		}
	}
	Montage->SetCompositeLength(Position);
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
}

bool UknightMonsterRecipeLibrary::AddMontageSegment(UAnimMontage* Montage, UAnimSequenceBase* Sequence, float StartTime, float EndTime)
{
	if (!Montage || !Sequence || Montage->SlotAnimTracks.IsEmpty() || StartTime < 0.f
		|| EndTime > Sequence->GetPlayLength() + UE_KINDA_SMALL_NUMBER || StartTime >= EndTime)
	{
		UE_LOG(LogTemp, Error, TEXT("AddMontageSegment %s: 시퀀스가 없거나 범위 %.3f~%.3f가 잘못됐습니다."), *GetNameSafe(Montage), StartTime, EndTime);
		return false;
	}
	Montage->Modify();
	TArray<FAnimSegment>& Segments = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments;
	FAnimSegment& Segment = Segments.AddDefaulted_GetRef();
	Segment.SetAnimReference(Sequence, true);
	Segment.AnimStartTime = StartTime;
	Segment.AnimEndTime = EndTime;
	Segment.AnimPlayRate = 1.f;
	Segment.LoopingCount = 1;
	float Position = 0.f;
	for (FAnimSegment& Each : Segments)
	{
		Each.StartPos = Position;
		Position += Each.GetLength();
	}
	Montage->SetCompositeLength(Position);
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
}

bool UknightMonsterRecipeLibrary::SetMontageSegmentSequence(UAnimMontage* Montage, int32 SegmentIndex, UAnimSequenceBase* Sequence)
{
	if (!Montage || !Sequence || Montage->SlotAnimTracks.IsEmpty() || !Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsValidIndex(SegmentIndex))
	{
		UE_LOG(LogTemp, Error, TEXT("SetMontageSegmentSequence %s: 구간 %d이나 시퀀스가 없습니다."), *GetNameSafe(Montage), SegmentIndex);
		return false;
	}
	Montage->Modify();
	Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[SegmentIndex].SetAnimReference(Sequence, true);
	return SetMontageSegmentRange(Montage, SegmentIndex, 0.f, Sequence->GetPlayLength());
}

int32 UknightMonsterRecipeLibrary::SetMontageSoundTime(UAnimMontage* Montage, const USoundBase* Sound, float Time)
{
	if (!Montage || !Sound || Time < 0.f || Time > Montage->GetPlayLength())
	{
		UE_LOG(LogTemp, Error, TEXT("SetMontageSoundTime %s: 몽타주나 소리가 없거나 시간 %.3f가 범위 밖입니다."), *GetNameSafe(Montage), Time);
		return 0;
	}
	Montage->Modify();
	int32 Moved = 0;
	for (FAnimNotifyEvent& Event : Montage->Notifies)
	{
		const UAnimNotify_PlaySound* const PlaySound = Cast<UAnimNotify_PlaySound>(Event.Notify);
		if (PlaySound && PlaySound->Sound == Sound)
		{
			Event.Link(Montage, Time);
			Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Time));
			++Moved;
		}
	}
	if (Moved > 0)
	{
		Montage->SortNotifies();
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		Montage->MarkPackageDirty();
	}
	return Moved;
}

bool UknightMonsterRecipeLibrary::AddHitFlinchNode(UAnimBlueprint* AnimBlueprint)
{
	UClass* const FlinchClass = FindObject<UClass>(nullptr, TEXT("/Script/knightAnimGraph.AnimGraphNode_knightHitFlinch"));
	if (!AnimBlueprint || !FlinchClass)
	{
		return false;
	}
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	UEdGraphNode* SlotNode = nullptr;
	for (UEdGraph* const Graph : Graphs)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (Node && Node->GetClass() == FlinchClass)
			{
				return true;
			}
			if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_Slot"))
			{
				SlotNode = Node;
			}
		}
	}
	UEdGraphPin* const SlotOut = SlotNode ? SlotNode->FindPin(TEXT("Pose"), EGPD_Output) : nullptr;
	if (!SlotOut)
	{
		UE_LOG(LogTemp, Error, TEXT("AddHitFlinchNode %s: Slot 노드를 찾지 못했습니다."), *GetNameSafe(AnimBlueprint));
		return false;
	}
	UEdGraph* const Graph = SlotNode->GetGraph();
	Graph->Modify();
	UEdGraphNode* const FlinchNode = NewObject<UEdGraphNode>(Graph, FlinchClass, NAME_None, RF_Transactional);
	Graph->AddNode(FlinchNode, false, false);
	FlinchNode->CreateNewGuid();
	FlinchNode->PostPlacedNewNode();
	FlinchNode->AllocateDefaultPins();
	FlinchNode->NodePosX = SlotNode->NodePosX + 280;
	FlinchNode->NodePosY = SlotNode->NodePosY + 160;
	UEdGraphPin* const FlinchIn = FlinchNode->FindPin(TEXT("Source"), EGPD_Input);
	UEdGraphPin* const FlinchOut = FlinchNode->FindPin(TEXT("Pose"), EGPD_Output);
	if (!FlinchIn || !FlinchOut)
	{
		Graph->RemoveNode(FlinchNode);
		return false;
	}
	const TArray<UEdGraphPin*> Targets = SlotOut->LinkedTo;
	SlotOut->BreakAllPinLinks();
	SlotOut->MakeLinkTo(FlinchIn);
	for (UEdGraphPin* const Target : Targets)
	{
		FlinchOut->MakeLinkTo(Target);
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBlueprint);
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	return true;
}

USoundCue* UknightMonsterRecipeLibrary::CreateRandomSoundCue(const FString& PackagePath, const TArray<USoundWave*>& Waves, USoundClass* SoundClass,
	USoundAttenuation* Attenuation, bool bModulate, float PitchMin, float PitchMax, float VolumeMin, float VolumeMax)
{
	if (Waves.Num() == 0 || Waves.Contains(nullptr) || !FPackageName::IsValidLongPackageName(PackagePath))
	{
		UE_LOG(LogTemp, Error, TEXT("CreateRandomSoundCue %s: 경로가 잘못됐거나 소리가 비어 있습니다."), *PackagePath);
		return nullptr;
	}
	USoundCue* Cue = LoadObject<USoundCue>(nullptr, *(PackagePath + TEXT(".") + FPackageName::GetShortName(PackagePath)), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Cue)
	{
		UPackage* const Package = CreatePackage(*PackagePath);
		Cue = NewObject<USoundCue>(Package, *FPackageName::GetShortName(PackagePath), RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Cue);
	}
	Cue->Modify();
	// 노드를 처음부터 다시 짠다(SoundCueFactoryNew와 같은 순서: 노드 생성 → FirstNode → 그래프 연결).
	Cue->ResetGraph();
	USoundNodeRandom* const Random = Cue->ConstructSoundNode<USoundNodeRandom>();
	Random->bRandomizeWithoutReplacement = true;
	for (int32 Index = 0; Index < Waves.Num(); ++Index)
	{
		USoundNodeWavePlayer* const Player = Cue->ConstructSoundNode<USoundNodeWavePlayer>();
		Player->SetSoundWave(Waves[Index]);
		Random->InsertChildNode(Index);
		Random->ChildNodes[Index] = Player;
	}
	Cue->FirstNode = Random;
	if (bModulate)
	{
		USoundNodeModulator* const Modulator = Cue->ConstructSoundNode<USoundNodeModulator>();
		Modulator->PitchMin = PitchMin;
		Modulator->PitchMax = PitchMax;
		Modulator->VolumeMin = VolumeMin;
		Modulator->VolumeMax = VolumeMax;
		Modulator->InsertChildNode(0);
		Modulator->ChildNodes[0] = Random;
		Cue->FirstNode = Modulator;
	}
	Cue->LinkGraphNodesFromSoundNodes();
	Cue->SoundClassObject = SoundClass;
	Cue->AttenuationSettings = Attenuation;
	Cue->PostEditChange();
	Cue->MarkPackageDirty();
	return Cue;
}

namespace
{
	void DescribeSoundNode(const USoundNode* Node, FString& Out)
	{
		if (!Node)
		{
			Out += TEXT("null");
			return;
		}
		if (const USoundNodeWavePlayer* const Player = Cast<USoundNodeWavePlayer>(Node))
		{
			Out += FString::Printf(TEXT("Wave(%s)"), *GetNameSafe(Player->GetSoundWave()));
			return;
		}
		Out += Node->GetClass()->GetName().Replace(TEXT("SoundNode"), TEXT(""));
		if (const USoundNodeModulator* const Modulator = Cast<USoundNodeModulator>(Node))
		{
			Out += FString::Printf(TEXT("[p%.2f-%.2f v%.2f-%.2f]"), Modulator->PitchMin, Modulator->PitchMax, Modulator->VolumeMin, Modulator->VolumeMax);
		}
		else if (const USoundNodeRandom* const Random = Cast<USoundNodeRandom>(Node))
		{
			Out += Random->bRandomizeWithoutReplacement ? TEXT("[noRepeat]") : TEXT("[repeat]");
		}
		Out += TEXT("(");
		for (int32 Index = 0; Index < Node->ChildNodes.Num(); ++Index)
		{
			if (Index > 0)
			{
				Out += TEXT(", ");
			}
			DescribeSoundNode(Node->ChildNodes[Index], Out);
		}
		Out += TEXT(")");
	}
}

bool UknightMonsterRecipeLibrary::SetSoundCueRepeatDelay(USoundCue* Cue, float DelayMin, float DelayMax)
{
	if (!Cue || !Cue->FirstNode || DelayMin < 0.f || DelayMax < DelayMin)
	{
		UE_LOG(LogTemp, Error, TEXT("SetSoundCueRepeatDelay %s: Cue가 비었거나 간격 %.2f~%.2f가 잘못됐습니다."), *GetNameSafe(Cue), DelayMin, DelayMax);
		return false;
	}
	Cue->Modify();
	// Delay는 기다린 뒤 자기 자식을 재생하는 노드다. 소리를 Delay의 자식으로 둬야 쉬는 시간이 생긴다.
	// Concatenator(Delay, 소리)로 두면 Concatenator가 소리를 내지 않는 입력(자식 없는 Delay)을 바로 건너뛰어
	// 소리가 쉬지 않고 이어 붙는다(철산 콧김이 0.9초마다 난 원인).
	if (USoundNodeLooping* const Looping = Cast<USoundNodeLooping>(Cue->FirstNode))
	{
		USoundNode* const Child = Looping->ChildNodes.Num() > 0 ? Looping->ChildNodes[0].Get() : nullptr;
		USoundNodeDelay* Delay = Cast<USoundNodeDelay>(Child);
		if (const USoundNodeConcatenator* const Concat = Cast<USoundNodeConcatenator>(Child))
		{
			// 예전 구조(Looping → Concatenator(Delay, 소리))는 Looping → Delay(소리)로 바꾼다.
			Delay = Concat->ChildNodes.Num() > 1 ? Cast<USoundNodeDelay>(Concat->ChildNodes[0]) : nullptr;
			USoundNode* const Body = Delay ? Concat->ChildNodes[1].Get() : nullptr;
			if (!Body)
			{
				UE_LOG(LogTemp, Error, TEXT("SetSoundCueRepeatDelay %s: 이미 Looping인데 Delay 구조가 아닙니다."), *Cue->GetName());
				return false;
			}
			if (Delay->ChildNodes.Num() == 0)
			{
				Delay->InsertChildNode(0);
			}
			Delay->ChildNodes[0] = Body;
			Looping->ChildNodes[0] = Delay;
			USoundNodeConcatenator* const OldConcat = const_cast<USoundNodeConcatenator*>(Concat);
			Cue->AllNodes.Remove(OldConcat);
			if (UEdGraphNode* const OldGraphNode = OldConcat->GetGraphNode())
			{
				Cue->GetGraph()->RemoveNode(OldGraphNode);
			}
		}
		if (!Delay)
		{
			UE_LOG(LogTemp, Error, TEXT("SetSoundCueRepeatDelay %s: 이미 Looping인데 Delay 구조가 아닙니다."), *Cue->GetName());
			return false;
		}
		Delay->DelayMin = DelayMin;
		Delay->DelayMax = DelayMax;
	}
	else
	{
		USoundNode* const Body = Cue->FirstNode;
		USoundNodeDelay* const Delay = Cue->ConstructSoundNode<USoundNodeDelay>();
		Delay->DelayMin = DelayMin;
		Delay->DelayMax = DelayMax;
		if (Delay->ChildNodes.Num() == 0)
		{
			Delay->InsertChildNode(0);
		}
		Delay->ChildNodes[0] = Body;
		USoundNodeLooping* const NewLooping = Cue->ConstructSoundNode<USoundNodeLooping>();
		NewLooping->bLoopIndefinitely = true;
		if (NewLooping->ChildNodes.Num() == 0)
		{
			NewLooping->InsertChildNode(0);
		}
		NewLooping->ChildNodes[0] = Delay;
		Cue->FirstNode = NewLooping;
	}
	Cue->LinkGraphNodesFromSoundNodes();
	Cue->PostEditChange();
	Cue->MarkPackageDirty();
	return true;
}

FString UknightMonsterRecipeLibrary::DescribeSoundCue(const USoundCue* Cue)
{
	FString Out;
	if (Cue)
	{
		DescribeSoundNode(Cue->FirstNode, Out);
	}
	return Out;
}

bool UknightMonsterRecipeLibrary::SetMontagePlayRateWindow(UAnimMontage* Montage, float Start, float End, float PlayRate)
{
	if (!Montage || Start < 0.f || End <= Start || End > Montage->GetPlayLength() || PlayRate <= 0.f)
	{
		UE_LOG(LogTemp, Error, TEXT("SetMontagePlayRateWindow %s: 구간 %.3f~%.3f이나 속도 %.2f가 잘못됐습니다."), *GetNameSafe(Montage), Start, End, PlayRate);
		return false;
	}
	Montage->Modify();
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		UknightAnimNotifyState_PlayRate* const Existing = Cast<UknightAnimNotifyState_PlayRate>(Event.NotifyStateClass);
		if (Existing && FMath::IsNearlyEqual(Event.GetTime(), Start, 0.001f) && FMath::IsNearlyEqual(Event.GetEndTriggerTime(), End, 0.001f))
		{
			Existing->Modify();
			if (float* const Rate = knightRecipe::ValuePtr<float>(Existing->GetClass(), Existing, TEXT("PlayRate"), nullptr))
			{
				*Rate = PlayRate;
			}
			Montage->PostEditChange();
			Montage->MarkPackageDirty();
			return true;
		}
	}
	UknightAnimNotifyState_PlayRate* const NotifyState = NewObject<UknightAnimNotifyState_PlayRate>(Montage, NAME_None, RF_Transactional);
	if (float* const Rate = knightRecipe::ValuePtr<float>(NotifyState->GetClass(), NotifyState, TEXT("PlayRate"), nullptr))
	{
		*Rate = PlayRate;
	}
	knightRecipe::AddNotifyState(Montage, NotifyState, Start, End, knightRecipe::FindOrAddNotifyTrack(Montage, TEXT("PlayRate")));
	Montage->SortNotifies();
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
}

int32 UknightMonsterRecipeLibrary::SmoothAnimationTracks(UAnimSequence* Animation, const float Start, const float End, const int32 WindowFrames, const int32 BlendFrames)
{
	if (!Animation || End <= Start || WindowFrames < 1)
	{
		UE_LOG(LogTemp, Error, TEXT("SmoothAnimationTracks %s: 구간 %.3f~%.3f이나 창 %d가 잘못됐습니다."), *GetNameSafe(Animation), Start, End, WindowFrames);
		return 0;
	}
	const IAnimationDataModel* const Model = Animation->GetDataModel();
	if (!Model)
	{
		return 0;
	}
	const int32 NumKeys = Model->GetNumberOfKeys();
	const FFrameRate Rate = Model->GetFrameRate();
	const int32 First = FMath::Clamp(Rate.AsFrameTime(Start).RoundToFrame().Value, 0, NumKeys - 1);
	const int32 Last = FMath::Clamp(Rate.AsFrameTime(End).RoundToFrame().Value, 0, NumKeys - 1);
	if (Last <= First)
	{
		return 0;
	}
	TArray<FName> TrackNames;
	Model->GetBoneTrackNames(TrackNames);
	IAnimationDataController& Controller = Animation->GetController();
	IAnimationDataController::FScopedBracket Bracket(Controller, NSLOCTEXT("knightRecipe", "SmoothAnimationTracks", "Smooth animation tracks"));
	int32 Changed = 0;
	for (const FName& TrackName : TrackNames)
	{
		TArray<FTransform> Keys;
		Model->GetBoneTrackTransforms(TrackName, Keys);
		if (Keys.Num() != NumKeys)
		{
			continue;
		}
		TArray<FVector> Positions; TArray<FQuat> Rotations; TArray<FVector> Scales;
		Positions.Reserve(NumKeys); Rotations.Reserve(NumKeys); Scales.Reserve(NumKeys);
		for (const FTransform& Key : Keys)
		{
			Positions.Add(Key.GetLocation()); Rotations.Add(Key.GetRotation()); Scales.Add(Key.GetScale3D());
		}
		const TArray<FVector> OriginalPositions = Positions;
		const TArray<FQuat> OriginalRotations = Rotations;
		const TArray<FVector> OriginalScales = Scales;
		for (int32 Frame = First; Frame <= Last; ++Frame)
		{
			FVector Position = FVector::ZeroVector, Scale = FVector::ZeroVector;
			FVector4 RotationSum(0.f, 0.f, 0.f, 0.f);
			const FQuat Center = OriginalRotations[Frame];
			int32 Count = 0;
			for (int32 Offset = -WindowFrames; Offset <= WindowFrames; ++Offset)
			{
				const int32 Index = FMath::Clamp(Frame + Offset, 0, NumKeys - 1);
				Position += OriginalPositions[Index];
				Scale += OriginalScales[Index];
				// 같은 회전이 q와 -q 두 가지로 있을 수 있어 가운데 프레임 쪽으로 부호를 맞춘 뒤 더한다.
				FQuat Q = OriginalRotations[Index];
				if ((Q | Center) < 0.f)
				{
					Q = -Q;
				}
				RotationSum += FVector4(Q.X, Q.Y, Q.Z, Q.W);
				++Count;
			}
			FQuat Smoothed(RotationSum.X, RotationSum.Y, RotationSum.Z, RotationSum.W);
			Smoothed.Normalize();
			const float Blend = BlendFrames > 0
				? FMath::Clamp(static_cast<float>(FMath::Min(Frame - First, Last - Frame)) / BlendFrames, 0.f, 1.f) : 1.f;
			Positions[Frame] = FMath::Lerp(OriginalPositions[Frame], Position / Count, Blend);
			Scales[Frame] = FMath::Lerp(OriginalScales[Frame], Scale / Count, Blend);
			Rotations[Frame] = FQuat::Slerp(Center, Smoothed, Blend).GetNormalized();
		}
		if (Controller.SetBoneTrackKeys(TrackName, Positions, Rotations, Scales))
		{
			++Changed;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SmoothAnimationTracks %s: %d tracks, frames %d-%d, window +-%d."), *GetNameSafe(Animation), Changed, First, Last, WindowFrames);
	return Changed;
}

bool UknightMonsterRecipeLibrary::MoveMontageNotifyState(UAnimMontage* Montage, TSubclassOf<UAnimNotifyState> OnlyClass, float OldStart, float NewStart, float NewEnd)
{
	if (!Montage || NewStart < 0.f || NewEnd <= NewStart || NewEnd > Montage->GetPlayLength())
	{
		UE_LOG(LogTemp, Error, TEXT("MoveMontageNotifyState %s: 구간 %.3f~%.3f가 잘못됐습니다."), *GetNameSafe(Montage), NewStart, NewEnd);
		return false;
	}
	for (FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (!Event.NotifyStateClass || (OnlyClass && !Event.NotifyStateClass->IsA(OnlyClass))
			|| !FMath::IsNearlyEqual(Event.GetTime(), OldStart, 0.01f))
		{
			continue;
		}
		Montage->Modify();
		Event.Link(Montage, NewStart);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(NewStart));
		Event.SetDuration(NewEnd - NewStart);
		Event.EndLink.Link(Montage, NewEnd);
		Event.EndTriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(NewEnd));
		Montage->SortNotifies();
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		Montage->MarkPackageDirty();
		return true;
	}
	UE_LOG(LogTemp, Error, TEXT("MoveMontageNotifyState %s: %.3f초에 시작하는 노티파이 상태가 없습니다."), *GetNameSafe(Montage), OldStart);
	return false;
}

int32 UknightMonsterRecipeLibrary::CopyMontageNotifies(const UAnimMontage* Source, float SourceStart, float SourceEnd, UAnimMontage* Target,
	float TargetStart, TSubclassOf<UObject> OnlyClass)
{
	if (!Source || !Target || Source == Target || SourceEnd < SourceStart || TargetStart < 0.f)
	{
		UE_LOG(LogTemp, Error, TEXT("CopyMontageNotifies %s -> %s: 몽타주가 없거나 구간 %.3f~%.3f가 잘못됐습니다."),
			*GetNameSafe(Source), *GetNameSafe(Target), SourceStart, SourceEnd);
		return 0;
	}
	const float TargetLength = Target->GetPlayLength();
	Target->Modify();
	int32 Copied = 0;
	for (const FAnimNotifyEvent& Event : Source->Notifies)
	{
		UObject* const Object = Event.Notify ? static_cast<UObject*>(Event.Notify) : static_cast<UObject*>(Event.NotifyStateClass);
		const float Time = Event.GetTime();
		if (!Object || Time < SourceStart || Time > SourceEnd || (OnlyClass && !Object->IsA(OnlyClass)))
		{
			continue;
		}
		const float Start = TargetStart + (Time - SourceStart);
		if (Start > TargetLength)
		{
			continue;
		}
		// 노티파이 객체는 몽타주 안에 사는 인스턴스라 Target을 Outer로 복제해야 Source와 값을 공유하지 않는다.
		UObject* const Copy = DuplicateObject(Object, Target);
		const FName TrackName = Source->AnimNotifyTracks.IsValidIndex(Event.TrackIndex) ? Source->AnimNotifyTracks[Event.TrackIndex].TrackName : FName(TEXT("Copied"));
		const int32 TrackIndex = knightRecipe::FindOrAddNotifyTrack(Target, TrackName);
		if (UAnimNotifyState* const State = Cast<UAnimNotifyState>(Copy))
		{
			knightRecipe::AddNotifyState(Target, State, Start, FMath::Min(Start + Event.GetDuration(), TargetLength), TrackIndex);
			Target->Notifies.Last().NotifyName = Event.NotifyName;
		}
		else
		{
			FAnimNotifyEvent& NewEvent = Target->Notifies.AddDefaulted_GetRef();
			NewEvent.NotifyName = Event.NotifyName;
			NewEvent.Notify = CastChecked<UAnimNotify>(Copy);
			NewEvent.Link(Target, Start);
			NewEvent.TriggerTimeOffset = GetTriggerTimeOffsetForType(Target->CalculateOffsetForNotify(Start));
			NewEvent.TrackIndex = TrackIndex;
			NewEvent.Guid = FGuid::NewGuid();
		}
		++Copied;
	}
	Target->SortNotifies();
	Target->RefreshCacheData();
	Target->PostEditChange();
	Target->MarkPackageDirty();
	return Copied;
}

int32 UknightMonsterRecipeLibrary::ClearMontageNotifies(UAnimMontage* Montage)
{
	if (!Montage)
	{
		return 0;
	}
	Montage->Modify();
	const int32 Removed = Montage->Notifies.Num();
	Montage->Notifies.Reset();
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return Removed;
}

float UknightMonsterRecipeLibrary::TrimMontageStart(UAnimMontage* Montage, float CutTime)
{
	if (!Montage || Montage->SlotAnimTracks.IsEmpty() || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1)
	{
		UE_LOG(LogTemp, Error, TEXT("TrimMontageStart %s: 구간이 하나인 몽타주만 자를 수 있습니다."), *GetNameSafe(Montage));
		return 0.f;
	}
	const FAnimSegment& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
	if (CutTime <= 0.f || CutTime >= Segment.GetLength() || !FMath::IsNearlyEqual(Segment.AnimPlayRate, 1.f))
	{
		UE_LOG(LogTemp, Error, TEXT("TrimMontageStart %s: 자를 길이 %.3f가 잘못됐거나 구간 재생 속도가 1이 아닙니다."), *GetNameSafe(Montage), CutTime);
		return 0.f;
	}
	// 노티파이의 원래 시각을 먼저 읽어 둔다. 구간을 자르면 몽타주 길이가 줄어 Link 계산이 달라진다.
	struct FNotifyTimes { float Start; float End; };
	TArray<FNotifyTimes> Times;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		Times.Add({ Event.GetTime(), Event.GetTime() + Event.GetDuration() });
	}
	if (!SetMontageSegmentRange(Montage, 0, Segment.AnimStartTime + CutTime, Segment.AnimEndTime))
	{
		return 0.f;
	}
	Montage->Modify();
	for (int32 Index = Montage->Notifies.Num() - 1; Index >= 0; --Index)
	{
		FAnimNotifyEvent& Event = Montage->Notifies[Index];
		const bool bState = Event.NotifyStateClass != nullptr;
		const float Start = Times[Index].Start - CutTime;
		const float End = Times[Index].End - CutTime;
		// 잘린 구간 안의 노티파이는 지운다. 상태는 잘린 지점 뒤로 남는 부분이 있으면 0초부터 남긴다.
		if ((!bState && Start < 0.f) || (bState && End <= 0.f))
		{
			Montage->Notifies.RemoveAt(Index);
			continue;
		}
		const float NewStart = FMath::Max(Start, 0.f);
		Event.Link(Montage, NewStart);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(NewStart));
		if (bState)
		{
			const float NewEnd = FMath::Min(End, Montage->GetPlayLength());
			Event.SetDuration(NewEnd - NewStart);
			Event.EndLink.Link(Montage, NewEnd);
			Event.EndTriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(NewEnd));
		}
	}
	Montage->SortNotifies();
	Montage->RefreshCacheData();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return CutTime;
}

FString UknightMonsterRecipeLibrary::GetPropertyText(const UObject* Object, FName PropertyName)
{
	const FProperty* const Property = Object ? Object->GetClass()->FindPropertyByName(PropertyName) : nullptr;
	FString Text;
	if (Property)
	{
		Property->ExportTextItem_InContainer(Text, Object, nullptr, nullptr, PPF_None);
	}
	return Text;
}

bool UknightMonsterRecipeLibrary::SetPropertyText(UObject* Object, FName PropertyName, const FString& Text)
{
	const FProperty* const Property = Object ? Object->GetClass()->FindPropertyByName(PropertyName) : nullptr;
	if (!Property)
	{
		UE_LOG(LogTemp, Error, TEXT("SetPropertyText %s: 속성 %s가 없습니다."), *GetNameSafe(Object), *PropertyName.ToString());
		return false;
	}
	Object->Modify();
	if (!Property->ImportText_InContainer(*Text, Object, Object, PPF_None))
	{
		UE_LOG(LogTemp, Error, TEXT("SetPropertyText %s: %s에 '%s'를 넣지 못했습니다."), *GetNameSafe(Object), *PropertyName.ToString(), *Text);
		return false;
	}
	FPropertyChangedEvent Changed(const_cast<FProperty*>(Property));
	Object->PostEditChangeProperty(Changed);
	Object->MarkPackageDirty();
	return true;
}

UPhysicsAsset* UknightMonsterRecipeLibrary::CreateMonsterPhysicsAsset(USkeletalMesh* Mesh, const FString& PackagePath,
	const TArray<FName>& CapsuleBones, const TArray<FName>& BoxBones)
{
	if (!Mesh || (CapsuleBones.IsEmpty() && BoxBones.IsEmpty()))
	{
		UE_LOG(LogTemp, Error, TEXT("CreateMonsterPhysicsAsset %s: 메시와 뼈 목록이 필요합니다."), *PackagePath);
		return nullptr;
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	TArray<TPair<int32, EPhysAssetFitGeomType>> Bodies;
	for (const TPair<const TArray<FName>*, EPhysAssetFitGeomType> List : { TPair<const TArray<FName>*, EPhysAssetFitGeomType>(&CapsuleBones, EFG_Sphyl),
		TPair<const TArray<FName>*, EPhysAssetFitGeomType>(&BoxBones, EFG_Box) })
	{
		for (const FName Bone : *List.Key)
		{
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(Bone);
			if (BoneIndex == INDEX_NONE)
			{
				UE_LOG(LogTemp, Error, TEXT("CreateMonsterPhysicsAsset %s: 뼈 %s가 메시에 없습니다."), *PackagePath, *Bone.ToString());
				return nullptr;
			}
			Bodies.Emplace(BoneIndex, List.Value);
		}
	}

	bool bCreated = false;
	UPhysicsAsset* const PhysicsAsset = knightRecipe::FindOrCreateAsset<UPhysicsAsset>(PackagePath, bCreated);
	PhysicsAsset->Modify();
	PhysicsAsset->SkeletalBodySetups.Reset();
	PhysicsAsset->ConstraintSetup.Reset();
	PhysicsAsset->CollisionDisableTable.Reset();
	PhysicsAsset->UpdateBodySetupIndexMap();

	// 목록에 없는 자식 뼈의 정점은 가장 가까운 목록 조상 바디에 들어간다(BoneIndicesInCreation).
	TArray<int32> BoneIndicesInCreation;
	for (const TPair<int32, EPhysAssetFitGeomType>& Body : Bodies)
	{
		BoneIndicesInCreation.Add(Body.Key);
	}
	TArray<FBoneVertInfo> Infos;
	FMeshUtilitiesEngine::CalcBoneVertInfos(Mesh, Infos, true, 0);

	for (const TPair<int32, EPhysAssetFitGeomType>& Body : Bodies)
	{
		FPhysAssetCreateParams Params;
		Params.GeomType = Body.Value;
		Params.bCreateConstraints = false;
		const FName BoneName = RefSkeleton.GetBoneName(Body.Key);
		const int32 BodyIndex = FPhysicsAssetUtils::CreateNewBody(PhysicsAsset, BoneName, Params);
		USkeletalBodySetup* const BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
		if (!FPhysicsAssetUtils::CreateCollisionFromBone(BodySetup, Mesh, Body.Key, Params, Infos[Body.Key], PhysicsAsset, BoneIndicesInCreation))
		{
			UE_LOG(LogTemp, Warning, TEXT("CreateMonsterPhysicsAsset %s: 뼈 %s에 붙은 정점이 없어 바디를 만들지 못했습니다."), *PackagePath, *BoneName.ToString());
		}
		// 피격 판정만 받는다. 시뮬레이션하지 않고 애니메이션을 따라간다.
		BodySetup->PhysicsType = PhysType_Kinematic;
	}
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->SetPreviewMesh(Mesh);
	PhysicsAsset->PostEditChange();
	PhysicsAsset->MarkPackageDirty();

	if (Mesh->GetPhysicsAsset() != PhysicsAsset)
	{
		Mesh->Modify();
		Mesh->SetPhysicsAsset(PhysicsAsset);
		Mesh->MarkPackageDirty();
	}
	return PhysicsAsset;
}

namespace knightPhysFit
{
	/** 기준 자세 컴포넌트 공간의 바디 모양 하나. */
	struct FShape
	{
		int32 Body = INDEX_NONE;
		FTransform Transform;
		int32 Type = 0; // 0 sphere, 1 sphyl, 2 box
		double Radius = 0.0;
		double HalfLength = 0.0;
		FVector HalfExtent = FVector::ZeroVector;

		/** 음수면 안쪽. */
		double Distance(const FVector& Point) const
		{
			const FVector Local = Transform.InverseTransformPositionNoScale(Point);
			if (Type == 0)
			{
				return Local.Size() - Radius;
			}
			if (Type == 1)
			{
				const FVector Axis(0.0, 0.0, FMath::Clamp(Local.Z, -HalfLength, HalfLength));
				return (Local - Axis).Size() - Radius;
			}
			const FVector Q = Local.GetAbs() - HalfExtent;
			return FVector(FMath::Max(Q.X, 0.0), FMath::Max(Q.Y, 0.0), FMath::Max(Q.Z, 0.0)).Size() + FMath::Min(Q.GetMax(), 0.0);
		}

		void Samples(TArray<FVector>& Out) const
		{
			auto Add = [&](const FVector& Local) { Out.Add(Transform.TransformPositionNoScale(Local)); };
			constexpr int32 Around = 16;
			if (Type == 2)
			{
				constexpr int32 Grid = 5;
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					for (const double Sign : { -1.0, 1.0 })
					{
						for (int32 A = 0; A < Grid; ++A)
						{
							for (int32 B = 0; B < Grid; ++B)
							{
								FVector P;
								const int32 U = (Axis + 1) % 3;
								const int32 V = (Axis + 2) % 3;
								P[Axis] = Sign * HalfExtent[Axis];
								P[U] = (-1.0 + 2.0 * (A + 0.5) / Grid) * HalfExtent[U];
								P[V] = (-1.0 + 2.0 * (B + 0.5) / Grid) * HalfExtent[V];
								Add(P);
							}
						}
					}
				}
				return;
			}
			// 구·캡슐: 원기둥 고리 + 양쪽 반구 위도.
			const int32 Rings = Type == 1 ? 7 : 0;
			for (int32 R = 0; R < Rings; ++R)
			{
				const double Z = -HalfLength + 2.0 * HalfLength * R / (Rings - 1);
				for (int32 I = 0; I < Around; ++I)
				{
					const double Angle = 2.0 * UE_DOUBLE_PI * I / Around;
					Add(FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z));
				}
			}
			for (const double Sign : { -1.0, 1.0 })
			{
				for (int32 Lat = 1; Lat <= 3; ++Lat)
				{
					const double Phi = 0.5 * UE_DOUBLE_PI * Lat / 4.0;
					for (int32 I = 0; I < Around; ++I)
					{
						const double Angle = 2.0 * UE_DOUBLE_PI * I / Around;
						Add(FVector(Radius * FMath::Cos(Phi) * FMath::Cos(Angle), Radius * FMath::Cos(Phi) * FMath::Sin(Angle),
							Sign * (HalfLength + Radius * FMath::Sin(Phi))));
					}
				}
				Add(FVector(0.0, 0.0, Sign * (HalfLength + Radius)));
			}
		}
	};

	struct FBodyStat
	{
		int32 Vertices = 0;
		int32 GapVertices = 0;
		double MaxGap = 0.0;
		TArray<double> Gaps;
		int32 Samples = 0;
		int32 OutSamples = 0;
		double MaxOut = 0.0;
		TArray<double> Outs;
	};

	double Percentile(TArray<double>& Values, double P)
	{
		if (Values.IsEmpty())
		{
			return 0.0;
		}
		Values.Sort();
		return Values[FMath::Clamp(FMath::FloorToInt32(P * (Values.Num() - 1)), 0, Values.Num() - 1)];
	}
}

FString UknightMonsterRecipeLibrary::ExportHiddenBoneStumpVertices(USkeletalMesh* Mesh, FName HiddenBone, const FString& CsvPath)
{
	if (!Mesh || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.IsEmpty())
	{
		return TEXT("no mesh");
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindBoneIndex(HiddenBone);
	const int32 ParentIndex = BoneIndex != INDEX_NONE ? RefSkeleton.GetParentIndex(BoneIndex) : INDEX_NONE;
	if (ParentIndex == INDEX_NONE)
	{
		return TEXT("no bone or parent");
	}
	TArray<bool> Hidden;
	Hidden.SetNumZeroed(RefSkeleton.GetNum());
	for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
	{
		Hidden[Index] = Index == BoneIndex || (RefSkeleton.GetParentIndex(Index) != INDEX_NONE && Hidden[RefSkeleton.GetParentIndex(Index)]);
	}
	const FTransform ParentRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, ParentIndex);
	const FTransform BoneRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex);
	const FVector Outward = (BoneRef.GetLocation() - ParentRef.GetLocation()).GetSafeNormal();
	const FTransform Frame(FRotationMatrix::MakeFromXZ(Outward, FVector::UpVector).ToQuat(), BoneRef.GetLocation());

	FString Csv = TEXT("x,y,z,w\n");
	int32 Count = 0;
	for (const FSkelMeshSection& Section : Mesh->GetImportedModel()->LODModels[0].Sections)
	{
		for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
		{
			double Total = 0.0;
			double HiddenWeight = 0.0;
			for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				const double Weight = Vertex.InfluenceWeights[Influence];
				const int32 Bone = Section.BoneMap.IsValidIndex(Vertex.InfluenceBones[Influence]) ? Section.BoneMap[Vertex.InfluenceBones[Influence]] : INDEX_NONE;
				Total += Weight;
				if (Bone != INDEX_NONE && Hidden[Bone])
				{
					HiddenWeight += Weight;
				}
			}
			const FVector Local = Frame.InverseTransformPosition(FVector(Vertex.Position));
			Csv += FString::Printf(TEXT("%.3f,%.3f,%.3f,%.4f\n"), Local.X, Local.Y, Local.Z, Total > 0.0 ? HiddenWeight / Total : 0.0);
			++Count;
		}
	}
	FFileHelper::SaveStringToFile(Csv, *CsvPath);
	return FString::Printf(TEXT("%d vertices, joint %s, outward %s"), Count, *BoneRef.GetLocation().ToString(), *Outward.ToString());
}

FString UknightMonsterRecipeLibrary::MeasurePhysicsAssetFit(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset, float MeshScale, float Tolerance, const FString& CsvPath)
{
	using namespace knightPhysFit;
	if (!Mesh || !PhysicsAsset || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.IsEmpty() || MeshScale <= 0.f)
	{
		return TEXT("MeasurePhysicsAssetFit: 메시·피직스 에셋·스케일이 필요합니다.");
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = RefSkeleton.GetNum();
	TArray<FTransform> ComponentPose;
	ComponentPose.SetNum(NumBones);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		const int32 Parent = RefSkeleton.GetParentIndex(Bone);
		ComponentPose[Bone] = Parent == INDEX_NONE ? RefSkeleton.GetRefBonePose()[Bone] : RefSkeleton.GetRefBonePose()[Bone] * ComponentPose[Parent];
	}

	// 바디가 있는 뼈 → 바디 번호, 모양 목록.
	TArray<int32> BodyOfBone;
	BodyOfBone.Init(INDEX_NONE, NumBones);
	TArray<FShape> Shapes;
	TArray<FName> BodyNames;
	for (int32 Body = 0; Body < PhysicsAsset->SkeletalBodySetups.Num(); ++Body)
	{
		const USkeletalBodySetup* const Setup = PhysicsAsset->SkeletalBodySetups[Body];
		const int32 Bone = Setup ? RefSkeleton.FindBoneIndex(Setup->BoneName) : INDEX_NONE;
		BodyNames.Add(Setup ? Setup->BoneName : NAME_None);
		if (Bone == INDEX_NONE)
		{
			continue;
		}
		BodyOfBone[Bone] = Body;
		FTransform BoneTransform = ComponentPose[Bone];
		BoneTransform.SetScale3D(FVector::OneVector);
		for (const FKSphereElem& Elem : Setup->AggGeom.SphereElems)
		{
			FShape& Shape = Shapes.AddDefaulted_GetRef();
			Shape.Body = Body;
			Shape.Type = 0;
			Shape.Radius = Elem.Radius;
			Shape.Transform = FTransform(Elem.Center) * BoneTransform;
		}
		for (const FKSphylElem& Elem : Setup->AggGeom.SphylElems)
		{
			FShape& Shape = Shapes.AddDefaulted_GetRef();
			Shape.Body = Body;
			Shape.Type = 1;
			Shape.Radius = Elem.Radius;
			Shape.HalfLength = Elem.Length * 0.5;
			Shape.Transform = FTransform(Elem.Rotation, Elem.Center) * BoneTransform;
		}
		for (const FKBoxElem& Elem : Setup->AggGeom.BoxElems)
		{
			FShape& Shape = Shapes.AddDefaulted_GetRef();
			Shape.Body = Body;
			Shape.Type = 2;
			Shape.HalfExtent = FVector(Elem.X, Elem.Y, Elem.Z) * 0.5;
			Shape.Transform = FTransform(Elem.Rotation, Elem.Center) * BoneTransform;
		}
	}
	auto OwnerBody = [&](int32 Bone)
	{
		while (Bone != INDEX_NONE && BodyOfBone[Bone] == INDEX_NONE)
		{
			Bone = RefSkeleton.GetParentIndex(Bone);
		}
		return Bone == INDEX_NONE ? INDEX_NONE : BodyOfBone[Bone];
	};

	// 정점(기준 자세 메시 공간)과 법선, 주 영향 뼈.
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<int32> DominantBones;
	for (const FSkelMeshSection& Section : Mesh->GetImportedModel()->LODModels[0].Sections)
	{
		for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
		{
			int32 Best = 0;
			for (int32 Influence = 1; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				if (Vertex.InfluenceWeights[Influence] > Vertex.InfluenceWeights[Best])
				{
					Best = Influence;
				}
			}
			Positions.Add(FVector(Vertex.Position));
			Normals.Add(FVector(FVector3f(Vertex.TangentZ.X, Vertex.TangentZ.Y, Vertex.TangentZ.Z)).GetSafeNormal());
			DominantBones.Add(Section.BoneMap.IsValidIndex(Vertex.InfluenceBones[Best]) ? Section.BoneMap[Vertex.InfluenceBones[Best]] : 0);
		}
	}

	const double Tol = Tolerance / MeshScale;
	TArray<FBodyStat> Stats;
	Stats.SetNum(BodyNames.Num());
	TMap<int32, int32> GapByBone; // 주 영향 뼈 → 빈틈 정점 수
	TMap<int32, int32> VertsByBone;
	int32 TotalGap = 0;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		double Best = TNumericLimits<double>::Max();
		for (const FShape& Shape : Shapes)
		{
			Best = FMath::Min(Best, Shape.Distance(Positions[Index]));
		}
		const int32 Owner = OwnerBody(DominantBones[Index]);
		++VertsByBone.FindOrAdd(DominantBones[Index]);
		if (Owner != INDEX_NONE)
		{
			FBodyStat& Stat = Stats[Owner];
			++Stat.Vertices;
			Stat.Gaps.Add(FMath::Max(Best, 0.0) * MeshScale);
			if (Best > Tol)
			{
				++Stat.GapVertices;
				Stat.MaxGap = FMath::Max(Stat.MaxGap, Best * MeshScale);
			}
		}
		if (Best > Tol)
		{
			++TotalGap;
			++GapByBone.FindOrAdd(DominantBones[Index]);
		}
	}

	// 돌출: 다른 모양 안에 묻힌 표본은 겉면이 아니라 뺀다.
	int32 TotalSamples = 0;
	int32 TotalOut = 0;
	TArray<FVector> Samples;
	for (int32 ShapeIndex = 0; ShapeIndex < Shapes.Num(); ++ShapeIndex)
	{
		const FShape& Shape = Shapes[ShapeIndex];
		Samples.Reset();
		Shape.Samples(Samples);
		FBodyStat& Stat = Stats[Shape.Body];
		for (const FVector& Sample : Samples)
		{
			bool bBuried = false;
			for (int32 Other = 0; Other < Shapes.Num() && !bBuried; ++Other)
			{
				bBuried = Other != ShapeIndex && Shapes[Other].Distance(Sample) < -0.5 * Tol;
			}
			if (bBuried)
			{
				continue;
			}
			int32 Nearest = INDEX_NONE;
			double NearestSq = TNumericLimits<double>::Max();
			for (int32 Index = 0; Index < Positions.Num(); ++Index)
			{
				const double DistSq = FVector::DistSquared(Sample, Positions[Index]);
				if (DistSq < NearestSq)
				{
					NearestSq = DistSq;
					Nearest = Index;
				}
			}
			if (Nearest == INDEX_NONE)
			{
				continue;
			}
			const double Out = FVector::DotProduct(Sample - Positions[Nearest], Normals[Nearest]);
			++Stat.Samples;
			++TotalSamples;
			Stat.Outs.Add(FMath::Max(Out, 0.0) * MeshScale);
			if (Out > Tol)
			{
				++Stat.OutSamples;
				++TotalOut;
				Stat.MaxOut = FMath::Max(Stat.MaxOut, Out * MeshScale);
			}
		}
	}

	FString Csv = TEXT("body,vertices,gap_pct,gap_p90_cm,gap_max_cm,samples,out_pct,out_p90_cm,out_max_cm\n");
	for (int32 Body = 0; Body < Stats.Num(); ++Body)
	{
		FBodyStat& Stat = Stats[Body];
		Csv += FString::Printf(TEXT("%s,%d,%.1f,%.1f,%.1f,%d,%.1f,%.1f,%.1f\n"), *BodyNames[Body].ToString(), Stat.Vertices,
			Stat.Vertices ? 100.0 * Stat.GapVertices / Stat.Vertices : 0.0, Percentile(Stat.Gaps, 0.9), Stat.MaxGap,
			Stat.Samples, Stat.Samples ? 100.0 * Stat.OutSamples / Stat.Samples : 0.0, Percentile(Stat.Outs, 0.9), Stat.MaxOut);
	}
	Csv += TEXT("\ngap_by_dominant_bone,vertices,gap_vertices\n");
	GapByBone.ValueSort(TGreater<int32>());
	for (const TPair<int32, int32>& Entry : GapByBone)
	{
		Csv += FString::Printf(TEXT("%s%s,%d,%d\n"), *RefSkeleton.GetBoneName(Entry.Key).ToString(),
			BodyOfBone[Entry.Key] == INDEX_NONE ? TEXT("") : TEXT(" (body)"), VertsByBone.FindRef(Entry.Key), Entry.Value);
	}
	Csv += TEXT("\nbone,parent,vertices,owner_body,extent_cm\n");
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		FBox Box(ForceInit);
		for (int32 Index = 0; Index < Positions.Num(); ++Index)
		{
			if (DominantBones[Index] == Bone)
			{
				Box += Positions[Index];
			}
		}
		const int32 Owner = OwnerBody(Bone);
		const int32 Parent = RefSkeleton.GetParentIndex(Bone);
		Csv += FString::Printf(TEXT("%s,%s,%d,%s,%.0f\n"), *RefSkeleton.GetBoneName(Bone).ToString(),
			Parent == INDEX_NONE ? TEXT("-") : *RefSkeleton.GetBoneName(Parent).ToString(), VertsByBone.FindRef(Bone),
			Owner == INDEX_NONE ? TEXT("-") : *BodyNames[Owner].ToString(), Box.IsValid ? Box.GetSize().GetMax() * MeshScale : 0.0);
	}
	if (!CsvPath.IsEmpty())
	{
		FFileHelper::SaveStringToFile(Csv, *CsvPath, FFileHelper::EEncodingOptions::ForceUTF8);
	}
	const FString Summary = FString::Printf(TEXT("%s: bodies %d, shapes %d, vertices %d, gap %.1f%% (>%.0f cm), surface out %.1f%% of %d samples"),
		*PhysicsAsset->GetName(), BodyNames.Num(), Shapes.Num(), Positions.Num(), Positions.Num() ? 100.0 * TotalGap / Positions.Num() : 0.0, Tolerance,
		TotalSamples ? 100.0 * TotalOut / TotalSamples : 0.0, TotalSamples);
	UE_LOG(LogTemp, Display, TEXT("%s"), *Summary);
	return Summary;
}

namespace knightPhysFit
{
	/** 대칭 3x3 행렬의 고유벡터(야코비 회전). Axes[0]이 분산이 가장 큰 축. */
	void PrincipalAxes(const TArray<FVector>& Points, const FVector& Mean, FVector OutAxes[3])
	{
		double A[3][3] = {};
		for (const FVector& Point : Points)
		{
			const FVector D = Point - Mean;
			for (int32 I = 0; I < 3; ++I)
			{
				for (int32 J = 0; J < 3; ++J)
				{
					A[I][J] += D[I] * D[J];
				}
			}
		}
		double V[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		for (int32 Sweep = 0; Sweep < 50; ++Sweep)
		{
			int32 P = 0, Q = 1;
			for (const TPair<int32, int32> Pair : { TPair<int32, int32>(0, 2), TPair<int32, int32>(1, 2) })
			{
				if (FMath::Abs(A[Pair.Key][Pair.Value]) > FMath::Abs(A[P][Q]))
				{
					P = Pair.Key;
					Q = Pair.Value;
				}
			}
			if (FMath::Abs(A[P][Q]) < 1e-9)
			{
				break;
			}
			const double Theta = 0.5 * FMath::Atan2(2.0 * A[P][Q], A[Q][Q] - A[P][P]);
			const double C = FMath::Cos(Theta), S = FMath::Sin(Theta);
			for (int32 K = 0; K < 3; ++K)
			{
				const double AKP = A[K][P], AKQ = A[K][Q];
				A[K][P] = C * AKP - S * AKQ;
				A[K][Q] = S * AKP + C * AKQ;
			}
			for (int32 K = 0; K < 3; ++K)
			{
				const double APK = A[P][K], AQK = A[Q][K];
				A[P][K] = C * APK - S * AQK;
				A[Q][K] = S * APK + C * AQK;
			}
			for (int32 K = 0; K < 3; ++K)
			{
				const double VKP = V[K][P], VKQ = V[K][Q];
				V[K][P] = C * VKP - S * VKQ;
				V[K][Q] = S * VKP + C * VKQ;
			}
		}
		int32 Order[3] = { 0, 1, 2 };
		Algo::Sort(Order, [&A](int32 L, int32 R) { return A[L][L] > A[R][R]; });
		for (int32 I = 0; I < 3; ++I)
		{
			OutAxes[I] = FVector(V[0][Order[I]], V[1][Order[I]], V[2][Order[I]]).GetSafeNormal();
		}
		OutAxes[2] = FVector::CrossProduct(OutAxes[0], OutAxes[1]).GetSafeNormal();
	}

	double PercentileOf(TArray<double> Values, double P)
	{
		return Percentile(Values, P);
	}

	struct FFit
	{
		TArray<FKSphylElem> Sphyls;
		TArray<FKBoxElem> Boxes;
		double Volume = 0.0;
		double Coverage = 0.0;
	};

	void FitOne(const TArray<FVector>& Points, bool bBox, double RadiusPercentile, double LengthTrim, double MinBoxThickness, FFit& Out)
	{
		FVector Mean = FVector::ZeroVector;
		for (const FVector& Point : Points)
		{
			Mean += Point;
		}
		Mean /= Points.Num();
		FVector Axes[3];
		PrincipalAxes(Points, Mean, Axes);
		TArray<double> Along[3];
		for (const FVector& Point : Points)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				Along[Axis].Add(FVector::DotProduct(Point - Mean, Axes[Axis]));
			}
		}
		if (bBox)
		{
			FVector Size, Offset;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const double Low = PercentileOf(Along[Axis], LengthTrim);
				const double High = PercentileOf(Along[Axis], 1.0 - LengthTrim);
				Size[Axis] = FMath::Max(High - Low, MinBoxThickness);
				Offset[Axis] = 0.5 * (Low + High);
			}
			FKBoxElem Box(Size.X, Size.Y, Size.Z);
			Box.Center = Mean + Axes[0] * Offset.X + Axes[1] * Offset.Y + Axes[2] * Offset.Z;
			Box.Rotation = FMatrix(Axes[0], Axes[1], Axes[2], FVector::ZeroVector).Rotator();
			Out.Boxes.Add(Box);
			Out.Volume += Size.X * Size.Y * Size.Z;
			return;
		}
		// 캡슐 축 = 가장 긴 축(엘리먼트 로컬 Z). 반경은 축에서 정점까지 거리의 백분위수라 튀어나온 가시·발톱 끝에 맞추지 않는다.
		const double Low = PercentileOf(Along[0], LengthTrim);
		const double High = PercentileOf(Along[0], 1.0 - LengthTrim);
		const FVector Center = Mean + Axes[0] * (0.5 * (Low + High));
		TArray<double> Radial;
		for (const FVector& Point : Points)
		{
			const FVector D = Point - Center;
			Radial.Add((D - Axes[0] * FVector::DotProduct(D, Axes[0])).Size());
		}
		const double Radius = FMath::Max(PercentileOf(Radial, RadiusPercentile), 1.0);
		const double Length = FMath::Max(High - Low - 2.0 * Radius, 0.0);
		FKSphylElem Sphyl(Radius, Length);
		Sphyl.Center = Center;
		Sphyl.Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Axes[0]).Rotator();
		Out.Sphyls.Add(Sphyl);
		Out.Volume += UE_DOUBLE_PI * Radius * Radius * Length + 4.0 / 3.0 * UE_DOUBLE_PI * Radius * Radius * Radius;
	}

	/** Points를 주축 방향으로 같은 길이 Segments 토막으로 나눠 토막마다 모양 하나. 토막 정점이 너무 적으면 false. */
	bool FitSegments(const TArray<FVector>& Points, bool bBox, int32 Segments, double RadiusPercentile, double LengthTrim, double MinBoxThickness, FFit& Out)
	{
		FVector Mean = FVector::ZeroVector;
		for (const FVector& Point : Points)
		{
			Mean += Point;
		}
		Mean /= Points.Num();
		FVector Axes[3];
		PrincipalAxes(Points, Mean, Axes);
		TArray<double> Along;
		for (const FVector& Point : Points)
		{
			Along.Add(FVector::DotProduct(Point - Mean, Axes[0]));
		}
		const double Low = PercentileOf(Along, LengthTrim);
		const double High = PercentileOf(Along, 1.0 - LengthTrim);
		TArray<TArray<FVector>> Parts;
		Parts.SetNum(Segments);
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const int32 Part = FMath::Clamp(FMath::FloorToInt32((Along[Index] - Low) / FMath::Max(High - Low, 1e-3) * Segments), 0, Segments - 1);
			Parts[Part].Add(Points[Index]);
		}
		for (const TArray<FVector>& Part : Parts)
		{
			if (Part.Num() < 30)
			{
				return false;
			}
		}
		for (const TArray<FVector>& Part : Parts)
		{
			FitOne(Part, bBox, RadiusPercentile, LengthTrim, MinBoxThickness, Out);
		}
		// 감싸는 정점 비율(몸 크기의 2% 여유).
		TArray<FShape> Shapes;
		for (const FKSphylElem& Elem : Out.Sphyls)
		{
			FShape& Shape = Shapes.AddDefaulted_GetRef();
			Shape.Type = 1;
			Shape.Radius = Elem.Radius;
			Shape.HalfLength = Elem.Length * 0.5;
			Shape.Transform = FTransform(Elem.Rotation, Elem.Center);
		}
		for (const FKBoxElem& Elem : Out.Boxes)
		{
			FShape& Shape = Shapes.AddDefaulted_GetRef();
			Shape.Type = 2;
			Shape.HalfExtent = FVector(Elem.X, Elem.Y, Elem.Z) * 0.5;
			Shape.Transform = FTransform(Elem.Rotation, Elem.Center);
		}
		const double Slack = 0.02 * (High - Low);
		int32 Inside = 0;
		for (const FVector& Point : Points)
		{
			for (const FShape& Shape : Shapes)
			{
				if (Shape.Distance(Point) <= Slack)
				{
					++Inside;
					break;
				}
			}
		}
		Out.Coverage = double(Inside) / Points.Num();
		return true;
	}
}

FString UknightMonsterRecipeLibrary::RefitMonsterPhysicsAsset(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset, const TArray<FName>& AddCapsuleBones,
	const TArray<FName>& AddBoxBones, float RadiusPercentile, float LengthTrim, float MinBoxThickness, int32 MaxSegments)
{
	using namespace knightPhysFit;
	if (!Mesh || !PhysicsAsset || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.IsEmpty())
	{
		return TEXT("RefitMonsterPhysicsAsset: 메시와 피직스 에셋이 필요합니다.");
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = RefSkeleton.GetNum();
	PhysicsAsset->Modify();

	// 새 바디: 모양은 아래에서 다시 잡는다.
	TSet<FName> BoxBones(AddBoxBones);
	int32 Added = 0;
	for (const TArray<FName>* List : { &AddCapsuleBones, &AddBoxBones })
	{
		for (const FName Bone : *List)
		{
			if (RefSkeleton.FindBoneIndex(Bone) == INDEX_NONE)
			{
				return FString::Printf(TEXT("RefitMonsterPhysicsAsset: 뼈 %s가 메시에 없습니다."), *Bone.ToString());
			}
			if (PhysicsAsset->FindBodyIndex(Bone) != INDEX_NONE)
			{
				continue;
			}
			FPhysAssetCreateParams Params;
			Params.GeomType = List == &AddBoxBones ? EFG_Box : EFG_Sphyl;
			Params.bCreateConstraints = false;
			const int32 BodyIndex = FPhysicsAssetUtils::CreateNewBody(PhysicsAsset, Bone, Params);
			PhysicsAsset->SkeletalBodySetups[BodyIndex]->PhysicsType = PhysType_Kinematic;
			++Added;
		}
	}
	PhysicsAsset->UpdateBodySetupIndexMap();

	TArray<FTransform> ComponentPose;
	ComponentPose.SetNum(NumBones);
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		const int32 Parent = RefSkeleton.GetParentIndex(Bone);
		ComponentPose[Bone] = Parent == INDEX_NONE ? RefSkeleton.GetRefBonePose()[Bone] : RefSkeleton.GetRefBonePose()[Bone] * ComponentPose[Parent];
		ComponentPose[Bone].SetScale3D(FVector::OneVector);
	}
	TArray<int32> BodyOfBone;
	BodyOfBone.Init(INDEX_NONE, NumBones);
	for (int32 Body = 0; Body < PhysicsAsset->SkeletalBodySetups.Num(); ++Body)
	{
		const int32 Bone = RefSkeleton.FindBoneIndex(PhysicsAsset->SkeletalBodySetups[Body]->BoneName);
		if (Bone != INDEX_NONE)
		{
			BodyOfBone[Bone] = Body;
		}
	}

	// 바디마다 맡는 정점(주 영향 뼈의 가장 가까운 바디 조상)을 그 뼈 공간으로.
	TArray<TArray<FVector>> BodyPoints;
	BodyPoints.SetNum(PhysicsAsset->SkeletalBodySetups.Num());
	for (const FSkelMeshSection& Section : Mesh->GetImportedModel()->LODModels[0].Sections)
	{
		for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
		{
			int32 Best = 0;
			for (int32 Influence = 1; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				if (Vertex.InfluenceWeights[Influence] > Vertex.InfluenceWeights[Best])
				{
					Best = Influence;
				}
			}
			int32 Bone = Section.BoneMap.IsValidIndex(Vertex.InfluenceBones[Best]) ? Section.BoneMap[Vertex.InfluenceBones[Best]] : 0;
			while (Bone != INDEX_NONE && BodyOfBone[Bone] == INDEX_NONE)
			{
				Bone = RefSkeleton.GetParentIndex(Bone);
			}
			if (Bone != INDEX_NONE)
			{
				BodyPoints[BodyOfBone[Bone]].Add(ComponentPose[Bone].InverseTransformPosition(FVector(Vertex.Position)));
			}
		}
	}

	FString Report = FString::Printf(TEXT("%s: added %d bodies, refit"), *PhysicsAsset->GetName(), Added);
	int32 Skipped = 0;
	int32 TotalElements = 0;
	for (int32 Body = 0; Body < PhysicsAsset->SkeletalBodySetups.Num(); ++Body)
	{
		USkeletalBodySetup* const Setup = PhysicsAsset->SkeletalBodySetups[Body];
		const TArray<FVector>& Points = BodyPoints[Body];
		if (Points.Num() < 8)
		{
			++Skipped;
			UE_LOG(LogTemp, Warning, TEXT("RefitMonsterPhysicsAsset %s: %s에 정점이 %d개뿐이라 모양을 그대로 둡니다."), *PhysicsAsset->GetName(), *Setup->BoneName.ToString(), Points.Num());
			continue;
		}
		const bool bBox = BoxBones.Contains(Setup->BoneName) || (Setup->AggGeom.BoxElems.Num() > 0 && Setup->AggGeom.SphylElems.IsEmpty());
		// 주축을 따라 1~MaxSegments 토막으로 나눠 맞춰 보고, 토막을 늘려 부피가 15% 넘게 줄고 감싸는 정점 비율이 2% 넘게 떨어지지 않을 때만 늘린다.
		// 넓적한 발, 뿔 달린 머리, 삼각형 날개 막처럼 모양 하나로는 허공까지 덮는 곳이 나뉜다.
		FFit Best;
		FitSegments(Points, bBox, 1, RadiusPercentile, LengthTrim, MinBoxThickness, Best);
		for (int32 Segments = 2; Segments <= MaxSegments; ++Segments)
		{
			FFit Candidate;
			if (!FitSegments(Points, bBox, Segments, RadiusPercentile, LengthTrim, MinBoxThickness, Candidate))
			{
				break;
			}
			if (Candidate.Volume < Best.Volume * 0.85 && Candidate.Coverage >= Best.Coverage - 0.02)
			{
				Best = MoveTemp(Candidate);
			}
		}
		Setup->Modify();
		Setup->AggGeom.EmptyElements();
		Setup->AggGeom.SphylElems = Best.Sphyls;
		Setup->AggGeom.BoxElems = Best.Boxes;
		TotalElements += Best.Sphyls.Num() + Best.Boxes.Num();
		Setup->InvalidatePhysicsData();
		Setup->CreatePhysicsMeshes();
	}
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->PostEditChange();
	PhysicsAsset->MarkPackageDirty();
	Report += FString::Printf(TEXT(" %d bodies into %d shapes (%d kept: too few vertices)"), PhysicsAsset->SkeletalBodySetups.Num() - Skipped, TotalElements, Skipped);
	UE_LOG(LogTemp, Display, TEXT("%s"), *Report);
	return Report;
}

FString UknightMonsterRecipeLibrary::SetupWingClearance(UAnimBlueprint* AnimBlueprint, const TArray<FString>& Wings, float Clearance)
{
	if (!AnimBlueprint)
	{
		return TEXT("애님 Blueprint가 없습니다.");
	}
	UEdGraphNode* LegGraphNode = nullptr;
	UEdGraphNode* WingGraphNode = nullptr;
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Graph : Graphs)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (Node && Node->GetClass()->GetFName() == TEXT("AnimGraphNode_knightLegPlacement") && !LegGraphNode)
			{
				LegGraphNode = Node;
			}
			else if (Node && Node->GetClass()->GetFName() == knightRecipe::WingClearanceNodeClass && !WingGraphNode)
			{
				WingGraphNode = Node;
			}
		}
	}
	FString Report;
	if (!WingGraphNode)
	{
		WingGraphNode = knightRecipe::InsertWingClearanceNode(LegGraphNode);
		if (!WingGraphNode)
		{
			return FString::Printf(TEXT("%s에 Knight Wing Clearance 노드를 넣지 못했습니다(Knight Leg Placement 노드 뒤에 넣습니다)."), *AnimBlueprint->GetName());
		}
		Report += TEXT("노드를 넣었습니다. ");
	}
	FAnimNode_knightWingClearance* const WingNode = knightRecipe::ValuePtr<FAnimNode_knightWingClearance>(WingGraphNode->GetClass(), WingGraphNode, TEXT("Node"), nullptr);
	if (!WingNode)
	{
		return TEXT("Knight Wing Clearance 노드 값을 찾지 못했습니다.");
	}
	AnimBlueprint->Modify();
	WingGraphNode->Modify();
	WingNode->Wings.Reset();
	for (const FString& Spec : Wings)
	{
		FString Root;
		FString Tips;
		if (!Spec.Split(TEXT(":"), &Root, &Tips))
		{
			Report += FString::Printf(TEXT("형식이 틀린 날개 \"%s\"를 건너뜁니다. "), *Spec);
			continue;
		}
		FknightWingClearanceWing& Wing = WingNode->Wings.AddDefaulted_GetRef();
		Wing.RootBone.BoneName = FName(*Root.TrimStartAndEnd());
		TArray<FString> TipNames;
		Tips.ParseIntoArray(TipNames, TEXT(","));
		for (const FString& Tip : TipNames)
		{
			Wing.TipBones.AddDefaulted_GetRef().BoneName = FName(*Tip.TrimStartAndEnd());
		}
		Report += FString::Printf(TEXT("날개 %s(끝 %d개). "), *Root, Wing.TipBones.Num());
	}
	WingNode->Clearance = Clearance;
	FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	UE_LOG(LogTemp, Display, TEXT("%s: %s"), *AnimBlueprint->GetName(), *Report);
	return Report;
}

FString UknightMonsterRecipeLibrary::SetupLegShoulderFollow(UAnimBlueprint* AnimBlueprint, float ShoulderFollow, float MaxShoulderAngle, float MinShoulderWidth)
{
	if (!AnimBlueprint)
	{
		return TEXT("애님 Blueprint가 없습니다.");
	}
	TArray<UEdGraph*> Graphs;
	AnimBlueprint->GetAllGraphs(Graphs);
	for (UEdGraph* const Graph : Graphs)
	{
		for (UEdGraphNode* const Node : Graph->Nodes)
		{
			if (!Node || Node->GetClass()->GetFName() != TEXT("AnimGraphNode_knightLegPlacement"))
			{
				continue;
			}
			FAnimNode_knightLegPlacement* const LegNode = knightRecipe::ValuePtr<FAnimNode_knightLegPlacement>(Node->GetClass(), Node, TEXT("Node"), nullptr);
			if (!LegNode)
			{
				return TEXT("Knight Leg Placement 노드 값을 찾지 못했습니다.");
			}
			AnimBlueprint->Modify();
			Node->Modify();
			LegNode->ShoulderFollow = FMath::Clamp(ShoulderFollow, 0.f, 1.f);
			LegNode->MaxShoulderAngle = FMath::Clamp(MaxShoulderAngle, 0.f, 60.f);
			LegNode->MinShoulderWidth = FMath::Clamp(MinShoulderWidth, 0.f, 1.f);

			// 어깨뼈를 쓸 수 있는 다리를 알려 준다(런타임과 같은 규칙: 뿌리의 부모가 다른 발의 조상이 아니어야 한다).
			FString Report = FString::Printf(TEXT("ShoulderFollow %.2f, MaxShoulderAngle %.0f, MinShoulderWidth %.2f. 어깨뼈:"), LegNode->ShoulderFollow, LegNode->MaxShoulderAngle, LegNode->MinShoulderWidth);
			if (const USkeleton* const Skeleton = AnimBlueprint->TargetSkeleton)
			{
				const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
				for (const FknightLegPlacementLeg& Leg : LegNode->Legs)
				{
					const int32 Foot = Ref.FindBoneIndex(Leg.FootBone.BoneName);
					const int32 Joint = Foot != INDEX_NONE ? Ref.GetParentIndex(Foot) : INDEX_NONE;
					const int32 Root = Joint != INDEX_NONE ? Ref.GetParentIndex(Joint) : INDEX_NONE;
					const int32 Shoulder = Root != INDEX_NONE ? Ref.GetParentIndex(Root) : INDEX_NONE;
					bool bShared = Shoulder == INDEX_NONE || Shoulder == Ref.FindBoneIndex(LegNode->PelvisBone.BoneName);
					for (const FknightLegPlacementLeg& Other : LegNode->Legs)
					{
						const int32 OtherFoot = Ref.FindBoneIndex(Other.FootBone.BoneName);
						bShared |= &Other != &Leg && OtherFoot != INDEX_NONE && Shoulder != INDEX_NONE && Ref.BoneIsChildOf(OtherFoot, Shoulder);
					}
					Report += FString::Printf(TEXT(" %s=%s"), *Leg.FootBone.BoneName.ToString(), bShared ? TEXT("(없음)") : *Ref.GetBoneName(Shoulder).ToString());
				}
			}
			FKismetEditorUtilities::CompileBlueprint(AnimBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			UE_LOG(LogTemp, Display, TEXT("%s: %s"), *AnimBlueprint->GetName(), *Report);
			return Report;
		}
	}
	return FString::Printf(TEXT("%s에 Knight Leg Placement 노드가 없습니다."), *AnimBlueprint->GetName());
}

#undef LOCTEXT_NAMESPACE
