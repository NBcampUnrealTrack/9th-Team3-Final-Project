#include "knightMotionGalleryDirector.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "AIController.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AbilitySystem/Attributes/knightAttributeSet.h"
#include "AbilitySystem/Attributes/knightCoreAttributeSet.h"
#include "AbilitySystem/Abilities/knightGameplayAbility_WeaponSkill.h"
#include "AbilitySystem/knightAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "BrainComponent.h"
#include "Components/AudioComponent.h"
#include "Character/knightMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/knightInputConfig.h"
#include "InputMappingContext.h"
#include "Monster/knightMonsterCharacterBase.h"
#include "AbilitySystem/Effects/knightGameplayEffect_Damage.h"
#include "Combat/knightCombatLibrary.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Item/knightItemDefinitions.h"
#include "Item/knightPartsComponent.h"
#include "System/knightGameplayTags.h"
#include "TimerManager.h"
#include "knightDev.h"
#include "knightGalleryLabelWidget.h"

#if WITH_EDITOR
#include "Editor.h"
#include "IAssetViewport.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "Containers/Ticker.h"
#include "Modules/ModuleManager.h"
#include "PlayInEditorDataTypes.h"
#endif

namespace
{
	/** 스탠스 바꾸기 입력을 넣은 뒤 다시 확인할 때까지 기다리는 시간(스탠스 전환 모션). */
	constexpr double StanceSwitchWait = 1.5;
	/** LoopGap이 지나도 동작(몽타주)이 재생 중이면 더 기다리는 최대 시간. 줄 끝 wait를 짧게 둬도 동작이 중간에 끊기지 않는다. */
	constexpr double MaxMontageWait = 2.0;
	/** 에디터 미리보기 버튼이 다음 플레이에 넘기는 요청(시뮬레이트 월드는 새로 복제되므로 정적 값으로 넘긴다). */
	bool GPreviewRequested = false;
	int32 GPreviewSoloEntry = INDEX_NONE;
#if WITH_EDITOR
	/** 재생 중에 버튼을 눌렀을 때: 지금 재생이 끝나길 기다렸다가 새로 시작하는 틱, 그때 옮길 카메라. */
	FTSTicker::FDelegateHandle GPreviewStartTicker;
	bool GPreviewCameraSet = false;
	FVector GPreviewCameraLocation = FVector::ZeroVector;
	FRotator GPreviewCameraRotation = FRotator::ZeroRotator;
#endif

	UknightAbilitySystemComponent* GetKnightASC(const APawn* Pawn)
	{
		return Cast<UknightAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn));
	}

	/** 키 이름을 한글로(자주 쓰는 키만). 나머지는 엔진 짧은 이름. */
	FString KoreanKeyName(const FKey& Key)
	{
		static const TMap<FName, FString> Names = {
			{ EKeys::LeftMouseButton.GetFName(), TEXT("마우스 왼쪽") },
			{ EKeys::RightMouseButton.GetFName(), TEXT("마우스 오른쪽") },
			{ EKeys::MiddleMouseButton.GetFName(), TEXT("마우스 휠") },
			{ EKeys::ThumbMouseButton.GetFName(), TEXT("마우스 뒤 버튼") },
			{ EKeys::ThumbMouseButton2.GetFName(), TEXT("마우스 앞 버튼") },
			{ EKeys::SpaceBar.GetFName(), TEXT("스페이스") },
			{ EKeys::LeftShift.GetFName(), TEXT("왼쪽 Shift") },
			{ EKeys::RightShift.GetFName(), TEXT("오른쪽 Shift") },
			{ EKeys::LeftControl.GetFName(), TEXT("왼쪽 Ctrl") },
			{ EKeys::RightControl.GetFName(), TEXT("오른쪽 Ctrl") },
			{ EKeys::LeftAlt.GetFName(), TEXT("왼쪽 Alt") },
			{ EKeys::Tab.GetFName(), TEXT("Tab") },
		};
		if (const FString* const Found = Names.Find(Key.GetFName()))
		{
			return *Found;
		}
		return Key.GetDisplayName(/*bLongDisplayName=*/false).ToString();
	}

	FString MoveKeyName(const FVector2D& Direction)
	{
		if (Direction.X > 0.5) return TEXT("W");
		if (Direction.X < -0.5) return TEXT("S");
		if (Direction.Y > 0.5) return TEXT("D");
		if (Direction.Y < -0.5) return TEXT("A");
		return TEXT("이동");
	}
}

AknightMotionGalleryDirector::AknightMotionGalleryDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AknightMotionGalleryDirector::BeginPlay()
{
	Super::BeginPlay();
	UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	// 디테일에서 고른 플레이어 콤보 후보를 넣는다(끝나면 EndPlay에서 -1).
	ApplyPlayerComboVariant(GetPlayerComboVariantIndex());
	// 에디터 '고른 동작만 재생'이면 그 동작만, 소리도 들리게(전시 나이트 소리 끄기를 하지 않는다).
	SoloEntryIndex = GPreviewRequested ? GPreviewSoloEntry : INDEX_NONE;
	GPreviewRequested = false;
	// 플레이어·몬스터가 먼저 자리 잡게 잠깐 뒤에 만든다.
	World->GetTimerManager().SetTimer(SpawnTimer, this, &ThisClass::SpawnRunners, 0.5f, false);
	// 몬스터 AI는 시작하자마자 멈춘다(늦으면 포효·접근부터 한다).
	World->GetTimerManager().SetTimer(MonsterTimer, this, &ThisClass::TickMonsters, 0.5f, true, 0.05f);
	// 플레이어 시작 장비·자세: 플레이어가 빙의되고 저장된 장비를 입은 뒤에 바꾼다.
	World->GetTimerManager().SetTimer(PlayerStartTimer, this, &ThisClass::ApplyPlayerStart, 0.3f, false);
}

namespace knightGalleryPlayerStart
{
	const TCHAR* const DefaultOption = TEXT("(기본)");

	/** 그 부위의 파츠 정의 전부(에셋 레지스트리, 무기 포함). 에셋 이름 순. */
	TArray<const UknightPartItemDefinition*> PartsForSlot(const FGameplayTag& Slot)
	{
		TArray<const UknightPartItemDefinition*> Result;
		TArray<FAssetData> Assets;
		if (IAssetRegistry* const Registry = IAssetRegistry::Get())
		{
			Registry->GetAssetsByClass(UknightPartItemDefinition::StaticClass()->GetClassPathName(), Assets, true);
		}
		for (const FAssetData& Asset : Assets)
		{
			const UknightPartItemDefinition* const Part = Cast<UknightPartItemDefinition>(Asset.GetAsset());
			if (Part && Part->SlotTag.MatchesTagExact(Slot))
			{
				Result.Add(Part);
			}
		}
		Result.Sort([](const UknightPartItemDefinition& A, const UknightPartItemDefinition& B) { return A.GetName() < B.GetName(); });
		return Result;
	}

