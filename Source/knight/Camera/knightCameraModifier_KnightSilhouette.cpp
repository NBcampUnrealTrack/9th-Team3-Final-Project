#include "Camera/knightCameraModifier_KnightSilhouette.h"

#include "Camera/knightCameraComponent.h"
#include "Camera/knightCameraFadeHandler.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/TargetableInterface.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "knight.h"

namespace
{
	// 가려진 나이트 실루엣 켜고 끄기(PIE·패키지에서 비교용), 2는 보여 줄지 정하는 몬스터 상자를 화면에 그린다.
	TAutoConsoleVariable<int32> CVarKnightSilhouette(TEXT("knight.Camera.KnightSilhouette"), 1,
		TEXT("1 = 나이트가 일부만 가려지면(또는 벽·지형에 가려지면) 가려진 부분에 윤곽선을 그림, 2 = 1 + 카메라와 나이트 사이 거대 몬스터 경계 상자 표시, 0 = 끔(가리는 것을 예전처럼 흐림)."),
		ECVF_Cheat);
}

UknightCameraModifier_KnightSilhouette::UknightCameraModifier_KnightSilhouette()
{
	// 어둠 모디파이어(기본 우선순위)보다 뒤에 돌아야 이번 프레임 어둠 후처리가 켜졌는지 볼 수 있다.
	Priority = 200;
	Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_KnightOccluded.M_PP_KnightOccluded")));
	SuppressingMaterials.Add(TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Knight/Camera/PostProcess/M_PP_Darkness.M_PP_Darkness"))));
}

void UknightCameraModifier_KnightSilhouette::GatherPreloadAssets(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Material.IsNull())
	{
		OutPaths.AddUnique(Material.ToSoftObjectPath());
	}
}

bool UknightCameraModifier_KnightSilhouette::IsSuppressedByOtherPostProcess() const
{
	if (SuppressingMaterials.IsEmpty() || !CameraOwner)
	{
		return false;
	}
	const TArray<FPostProcessSettings>* Settings = nullptr;
	const TArray<float>* Weights = nullptr;
	CameraOwner->GetCachedPostProcessBlends(Settings, Weights);
	if (!Settings || !Weights)
	{
		return false;
	}
	for (int32 Index = 0; Index < Settings->Num() && Index < Weights->Num(); ++Index)
	{
		if ((*Weights)[Index] <= 0.f)
		{
			continue;
		}
		for (const FWeightedBlendable& Blendable : (*Settings)[Index].WeightedBlendables.Array)
		{
			UMaterialInterface* const Blended = Cast<UMaterialInterface>(Blendable.Object.Get());
			const UMaterial* const Base = Blended && Blendable.Weight > 0.f ? Blended->GetBaseMaterial() : nullptr;
			if (!Base)
			{
				continue;
			}
			const FSoftObjectPath BasePath(Base);
			for (const TSoftObjectPtr<UMaterialInterface>& Suppressing : SuppressingMaterials)
			{
				if (Suppressing.ToSoftObjectPath() == BasePath)
				{
					return true;
				}
			}
		}
	}
	return false;
}

void UknightCameraModifier_KnightSilhouette::RefreshMonsterCandidates(const APawn& Pawn)
{
	MonsterCandidates.Reset();
	UWorld* const World = Pawn.GetWorld();
	if (!World)
	{
		return;
	}
	const FVector KnightLocation = Pawn.GetActorLocation();
	const double SearchRadiusSquared = FMath::Square(static_cast<double>(MonsterSearchRadius));
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* const Monster = *It;
		if (!IsValid(Monster) || Monster == &Pawn || Monster->IsHidden()
			|| !Monster->GetClass()->ImplementsInterface(UTargetableInterface::StaticClass())
			|| FVector::DistSquared(Monster->GetActorLocation(), KnightLocation) > SearchRadiusSquared
			|| ITargetableInterface::Execute_QueryTargetRadius(Monster) < MinMonsterRadius)
		{
			continue;
		}
		MonsterCandidates.Add(Monster);
	}
}