	/** 고르기 목록 한 줄: '표시 이름 (에셋 이름)'. 표시 이름이 없으면 에셋 이름만. */
	FString OptionText(const UknightPartItemDefinition& Part)
	{
		const FString Display = Part.DisplayName.ToString();
		return Display.IsEmpty() ? Part.GetName() : FString::Printf(TEXT("%s (%s)"), *Display, *Part.GetName());
	}

	TArray<FString> Options(const FGameplayTag& Slot)
	{
		TArray<FString> Result = { DefaultOption };
		for (const UknightPartItemDefinition* const Part : PartsForSlot(Slot))
		{
			Result.Add(OptionText(*Part));
		}
		return Result;
	}

	/** 고른 줄 → 파츠. '(기본)'·빈 값·못 찾음이면 nullptr. */
	const UknightPartItemDefinition* FindPart(const FString& Option, const FGameplayTag& Slot)
	{
		if (Option.IsEmpty() || Option == DefaultOption)
		{
			return nullptr;
		}
		for (const UknightPartItemDefinition* const Part : PartsForSlot(Slot))
		{
			if (OptionText(*Part) == Option || Part->GetName() == Option)
			{
				return Part;
			}
		}
		return nullptr;
	}
}

TArray<FString> AknightMotionGalleryDirector::GetPlayerStartWeaponOptions() const { return knightGalleryPlayerStart::Options(knightGameplayTags::Equipment_Slot_Weapon); }
TArray<FString> AknightMotionGalleryDirector::GetPlayerStartHeadOptions() const { return knightGalleryPlayerStart::Options(knightGameplayTags::Equipment_Slot_Head); }
TArray<FString> AknightMotionGalleryDirector::GetPlayerStartTorsoOptions() const { return knightGalleryPlayerStart::Options(knightGameplayTags::Equipment_Slot_Torso); }
TArray<FString> AknightMotionGalleryDirector::GetPlayerStartArmsOptions() const { return knightGalleryPlayerStart::Options(knightGameplayTags::Equipment_Slot_Arms); }
TArray<FString> AknightMotionGalleryDirector::GetPlayerStartLegsOptions() const { return knightGalleryPlayerStart::Options(knightGameplayTags::Equipment_Slot_Legs); }

void AknightMotionGalleryDirector::ApplyPlayerStart()
{
	UWorld* const World = GetWorld();
	APlayerController* const Controller = World ? World->GetFirstPlayerController() : nullptr;
	APawn* const Player = Controller ? Controller->GetPawn() : nullptr;
	if (!Player)
	{
		return;
	}
	auto Warn = [](const FString& Message)
	{
		UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: %s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Yellow, FString(TEXT("모션 전시: ")) + Message);
		}
	};
	if (UknightPartsComponent* const Parts = Player->FindComponentByClass<UknightPartsComponent>())
	{
		// 다리부터 입는다(적재 한도는 다리가 정하는 경우가 많아, 무거운 몸·팔을 먼저 입으면 한도에 걸릴 수 있다).
		struct FStartPart
		{
			const FString* Option;
			FGameplayTag Slot;
			const TCHAR* Name;
		};
		const FStartPart StartParts[] = {
			{ &PlayerStartLegs, knightGameplayTags::Equipment_Slot_Legs, TEXT("다리") },
			{ &PlayerStartTorso, knightGameplayTags::Equipment_Slot_Torso, TEXT("몸") },
			{ &PlayerStartArms, knightGameplayTags::Equipment_Slot_Arms, TEXT("팔") },
			{ &PlayerStartHead, knightGameplayTags::Equipment_Slot_Head, TEXT("머리") },
			{ &PlayerStartWeapon, knightGameplayTags::Equipment_Slot_Weapon, TEXT("무기") },
		};
		for (const FStartPart& Start : StartParts)
		{
			if (Start.Option->IsEmpty() || *Start.Option == knightGalleryPlayerStart::DefaultOption)
			{
				continue;
			}
			const UknightPartItemDefinition* const Part = knightGalleryPlayerStart::FindPart(*Start.Option, Start.Slot);
			if (!Part)
			{
				Warn(FString::Printf(TEXT("%s '%s'를 찾지 못했습니다(이름이 바뀌었거나 지워진 파츠)."), Start.Name, **Start.Option));
				continue;
			}
			if (!Parts->EquipPart(Part, 0))
			{
				Warn(FString::Printf(TEXT("%s(%s)를 입지 못했습니다(적재 한도 초과)."), Start.Name, *GetNameSafe(Part)));
			}
		}
	}
	if (bPlayerStartTwoHanded)
	{
		UknightAbilitySystemComponent* const ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player));
		if (ASC && !ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded))
		{
			ASC->AbilityInputTagPressed(knightGameplayTags::InputTag_StanceSwitch);
			World->GetTimerManager().SetTimer(PlayerStartTimer, this, &ThisClass::ReleasePlayerStanceInput, 0.1f, false);
		}
	}
}

void AknightMotionGalleryDirector::ReleasePlayerStanceInput()
{
	const UWorld* const World = GetWorld();
	const APlayerController* const Controller = World ? World->GetFirstPlayerController() : nullptr;
	if (UknightAbilitySystemComponent* const ASC = Cast<UknightAbilitySystemComponent>(UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Controller ? Controller->GetPawn() : nullptr)))
	{
		ASC->AbilityInputTagReleased(knightGameplayTags::InputTag_StanceSwitch);
	}
}

void AknightMotionGalleryDirector::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpawnTimer);
		World->GetTimerManager().ClearTimer(MonsterTimer);
		World->GetTimerManager().ClearTimer(PlayerStartTimer);
	}
	Runners.Reset();
	Boards.Reset();
	ApplyPlayerComboVariant(INDEX_NONE);
	Super::EndPlay(EndPlayReason);
}

namespace
{
	const TCHAR* const FixedComboOption = TEXT("정해진 콤보 (-1)");
}

TArray<FString> AknightMotionGalleryDirector::GetPlayerComboOptions() const
{
	TArray<FString> Options = { FixedComboOption };
	for (int32 Index = 0; Index < PlayerComboVariantNames.Num(); ++Index)
	{
		Options.Add(FString::Printf(TEXT("%d: %s"), Index, *PlayerComboVariantNames[Index]));
	}
	return Options;
}

int32 AknightMotionGalleryDirector::GetPlayerComboVariantIndex() const
{
	const TArray<FString> Options = GetPlayerComboOptions();
	const int32 Found = Options.IndexOfByKey(PlayerComboVariant);
	return Found > 0 ? Found - 1 : INDEX_NONE;
}

void AknightMotionGalleryDirector::ApplyPlayerComboVariant(const int32 Index)
{
	if (IConsoleVariable* const Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("knight.Player.ComboVariant")))
	{
		Variable->Set(Index, ECVF_SetByConsole);
		UE_LOG(LogknightDev, Log, TEXT("Motion gallery: knight.Player.ComboVariant = %d"), Index);
	}
}

#if WITH_EDITOR
void AknightMotionGalleryDirector::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(AknightMotionGalleryDirector, PlayerComboVariant))
	{
		ApplyPlayerComboVariant(GetPlayerComboVariantIndex());
	}
}
#endif

UknightGalleryLabelWidget* AknightMotionGalleryDirector::MakeBoard(const FVector& WorldLocation, float WorldYaw, int32 LineCount, int32 TitleSize, int32 LineSize)
{
	// 글꼴·줄 수를 처음 그리기 전에 정해야 해서 위젯을 직접 만들어 넘긴다.
	UknightGalleryLabelWidget* const Widget = CreateWidget<UknightGalleryLabelWidget>(GetWorld(), UknightGalleryLabelWidget::StaticClass());
	if (!Widget)
	{
		return nullptr;
	}
	Widget->Setup(LineCount, LabelFont, TitleSize, LineSize);
	UWidgetComponent* const Board = NewObject<UWidgetComponent>(this);
	Board->SetupAttachment(GetRootComponent());
	Board->SetWidgetSpace(EWidgetSpace::World);
	Board->SetDrawAtDesiredSize(true);
	Board->SetPivot(FVector2D(0.5f, 1.f));
	Board->SetTwoSided(true);
	Board->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Board->RegisterComponent();
	// 나이트를 따라가지 않고, 처음 자리 위에서 WorldYaw 쪽(보통 플레이어 시작 자리)을 본다.
	Board->SetWorldLocationAndRotation(WorldLocation, FRotator(0.f, WorldYaw, 0.f));
	Board->SetWorldScale3D(FVector(LabelScale));
	Board->SetWidget(Widget);
	Boards.Add(Board);
	return Widget;
}

void AknightMotionGalleryDirector::SpawnRunners()
{
	UWorld* const World = GetWorld();
	if (!World || !KnightClass)
	{
		UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: KnightClass가 비어 있어 전시 나이트를 만들지 않았습니다."));
		return;
	}
	// 묶음 간판
	for (const FknightShowcaseSign& Sign : Signs)
	{
		if (UknightGalleryLabelWidget* const Widget = MakeBoard(GetActorTransform().TransformPosition(Sign.Offset), GetActorRotation().Yaw + LabelYaw, 1, 44, 18))
		{
			Widget->SetLines({ Sign.Text }, FLinearColor(1.f, 0.85f, 0.4f));
		}
	}
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (SoloEntryIndex != INDEX_NONE && Index != SoloEntryIndex)
		{
			continue;
		}
		const FknightShowcaseEntry& Entry = Entries[Index];
		const FVector Ground = GetActorTransform().TransformPosition(Entry.Offset);
		const FTransform Start(FRotator(0.f, GetActorRotation().Yaw + Entry.Yaw, 0.f), Ground + FVector(0.f, 0.f, 100.f));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		APawn* const Pawn = World->SpawnActor<APawn>(KnightClass, Start, Params);
		if (!Pawn)
		{
			continue;
		}
		// AI 컨트롤러로 빙의해야 캐릭터의 PossessedBy가 ASC·어빌리티를 준비한다. 컨트롤러는 몸 방향을 따라간다.
		if (!Pawn->GetController())
		{
			Pawn->AIControllerClass = AAIController::StaticClass();
			Pawn->SpawnDefaultController();
		}

		FRunner& Runner = Runners.AddDefaulted_GetRef();
		Runner.EntryIndex = Index;
		Runner.Pawn = Pawn;
		Pawn->Tags.Append(Entry.SpawnTags);
		// 전시 표시: 화면 흔들림·히트 스톱을 내지 않고, '고른 동작만 재생'이 아니면 소리도 내지 않는다.
		AddShowcaseTags(*Pawn);
		ApplyShowcaseSetupTags(*Pawn);
		Runner.Start = Start;
		Runner.Phase = EPhase::Starting;
		Runner.PhaseEndTime = World->GetTimeSeconds() + 0.5;
		Runner.KeyLine = BuildKeyLine(Entry);
		const FVector BoardLocation = Ground + FVector(0.f, 0.f, LabelHeight);
		float BoardYaw = GetActorRotation().Yaw + LabelYaw;
#if WITH_EDITORONLY_DATA
		// 고른 동작만 볼 때는 옆에서 보는 미리보기 카메라 쪽으로 설명판을 돌린다.
		if (SoloEntryIndex != INDEX_NONE)
		{
			const FVector Eye = FTransform(Start.GetRotation(), Ground).TransformPosition(PreviewCameraOffset);
			BoardYaw = (Eye - BoardLocation).GetSafeNormal2D().Rotation().Yaw;
		}
#endif
		Runner.Label = MakeBoard(BoardLocation, BoardYaw, 3, 30, 19);
	}
	UE_LOG(LogknightDev, Display, TEXT("MotionGallery: 전시 나이트 %d명%s."), Runners.Num(),
		SoloEntryIndex != INDEX_NONE ? TEXT(" (고른 동작만, 소리 켬)") : TEXT(""));
}

void AknightMotionGalleryDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const UWorld* const World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (FRunner& Runner : Runners)
	{
		TickRunner(Runner, DeltaSeconds, Now);
	}
	if (bBillboardLabels)
	{
		FaceBoardsToCamera();
	}
}

void AknightMotionGalleryDirector::FaceBoardsToCamera()
{
	FVector Eye;
	if (!GetViewLocation(Eye))
	{
		return;
	}
	for (UWidgetComponent* const Board : Boards)
	{
		if (Board)
		{
			// 판 앞면(+X)이 카메라를 보게. 위아래는 세운 채로 둔다.
			const FVector ToEye = (Eye - Board->GetComponentLocation()).GetSafeNormal2D();
			if (!ToEye.IsNearlyZero())
			{
				Board->SetWorldRotation(FRotator(0.f, ToEye.Rotation().Yaw, 0.f));
			}
		}
	}
}