AActor* UknightCameraModifier_KnightSilhouette::FindMonsterBetween(const APawn& Pawn, const FVector& CameraLocation, FBox& OutBox) const
{
	const FVector KnightLocation = Pawn.GetActorLocation();
	const FVector CameraToKnight = KnightLocation - CameraLocation;
	if (CameraToKnight.IsNearlyZero())
	{
		return nullptr;
	}
	for (const TWeakObjectPtr<AActor>& Candidate : MonsterCandidates)
	{
		AActor* const Monster = Candidate.Get();
		if (!IsValid(Monster) || Monster->IsHidden())
		{
			continue;
		}
		// 보이는 메시를 모두 덮는 상자. 렌더 경계라서 물리 바디가 없는 날개막까지 들어간다.
		FBox Box(ForceInit);
		float Faded = 0.f;
		Monster->ForEachComponent<UMeshComponent>(false, [this, &Box, &Faded](UMeshComponent* Mesh)
		{
			if (!Mesh || !Mesh->IsVisible())
			{
				return;
			}
			Box += Mesh->Bounds.GetBox();
			const int32 FadeIndex = CameraFadeParameterName.IsNone() ? INDEX_NONE
				: Mesh->GetCustomPrimitiveDataIndexForScalarParameter(CameraFadeParameterName);
			const TArray<float>& FadeData = Mesh->GetCustomPrimitiveData().Data;
			if (FadeData.IsValidIndex(FadeIndex))
			{
				Faded = FMath::Max(Faded, FadeData[FadeIndex]);
			}
		});
		if (!Box.IsValid)
		{
			continue;
		}
		Box = Box.ExpandBy(MonsterBoundsMargin);
		// 카메라가 상자 안에 있어도 참(나이트가 보스 배 밑·다리 사이에 있을 때).
		if (!FMath::LineBoxIntersection(Box, CameraLocation, KnightLocation, CameraToKnight))
		{
			continue;
		}
		// 카메라 페이드로 흐려진 몬스터는 나이트가 이미 비쳐 보인다.
		if (Faded > FadedMonsterThreshold)
		{
			continue;
		}
		OutBox = Box;
		return Monster;
	}
	return nullptr;
}

void UknightCameraModifier_KnightSilhouette::EnableCustomDepth(APawn& Pawn)
{
	TArray<AActor*> Actors;
	Actors.Add(&Pawn);
	Pawn.GetAttachedActors(Actors, false, true);
	for (AActor* const Actor : Actors)
	{
		if (!Actor)
		{
			continue;
		}
		Actor->ForEachComponent<UMeshComponent>(false, [this](UMeshComponent* Mesh)
		{
			if (!Mesh || !Mesh->IsVisible())
			{
				return;
			}
			// 다른 시스템이 이미 켠 커스텀 뎁스는 끄지 않는다(이 모디파이어가 켠 것만 기억한다).
			if (!Mesh->bRenderCustomDepth)
			{
				Mesh->SetRenderCustomDepth(true);
				EnabledComponents.AddUnique(Mesh);
			}
			// 후처리가 나이트 화소를 고르는 표시. 원래 값은 처음 바꿀 때 한 번만 기억한다.
			if (Mesh->CustomDepthStencilValue != KnightStencilValue)
			{
				if (!OriginalStencils.Contains(Mesh))
				{
					OriginalStencils.Add(Mesh, Mesh->CustomDepthStencilValue);
				}
				Mesh->SetCustomDepthStencilValue(KnightStencilValue);
			}
		});
	}
	CustomDepthPawn = &Pawn;
}

void UknightCameraModifier_KnightSilhouette::RestoreCustomDepth()
{
	for (const TWeakObjectPtr<UPrimitiveComponent>& Component : EnabledComponents)
	{
		if (UPrimitiveComponent* const Primitive = Component.Get())
		{
			Primitive->SetRenderCustomDepth(false);
		}
	}
	EnabledComponents.Reset();
	for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, int32>& Pair : OriginalStencils)
	{
		if (UPrimitiveComponent* const Primitive = Pair.Key.Get())
		{
			Primitive->SetCustomDepthStencilValue(Pair.Value);
		}
	}
	OriginalStencils.Reset();
	CustomDepthPawn.Reset();
	NextMeshRefreshTime = 0.0;
}

bool UknightCameraModifier_KnightSilhouette::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	APlayerController* const PC = CameraOwner ? CameraOwner->GetOwningPlayerController() : nullptr;
	APawn* const Pawn = PC ? PC->GetPawn() : nullptr;
	const UWorld* const World = CameraOwner ? CameraOwner->GetWorld() : nullptr;

	const TCHAR* OffReason = nullptr;
	if (CVarKnightSilhouette.GetValueOnGameThread() == 0)
	{
		OffReason = TEXT("knight.Camera.KnightSilhouette 0");
	}
	else if (!Pawn || !World)
	{
		OffReason = TEXT("no knight");
	}
	else if (CameraOwner->GetViewTarget() != Pawn)
	{
		OffReason = TEXT("view target is not the knight");
	}
	else if (IsSuppressedByOtherPostProcess())
	{
		OffReason = TEXT("another screen effect uses custom depth");
	}
	const bool bActive = OffReason == nullptr;
	if (bActive != bWasActive || (!bActive && LastOffReason != OffReason))
	{
		UE_LOG(LogknightCamera, Log, TEXT("knight silhouette: %s (%s)"), bActive ? TEXT("on") : TEXT("off"),
			bActive ? *GetNameSafe(Pawn) : OffReason);
		bWasActive = bActive;
		LastOffReason = bActive ? FString() : FString(OffReason);
	}

	if (bActive)
	{
		// 폰이 바뀌면 이전 폰에서 켠 것을 되돌리고 새 폰에서 다시 켠다.
		if (CustomDepthPawn.Get() != Pawn)
		{
			RestoreCustomDepth();
		}
		const double Now = World->GetRealTimeSeconds();
		if (Now >= NextMeshRefreshTime)
		{
			EnableCustomDepth(*Pawn);
			RefreshMonsterCandidates(*Pawn);
			NextMeshRefreshTime = Now + MeshRefreshInterval;
		}

		// 카메라 페이드에 실루엣을 쓸 수 있다고 알린다. 페이드는 이걸 보고 '전부 가렸을 때만 투명' 규칙을 쓴다(못 쓰면 예전처럼 흐린다).
		const UknightCameraComponent* const CameraComponent = Pawn->FindComponentByClass<UknightCameraComponent>();
		UknightCameraFadeHandler* const FadeHandler = CameraComponent ? CameraComponent->GetFadeHandler() : nullptr;
		if (FadeHandler)
		{
			FadeHandler->ReportSilhouetteAvailable(Now);
		}
		const bool bCoverRule = FadeHandler && FadeHandler->UsesFullCoverRule();

		// 보여 줄 때:
		//   - 카메라 페이드의 몸 표본 판정이 일부 가림(또는 투명하게 할 수 없는 벽·지형 가림)이라고 할 때.
		//   - 거대 몬스터 메시 경계 상자가 카메라~나이트 선분을 지날 때(피격 바디가 없는 날개막 대비). 단, 전부 가려 몬스터를 투명하게
		//     하는 중에는 빼서 점무늬 위에 윤곽선이 겹치지 않게 한다.
		const bool bCoverWants = bCoverRule && FadeHandler->WantsKnightSilhouette();
		FBox MonsterBox(ForceInit);
		AActor* const Monster = (!bCoverRule || !FadeHandler->IsKnightFullyCovered()) ? FindMonsterBetween(*Pawn, InOutPOV.Location, MonsterBox) : nullptr;
		// 보스 가림 부분 투명이 켜지는 동안(전부 가림·보스 몸이 카메라에 바짝 붙음)은 비운 점무늬 위에 윤곽선이 겹쳐 얼룩덜룩하므로 뺀다.
		const bool bMaskOn = bCoverRule && FadeHandler->WantsOcclusionMask();
		const bool bShow = (bCoverWants || Monster) && !bMaskOn;
		if (bShow != bLastShown || Monster != LastBetweenMonster.Get())
		{
			UE_LOG(LogknightCamera, Verbose, TEXT("knight silhouette: %s (cover samples %d, monster between = %s)"),
				bShow ? TEXT("shown") : TEXT("hidden"), bCoverWants ? 1 : 0, Monster ? *Monster->GetName() : TEXT("none"));
			LastBetweenMonster = Monster;
			bLastShown = bShow;
		}
		Alpha = bShow ? FMath::FInterpConstantTo(Alpha, 1.f, DeltaTime, 1.f / FadeInTime)
			: FMath::FInterpConstantTo(Alpha, 0.f, DeltaTime, 1.f / FadeOutTime);
#if ENABLE_DRAW_DEBUG
		if (CVarKnightSilhouette.GetValueOnGameThread() == 2)
		{
			if (Monster)
			{
				DrawDebugBox(World, MonsterBox.GetCenter(), MonsterBox.GetExtent(), FColor::Red, false, -1.f, 0, 4.f);
			}
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()) + 7320, 0.f, bShow ? FColor::Cyan : FColor::Green,
					FString::Printf(TEXT("Knight silhouette: %s | cover rule %d, cover wants %d, monster %s (candidates %d) alpha %.2f"),
						bShow ? TEXT("shown") : TEXT("hidden"), bCoverRule ? 1 : 0, bCoverWants ? 1 : 0,
						Monster ? *Monster->GetName() : TEXT("none"), MonsterCandidates.Num(), Alpha));
			}
		}