bool AknightMotionGalleryDirector::GetViewLocation(FVector& OutLocation) const
{
#if WITH_EDITOR
	// 시뮬레이트는 플레이어가 없고 에디터 뷰포트 카메라로 본다.
	if (GEditor && GEditor->bIsSimulatingInEditor && GCurrentLevelEditingViewportClient)
	{
		OutLocation = GCurrentLevelEditingViewportClient->GetViewLocation();
		return true;
	}
#endif
	const UWorld* const World = GetWorld();
	const APlayerController* const PC = World ? World->GetFirstPlayerController() : nullptr;
	if (PC && PC->PlayerCameraManager)
	{
		OutLocation = PC->PlayerCameraManager->GetCameraLocation();
		return true;
	}
	return false;
}

void AknightMotionGalleryDirector::TickRunner(FRunner& Runner, float DeltaSeconds, double Now)
{
	APawn* const Pawn = Runner.Pawn.Get();
	UknightAbilitySystemComponent* const ASC = Pawn ? GetKnightASC(Pawn) : nullptr;
	if (!Pawn || !ASC || !Entries.IsValidIndex(Runner.EntryIndex))
	{
		return;
	}
	const FknightShowcaseEntry& Entry = Entries[Runner.EntryIndex];

	// 플레이어 컨트롤러가 매 프레임 하는 입력 처리를 대신한다(누른 입력 → 어빌리티 발동·누름 전달).
	ASC->ProcessAbilityInput(DeltaSeconds, false);
	if (Runner.bMoving)
	{
		Pawn->AddMovementInput(Runner.MoveWorldDirection, 1.f);
	}
	if (Runner.TapReleaseTime > 0.0 && Now >= Runner.TapReleaseTime)
	{
		// 탭한 입력만 뗀다(이어 가는 이동·누르고 있는 가드는 그대로).
		Runner.TapReleaseTime = 0.0;
		if (Runner.TapTag.IsValid())
		{
			ASC->AbilityInputTagReleased(Runner.TapTag);
			Runner.HeldTags.Remove(Runner.TapTag);
			Runner.TapTag = FGameplayTag();
		}
	}
	// 실제로 재생된 몽타주를 모은다(설명판 둘째 줄). 어빌리티에 넣은 몽타주가 바뀌면 그대로 따라 바뀐다.
	if (const ACharacter* const Character = Cast<ACharacter>(Pawn))
	{
		const UAnimInstance* const Anim = Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
		const UAnimMontage* const Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		if (Montage && Montage != Runner.LastMontage.Get())
		{
			Runner.LoopMontages.AddUnique(Montage->GetName());
		}
		Runner.LastMontage = Montage;
	}
	UpdateLabel(Runner);

	// 태그 기다리기 단계: 태그가 붙으면 시간 전이라도 바로 다음 단계로.
	if (Runner.Phase == EPhase::Steps && Entry.Steps.IsValidIndex(Runner.StepIndex))
	{
		const FknightShowcaseStep& Current = Entry.Steps[Runner.StepIndex];
		if (Current.Type == EknightShowcaseStepType::WaitForTag && Current.Tag.IsValid() && ASC->HasMatchingGameplayTag(Current.Tag))
		{
			Runner.PhaseEndTime = Now;
		}
	}
	if (Now < Runner.PhaseEndTime)
	{
		return;
	}

	switch (Runner.Phase)
	{
	case EPhase::Starting:
		// 빙의되어 어빌리티를 받은 뒤 시작한다.
		if (ASC->GetActivatableAbilities().Num() > 0)
		{
			SwapShowcaseAbilities(*Pawn);
			Runner.Phase = EPhase::Stance;
		}
		Runner.PhaseEndTime = Now + 0.2;
		break;

	case EPhase::Stance:
	{
		const bool bTwoHanded = ASC->HasMatchingGameplayTag(knightGameplayTags::State_Stance_TwoHanded);
		if (bTwoHanded == Entry.bOneHanded)
		{
			ASC->AbilityInputTagPressed(knightGameplayTags::InputTag_StanceSwitch);
			Runner.HeldTags.AddUnique(knightGameplayTags::InputTag_StanceSwitch);
			Runner.TapTag = knightGameplayTags::InputTag_StanceSwitch;
			Runner.TapReleaseTime = Now + 0.05;
			Runner.PhaseEndTime = Now + StanceSwitchWait;
			break;
		}
		Runner.Phase = EPhase::Steps;
		Runner.StepIndex = -1;
		Runner.LoopMontages.Reset();
		Runner.LastMontage = nullptr;
		Runner.PhaseEndTime = Now;
		break;
	}

	case EPhase::Steps:
		EndCurrentStep(Runner);
		++Runner.StepIndex;
		if (Entry.Steps.IsValidIndex(Runner.StepIndex))
		{
			BeginStep(Runner, Entry.Steps[Runner.StepIndex], Now);
		}
		else
		{
			ReleaseAll(Runner);
			Runner.Phase = EPhase::Gap;
			Runner.GapStartTime = Now;
			Runner.PhaseEndTime = Now + Entry.LoopGap;
		}
		break;

	case EPhase::Gap:
		// 맞거나 넘어진 동안에는 기다렸다가 되돌린다. 일어나는 동작까지 모은 뒤 설명판에 올린다.
		if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_HitReact))
		{
			Runner.PhaseEndTime = Now + 0.2;
			break;
		}
		// LoopGap이 지나도 동작(몽타주)이 아직 재생 중이면 끝날 때까지 기다린다(동작 중간에 끊지 않음). 끝나지 않는 몽타주가 있어도
		// LoopGap + MaxMontageWait 뒤에는 넘어간다.
		{
			const ACharacter* const Character = Cast<ACharacter>(Pawn);
			const UAnimInstance* const Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
			if (Anim && Anim->GetCurrentActiveMontage() && Now < Runner.GapStartTime + Entry.LoopGap + MaxMontageWait)
			{
				Runner.PhaseEndTime = Now + 0.05;
				break;
			}
		}
		if (!Runner.LoopMontages.IsEmpty())
		{
			Runner.ShownMontages = Runner.LoopMontages;
		}
		ResetToStart(Runner);
		// 실제로 맞는 동작(막기·패링)도 있어서 체력·그로기를 한 바퀴마다 채운다.
		if (ASC->HasAttributeSetForAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()))
		{
			ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(), ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()));
			ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetPoiseAttribute(), ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxPoiseAttribute()));
		}
		// 행동 에너지도 채운다. 반복 간격을 줄이자 회복이 못 따라가 몇 바퀴 뒤부터 콤보·낙하 공격이 비용 부족으로 안 나갔다(전시 맵 실측).
		if (ASC->HasAttributeSetForAttribute(UknightAttributeSet::GetMaxBoostGaugeAttribute()))
		{
			ASC->SetNumericAttributeBase(UknightAttributeSet::GetBoostGaugeAttribute(), ASC->GetNumericAttribute(UknightAttributeSet::GetMaxBoostGaugeAttribute()));
		}
		// 무기 스킬 쿨다운도 지운다. 스킬 줄이 쿨타임을 기다리지 않고 후딜이 끝나면 바로 다시 보여 준다.
		UknightGameplayAbility_WeaponSkill::ResetCooldowns(ASC);
		Runner.Phase = EPhase::Stance;
		Runner.PhaseEndTime = Now + 0.3;
		break;
	}
}

void AknightMotionGalleryDirector::BeginStep(FRunner& Runner, const FknightShowcaseStep& Step, double Now)
{
	APawn* const Pawn = Runner.Pawn.Get();
	UknightAbilitySystemComponent* const ASC = GetKnightASC(Pawn);
	if (!Pawn || !ASC)
	{
		return;
	}
	Runner.PhaseEndTime = Now + Step.Duration;

	switch (Step.Type)
	{
	case EknightShowcaseStepType::Tap:
		if (Step.Tag.IsValid())
		{
			ASC->AbilityInputTagPressed(Step.Tag);
			Runner.HeldTags.AddUnique(Step.Tag);
			Runner.TapTag = Step.Tag;
			Runner.TapReleaseTime = Now + FMath::Max(Step.Duration, 0.05f);
			Runner.PhaseEndTime = Runner.TapReleaseTime;
		}
		break;

	case EknightShowcaseStepType::Press:
		if (Step.Tag.IsValid())
		{
			ASC->AbilityInputTagPressed(Step.Tag);
			Runner.HeldTags.AddUnique(Step.Tag);
		}
		break;

	case EknightShowcaseStepType::Release:
		if (Step.Tag.IsValid())
		{
			ASC->AbilityInputTagReleased(Step.Tag);
			Runner.HeldTags.Remove(Step.Tag);
		}
		break;

	case EknightShowcaseStepType::StopMove:
		EndCurrentStep(Runner, /*bForce=*/true);
		break;

	case EknightShowcaseStepType::Move:
	{
		const FVector Local(Step.MoveDirection.X, Step.MoveDirection.Y, 0.f);
		Runner.MoveWorldDirection = Runner.Start.GetRotation().RotateVector(Local).GetSafeNormal2D();
		Runner.bMoving = !Runner.MoveWorldDirection.IsNearlyZero();
		Runner.bKeepMoving = Step.bKeepMoving;
		if (const ACharacter* const Character = Cast<ACharacter>(Pawn))
		{
			if (UknightMovementComponent* const Movement = Cast<UknightMovementComponent>(Character->GetCharacterMovement()))
			{
				Movement->SetWantsToRun(Step.bRun);
			}
		}
		break;
	}

	case EknightShowcaseStepType::Event:
		if (Step.Tag.IsValid())
		{
			FGameplayEventData Payload;
			Payload.EventTag = Step.Tag;
			Payload.EventMagnitude = Step.Magnitude;
			Payload.Target = Pawn;
			Payload.Instigator = Step.bFromTarget ? FindNearestMonster(Pawn->GetActorLocation()) : nullptr;
			UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Pawn, Step.Tag, Payload);
		}
		break;

	case EknightShowcaseStepType::HitFromTarget:
		if (AActor* const Attacker = FindNearestMonster(Pawn->GetActorLocation()))
		{
			// 몬스터가 나이트 정면에서 가슴께를 친 것처럼 전투 판정을 그대로 탄다(가드 막기·패링 불꽃 이펙트, 반격 창).
			// 막는 방향은 TraceStart(정면 2m)로 재므로 몬스터가 어디 있든 정면에서 막는다. 몬스터는 공격한 쪽 역할만 한다.
			const ACharacter* const Character = Cast<ACharacter>(Pawn);
			UPrimitiveComponent* const HitComponent = Character && Character->GetMesh() ? Character->GetMesh() : Cast<UPrimitiveComponent>(Pawn->GetRootComponent());
			const FVector Forward = Pawn->GetActorForwardVector().GetSafeNormal2D();
			const FVector HitLocation = Pawn->GetActorLocation() + Forward * 40.f + FVector(0.f, 0.f, 30.f);
			FHitResult Hit(Pawn, HitComponent, HitLocation, Forward);
			Hit.TraceStart = HitLocation + Forward * 200.f;
			Hit.TraceEnd = HitLocation;
			FknightMeleeHitParams Params;
			Params.DamageEffect = UknightGameplayEffect_Damage::StaticClass();
			Params.MotionValue = Step.Magnitude > 0.f ? Step.Magnitude : 30.f;
			Params.PoiseDamage = 5.f;
			UknightCombatLibrary::ApplyMeleeHit(Attacker, Hit, Params);
			// 반격이 멀리 있는 몬스터 쪽으로 돌아서 돌진하지 않게 반격 대상을 비운다(정면으로 나간다).
			if (UknightAbilitySystemComponent* const KnightASC = GetKnightASC(Pawn))
			{
				KnightASC->SetParryCounterTarget(nullptr);
			}
		}
		break;

	case EknightShowcaseStepType::FaceTarget:
		if (const AActor* const Target = FindNearestMonster(Pawn->GetActorLocation()))
		{
			const FVector To = (Target->GetActorLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
			if (!To.IsNearlyZero())
			{
				Pawn->SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
				if (AController* const Controller = Pawn->GetController())
				{
					Controller->SetControlRotation(Pawn->GetActorRotation());
				}
			}
		}
		break;

	default:
		break;
	}
}

void AknightMotionGalleryDirector::EndCurrentStep(FRunner& Runner, bool bForce)
{
	if (!Runner.bMoving || (Runner.bKeepMoving && !bForce))
	{
		return;
	}
	Runner.bMoving = false;
	Runner.bKeepMoving = false;
	if (const ACharacter* const Character = Cast<ACharacter>(Runner.Pawn.Get()))
	{
		if (UknightMovementComponent* const Movement = Cast<UknightMovementComponent>(Character->GetCharacterMovement()))
		{
			Movement->SetWantsToRun(false);
		}
	}
}

void AknightMotionGalleryDirector::ReleaseAll(FRunner& Runner)
{
	if (UknightAbilitySystemComponent* const ASC = GetKnightASC(Runner.Pawn.Get()))
	{
		for (const FGameplayTag& Tag : Runner.HeldTags)
		{
			ASC->AbilityInputTagReleased(Tag);
		}
	}
	Runner.HeldTags.Reset();
	Runner.TapTag = FGameplayTag();
	Runner.TapReleaseTime = 0.0;
	EndCurrentStep(Runner, /*bForce=*/true);
}