#endif

		if (!MaterialInstance)
		{
			if (UMaterialInterface* const Base = Material.LoadSynchronous())
			{
				MaterialInstance = UMaterialInstanceDynamic::Create(Base, this);
			}
		}
		if (MaterialInstance)
		{
			// 머티리얼의 화소 위치는 카메라 기준이라 발 위치도 카메라 기준으로 넘긴다(발 근처 물·바닥 빼기).
			const ACharacter* const Character = Cast<ACharacter>(Pawn);
			const UCapsuleComponent* const Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
			const float FeetOffset = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f;
			const FVector Feet = Pawn->GetActorLocation() - FVector(0.f, 0.f, FeetOffset) - InOutPOV.Location;
			MaterialInstance->SetScalarParameterValue(TEXT("Alpha"), Alpha);
			MaterialInstance->SetVectorParameterValue(TEXT("KnightFeet"), FLinearColor(Feet.X, Feet.Y, Feet.Z, 0.f));
			MaterialInstance->SetScalarParameterValue(TEXT("GroundBand"), GroundBand);
			MaterialInstance->SetScalarParameterValue(TEXT("GroundNormalZ"), GroundNormalZ);
			MaterialInstance->SetScalarParameterValue(TEXT("KnightStencil"), static_cast<float>(KnightStencilValue));
			MaterialInstance->SetScalarParameterValue(TEXT("DepthBias"), DepthBias);
			MaterialInstance->SetScalarParameterValue(TEXT("FillOpacity"), FillOpacity);
			MaterialInstance->SetScalarParameterValue(TEXT("EdgeOpacity"), EdgeOpacity);
			MaterialInstance->SetScalarParameterValue(TEXT("EdgeThickness"), EdgeThickness);
			MaterialInstance->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
	}
	else
	{
		// 꺼지는 조건은 모두 화면이 바뀌는 순간(컷신·어둠)이라 바로 끈다.
		Alpha = 0.f;
		MonsterCandidates.Reset();
		LastBetweenMonster.Reset();
		bLastShown = false;
		if (!EnabledComponents.IsEmpty() || !OriginalStencils.IsEmpty() || CustomDepthPawn.IsValid())
		{
			RestoreCustomDepth();
		}
	}
	return Super::ModifyCamera(DeltaTime, InOutPOV);
}

void UknightCameraModifier_KnightSilhouette::ModifyPostProcess(float DeltaTime, float& PostProcessBlendWeight, FPostProcessSettings& PostProcessSettings)
{
	if (MaterialInstance && Alpha > 0.f)
	{
		PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MaterialInstance));
		PostProcessBlendWeight = 1.f;
	}
}