void AknightMotionGalleryDirector::ResetToStart(FRunner& Runner)
{
	APawn* const Pawn = Runner.Pawn.Get();
	if (!Pawn)
	{
		return;
	}
	Pawn->SetActorLocationAndRotation(Runner.Start.GetLocation(), Runner.Start.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	if (const ACharacter* const Character = Cast<ACharacter>(Pawn))
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
	}
	if (AController* const Controller = Pawn->GetController())
	{
		Controller->SetControlRotation(Runner.Start.Rotator());
	}
}

void AknightMotionGalleryDirector::UpdateLabel(FRunner& Runner) const
{
	UknightGalleryLabelWidget* const Label = Runner.Label.Get();
	const UknightAbilitySystemComponent* const ASC = GetKnightASC(Runner.Pawn.Get());
	if (!Label || !ASC || !Entries.IsValidIndex(Runner.EntryIndex))
	{
		return;
	}
	FLinearColor Color = FLinearColor::White;
	if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_SuperArmor))
	{
		Color = FLinearColor(1.f, 0.3f, 0.25f);
	}
	else if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Parrying))
	{
		Color = FLinearColor(1.f, 0.85f, 0.25f);
	}
	else if (ASC->HasMatchingGameplayTag(knightGameplayTags::Window_Cancel))
	{
		Color = FLinearColor(0.35f, 1.f, 0.5f);
	}
	else if (ASC->HasMatchingGameplayTag(knightGameplayTags::State_Airborne))
	{
		Color = FLinearColor(0.5f, 0.8f, 1.f);
	}
	// 지난 바퀴 목록이 있으면 그것을, 첫 바퀴면 지금까지 모은 것을 보여 준다.
	const TArray<FString>& Montages = Runner.ShownMontages.IsEmpty() ? Runner.LoopMontages : Runner.ShownMontages;
	const FString AnimLine = Montages.IsEmpty() ? TEXT("애니메이션: (재생하면 표시)") : TEXT("애니메이션: ") + FString::Join(Montages, TEXT(", "));
	Label->SetLines({ Entries[Runner.EntryIndex].Title, AnimLine, TEXT("키: ") + Runner.KeyLine }, Color);
}

FString AknightMotionGalleryDirector::GetKeyName(const FGameplayTag& InputTag) const
{
	const UInputAction* Action = nullptr;
	if (InputConfig)
	{
		Action = InputConfig->FindAbilityInputActionForTag(InputTag, false);
		if (!Action)
		{
			Action = InputConfig->FindNativeInputActionForTag(InputTag, false);
		}
	}
	if (Action)
	{
		// 플레이 중이면 플레이어가 바꾼 키까지 반영된 지금 키를 쓴다.
		if (const UWorld* const World = GetWorld())
		{
			const APlayerController* const PC = World->GetFirstPlayerController();
			const ULocalPlayer* const LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
			if (const UEnhancedInputLocalPlayerSubsystem* const Input = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr)
			{
				for (const FKey& Key : Input->QueryKeysMappedToAction(Action))
				{
					if (!Key.IsGamepadKey())
					{
						return KoreanKeyName(Key);
					}
				}
			}
		}
		for (const UInputMappingContext* const Context : MappingContexts)
		{
			if (!Context)
			{
				continue;
			}
			for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
			{
				if (Mapping.Action == Action && !Mapping.Key.IsGamepadKey())
				{
					return KoreanKeyName(Mapping.Key);
				}
			}
		}
	}
	FString Name = InputTag.ToString();
	int32 Dot = INDEX_NONE;
	return Name.FindLastChar(TEXT('.'), Dot) ? Name.RightChop(Dot + 1) : Name;
}

FString AknightMotionGalleryDirector::BuildKeyLine(const FknightShowcaseEntry& Entry) const
{
	if (!Entry.KeyText.IsEmpty())
	{
		// {InputTag.Guard} → 지금 키 이름
		FString Out = Entry.KeyText;
		int32 Open = INDEX_NONE;
		while (Out.FindChar(TEXT('{'), Open))
		{
			const int32 Close = Out.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
			if (Close == INDEX_NONE)
			{
				break;
			}
			const FString TagName = Out.Mid(Open + 1, Close - Open - 1);
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
			Out = Out.Left(Open) + (Tag.IsValid() ? GetKeyName(Tag) : TagName) + Out.Mid(Close + 1);
		}
		return Out;
	}

	// 자동: 입력 단계를 차례로 키 이름으로. 같은 탭이 이어지면 ×N으로 묶는다.
	TArray<FString> Tokens;
	FString LastTap;
	int32 TapCount = 0;
	const auto FlushTap = [&]()
	{
		if (TapCount > 0)
		{
			Tokens.Add(TapCount > 1 ? FString::Printf(TEXT("%s ×%d"), *LastTap, TapCount) : LastTap);
		}
		TapCount = 0;
		LastTap.Reset();
	};
	for (const FknightShowcaseStep& Step : Entry.Steps)
	{
		switch (Step.Type)
		{
		case EknightShowcaseStepType::Tap:
		{
			const FString Name = GetKeyName(Step.Tag);
			if (Name != LastTap)
			{
				FlushTap();
				LastTap = Name;
			}
			++TapCount;
			break;
		}
		case EknightShowcaseStepType::Press:
			FlushTap();
			Tokens.Add(Step.Duration >= 0.3f
				? FString::Printf(TEXT("%s 누르고 %.1f초"), *GetKeyName(Step.Tag), Step.Duration)
				: FString::Printf(TEXT("%s 누른 채로"), *GetKeyName(Step.Tag)));
			break;
		case EknightShowcaseStepType::Release:
			FlushTap();
			Tokens.Add(TEXT("떼기"));
			break;
		case EknightShowcaseStepType::Move:
			FlushTap();
			Tokens.Add(Step.bRun ? GetKeyName(knightGameplayTags::InputTag_Run) + TEXT(" + ") + MoveKeyName(Step.MoveDirection)
				: MoveKeyName(Step.MoveDirection));
			break;
		default:
			break;
		}
	}
	FlushTap();
	return Tokens.IsEmpty() ? TEXT("(키 없음)") : FString::Join(Tokens, TEXT(" → "));
}

void AknightMotionGalleryDirector::AddShowcaseTags(AActor& Actor) const
{
	Actor.Tags.AddUnique(UknightCombatLibrary::ShowcaseTag);
	if (SoloEntryIndex == INDEX_NONE)
	{
		Actor.Tags.AddUnique(UknightCombatLibrary::ShowcaseMutedTag);
	}
	else
	{
		Actor.Tags.Remove(UknightCombatLibrary::ShowcaseMutedTag);
	}
}

void AknightMotionGalleryDirector::SwapShowcaseAbilities(APawn& Pawn) const
{
	UknightAbilitySystemComponent* const ASC = GetKnightASC(&Pawn);
	if (!ASC)
	{
		return;
	}
	for (const FName& Tag : Pawn.Tags)
	{
		FString Text = Tag.ToString();
		FString FromName, ToPath;
		if (!Text.RemoveFromStart(TEXT("ShowcaseAbility=")) || !Text.Split(TEXT(">"), &FromName, &ToPath))
		{
			continue;
		}
		UClass* const NewClass = LoadClass<UGameplayAbility>(nullptr, *ToPath);
		if (!NewClass)
		{
			UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: 어빌리티를 못 찾았습니다: %s"), *ToPath);
			continue;
		}
		// 바꾸는 동안 목록이 변하므로 복사해서 돈다.
		const TArray<FGameplayAbilitySpec> Specs = ASC->GetActivatableAbilities();
		int32 Swapped = 0;
		for (const FGameplayAbilitySpec& Spec : Specs)
		{
			if (!Spec.Ability || Spec.Ability->GetClass()->GetName() != FromName)
			{
				continue;
			}
			FGameplayAbilitySpec NewSpec(NewClass, Spec.Level, INDEX_NONE, Spec.SourceObject.Get());
			NewSpec.GetDynamicSpecSourceTags().AppendTags(Spec.GetDynamicSpecSourceTags());
			ASC->ClearAbility(Spec.Handle);
			ASC->GiveAbility(NewSpec);
			++Swapped;
		}
		UE_LOG(LogknightDev, Log, TEXT("MotionGallery: %s %s -> %s (%d개)"), *GetNameSafe(&Pawn), *FromName, *NewClass->GetName(), Swapped);
	}
}

void AknightMotionGalleryDirector::ApplyShowcaseSetupTags(APawn& Pawn) const
{
	ACharacter* const Character = Cast<ACharacter>(&Pawn);
	USkeletalMeshComponent* const Body = Character ? Character->GetMesh() : nullptr;
	// 태그 순서와 상관없이 애니 BP → 변수 → 장비 → 무기 메시 순서로 적용한다.
	auto FindValue = [&Pawn](const TCHAR* Prefix, TArray<FString>& OutValues)
	{
		for (const FName& Tag : Pawn.Tags)
		{
			FString Text = Tag.ToString();
			if (Text.RemoveFromStart(Prefix))
			{
				OutValues.Add(Text);
			}
		}
	};
	TArray<FString> AnimClasses, AnimVectors, Equips, WeaponMeshes;
	FindValue(TEXT("ShowcaseAnimClass="), AnimClasses);
	FindValue(TEXT("ShowcaseAnimVector="), AnimVectors);
	FindValue(TEXT("ShowcaseEquip="), Equips);
	FindValue(TEXT("ShowcaseWeaponMesh="), WeaponMeshes);

	if (Body && !AnimClasses.IsEmpty())
	{
		if (UClass* const AnimClass = LoadClass<UAnimInstance>(nullptr, *AnimClasses[0]))
		{
			Body->SetAnimInstanceClass(AnimClass);
		}
		else
		{
			UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: 애니 BP를 못 찾았습니다: %s"), *AnimClasses[0]);
		}
	}
	if (UAnimInstance* const Anim = Body ? Body->GetAnimInstance() : nullptr)
	{
		for (const FString& Text : AnimVectors)
		{
			FString Name, Numbers;
			TArray<FString> Parts;
			if (!Text.Split(TEXT("="), &Name, &Numbers) || Numbers.ParseIntoArray(Parts, TEXT(",")) != 3)
			{
				continue;
			}
			const FStructProperty* const Property = FindFProperty<FStructProperty>(Anim->GetClass(), *Name);
			if (Property && Property->Struct == TBaseStructure<FVector>::Get())
			{
				*Property->ContainerPtrToValuePtr<FVector>(Anim) = FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
			}
			else
			{
				UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: %s에 벡터 변수 %s가 없습니다."), *GetNameSafe(Anim->GetClass()), *Name);
			}
		}
	}
	if (UknightPartsComponent* const Parts = Pawn.FindComponentByClass<UknightPartsComponent>())
	{
		for (const FString& Path : Equips)
		{
			const UknightPartItemDefinition* const Part = LoadObject<UknightPartItemDefinition>(nullptr, *Path);
			if (!Part || !Parts->EquipPart(Part, 0))
			{
				UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: %s를 입히지 못했습니다."), *Path);
			}
		}
	}
	if (!WeaponMeshes.IsEmpty())
	{
		UStaticMesh* const NewMesh = LoadObject<UStaticMesh>(nullptr, *WeaponMeshes[0]);
		TArray<UStaticMeshComponent*> Meshes;
		Pawn.GetComponents<UStaticMeshComponent>(Meshes);
		for (UStaticMeshComponent* const Mesh : Meshes)
		{
			if (NewMesh && Mesh->GetAttachSocketName() == TEXT("weapon_r"))
			{
				Mesh->SetStaticMesh(NewMesh);
			}
		}
	}
}

AActor* AknightMotionGalleryDirector::FindNearestMonster(const FVector& From) const
{
	AActor* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		const double Distance = FVector::DistSquared(It->GetActorLocation(), From);
		if (!It->IsDead() && !It->ActorHasTag(PlayerDummyTag) && !It->ActorHasTag(PushTestTag) && Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = *It;
		}
	}
	return Best;
}

void AknightMotionGalleryDirector::TickPushTest()
{
	UWorld* const World = GetWorld();
	if (!World || PushTestMontages.IsEmpty() || World->GetTimeSeconds() < PushTestNextTime)
	{
		return;
	}
	const UAnimMontage* const Montage = PushTestMontages[PushTestIndex % PushTestMontages.Num()];
	++PushTestIndex;
	UAnimSequenceBase* Animation = nullptr;
	FName SlotName = NAME_None;
	if (Montage && !Montage->SlotAnimTracks.IsEmpty() && !Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty())
	{
		Animation = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
		SlotName = Montage->SlotAnimTracks[0].SlotName;
	}
	float Length = 0.f;
	for (TActorIterator<AknightMonsterCharacterBase> It(World); It; ++It)
	{
		if (It->IsDead() || !It->ActorHasTag(PushTestTag))
		{
			continue;
		}
		// 루트 모션으로 자리가 옮겨지므로 동작마다 처음 자리에서 다시 시작한다.
		const FTransform Start = PushTestStarts.FindOrAdd(*It, It->GetActorTransform());
		It->SetActorTransform(Start, false, nullptr, ETeleportType::TeleportPhysics);
		UAnimInstance* const Anim = It->GetMesh() ? It->GetMesh()->GetAnimInstance() : nullptr;
		if (Anim && Animation)
		{
			Anim->PlaySlotAnimationAsDynamicMontage(Animation, SlotName, 0.2f, 0.2f, 1.f, 1, -1.f, 0.f);
			Length = Animation->GetPlayLength();
		}
	}
	PushTestNextTime = World->GetTimeSeconds() + FMath::Max(Length, 0.5f) + PushTestRest;
}

void AknightMotionGalleryDirector::TickMonsters()
{
	TickPushTest();
	for (TActorIterator<AknightMonsterCharacterBase> It(GetWorld()); It; ++It)
	{
		if (It->IsDead())
		{
			continue;
		}
		// 전시 나이트가 때리는 잔열에도 전시 표시를 붙인다(맞을 때의 흔들림·소리·히트 스톱 끔).
		// 플레이어가 치는 허수아비(PlayerDummyTag)는 게임과 똑같이 느껴야 해서 붙이지 않는다.
		if (!It->ActorHasTag(PlayerDummyTag))
		{
			AddShowcaseTags(**It);
			// 소리 끔이면 잔열 몸에서 계속 나는 반복 소리(숨소리·열기)도 끈다. 몬스터가 다시 켜도 다음 확인 때 다시 끈다.
			if (UknightCombatLibrary::IsShowcaseMuted(*It))
			{
				TInlineComponentArray<UAudioComponent*> Sounds(*It);
				for (UAudioComponent* const Sound : Sounds)
				{
					Sound->SetVolumeMultiplier(0.f);
				}
			}
		}
		if (bFreezeMonsters)
		{
			AAIController* const Controller = Cast<AAIController>(It->GetController());
			UBrainComponent* const Brain = Controller ? Controller->GetBrainComponent() : nullptr;
			if (Brain && !Brain->IsPaused())
			{
				Controller->StopMovement();
				Brain->PauseLogic(TEXT("MotionGallery"));
			}
		}
		if (bRefillMonsterHealth)
		{
			if (UAbilitySystemComponent* const ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(*It))
			{
				if (ASC->HasAttributeSetForAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()))
				{
					ASC->SetNumericAttributeBase(UknightCoreAttributeSet::GetHealthAttribute(),
						ASC->GetNumericAttribute(UknightCoreAttributeSet::GetMaxHealthAttribute()));
				}
			}
		}
	}
}

#if WITH_EDITOR
TArray<FString> AknightMotionGalleryDirector::GetEntryTitles() const
{
	TArray<FString> Titles;
	for (const FknightShowcaseEntry& Entry : Entries)
	{
		Titles.Add(Entry.Title);
	}
	return Titles;
}

void AknightMotionGalleryDirector::PlayAllPreview()
{
	StartPreviewSession(INDEX_NONE, nullptr, nullptr);
}

void AknightMotionGalleryDirector::PlaySelectedPreview()
{
	const int32 Index = Entries.IndexOfByPredicate([this](const FknightShowcaseEntry& Entry) { return Entry.Title == PreviewEntry; });
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogknightDev, Warning, TEXT("MotionGallery: Preview Entry에서 동작을 먼저 고르세요."));
		return;
	}
	// 카메라를 그 나이트의 앞쪽 비스듬히(PreviewCameraOffset)로 옮겨 동작 전체와 설명판이 같이 보이게 한다.
	const FknightShowcaseEntry& Entry = Entries[Index];
	const FVector Ground = GetActorTransform().TransformPosition(Entry.Offset);
	const FTransform Local(FRotator(0.f, GetActorRotation().Yaw + Entry.Yaw, 0.f), Ground);
	const FVector Eye = Local.TransformPosition(PreviewCameraOffset);
	const FRotator Facing = (Local.TransformPosition(PreviewLookOffset) - Eye).Rotation();
	StartPreviewSession(Index, &Eye, &Facing);
}

void AknightMotionGalleryDirector::StopPreview()
{
	CancelPendingPreview();
	if (GEditor && GEditor->PlayWorld)
	{
		GEditor->RequestEndPlayMap();
	}
}

void AknightMotionGalleryDirector::StartPreviewSession(int32 SoloEntry, const FVector* CameraLocation, const FRotator* CameraRotation)
{
	if (!GEditor)
	{
		return;
	}
	// 다음 시뮬레이트가 읽을 요청. 기다리는 중에 다른 버튼을 누르면 마지막 버튼 것으로 바뀐다.
	GPreviewSoloEntry = SoloEntry;
	GPreviewCameraSet = CameraLocation && CameraRotation;
	if (GPreviewCameraSet)
	{
		GPreviewCameraLocation = *CameraLocation;
		GPreviewCameraRotation = *CameraRotation;
	}
	// 아직 시작 안 한 요청(버튼을 빨리 두 번 누름)은 취소하고 새로 낸다.
	if (GEditor->IsPlaySessionRequestQueued())
	{
		GEditor->CancelRequestPlaySession();
	}
	if (!GEditor->PlayWorld && !GEditor->IsPlayingSessionInEditor())
	{
		CancelPendingPreview();
		LaunchPendingPreview();
		return;
	}
	// 재생 중이면 멈추고, 완전히 끝난 다음 틱에 새로 시작한다(끝나기 전에 시작을 요청하면 무시된다).
	GEditor->RequestEndPlayMap();
	if (!GPreviewStartTicker.IsValid())
	{
		GPreviewStartTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			if (GEditor && (GEditor->PlayWorld || GEditor->IsPlayingSessionInEditor()))
			{
				return true;
			}
			GPreviewStartTicker.Reset();
			LaunchPendingPreview();
			return false;
		}));
	}
}

void AknightMotionGalleryDirector::LaunchPendingPreview()
{
	if (!GEditor)
	{
		return;
	}
	if (GPreviewCameraSet && GCurrentLevelEditingViewportClient)
	{
		GCurrentLevelEditingViewportClient->SetViewLocation(GPreviewCameraLocation);
		GCurrentLevelEditingViewportClient->SetViewRotation(GPreviewCameraRotation);
	}
	GPreviewRequested = true;
	FRequestPlaySessionParams Params;
	Params.WorldType = EPlaySessionWorldType::SimulateInEditor;
	FLevelEditorModule& LevelEditor = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
	Params.DestinationSlateViewport = LevelEditor.GetFirstActiveViewport();
	GEditor->RequestPlaySession(Params);
}

void AknightMotionGalleryDirector::CancelPendingPreview()
{
	if (GPreviewStartTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(GPreviewStartTicker);
		GPreviewStartTicker.Reset();
	}
}
#endif
