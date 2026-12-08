#include "knightMonsterFXBuilder.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NiagaraDecalRendererProperties.h"
#include "NiagaraEffectType.h"
#include "NiagaraEmitter.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraParameterStore.h"
#include "NiagaraPlatformSet.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "Stateless/NiagaraStatelessEmitterData.h"
#include "Stateless/Modules/NiagaraStatelessModule_AccelerationForce.h"
#include "Stateless/Modules/NiagaraStatelessModule_AddVelocity.h"
#include "Stateless/Modules/NiagaraStatelessModule_CurlNoiseForce.h"
#include "Stateless/Modules/NiagaraStatelessModule_DecalAttributes.h"
#include "Stateless/Modules/NiagaraStatelessModule_Drag.h"
#include "Stateless/Modules/NiagaraStatelessModule_InitializeParticle.h"
#include "Stateless/Modules/NiagaraStatelessModule_InitialMeshOrientation.h"
#include "Stateless/Modules/NiagaraStatelessModule_MeshIndex.h"
#include "Stateless/Modules/NiagaraStatelessModule_MeshRotationRate.h"
#include "Stateless/Modules/NiagaraStatelessModule_ScaleColor.h"
#include "Stateless/Modules/NiagaraStatelessModule_ScaleMeshSize.h"
#include "Stateless/Modules/NiagaraStatelessModule_ScaleSpriteSize.h"
#include "Stateless/Modules/NiagaraStatelessModule_ShapeLocation.h"
#include "Stateless/Modules/NiagaraStatelessModule_SpriteFacingAndAlignment.h"
#include "Stateless/Modules/NiagaraStatelessModule_SpriteRotationRate.h"
#include "Stateless/Modules/NiagaraStatelessModule_SubUVAnimation.h"
#include "Stateless/NiagaraStatelessEmitter.h"

namespace knightMonsterFX
{
	/** 경로에 이미 있으면 그 시스템을, 없으면 경량 템플릿 복제본을 돌려준다. */
	UNiagaraSystem* LoadOrDuplicateTemplate(const FString& PackagePath, bool& bOutCreated)
	{
		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		if (UNiagaraSystem* const Existing = LoadObject<UNiagaraSystem>(nullptr, *(PackagePath + TEXT(".") + AssetName)))
		{
			bOutCreated = false;
			return Existing;
		}
		UNiagaraSystem* const Template = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Niagara/DefaultAssets/Templates/Systems/FountainLightweight.FountainLightweight"));
		if (!Template)
		{
			return nullptr;
		}
		UNiagaraSystem* const System = Cast<UNiagaraSystem>(StaticDuplicateObject(Template, CreatePackage(*PackagePath), *AssetName));
		if (System)
		{
			System->SetFlags(RF_Public | RF_Standalone);
			bOutCreated = true;
		}
		return System;
	}

	/** 템플릿의 모듈 중 Enabled에 있는 것만 켠다. */
	void EnableOnly(UNiagaraStatelessEmitter& Emitter, std::initializer_list<UClass*> Enabled)
	{
		for (UNiagaraStatelessModule* const Module : Emitter.GetModules())
		{
			if (!Module)
			{
				continue;
			}
			bool bOn = Module->GetClass()->GetName().Contains(TEXT("SolveVelocitiesAndForces"));
			for (UClass* const Class : Enabled)
			{
				bOn |= Module->IsA(Class);
			}
			Module->SetIsModuleEnabled(bOn);
		}
	}

	/** 이미터의 보호된 UPROPERTY(FixedBounds, EmitterState)를 리플렉션으로 꺼낸다. */
	template <typename ValueType>
	ValueType* GetProtected(UNiagaraStatelessEmitter& Emitter, const TCHAR* Name)
	{
		const FStructProperty* const Property = FindFProperty<FStructProperty>(Emitter.GetClass(), Name);
		return Property && Property->GetElementSize() == sizeof(ValueType) ? Property->ContainerPtrToValuePtr<ValueType>(&Emitter) : nullptr;
	}

	template <typename ModuleType>
	ModuleType* Get(UNiagaraStatelessEmitter& Emitter)
	{
		return Cast<ModuleType>(Emitter.GetModule(ModuleType::StaticClass()));
	}

	/** 수명 비율(0..1)에 따른 곡선. Keys는 (시간, 값) 쌍. */
	void SetCurve(FRichCurve& Curve, std::initializer_list<TPair<float, float>> Keys)
	{
		Curve.Reset();
		for (const TPair<float, float>& Key : Keys)
		{
			Curve.AddKey(Key.Key, Key.Value);
		}
	}

	/** 정사각형 스프라이트 크기를 Min..Max 사이에서 고른다. */
	void SetUniformRange(FNiagaraDistributionRangeVector2& Distribution, float Min, float Max)
	{
		Distribution.Mode = ENiagaraDistributionMode::UniformRange;
		Distribution.Min = FVector2f(Min);
		Distribution.Max = FVector2f(Max);
		Distribution.ChannelConstantsAndRanges = { Min, Max };
	}

	void SetSprite(UNiagaraStatelessEmitter& Emitter, UMaterialInterface* Material, ENiagaraSpriteAlignment Alignment = ENiagaraSpriteAlignment::Unaligned)
	{
		for (UNiagaraRendererProperties* const Renderer : Emitter.GetRenderers())
		{
			if (UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Sprite->Material = Material;
				Sprite->Alignment = Alignment;
				Sprite->FacingMode = ENiagaraSpriteFacingMode::FaceCamera;
				Sprite->SortMode = ENiagaraSortMode::ViewDepth;
			}
		}
	}

	/** 한 번 터지고 끝나는 이미터. 루프 길이를 수명보다 길게 두어 마지막 입자까지 보이고 나서 시스템이 끝나게 한다. */
	void SetBurst(UNiagaraStatelessEmitter& Emitter, int32 MinCount, int32 MaxCount, float MaxLifetime)
	{
		if (FNiagaraEmitterStateData* const State = GetProtected<FNiagaraEmitterStateData>(Emitter, TEXT("EmitterState")))
		{
			State->LoopBehavior = ENiagaraLoopBehavior::Once;
			State->LoopDuration.InitConstant(MaxLifetime);
		}
		for (int32 Index = 0; Index < Emitter.GetNumSpawnInfos(); ++Index)
		{
			Emitter.GetSpawnInfoByIndex(Index)->bEnabled = false;
		}
		FNiagaraStatelessSpawnInfo& Spawn = *Emitter.GetSpawnInfoByIndex(0);
		Spawn.bEnabled = true;
		Spawn.Type = ENiagaraStatelessSpawnInfoType::Burst;
		Spawn.SpawnTime = 0.f;
		Spawn.Amount.Mode = ENiagaraDistributionMode::UniformRange;
		Spawn.Amount.Min = MinCount;
		Spawn.Amount.Max = MaxCount;
	}

	/** 알파: 빠르게 나타났다가 Peak 뒤로 서서히 사라진다. 색은 그대로. */
	void SetFade(UNiagaraStatelessEmitter& Emitter, float Peak, float PeakAlpha)
	{
		if (UNiagaraStatelessModule_ScaleColor* const Color = Get<UNiagaraStatelessModule_ScaleColor>(Emitter))
		{
			FNiagaraDistributionColor& Curve = Color->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(4);
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], { {0.f, 1.f}, {1.f, 1.f} });
			}
			SetCurve(Curve.ChannelCurves[3], { {0.f, 0.f}, {Peak, PeakAlpha}, {1.f, 0.f} });
			Curve.UpdateValuesFromDistribution();
		}
	}

	/** 스프라이트 렌더러를 메시 렌더러 하나로 바꾼다(다시 구울 때는 있는 메시 렌더러를 그대로 쓴다). */
	void SetMeshRenderer(UNiagaraStatelessEmitter& Emitter, UStaticMesh* Mesh, UMaterialInterface* Material)
	{
		UNiagaraMeshRendererProperties* MeshRenderer = nullptr;
		for (UNiagaraRendererProperties* const Renderer : TArray<UNiagaraRendererProperties*>(Emitter.GetRenderers()))
		{
			if (UNiagaraMeshRendererProperties* const Existing = Cast<UNiagaraMeshRendererProperties>(Renderer))
			{
				MeshRenderer = Existing;
			}
			else if (Renderer)
			{
				Emitter.RemoveRenderer(Renderer, FGuid());
			}
		}
		if (!MeshRenderer)
		{
			MeshRenderer = NewObject<UNiagaraMeshRendererProperties>(&Emitter, NAME_None, RF_Transactional);
			Emitter.AddRenderer(MeshRenderer, FGuid());
		}
		MeshRenderer->Meshes.SetNum(1);
		MeshRenderer->Meshes[0].Mesh = Mesh;
		MeshRenderer->bOverrideMaterials = true;
		MeshRenderer->OverrideMaterials.SetNum(1);
		MeshRenderer->OverrideMaterials[0].ExplicitMat = Material;
	}

	UNiagaraSystem* Finish(UNiagaraSystem* System, bool bCreated)
	{
		System->PostEditChange();
		System->RequestCompile(false);
		System->WaitForCompilationComplete();
		System->MarkPackageDirty();
		if (bCreated)
		{
			FAssetRegistryModule::AssetCreated(System);
		}
		return System;
	}
}

namespace knightMonsterFX
{
	/**
	 * 스프라이트 레이어 하나(경량 이미터 하나)의 설정. 거리·속도·힘은 월드 cm(빌더가 OwnerScale로 나눈다), 크기는 cm,
	 * 곡선은 수명 비율(0..1). 속도는 기본으로 로컬 +X 방향(기준 속도 x SpeedScale, 옆 퍼짐 Spread)이고, bUseVelocity면
	 * VelocityMin~Max(월드 cm/s)를 그대로 쓴다. BoxSize가 0이 아니면 그 크기의 상자 안에서 생긴다.
	 */
	struct FSpriteLayer
	{
		FName Name;
		UMaterialInterface* Material = nullptr;
		float Rate = 0.f;
		FVector2f Life;
		FVector2f SizeMin, SizeMax;
		FVector2f SpeedScale;
		float Spread = 0.f;
		float Rise = 0.f;
		float Drag = 0.f;
		float CurlStrength = 0.f;
		float CurlFrequency = 0.f;
		TArray<TPair<float, float>> ColorKeys;
		TArray<TPair<float, float>> AlphaKeys;
		TArray<TPair<float, float>> SizeKeys;
		ENiagaraSpriteAlignment Alignment = ENiagaraSpriteAlignment::Unaligned;
		int32 SortOrder = 0;
		FVector3f BoxSize = FVector3f::ZeroVector;
		bool bUseVelocity = false;
		FVector3f VelocityMin = FVector3f::ZeroVector;
		FVector3f VelocityMax = FVector3f::ZeroVector;
		/** 바닥에 눕힌다(로컬 +Z를 바라봄, 돌지 않음). */
		bool bFaceUp = false;
		float SpawnRadius = 40.f;
		/** 스프라이트 대신 데칼로 바닥(로컬 -Z)에 투영한다. 지형 높낮이를 따라 붙는다. 크기는 DecalSizeMin~Max(월드 cm, 투영 깊이 x 가로 x 세로). */
		bool bDecal = false;
		FVector3f DecalSizeMin = FVector3f::ZeroVector;
		FVector3f DecalSizeMax = FVector3f::ZeroVector;
		/** 데칼 회전 범위(투영 축 기준, 도). 0이면 몬스터 방향으로 정렬한다. */
		float DecalRollRange = 360.f;
		/** 입자 색 RGB를 0~1 무작위로 둔다(머티리얼이 무늬 위치를 고르는 씨앗으로 쓴다). 알파 곡선은 그대로다. */
		bool bRandomColorSeed = false;
		/** 0 이상이면 시스템의 OnceDuration 대신 이 레이어만 이 시간(초) 동안 생성한다(한 번에 끝나는 시스템에서 잔불처럼 오래 남는 레이어용). */
		float OnceDuration = -1.f;
		/** X가 0보다 크면 로컬 XY 평면의 링(반지름 X~Y cm)에서 생긴다. bShell이면 같은 반지름의 구 껍질에서 생긴다. BoxSize보다 먼저 본다. */
		FVector2f RingRadius = FVector2f::ZeroVector;
		bool bShell = false;
		/** 0이 아니면 PointOrigin에서 멀어지는 방향으로 이 속력(cm/s)을 준다. 음수면 그 점으로 빨려 든다. bUseVelocity보다 먼저 본다. */
		FVector2f PointSpeed = FVector2f::ZeroVector;
		FVector3f PointOrigin = FVector3f::ZeroVector;
		/** 입자 처음 색. ColorKeys(밝기 곡선)와 곱해진다. */
		FLinearColor Tint = FLinearColor::White;
		/** 생성 모양을 이만큼(cm) 옮긴다. 바닥에 닿으면 흐려지는(소프트 파티클) 재질을 바닥에서 띄울 때 쓴다. */
		FVector3f SpawnOffset = FVector3f::ZeroVector;
	};

	void SetCurve(FRichCurve& Curve, const TArray<TPair<float, float>>& Keys)
	{
		Curve.Reset();
		for (const TPair<float, float>& Key : Keys)
		{
			Curve.AddKey(Key.Key, Key.Value);
		}
	}

	void SetVectorRange(FNiagaraDistributionRangeVector3& Distribution, const FVector3f& Min, const FVector3f& Max)
	{
		Distribution.Mode = ENiagaraDistributionMode::NonUniformRange;
		Distribution.Min = Min;
		Distribution.Max = Max;
		Distribution.ChannelConstantsAndRanges = { Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z };
	}

	void ApplySpriteLayer(UNiagaraStatelessEmitter& Emitter, const FSpriteLayer& Layer, float Speed, float ToLocal)
	{
		EnableOnly(Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
			UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_AccelerationForce::StaticClass(),
			UNiagaraStatelessModule_Drag::StaticClass(), UNiagaraStatelessModule_CurlNoiseForce::StaticClass(),
			UNiagaraStatelessModule_SpriteRotationRate::StaticClass(), UNiagaraStatelessModule_ScaleColor::StaticClass(),
			UNiagaraStatelessModule_ScaleSpriteSize::StaticClass(), UNiagaraStatelessModule_SpriteFacingAndAlignment::StaticClass(),
			UNiagaraStatelessModule_DecalAttributes::StaticClass() });

		for (int32 Index = 0; Index < Emitter.GetNumSpawnInfos(); ++Index)
		{
			Emitter.GetSpawnInfoByIndex(Index)->bEnabled = false;
		}
		FNiagaraStatelessSpawnInfo& Spawn = *Emitter.GetSpawnInfoByIndex(0);
		Spawn.bEnabled = true;
		Spawn.Type = ENiagaraStatelessSpawnInfoType::Rate;
		Spawn.Rate.InitConstant(Layer.Rate);

		if (UNiagaraStatelessModule_DecalAttributes* const Decal = Get<UNiagaraStatelessModule_DecalAttributes>(Emitter))
		{
			Decal->SetIsModuleEnabled(Layer.bDecal);
			// 데칼은 로컬 X 방향으로 투영하므로 아래(-Z)를 보게 세우고, 투영 축으로 무작위로 돌린다. 크기는 메시 스케일을 받지 않아 월드 cm 그대로 넣는다.
			Decal->bApplyOrientation = true;
			Decal->OrientationCoordinateSpace = ENiagaraCoordinateSpace::Local;
			Decal->Orientation.Mode = ENiagaraDistributionMode::NonUniformRange;
			Decal->Orientation.ChannelConstantsAndRanges = { -90.f, 0.f, -Layer.DecalRollRange * 0.5f, -90.f, 0.f, Layer.DecalRollRange * 0.5f };
			Decal->Orientation.UpdateValuesFromDistribution();
			Decal->bApplySize = true;
			const FVector3f SizeMin = Layer.DecalSizeMin;
			const FVector3f SizeMax = Layer.DecalSizeMax;
			Decal->Size.Mode = ENiagaraDistributionMode::NonUniformRange;
			Decal->Size.ChannelConstantsAndRanges = { SizeMin.X, SizeMin.Y, SizeMin.Z, SizeMax.X, SizeMax.Y, SizeMax.Z };
			Decal->Size.UpdateValuesFromDistribution();
			Decal->bApplyFade = false;
		}

		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(Emitter))
		{
			Init->LifetimeDistribution.InitRange(Layer.Life.X, Layer.Life.Y);
			FNiagaraDistributionRangeVector2& Size = Init->SpriteSizeDistribution;
			const bool bSquare = Layer.SizeMin.X == Layer.SizeMin.Y && Layer.SizeMax.X == Layer.SizeMax.Y;
			Size.Mode = bSquare ? ENiagaraDistributionMode::UniformRange : ENiagaraDistributionMode::NonUniformRange;
			Size.Min = Layer.SizeMin;
			Size.Max = Layer.SizeMax;
			Size.ChannelConstantsAndRanges = bSquare ? TArray<float>{ Layer.SizeMin.X, Layer.SizeMax.X }
				: TArray<float>{ Layer.SizeMin.X, Layer.SizeMin.Y, Layer.SizeMax.X, Layer.SizeMax.Y };
			Init->SpriteRotationDistribution.InitRange(-180.f, 180.f);
			Init->ColorDistribution = FNiagaraDistributionColor(Layer.Tint);
			if (Layer.bRandomColorSeed)
			{
				Init->ColorDistribution.Mode = ENiagaraDistributionMode::NonUniformRange;
				Init->ColorDistribution.ChannelConstantsAndRanges = { 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f };
				Init->ColorDistribution.UpdateValuesFromDistribution();
			}
		}
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(Emitter))
		{
			Shape->TransformOffset = FNiagaraDistributionPosition(Layer.SpawnOffset * ToLocal);
			if (Layer.RingRadius.X > 0.f && Layer.bShell)
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Sphere;
				Shape->SphereRadius.InitRange(Layer.RingRadius.X * ToLocal, Layer.RingRadius.Y * ToLocal);
			}
			else if (Layer.RingRadius.X > 0.f)
			{
				// 링 모양은 반지름을 값 하나(바깥 반지름)만 받고, 안쪽 반지름은 채움 비율로 정한다: 안쪽 = 바깥 x sqrt(1 - 채움).
				const float Outer = FMath::Max(Layer.RingRadius.X, Layer.RingRadius.Y);
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
				Shape->RingRadius.InitConstant(Outer * ToLocal);
				Shape->DiscCoverage.InitConstant(1.f - FMath::Square(Layer.RingRadius.X / Outer));
				Shape->ShapeRotation.InitConstant(FRotator3f::ZeroRotator);
			}
			else if (Layer.BoxSize.IsNearlyZero())
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Sphere;
				Shape->SphereRadius.InitConstant(Layer.SpawnRadius * ToLocal);
			}
			else
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Box;
				Shape->BoxSize.InitConstant(Layer.BoxSize * ToLocal);
			}
		}
		UNiagaraStatelessModule_AddVelocity* const PointVelocity = Layer.PointSpeed.IsNearlyZero() ? nullptr : Get<UNiagaraStatelessModule_AddVelocity>(Emitter);
		if (PointVelocity)
		{
			PointVelocity->VelocityType = ENSM_VelocityType::FromPoint;
			PointVelocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			PointVelocity->PointOrigin = Layer.PointOrigin * ToLocal;
			PointVelocity->PointVelocityDistribution.InitRange(Layer.PointSpeed.X * ToLocal, Layer.PointSpeed.Y * ToLocal);
			PointVelocity->PointVelocityScale.InitConstant(1.f);
		}
		else if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(Emitter))
		{
			FVector3f Min, Max;
			if (Layer.bUseVelocity)
			{
				Min = Layer.VelocityMin * ToLocal;
				Max = Layer.VelocityMax * ToLocal;
			}
			else
			{
				// 로컬 X로 나가는 직선 속도에 옆 퍼짐을 범위로 준다.
				const float Forward = Speed * Layer.SpeedScale.Y;
				Min = FVector3f(Speed * Layer.SpeedScale.X, -Forward * Layer.Spread, -Forward * Layer.Spread);
				Max = FVector3f(Forward, Forward * Layer.Spread, Forward * Layer.Spread);
			}
			Velocity->VelocityType = ENSM_VelocityType::Linear;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			SetVectorRange(Velocity->LinearVelocityDistribution, Min, Max);
			Velocity->LinearVelocityScale.InitConstant(1.f);
		}
		// 뜨거운 것은 위로 말려 올라간다. 월드 방향 힘도 메시 스케일을 받으므로 로컬 단위로 나눈다.
		if (UNiagaraStatelessModule_AccelerationForce* const Rise = Get<UNiagaraStatelessModule_AccelerationForce>(Emitter))
		{
			Rise->SetIsModuleEnabled(Layer.Rise != 0.f);
			Rise->CoordinateSpace = ENiagaraCoordinateSpace::World;
			Rise->AccelerationDistribution.InitConstant(FVector3f(0.f, 0.f, Layer.Rise * ToLocal));
		}
		if (UNiagaraStatelessModule_Drag* const Drag = Get<UNiagaraStatelessModule_Drag>(Emitter))
		{
			Drag->SetIsModuleEnabled(Layer.Drag > 0.f);
			Drag->DragDistribution.InitConstant(Layer.Drag);
		}
		// 난류: 힘은 로컬 단위로 나누고, 주파수는 로컬 공간 기준이라 메시 스케일을 곱한다(월드에서 같은 크기의 소용돌이).
		if (UNiagaraStatelessModule_CurlNoiseForce* const Curl = Get<UNiagaraStatelessModule_CurlNoiseForce>(Emitter))
		{
			Curl->SetIsModuleEnabled(Layer.CurlStrength > 0.f);
			Curl->NoiseStrength = Layer.CurlStrength * ToLocal;
			Curl->NoiseFrequency = Layer.CurlFrequency / FMath::Max(ToLocal, KINDA_SMALL_NUMBER);
		}
		if (UNiagaraStatelessModule_SpriteRotationRate* const Spin = Get<UNiagaraStatelessModule_SpriteRotationRate>(Emitter))
		{
			Spin->SetIsModuleEnabled(!Layer.bFaceUp);
			Spin->RotationRateDistribution.InitRange(-90.f, 90.f);
		}
		if (UNiagaraStatelessModule_SpriteFacingAndAlignment* const Facing = Get<UNiagaraStatelessModule_SpriteFacingAndAlignment>(Emitter))
		{
			Facing->SetIsModuleEnabled(Layer.bFaceUp);
			Facing->bSpriteFacingEnabled = true;
			Facing->bSpriteAlignmentEnabled = false;
			Facing->SpriteFacing.InitConstant(FVector3f::ZAxisVector);
		}
		if (UNiagaraStatelessModule_ScaleColor* const Color = Get<UNiagaraStatelessModule_ScaleColor>(Emitter))
		{
			FNiagaraDistributionColor& Curve = Color->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(4);
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], Layer.ColorKeys);
			}
			SetCurve(Curve.ChannelCurves[3], Layer.AlphaKeys);
			Curve.UpdateValuesFromDistribution();
		}
		if (UNiagaraStatelessModule_ScaleSpriteSize* const Size = Get<UNiagaraStatelessModule_ScaleSpriteSize>(Emitter))
		{
			FNiagaraDistributionVector2& Curve = Size->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(2);
			for (int32 Channel = 0; Channel < 2; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], Layer.SizeKeys);
			}
			Curve.UpdateValuesFromDistribution();
		}
		if (Layer.bDecal)
		{
			// 스프라이트 렌더러를 데칼 렌더러로 바꾼다(다시 구울 때는 있는 데칼 렌더러를 그대로 쓴다).
			UNiagaraDecalRendererProperties* DecalRenderer = nullptr;
			for (UNiagaraRendererProperties* const Renderer : TArray<UNiagaraRendererProperties*>(Emitter.GetRenderers()))
			{
				if (UNiagaraDecalRendererProperties* const Existing = Cast<UNiagaraDecalRendererProperties>(Renderer))
				{
					DecalRenderer = Existing;
				}
				else if (Renderer)
				{
					Emitter.RemoveRenderer(Renderer, FGuid());
				}
			}
			if (!DecalRenderer)
			{
				DecalRenderer = NewObject<UNiagaraDecalRendererProperties>(&Emitter, NAME_None, RF_Transactional);
				Emitter.AddRenderer(DecalRenderer, FGuid());
			}
			DecalRenderer->Material = Layer.Material;
			DecalRenderer->SortOrderHint = Layer.SortOrder;
			return;
		}
		SetSprite(Emitter, Layer.Material, Layer.Alignment);
		for (UNiagaraRendererProperties* const Renderer : Emitter.GetRenderers())
		{
			if (UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Sprite->SortOrderHint = Layer.SortOrder;
				if (Layer.bFaceUp)
				{
					Sprite->FacingMode = ENiagaraSpriteFacingMode::CustomFacingVector;
				}
			}
		}
	}

	/**
	 * 레이어마다 이미터 하나인 경량 시스템을 PackagePath에 만든다(모자란 이미터는 첫 이미터를 복제). 머티리얼이 없는 레이어는 끈다.
	 * Speed는 로컬 +X 기준 속도(월드 cm/s), BoundsMin/Max는 월드 cm의 고정 바운드.
	 */
	UNiagaraSystem* BuildLayeredSystem(const FString& PackagePath, TArrayView<const FSpriteLayer> Layers, float Speed, float OwnerScale,
		const FVector& BoundsMin, const FVector& BoundsMax, float OnceDuration = 0.f)
	{
		bool bCreated = false;
		UNiagaraSystem* const System = LoadOrDuplicateTemplate(PackagePath, bCreated);
		if (!System)
		{
			return nullptr;
		}
		// 위치와 속도는 메시 스케일을 받으므로 로컬 단위로 나눠 넣는다.
		const float ToLocal = 1.f / FMath::Max(OwnerScale, KINDA_SMALL_NUMBER);
		while (System->GetEmitterHandles().Num() < Layers.Num())
		{
			System->DuplicateEmitterHandle(System->GetEmitterHandles()[0], Layers[System->GetEmitterHandles().Num()].Name);
		}
		for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
		{
			FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Index);
			const FSpriteLayer* const Layer = Layers.IsValidIndex(Index) ? &Layers[Index] : nullptr;
			Handle.SetIsEnabled(Layer && Layer->Material, *System, false);
			UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
			if (!Layer || !Emitter || !Layer->Material)
			{
				continue;
			}
			Handle.SetName(Layer->Name, *System);
			ApplySpriteLayer(*Emitter, *Layer, Speed * ToLocal, ToLocal);
			// 일회성: OnceDuration 동안만 생성하고 남은 입자가 수명을 다하면 끝난다. 0이면 컴포넌트가 멈출 때까지 계속 생성한다.
			if (FNiagaraEmitterStateData* const State = GetProtected<FNiagaraEmitterStateData>(*Emitter, TEXT("EmitterState")))
			{
				const float Duration = Layer->OnceDuration >= 0.f ? Layer->OnceDuration : OnceDuration;
				State->LoopBehavior = Duration > 0.f ? ENiagaraLoopBehavior::Once : ENiagaraLoopBehavior::Infinite;
				State->LoopDuration.InitConstant(Duration > 0.f ? Duration : 1.f);
				State->InactiveResponse = ENiagaraEmitterInactiveResponse::Complete;
			}
			if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds")))
			{
				*Bounds = FBox(BoundsMin * ToLocal, BoundsMax * ToLocal);
			}
			Emitter->PostEditChange();
		}
		return Finish(System, bCreated);
	}
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSandstormDustSystem(const FString& PackagePath, UMaterialInterface* Material)
{
	using namespace knightMonsterFX;
	if (!Material) return nullptr;
	FSpriteLayer Fine;
	Fine.Name = TEXT("FineDust"); Fine.Material = Material; Fine.Rate = 160.f;
	Fine.Life = FVector2f(2.f,4.f); Fine.SizeMin = FVector2f(4.f,8.f); Fine.SizeMax = FVector2f(9.f,18.f);
	Fine.BoxSize = FVector3f(20000,20000,4000); Fine.bUseVelocity = true;
	Fine.VelocityMin = Fine.VelocityMax = FVector3f(350,80,0);
	Fine.CurlStrength = 35.f; Fine.CurlFrequency = .001f;
	Fine.ColorKeys = {{0.f,1.f},{1.f,1.f}};
	Fine.AlphaKeys = {{0.f,0.f},{.2f,.32f},{.65f,.32f},{1.f,0.f}};
	Fine.SizeKeys = {{0.f,1.f},{1.f,1.f}};
	FSpriteLayer Wisps = Fine;
	Wisps.Name = TEXT("SoftWisps"); Wisps.Rate = 12.f; Wisps.Life = FVector2f(4.f,6.f);
	Wisps.SizeMin = FVector2f(220.f,140.f); Wisps.SizeMax = FVector2f(520.f,280.f);
	Wisps.AlphaKeys = {{0.f,0.f},{.25f,.12f},{.7f,.12f},{1.f,0.f}};
	Wisps.CurlStrength = 55.f;
	const FSpriteLayer Layers[] = {Fine,Wisps};
	UNiagaraSystem* System = BuildLayeredSystem(PackagePath,Layers,350.f,1.f,FVector(-60000),FVector(60000));
	if (!System) return nullptr;
	auto Parameter = [System](FName Name, const FNiagaraTypeDefinition& Type, auto Value)
	{
		FNiagaraVariable Var(Type,Name); Var.SetValue(Value);
		System->GetExposedParameters().AddParameter(Var);
		System->GetExposedParameters().SetParameterData(Var.GetData(),Var);
	};
	Parameter(TEXT("User.FineRate"),FNiagaraTypeDefinition::GetFloatDef(),160.f);
	Parameter(TEXT("User.WispRate"),FNiagaraTypeDefinition::GetFloatDef(),12.f);
	Parameter(TEXT("User.BoxSize"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(20000,20000,4000));
	Parameter(TEXT("User.WindVelocity"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(350,80,0));
	Parameter(TEXT("User.SizeScale"),FNiagaraTypeDefinition::GetVec2Def(),FVector2f(1.f));
	FNiagaraVariable MaterialVar(FNiagaraTypeDefinition(UMaterialInterface::StaticClass()),TEXT("User.DustMaterial"));
	System->GetExposedParameters().AddParameter(MaterialVar);
	System->GetExposedParameters().SetUObject(Material,MaterialVar);
	auto Bind = [](FNiagaraDistributionBase& D,FName Name,const FNiagaraTypeDefinition& Type)
	{
		D.Mode = ENiagaraDistributionMode::Binding; D.ParameterBinding = FNiagaraVariableBase(Type,Name);
	};
	for (int32 Index=0;Index<System->GetEmitterHandles().Num();++Index)
	{
		UNiagaraStatelessEmitter* E = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!E) continue;
		Bind(E->GetSpawnInfoByIndex(0)->Rate,Index==0?TEXT("User.FineRate"):TEXT("User.WispRate"),FNiagaraTypeDefinition::GetFloatDef());
		Bind(Get<UNiagaraStatelessModule_ShapeLocation>(*E)->BoxSize,TEXT("User.BoxSize"),FNiagaraTypeDefinition::GetVec3Def());
		Bind(Get<UNiagaraStatelessModule_AddVelocity>(*E)->LinearVelocityDistribution,TEXT("User.WindVelocity"),FNiagaraTypeDefinition::GetVec3Def());
		Bind(Get<UNiagaraStatelessModule_ScaleSpriteSize>(*E)->ScaleDistribution,TEXT("User.SizeScale"),FNiagaraTypeDefinition::GetVec2Def());
		Get<UNiagaraStatelessModule_SpriteRotationRate>(*E)->RotationRateDistribution.InitRange(-12.f,12.f);
		for (UNiagaraRendererProperties* R:E->GetRenderers())
			if (UNiagaraSpriteRendererProperties* S=Cast<UNiagaraSpriteRendererProperties>(R)) S->MaterialUserParamBinding.Parameter=MaterialVar;
		E->PostEditChange();
	}
	System->SetFixedBounds(FBox(FVector(-60000),FVector(60000)));
	return Finish(System,false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildBreathSystem(const FString& PackagePath, UMaterialInterface* FireMaterial, UMaterialInterface* CoreMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Reach, float OwnerScale)
{
	using namespace knightMonsterFX;
	if (!FireMaterial)
	{
		return nullptr;
	}
	const FSpriteLayer Layers[] = {
		// 연기: 불줄기를 따라 나가다 끝쯤에서 짙어지고, 넓게 퍼지며 천천히 오른다. 쏘기가 끝난 뒤에도 1~2초 남는다.
		// 불 바로 뒤라 처음엔 붉게 달아 있고, 완전한 검정이 아니라 짙은 회갈색이다.
		{ TEXT("Smoke"), SmokeMaterial, 45.f, {1.4f, 2.f}, {250.f, 250.f}, {400.f, 400.f}, {0.75f, 0.95f}, 0.2f, 350.f, 0.6f, 500.f, 0.002f,
			{ {0.f, 10.f}, {0.35f, 5.f}, {0.6f, 4.f}, {1.f, 4.f} }, { {0.f, 0.f}, {0.35f, 0.f}, {0.5f, 0.5f}, {0.8f, 0.3f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 2.5f} }, ENiagaraSpriteAlignment::Unaligned, 0 },
		// 화염: 불줄기 몸통.
		{ TEXT("Fire"), FireMaterial, 160.f, {0.8f, 1.f}, {150.f, 150.f}, {250.f, 250.f}, {0.8f, 1.f}, 0.12f, 500.f, 0.f, 250.f, 0.003f,
			{ {0.f, 1.f}, {0.5f, 0.75f}, {1.f, 0.25f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.55f, 0.85f}, {1.f, 0.f} },
			{ {0.f, 0.4f}, {0.25f, 1.f}, {1.f, 3.f} }, ENiagaraSpriteAlignment::Unaligned, 1 },
		// 심지: 입 앞 40%쯤까지 가는 흰빛 불. 짧고 밝다.
		{ TEXT("Core"), CoreMaterial, 140.f, {0.3f, 0.45f}, {90.f, 90.f}, {150.f, 150.f}, {0.7f, 0.9f}, 0.06f, 0.f, 0.f, 0.f, 0.f,
			{ {0.f, 1.6f}, {0.5f, 1.2f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} }, ENiagaraSpriteAlignment::Unaligned, 2 },
		// 불씨: 넓게 튀어 흩날리는 작은 불똥. 속도 방향으로 늘인다.
		{ TEXT("Embers"), EmberMaterial, 70.f, {0.8f, 1.4f}, {8.f, 30.f}, {14.f, 60.f}, {0.6f, 1.1f}, 0.35f, 300.f, 0.5f, 600.f, 0.004f,
			{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} },
			{ {0.f, 1.f}, {1.f, 0.6f} }, ENiagaraSpriteAlignment::VelocityAligned, 3 },
	};
	const float Margin = 900.f;
	return BuildLayeredSystem(PackagePath, Layers, Reach, OwnerScale, FVector(-Margin, -Reach * 0.4f - Margin, -Reach * 0.4f - Margin),
		FVector(Reach * 1.2f + Margin, Reach * 0.4f + Margin, Reach * 0.8f + Margin));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildBreathHeatSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial, float Reach, float OwnerScale)
{
	using namespace knightMonsterFX;
	if (!HazeMaterial)
	{
		return nullptr;
	}
	// 불줄기(BuildBreathSystem의 Fire) 안쪽에만 열왜곡이 머물도록 크기·퍼짐·왜곡 범위를 조인다.
	FSpriteLayer Heat{ TEXT("Heat"), HazeMaterial, 28.f, {0.75f, 1.05f}, {220.f, 220.f}, {340.f, 340.f}, {0.65f, 0.9f}, 0.12f, 220.f, 0.f, 110.f, 0.0025f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.12f, 1.f}, {0.55f, 0.7f}, {1.f, 0.f} },
		{ {0.f, 0.5f}, {0.3f, 0.9f}, {1.f, 1.35f} }, ENiagaraSpriteAlignment::Unaligned, 0 };
	const FSpriteLayer Layers[] = { Heat };
	const float Margin = 900.f;
	return BuildLayeredSystem(PackagePath, Layers, Reach, OwnerScale, FVector(-Margin, -Reach * 0.4f - Margin, -Reach * 0.4f - Margin),
		FVector(Reach * 1.2f + Margin, Reach * 0.4f + Margin, Reach * 0.8f + Margin));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildHeatRiseSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial, float Radius, float Height,
	float ActiveTime)
{
	using namespace knightMonsterFX;
	if (!HazeMaterial)
	{
		return nullptr;
	}
	// 바닥 원판 안에서 생겨 천천히 오르며 커지고 흩어진다. 수명 동안 Height쯤 오른다.
	FSpriteLayer Heat{ TEXT("Heat"), HazeMaterial, 12.f, {1.f, 1.6f}, {220.f, 220.f}, {380.f, 380.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 120.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.2f, 1.f}, {0.7f, 0.6f}, {1.f, 0.f} },
		{ {0.f, 0.6f}, {1.f, 1.8f} }, ENiagaraSpriteAlignment::Unaligned, 0 };
	Heat.BoxSize = FVector3f(Radius * 2.f, Radius * 2.f, 40.f);
	Heat.bUseVelocity = true;
	Heat.VelocityMin = FVector3f(-30.f, -30.f, Height / 1.6f);
	Heat.VelocityMax = FVector3f(30.f, 30.f, Height / 1.1f);
	Heat.SpawnOffset = FVector3f(0.f, 0.f, 60.f);
	const FSpriteLayer Layers[] = { Heat };
	const float Spread = Radius + 400.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread, -Spread, -100.f), FVector(Spread, Spread, Height + 600.f), ActiveTime);
}
UNiagaraSystem* UknightMonsterFXBuilder::BuildExhaustBreathSystem(const FString& PackagePath, UMaterialInterface* WispMaterial, FLinearColor Tint,
	float OwnerScale, float BreathRate)
{
	using namespace knightMonsterFX;
	if (!WispMaterial)
	{
		return nullptr;
	}
	// 숨결: 입 앞으로 짧게 뿜어져 아래로 처지며 퍼진다. 한 번 숨에 여러 입자가 겹쳐 나오도록 수명보다 촘촘히 낸다.
	FSpriteLayer Breath{ TEXT("Breath"), WispMaterial, BreathRate * 6.f, {1.f, 1.6f}, {90.f, 90.f}, {160.f, 160.f}, {0.f, 0.f}, 0.f, -40.f, 1.2f, 60.f, 0.006f,
		{ {0.f, 1.f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.1f, 0.55f}, {0.5f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 2.6f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Breath.bUseVelocity = true;
	Breath.VelocityMin = FVector3f(150.f, -60.f, -80.f);
	Breath.VelocityMax = FVector3f(320.f, 60.f, 10.f);
	Breath.SpawnRadius = 25.f;
	Breath.Tint = Tint;
	// 숨 사이사이 흩날리는 작은 물방울·먼지 알갱이.
	FSpriteLayer Motes{ TEXT("Motes"), WispMaterial, BreathRate * 4.f, {0.8f, 1.3f}, {8.f, 8.f}, {18.f, 18.f}, {0.f, 0.f}, 0.f, -120.f, 0.8f, 0.f, 0.f,
		{ {0.f, 1.2f}, {1.f, 0.8f} }, { {0.f, 0.f}, {0.1f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Motes.bUseVelocity = true;
	Motes.VelocityMin = FVector3f(100.f, -80.f, -60.f);
	Motes.VelocityMax = FVector3f(260.f, 80.f, 40.f);
	Motes.SpawnRadius = 30.f;
	Motes.Tint = Tint;
	const FSpriteLayer Layers[] = { Breath, Motes };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, OwnerScale, FVector(-400.f, -500.f, -600.f), FVector(900.f, 500.f, 400.f));
}
UNiagaraSystem* UknightMonsterFXBuilder::BuildBreathChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float OwnerScale)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	// 입 안에서 달아오르는 빛, 콧김처럼 새어 나와 오르는 연기, 입가에서 튀는 작은 불씨. 로컬 +X가 입 앞이다.
	FSpriteLayer Glow{ TEXT("Glow"), GlowMaterial, 60.f, {0.25f, 0.4f}, {140.f, 140.f}, {220.f, 220.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.6f}, {0.5f, 1.f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.2f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Glow.bUseVelocity = true;
	Glow.VelocityMin = FVector3f(20.f, -20.f, -10.f);
	Glow.VelocityMax = FVector3f(80.f, 20.f, 20.f);
	Glow.SpawnRadius = 30.f;

	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 25.f, {1.f, 1.5f}, {150.f, 150.f}, {260.f, 260.f}, {0.f, 0.f}, 0.f, 250.f, 0.8f, 120.f, 0.01f,
		{ {0.f, 8.f}, {0.4f, 4.f}, {1.f, 4.f} }, { {0.f, 0.f}, {0.2f, 0.55f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(40.f, -60.f, 0.f);
	Smoke.VelocityMax = FVector3f(120.f, 60.f, 60.f);
	Smoke.SpawnRadius = 50.f;

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 40.f, {0.5f, 0.9f}, {5.f, 14.f}, {9.f, 26.f}, {0.f, 0.f}, 0.f, 200.f, 0.6f, 200.f, 0.01f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(50.f, -150.f, -50.f);
	Embers.VelocityMax = FVector3f(250.f, 150.f, 200.f);
	Embers.SpawnRadius = 40.f;

	const FSpriteLayer Layers[] = { Smoke, Glow, Embers };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, OwnerScale, FVector(-600.f, -600.f, -400.f), FVector(800.f, 600.f, 900.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildBreathGroundSystem(const FString& PackagePath, UMaterialInterface* FlameMaterial,
	UMaterialInterface* ScorchMaterial, float Length, float Width, float ActiveTime, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial)
{
	using namespace knightMonsterFX;
	if (!FlameMaterial)
	{
		return nullptr;
	}
	// 불줄기가 바닥에 닿는 띠(로컬 X가 앞, Length x Width)에서 짧게 솟는 불길.
	FSpriteLayer Flames{ TEXT("GroundFlames"), FlameMaterial, 70.f, {0.5f, 0.8f}, {160.f, 160.f}, {300.f, 300.f}, {0.f, 0.f}, 0.f, 300.f, 0.f, 200.f, 0.004f,
		{ {0.f, 1.2f}, {0.5f, 0.8f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.5f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Flames.BoxSize = FVector3f(Length, Width, 20.f);
	Flames.bUseVelocity = true;
	Flames.VelocityMin = FVector3f(-80.f, -120.f, 150.f);
	Flames.VelocityMax = FVector3f(200.f, 120.f, 400.f);

	// 빛나는 잔열 자국: 바닥에 투영한 데칼. 불이 지나간 뒤 5초쯤 남아 노란빛 균열이 붉게 식으며 사라진다.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 14.f, {4.5f, 6.f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.5f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.9f}, {0.1f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.BoxSize = FVector3f(Length, Width * 0.8f, 0.f);
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	// 균열 줄무늬가 브레스 방향(로컬 X)을 따라 눕도록 크게 돌리지 않는다.
	Scorch.DecalRollRange = 30.f;
	Scorch.bRandomColorSeed = true;
	Scorch.DecalSizeMin = FVector3f(400.f, 500.f, 500.f);
	Scorch.DecalSizeMax = FVector3f(400.f, 850.f, 850.f);

	FSpriteLayer GroundSmoke{ TEXT("GroundSmoke"), SmokeMaterial, 28.f, {0.75f, 1.25f}, {200.f, 200.f}, {360.f, 360.f}, {0.f, 0.f}, 0.f, 280.f, 0.6f, 180.f, 0.006f,
		{ {0.f, 5.f}, {0.5f, 3.5f}, {1.f, 2.5f} }, { {0.f, 0.f}, {0.15f, 0.48f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.1f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	GroundSmoke.BoxSize = FVector3f(Length, Width * 0.9f, 30.f);
	GroundSmoke.bUseVelocity = true;
	GroundSmoke.VelocityMin = FVector3f(-60.f, -90.f, 120.f);
	GroundSmoke.VelocityMax = FVector3f(140.f, 90.f, 280.f);

	FSpriteLayer GroundEmbers{ TEXT("GroundEmbers"), EmberMaterial, 55.f, {0.4f, 0.75f}, {5.f, 14.f}, {10.f, 28.f}, {0.f, 0.f}, 0.f, 240.f, 0.5f, 220.f, 0.008f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	GroundEmbers.BoxSize = FVector3f(Length, Width, 25.f);
	GroundEmbers.bUseVelocity = true;
	GroundEmbers.VelocityMin = FVector3f(-80.f, -150.f, 200.f);
	GroundEmbers.VelocityMax = FVector3f(220.f, 150.f, 520.f);

	TArray<FSpriteLayer> Layers;
	Layers.Add(Scorch);
	if (SmokeMaterial)
	{
		Layers.Add(GroundSmoke);
	}
	Layers.Add(Flames);
	if (EmberMaterial)
	{
		Layers.Add(GroundEmbers);
	}
	const float Margin = 600.f;
	// 몸에 붙이지 않고 바닥에 스폰하므로 스케일 1(cm 그대로)이고, ActiveTime 동안만 생성하고 스스로 끝난다.
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Length * 0.5f - Margin, -Width * 0.5f - Margin, -300.f),
		FVector(Length * 0.5f + Margin, Width * 0.5f + Margin, 1200.f), ActiveTime);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildFireEruptionSystem(const FString& PackagePath, UMaterialInterface* FireMaterial,
	UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial,
	float Height, float Radius)
{
	using namespace knightMonsterFX;
	if (!FireMaterial)
	{
		return nullptr;
	}
	// 0.35초 동안 한꺼번에 솟고 끝난다. 속도는 수명 동안 Height까지 오르도록 잡는다.
	const float Burst = 0.35f;
	const float RiseSpeed = Height / 0.8f;
	const FVector3f Base(Radius * 2.f, Radius * 2.f, 20.f);

	// 밑동의 흰빛 심지: 짧고 밝게 터진다.
	FSpriteLayer Core{ TEXT("Core"), CoreMaterial, 90.f, {0.25f, 0.4f}, {140.f, 140.f}, {240.f, 240.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.6f}, {0.5f, 1.1f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Core.BoxSize = Base;
	Core.bUseVelocity = true;
	Core.VelocityMin = FVector3f(-100.f, -100.f, RiseSpeed * 0.2f);
	Core.VelocityMax = FVector3f(100.f, 100.f, RiseSpeed * 0.5f);

	// 불기둥: 위로 솟으며 커지고, 위쪽은 노이즈로 흔들리며 깎인다.
	FSpriteLayer Fire{ TEXT("Fire"), FireMaterial, 130.f, {0.6f, 0.9f}, {150.f, 150.f}, {260.f, 260.f}, {0.f, 0.f}, 0.f, 300.f, 0.8f, 300.f, 0.003f,
		{ {0.f, 1.f}, {0.5f, 0.75f}, {1.f, 0.25f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.55f, 0.85f}, {1.f, 0.f} }, { {0.f, 0.4f}, {0.25f, 1.f}, {1.f, 2.4f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Fire.BoxSize = Base;
	Fire.bUseVelocity = true;
	Fire.VelocityMin = FVector3f(-150.f, -150.f, RiseSpeed * 0.6f);
	Fire.VelocityMax = FVector3f(150.f, 150.f, RiseSpeed * 1.3f);

	// 불이 꺼진 뒤 피어오르는 짙은 연기.
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 30.f, {1.4f, 2.f}, {250.f, 250.f}, {400.f, 400.f}, {0.f, 0.f}, 0.f, 200.f, 0.8f, 300.f, 0.002f,
		{ {0.f, 8.f}, {0.35f, 4.f}, {1.f, 4.f} }, { {0.f, 0.f}, {0.3f, 0.f}, {0.45f, 0.45f}, {0.8f, 0.25f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 2.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.BoxSize = Base;
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-100.f, -100.f, RiseSpeed * 0.5f);
	Smoke.VelocityMax = FVector3f(100.f, 100.f, RiseSpeed * 0.9f);

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 80.f, {0.8f, 1.4f}, {8.f, 30.f}, {14.f, 60.f}, {0.f, 0.f}, 0.f, 200.f, 0.6f, 500.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Embers.BoxSize = Base;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-500.f, -500.f, RiseSpeed * 0.6f);
	Embers.VelocityMax = FVector3f(500.f, 500.f, RiseSpeed * 1.6f);

	// 불기둥이 솟은 자리에 남는 잔열 자국. 몇 장을 겹쳐 아무 방향으로 돌린다.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 14.f, {5.f, 7.f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.5f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.9f}, {0.1f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.BoxSize = FVector3f(Radius * 2.f, Radius * 2.f, 0.f);
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	Scorch.bRandomColorSeed = true;
	Scorch.DecalSizeMin = FVector3f(400.f, Radius * 4.f, Radius * 4.f);
	Scorch.DecalSizeMax = FVector3f(400.f, Radius * 7.f, Radius * 7.f);

	const FSpriteLayer Layers[] = { Scorch, Smoke, Fire, Core, Embers };
	const float Spread = Radius + 900.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread, -Spread, -300.f), FVector(Spread, Spread, Height * 2.f + 600.f), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBreathSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial,
	float Reach, float OwnerScale, float OnceDuration)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 불덩이는 빠르게 나가 끌림(Drag)으로 느려지며 커지고, 뜨거운 공기처럼 위로 말려 오른다. 끌림이 있으므로 기준 속도는 Reach보다 크게 잡는다.
	const FSpriteLayer Layers[] = {
		// 그을음: 불길 끝에서 짙어져 넓게 퍼지며 오르는 검은 연기. 쏘기가 끝난 뒤에도 1~2초 남는다.
		{ TEXT("Smoke"), SmokeMaterial, 40.f, {1.4f, 2.f}, {450.f, 450.f}, {700.f, 700.f}, {0.9f, 1.1f}, 0.22f, 380.f, 0.9f, 500.f, 0.002f,
			{ {0.f, 0.08f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.3f, 0.f}, {0.45f, 0.4f}, {0.8f, 0.2f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 1.8f} }, ENiagaraSpriteAlignment::Unaligned, 0 },
		// 불씨 빛: 몸통보다 조금 크고 먼저 그려, 몸통 밖으로 비어져 나온 가장자리만 보인다. 식으면서 빨리 사라진다.
		{ TEXT("Rim"), RimMaterial, 150.f, {0.7f, 0.9f}, {430.f, 430.f}, {650.f, 650.f}, {1.2f, 1.45f}, 0.13f, 260.f, 1.1f, 250.f, 0.003f,
			{ {0.f, 1.f}, {0.5f, 0.7f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.45f, 0.6f}, {1.f, 0.f} },
			{ {0.f, 0.4f}, {0.25f, 1.f}, {1.f, 3.4f} }, ENiagaraSpriteAlignment::Unaligned, 1 },
		// 몸통: 검은 불덩이. 처음엔 옅어 불꽃이 먼저 보이고, 수명 뒤쪽(불길 끝)에서 짙어져 연기 꼬리가 된다.
		{ TEXT("Body"), BodyMaterial, 130.f, {0.75f, 0.95f}, {280.f, 280.f}, {420.f, 420.f}, {1.2f, 1.45f}, 0.12f, 260.f, 1.1f, 250.f, 0.003f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.3f, 0.15f}, {0.55f, 0.75f}, {0.8f, 0.6f}, {1.f, 0.f} },
			{ {0.f, 0.35f}, {0.25f, 0.95f}, {1.f, 3.2f} }, ENiagaraSpriteAlignment::Unaligned, 2 },
		// 불꽃: 몸통 위에 그리는 불씨 색 불길. 불길 앞쪽 절반 이상을 덮고, 뒤로 갈수록 식어 검은 연기에 자리를 내준다.
		{ TEXT("Inner"), RimMaterial, 200.f, {0.5f, 0.7f}, {300.f, 300.f}, {460.f, 460.f}, {1.2f, 1.45f}, 0.11f, 260.f, 1.1f, 250.f, 0.003f,
			{ {0.f, 1.2f}, {0.6f, 0.8f}, {1.f, 0.4f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.55f, 0.75f}, {1.f, 0.f} },
			{ {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 2.8f} }, ENiagaraSpriteAlignment::Unaligned, 3 },
		// 뜨거운 속: 입에서 불길 앞쪽 3분의 1쯤까지 밝게 달아오른다.
		{ TEXT("Core"), CoreMaterial, 150.f, {0.3f, 0.45f}, {200.f, 200.f}, {330.f, 330.f}, {0.95f, 1.15f}, 0.08f, 0.f, 0.3f, 0.f, 0.f,
			{ {0.f, 1.4f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.08f, 1.f}, {0.6f, 0.7f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} }, ENiagaraSpriteAlignment::Unaligned, 4 },
		// 불티: 넓게 튀어 흩날린다. 속도 방향으로 늘인다.
		{ TEXT("Embers"), EmberMaterial, 30.f, {0.8f, 1.4f}, {6.f, 16.f}, {10.f, 30.f}, {0.7f, 1.2f}, 0.35f, 250.f, 0.5f, 600.f, 0.004f,
			{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} },
			{ {0.f, 1.f}, {1.f, 0.6f} }, ENiagaraSpriteAlignment::VelocityAligned, 5 },
	};
	const float Margin = 900.f;
	return BuildLayeredSystem(PackagePath, Layers, Reach, OwnerScale, FVector(-Margin, -Reach * 0.5f - Margin, -Reach * 0.6f - Margin),
		FVector(Reach * 1.3f + Margin, Reach * 0.5f + Margin, Reach * 0.8f + Margin), OnceDuration);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkFlameStreamSystem(const FString& PackagePath, UMaterialInterface* FlameMaterial,
	UMaterialInterface* InnerMaterial, UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial,
	float Reach, float OwnerScale, float OnceDuration, int32 Columns, int32 Rows)
{
	using namespace knightMonsterFX;
	if (!FlameMaterial)
	{
		return nullptr;
	}
	// 잔열 브레스와 같은 짜임에 흑관 덩치(약 1.8배)와 흑염 색을 입힌다. 플립북 칸 안의 불꽃은 칸보다 작아서 스프라이트를 크게 둔다.
	const FSpriteLayer Layers[] = {
		// 그을음: 불길 끝에서 늦게 짙어져 넓게 퍼지며 오른다.
		{ TEXT("Smoke"), SmokeMaterial, 40.f, {1.4f, 2.f}, {360.f, 360.f}, {560.f, 560.f}, {0.75f, 0.95f}, 0.22f, 380.f, 0.6f, 500.f, 0.002f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.4f, 0.f}, {0.55f, 0.25f}, {0.8f, 0.14f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 2.5f} }, ENiagaraSpriteAlignment::Unaligned, 0 },
		// 검은 불 몸통: 넓게 퍼지며 나가 3배로 부풀고 위로 피어오른다.
		{ TEXT("Fire"), FlameMaterial, 170.f, {0.8f, 1.f}, {340.f, 340.f}, {520.f, 520.f}, {0.8f, 1.f}, 0.2f, 500.f, 0.f, 300.f, 0.003f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.55f, 0.85f}, {1.f, 0.f} },
			{ {0.f, 0.4f}, {0.25f, 1.f}, {1.f, 3.f} }, ENiagaraSpriteAlignment::Unaligned, 1 },
		// 보라 속불: 몸통 앞쪽 절반에서 비치고 뒤로 갈수록 식는다.
		{ TEXT("Inner"), InnerMaterial, 110.f, {0.5f, 0.7f}, {280.f, 280.f}, {420.f, 420.f}, {0.8f, 1.f}, 0.16f, 420.f, 0.f, 250.f, 0.003f,
			{ {0.f, 1.f}, {0.6f, 0.8f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.5f, 0.7f}, {1.f, 0.f} },
			{ {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 2.6f} }, ENiagaraSpriteAlignment::Unaligned, 2 },
		// 심지: 입 앞 4분의 1쯤에서만 짧게 달아오른다(길게 깔리면 레이저처럼 보인다).
		{ TEXT("Core"), CoreMaterial, 120.f, {0.18f, 0.26f}, {160.f, 160.f}, {260.f, 260.f}, {0.7f, 0.9f}, 0.08f, 0.f, 0.f, 0.f, 0.f,
			{ {0.f, 1.f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.08f, 1.f}, {0.5f, 0.6f}, {1.f, 0.f} },
			{ {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} }, ENiagaraSpriteAlignment::Unaligned, 3 },
		// 불티: 넓게 튀어 흩날린다.
		{ TEXT("Embers"), EmberMaterial, 50.f, {0.8f, 1.4f}, {8.f, 22.f}, {14.f, 40.f}, {0.6f, 1.1f}, 0.35f, 300.f, 0.5f, 600.f, 0.004f,
			{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} },
			{ {0.f, 1.f}, {1.f, 0.6f} }, ENiagaraSpriteAlignment::VelocityAligned, 4 },
	};
	const float Margin = 1200.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, Reach, OwnerScale, FVector(-Margin, -Reach * 0.5f - Margin, -Reach * 0.5f - Margin),
		FVector(Reach * 1.3f + Margin, Reach * 0.5f + Margin, Reach + Margin), OnceDuration);
	SetLayerFlipbook(System, TEXT("Fire"), FlameMaterial, Columns, Rows);
	if (InnerMaterial)
	{
		SetLayerFlipbook(System, TEXT("Inner"), InnerMaterial, Columns, Rows);
	}
	return System;
}

bool UknightMonsterFXBuilder::SetLayerFlipbook(UNiagaraSystem* System, FName LayerName, UMaterialInterface* Material, int32 Columns, int32 Rows,
	float ColorScale, float AlphaScale, float SizeScale)
{
	using namespace knightMonsterFX;
	if (!System || !Material || Columns < 1 || Rows < 1)
	{
		return false;
	}
	bool bChanged = false;
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Index);
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter || Handle.GetName() != LayerName)
		{
			continue;
		}
		for (UNiagaraRendererProperties* const Renderer : Emitter->GetRenderers())
		{
			if (UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Sprite->Material = Material;
				Sprite->SubImageSize = FVector2D(Columns, Rows);
				Sprite->bSubImageBlend = true;
			}
		}
		if (UNiagaraStatelessModule_SubUVAnimation* const SubUV = Get<UNiagaraStatelessModule_SubUVAnimation>(*Emitter))
		{
			SubUV->SetIsModuleEnabled(true);
			SubUV->NumFrames = Columns * Rows;
			SubUV->AnimationMode = ENSMSubUVAnimation_Mode::Linear;
		}
		// 플립북 칸 안에서 불꽃이 차지하는 부분이 작으면 같은 크기에서 불이 작게 보이므로 처음 크기를 키운다.
		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter); Init && SizeScale != 1.f)
		{
			FNiagaraDistributionRangeVector2& Size = Init->SpriteSizeDistribution;
			Size.Min *= SizeScale;
			Size.Max *= SizeScale;
			for (float& Value : Size.ChannelConstantsAndRanges)
			{
				Value *= SizeScale;
			}
		}
		if (UNiagaraStatelessModule_ScaleColor* const Color = Get<UNiagaraStatelessModule_ScaleColor>(*Emitter))
		{
			FNiagaraDistributionColor& Curve = Color->ScaleDistribution;
			for (int32 Channel = 0; Channel < Curve.ChannelCurves.Num(); ++Channel)
			{
				const float Scale = Channel < 3 ? ColorScale : AlphaScale;
				for (auto It = Curve.ChannelCurves[Channel].GetKeyHandleIterator(); It; ++It)
				{
					Curve.ChannelCurves[Channel].GetKey(*It).Value *= Scale;
				}
			}
			Curve.UpdateValuesFromDistribution();
		}
		Emitter->PostEditChange();
		bChanged = true;
	}
	if (bChanged)
	{
		Finish(System, false);
	}
	return bChanged;
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBreathChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float OwnerScale)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	FSpriteLayer Glow{ TEXT("Glow"), GlowMaterial, 50.f, {0.25f, 0.4f}, {120.f, 120.f}, {200.f, 200.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.6f}, {0.5f, 1.f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.2f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Glow.bUseVelocity = true;
	Glow.VelocityMin = FVector3f(10.f, -15.f, -10.f);
	Glow.VelocityMax = FVector3f(60.f, 15.f, 15.f);
	Glow.SpawnRadius = 30.f;

	// 입가로 새어 나와 오르는 검은 연기(그을음 색).
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 30.f, {1.f, 1.6f}, {140.f, 140.f}, {240.f, 240.f}, {0.f, 0.f}, 0.f, 260.f, 0.8f, 120.f, 0.01f,
		{ {0.f, 0.08f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.2f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.6f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(30.f, -70.f, 0.f);
	Smoke.VelocityMax = FVector3f(120.f, 70.f, 80.f);
	Smoke.SpawnRadius = 60.f;

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 30.f, {0.5f, 0.9f}, {5.f, 14.f}, {9.f, 26.f}, {0.f, 0.f}, 0.f, 200.f, 0.6f, 200.f, 0.01f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(50.f, -150.f, -50.f);
	Embers.VelocityMax = FVector3f(250.f, 150.f, 200.f);
	Embers.SpawnRadius = 40.f;

	const FSpriteLayer Layers[] = { Smoke, Glow, Embers };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, OwnerScale, FVector(-600.f, -600.f, -400.f), FVector(800.f, 600.f, 900.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBreathGroundSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* LingerMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial,
	UMaterialInterface* ScorchMaterial, float Length, float Width, float RollTime, float LingerTime, float SmokeAmount)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 바닥을 따라 앞으로 쓸려 가는 불덩이. 띠 안에서 생겨 앞으로 미끄러지며 커진다(불씨 빛을 먼저, 검은 몸통을 위에).
	const FVector3f RollBox(Length * 0.5f, Width * 0.7f, 40.f);
	FSpriteLayer RollRim{ TEXT("RollRim"), RimMaterial, 90.f, {0.8f, 1.1f}, {420.f, 420.f}, {620.f, 620.f}, {0.f, 0.f}, 0.f, 200.f, 1.2f, 250.f, 0.003f,
		{ {0.f, 1.f}, {0.5f, 0.6f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.45f, 0.55f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 2.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	RollRim.BoxSize = RollBox;
	RollRim.bUseVelocity = true;
	RollRim.VelocityMin = FVector3f(700.f, -250.f, 40.f);
	RollRim.VelocityMax = FVector3f(1500.f, 250.f, 220.f);
	RollRim.OnceDuration = RollTime;

	FSpriteLayer RollBody = RollRim;
	RollBody.Name = TEXT("RollBody");
	RollBody.Material = BodyMaterial;
	RollBody.Rate = 110.f;
	RollBody.SizeMin = FVector2f(380.f, 380.f);
	RollBody.SizeMax = FVector2f(560.f, 560.f);
	RollBody.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	RollBody.AlphaKeys = { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.85f}, {1.f, 0.f} };
	RollBody.SortOrder = 2;

	// 잔불 밑동의 불씨 빛: 바닥에 붙어 거의 오르지 않는다.
	const FVector3f StripBox(Length, Width * 0.6f, 20.f);
	FSpriteLayer LingerGlow{ TEXT("LingerGlow"), RimMaterial, 26.f, {0.6f, 0.9f}, {150.f, 150.f}, {240.f, 240.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.8f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.2f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.7f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	LingerGlow.BoxSize = StripBox;
	LingerGlow.bUseVelocity = true;
	LingerGlow.VelocityMin = FVector3f(-20.f, -20.f, 10.f);
	LingerGlow.VelocityMax = FVector3f(20.f, 20.f, 50.f);
	LingerGlow.OnceDuration = LingerTime;

	// 낮게 일렁이는 검은 잔불.
	FSpriteLayer Linger{ TEXT("Linger"), LingerMaterial, 60.f, {0.5f, 0.8f}, {160.f, 160.f}, {300.f, 300.f}, {0.f, 0.f}, 0.f, 200.f, 0.f, 150.f, 0.006f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.5f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Linger.BoxSize = StripBox;
	Linger.bUseVelocity = true;
	Linger.VelocityMin = FVector3f(-40.f, -40.f, 80.f);
	Linger.VelocityMax = FVector3f(40.f, 40.f, 220.f);
	Linger.OnceDuration = LingerTime;

	// 잔불에서 오르는 그을음.
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 10.f, {1.6f, 2.4f}, {260.f, 260.f}, {420.f, 420.f}, {0.f, 0.f}, 0.f, 120.f, 0.5f, 200.f, 0.003f,
		{ {0.f, 0.08f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.2f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.4f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.BoxSize = StripBox;
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-40.f, -40.f, 120.f);
	Smoke.VelocityMax = FVector3f(80.f, 40.f, 260.f);
	Smoke.OnceDuration = LingerTime;

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 70.f, {0.6f, 1.1f}, {8.f, 24.f}, {14.f, 48.f}, {0.f, 0.f}, 0.f, 0.f, 0.4f, 300.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Embers.BoxSize = RollBox;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-200.f, -400.f, 300.f);
	Embers.VelocityMax = FVector3f(900.f, 400.f, 900.f);
	Embers.OnceDuration = RollTime;

	// 그을음 자국: 불길 띠를 따라 투영한다. 잔불보다 조금 더 남는다.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 14.f, {LingerTime + 1.f, LingerTime + 2.5f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.9f}, {0.1f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.BoxSize = FVector3f(Length, Width * 0.7f, 0.f);
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	Scorch.DecalRollRange = 30.f;
	Scorch.bRandomColorSeed = true;
	Scorch.DecalSizeMin = FVector3f(400.f, 500.f, 500.f);
	Scorch.DecalSizeMax = FVector3f(400.f, 850.f, 850.f);
	Scorch.OnceDuration = RollTime;

	// 연기와 검은 불 몸통의 양. 낮추면 불씨 빛(RollRim·LingerGlow)이 더 드러난다.
	const float Amount = FMath::Clamp(SmokeAmount, 0.f, 1.f);
	Smoke.Rate *= Amount;
	RollBody.Rate *= FMath::Lerp(0.35f, 1.f, Amount);
	const FSpriteLayer Layers[] = { Scorch, Smoke, RollRim, LingerGlow, RollBody, Linger, Embers };
	const float Margin = 900.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Length - Margin, -Width - Margin, -300.f),
		FVector(Length * 1.5f + Margin, Width + Margin, 1500.f), RollTime);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkFireballSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 경량 이미터는 붙은 투사체와 함께 움직이므로, 입자를 뒤(-X)로 흘려 보내 꼬리를 만든다. 꼬리 길이 = 뒤로 가는 속도 x 수명.
	FSpriteLayer Body{ TEXT("Body"), BodyMaterial, 90.f, {0.3f, 0.45f}, {Radius * 1.4f, Radius * 1.4f}, {Radius * 2.1f, Radius * 2.1f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 150.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Body.bUseVelocity = true;
	Body.VelocityMin = FVector3f(-1300.f, -120.f, -60.f);
	Body.VelocityMax = FVector3f(-400.f, 120.f, 160.f);
	Body.SpawnRadius = Radius * 0.5f;

	FSpriteLayer Rim = Body;
	Rim.Name = TEXT("Rim");
	Rim.Material = RimMaterial;
	Rim.Rate = 80.f;
	Rim.SizeMin = FVector2f(Radius * 1.7f, Radius * 1.7f);
	Rim.SizeMax = FVector2f(Radius * 2.5f, Radius * 2.5f);
	Rim.ColorKeys = { {0.f, 1.f}, {1.f, 0.4f} };
	Rim.AlphaKeys = { {0.f, 0.f}, {0.06f, 1.f}, {0.45f, 0.5f}, {1.f, 0.f} };
	Rim.SortOrder = 1;

	// 머리 쪽의 뜨거운 속. 거의 따라붙어 짧게 깜빡인다.
	FSpriteLayer Core{ TEXT("Core"), CoreMaterial, 50.f, {0.12f, 0.2f}, {Radius * 1.1f, Radius * 1.1f}, {Radius * 1.5f, Radius * 1.5f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.2f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.15f, 0.9f}, {1.f, 0.f} }, { {0.f, 0.7f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Core.bUseVelocity = true;
	Core.VelocityMin = FVector3f(-250.f, -40.f, -40.f);
	Core.VelocityMax = FVector3f(0.f, 40.f, 40.f);
	Core.SpawnRadius = Radius * 0.2f;

	// 지나간 자리에 남는 검은 그을음 꼬리.
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 30.f, {0.8f, 1.2f}, {Radius * 1.4f, Radius * 1.4f}, {Radius * 2.2f, Radius * 2.2f}, {0.f, 0.f}, 0.f, 150.f, 0.6f, 200.f, 0.003f,
		{ {0.f, 0.08f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.15f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-700.f, -80.f, 0.f);
	Smoke.VelocityMax = FVector3f(-250.f, 80.f, 120.f);
	Smoke.SpawnRadius = Radius * 0.5f;

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 40.f, {0.4f, 0.8f}, {8.f, 22.f}, {14.f, 44.f}, {0.f, 0.f}, 0.f, 0.f, 0.4f, 300.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-1200.f, -400.f, -300.f);
	Embers.VelocityMax = FVector3f(-300.f, 400.f, 400.f);
	Embers.SpawnRadius = Radius * 0.5f;

	const FSpriteLayer Layers[] = { Smoke, Rim, Body, Core, Embers };
	const float Margin = Radius * 4.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-1500.f - Margin, -Margin, -Margin), FVector(Margin, Margin, Margin + 300.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkFireballImpactSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial,
	UMaterialInterface* ScorchMaterial, float Radius, float SmokeAmount)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 0.15초 동안 사방으로 터지는 검은 불덩이와 그 뒤로 비어져 나오는 불씨 빛.
	const float Burst = 0.15f;
	const float Speed = Radius * 2.5f;
	FSpriteLayer Body{ TEXT("Body"), BodyMaterial, 160.f, {0.5f, 0.8f}, {Radius * 0.7f, Radius * 0.7f}, {Radius * 1.1f, Radius * 1.1f}, {0.f, 0.f}, 0.f, 150.f, 2.f, 200.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.4f}, {0.25f, 1.f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Body.bUseVelocity = true;
	Body.VelocityMin = FVector3f(-Speed, -Speed, -Speed * 0.2f);
	Body.VelocityMax = FVector3f(Speed, Speed, Speed);
	Body.SpawnRadius = Radius * 0.2f;
	Body.OnceDuration = Burst;

	FSpriteLayer Rim = Body;
	Rim.Name = TEXT("Rim");
	Rim.Material = RimMaterial;
	Rim.Rate = 120.f;
	Rim.Life = FVector2f(0.35f, 0.55f);
	Rim.SizeMin = FVector2f(Radius * 0.9f, Radius * 0.9f);
	Rim.SizeMax = FVector2f(Radius * 1.4f, Radius * 1.4f);
	Rim.ColorKeys = { {0.f, 1.f}, {1.f, 0.4f} };
	Rim.SortOrder = 1;

	// 가운데서 한 번 번쩍이는 뜨거운 속.
	FSpriteLayer Core{ TEXT("Core"), CoreMaterial, 60.f, {0.15f, 0.25f}, {Radius * 0.9f, Radius * 0.9f}, {Radius * 1.3f, Radius * 1.3f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.4f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Core.bUseVelocity = true;
	Core.VelocityMin = FVector3f(-100.f, -100.f, 0.f);
	Core.VelocityMax = FVector3f(100.f, 100.f, 200.f);
	Core.SpawnRadius = Radius * 0.2f;
	Core.OnceDuration = Burst;

	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 40.f, {1.2f, 1.8f}, {Radius * 0.9f, Radius * 0.9f}, {Radius * 1.4f, Radius * 1.4f}, {0.f, 0.f}, 0.f, 200.f, 0.8f, 200.f, 0.003f,
		{ {0.f, 0.08f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.2f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.2f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-Speed * 0.4f, -Speed * 0.4f, 100.f);
	Smoke.VelocityMax = FVector3f(Speed * 0.4f, Speed * 0.4f, Speed * 0.6f);
	Smoke.SpawnRadius = Radius * 0.3f;
	Smoke.OnceDuration = Burst * 2.f;

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 90.f, {0.5f, 1.f}, {4.f, 10.f}, {8.f, 20.f}, {0.f, 0.f}, 0.f, -600.f, 0.5f, 300.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-Speed * 1.6f, -Speed * 1.6f, 200.f);
	Embers.VelocityMax = FVector3f(Speed * 1.6f, Speed * 1.6f, Speed * 2.f);
	Embers.SpawnRadius = Radius * 0.2f;
	Embers.OnceDuration = Burst;

	// 터진 자리에 남는 그을음 자국 한 장.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 10.f, {4.f, 5.f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.9f}, {0.1f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	Scorch.bRandomColorSeed = true;
	Scorch.SpawnRadius = 1.f;
	Scorch.DecalSizeMin = FVector3f(400.f, Radius * 1.6f, Radius * 1.6f);
	Scorch.DecalSizeMax = FVector3f(400.f, Radius * 2.2f, Radius * 2.2f);
	Scorch.OnceDuration = 0.1f;

	// 연기와 검은 불 몸통의 양. 낮추면 불씨 빛(Rim·Core)이 더 드러난다.
	const float Amount = FMath::Clamp(SmokeAmount, 0.f, 1.f);
	Smoke.Rate *= Amount;
	Body.Rate *= FMath::Lerp(0.35f, 1.f, Amount);
	const FSpriteLayer Layers[] = { Scorch, Smoke, Rim, Body, Core, Embers };
	const float Margin = Radius * 4.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Margin), FVector(Margin, Margin, Margin * 2.f), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildFootDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, float Radius,
	FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	// 발바닥 둘레에서 바닥을 따라 옆으로 밀려 나갔다가 금방 멈추고 살짝 피어오른다. 공격 땅울림보다 훨씬 작고 옅게.
	FSpriteLayer Puff{ TEXT("Puff"), SmokeMaterial, 360.f, {0.9f, 1.5f}, {Radius * 0.45f, Radius * 0.45f}, {Radius * 0.8f, Radius * 0.8f}, {0.f, 0.f}, 0.f, 45.f, 3.5f, 30.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.08f, 0.9f}, {0.4f, 0.6f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.2f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	// 연기 재질은 바닥에 닿은 부분이 흐려지므로 스프라이트 반지름만큼 띄워서 생긴다.
	Puff.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.35f);
	Puff.RingRadius = FVector2f(Radius * 0.15f, Radius * 0.35f);
	Puff.PointSpeed = FVector2f(Radius * 2.f, Radius * 3.5f);
	Puff.PointOrigin = FVector3f(0.f, 0.f, Radius * 0.2f);
	Puff.Tint = Tint;
	Puff.OnceDuration = 0.06f;

	// 발밑에서 튀는 잔 흙 알갱이.
	FSpriteLayer Grit{ TEXT("Grit"), SmokeMaterial, 400.f, {0.35f, 0.6f}, {Radius * 0.05f, Radius * 0.05f}, {Radius * 0.1f, Radius * 0.1f}, {0.f, 0.f}, 0.f, -900.f, 1.f, 0.f, 0.f,
		{ {0.f, 0.7f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.1f, 0.8f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Grit.RingRadius = FVector2f(Radius * 0.1f, Radius * 0.3f);
	Grit.PointSpeed = FVector2f(Radius * 1.5f, Radius * 3.f);
	Grit.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.1f);
	Grit.PointOrigin = FVector3f(0.f, 0.f, -Radius * 0.3f);
	Grit.Tint = Tint;
	Grit.OnceDuration = 0.04f;

	const FSpriteLayer Layers[] = { Puff, Grit };
	const float Margin = Radius * 4.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -100.f), FVector(Margin, Margin, Margin), 0.06f);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRunKickSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial,
	UMaterialInterface* ChunkMaterial, UMaterialInterface* EmberMaterial, float Radius, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.05f;
	const FVector3f Foot(Radius * 0.5f, Radius * 0.6f, Radius * 0.1f);

	// 뒤로 차여 낮게 밀려 나가다 피어오르는 흙먼지. 바닥에 닿으면 흐려지는 재질이라 띄워서 낸다.
	FSpriteLayer Puff{ TEXT("Puff"), SmokeMaterial, 500.f, {0.8f, 1.4f}, {Radius * 0.4f, Radius * 0.4f}, {Radius * 0.8f, Radius * 0.8f}, {0.f, 0.f}, 0.f, 40.f, 3.f, 30.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.06f, 0.85f}, {0.4f, 0.55f}, {1.f, 0.f} }, { {0.f, 0.45f}, {0.3f, 1.1f}, {1.f, 1.9f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Puff.BoxSize = Foot;
	Puff.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.3f);
	Puff.bUseVelocity = true;
	Puff.VelocityMin = FVector3f(Radius * 1.5f, -Radius * 1.2f, Radius * 0.2f);
	Puff.VelocityMax = FVector3f(Radius * 4.5f, Radius * 1.2f, Radius * 1.5f);
	Puff.Tint = Tint;
	Puff.OnceDuration = Burst;

	// 포물선으로 떨어지는 흙덩이(어두운 알갱이).
	const FLinearColor Clod = Tint * 0.55f;
	FSpriteLayer Clods{ TEXT("Clods"), SmokeMaterial, 700.f, {0.5f, 0.85f}, {Radius * 0.06f, Radius * 0.06f}, {Radius * 0.14f, Radius * 0.14f}, {0.f, 0.f}, 0.f, -1400.f, 0.6f, 0.f, 0.f,
		{ {0.f, 0.6f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.8f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Clods.BoxSize = Foot;
	Clods.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.1f);
	Clods.bUseVelocity = true;
	Clods.VelocityMin = FVector3f(Radius * 2.f, -Radius * 1.2f, Radius * 2.f);
	Clods.VelocityMax = FVector3f(Radius * 5.f, Radius * 1.2f, Radius * 4.5f);
	Clods.Tint = Clod;
	Clods.OnceDuration = Burst;

	TArray<FSpriteLayer> Layers = { Puff, Clods };

	// 속도 방향으로 늘인 잔돌: 빠르게 튀어 나가 떨어진다.
	if (ChunkMaterial)
	{
		FSpriteLayer Chips{ TEXT("Chips"), ChunkMaterial, 500.f, {0.35f, 0.6f}, {Radius * 0.02f, Radius * 0.08f}, {Radius * 0.04f, Radius * 0.18f}, {0.f, 0.f}, 0.f, -1600.f, 0.4f, 0.f, 0.f,
			{ {0.f, 0.7f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.9f} },
			ENiagaraSpriteAlignment::VelocityAligned, 2 };
		Chips.BoxSize = Foot;
		Chips.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.1f);
		Chips.bUseVelocity = true;
		Chips.VelocityMin = FVector3f(Radius * 3.f, -Radius * 1.5f, Radius * 1.5f);
		Chips.VelocityMax = FVector3f(Radius * 7.f, Radius * 1.5f, Radius * 4.f);
		Chips.Tint = Clod;
		Chips.OnceDuration = Burst;
		Layers.Add(Chips);
	}
	// 분노: 디딘 자리에서 위로 날리는 불씨.
	if (EmberMaterial)
	{
		FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 400.f, {0.5f, 1.f}, {Radius * 0.03f, Radius * 0.03f}, {Radius * 0.06f, Radius * 0.06f}, {0.f, 0.f}, 0.f, 120.f, 1.5f, 60.f, 0.01f,
			{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.7f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
			ENiagaraSpriteAlignment::Unaligned, 3 };
		Embers.BoxSize = Foot;
		Embers.SpawnOffset = FVector3f(0.f, 0.f, Radius * 0.1f);
		Embers.bUseVelocity = true;
		Embers.VelocityMin = FVector3f(Radius * 0.5f, -Radius * 0.8f, Radius * 1.f);
		Embers.VelocityMax = FVector3f(Radius * 2.f, Radius * 0.8f, Radius * 3.f);
		Embers.OnceDuration = Burst;
		Layers.Add(Embers);
	}
	const float Margin = Radius * 8.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Radius * 2.f, -Margin, -Radius), FVector(Margin, Margin, Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildWingGustDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial,
	float Radius, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.08f;
	const float Low = Radius * 0.1f;
	// 먼지 막: 바람이 땅을 때린 둘레에서 바닥을 따라 바깥으로 세게 밀려 나가다 멈추고, 천천히 퍼지며 사라진다.
	FSpriteLayer Sheet{ TEXT("Sheet"), SmokeMaterial, 2600.f, {1.2f, 2.f}, {Radius * 0.3f, Radius * 0.3f}, {Radius * 0.6f, Radius * 0.6f}, {0.f, 0.f}, 0.f, 25.f, 2.2f, 40.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.85f} }, { {0.f, 0.f}, {0.05f, 0.85f}, {0.45f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.25f, 1.1f}, {1.f, 1.9f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	// 연기 재질은 바닥에 닿은 부분이 흐려지므로 띄워서 생기고, 같은 높이에서 바깥으로 민다(위아래로 흩어지지 않게).
	Sheet.SpawnOffset = FVector3f(0.f, 0.f, Low);
	Sheet.RingRadius = FVector2f(Radius * 0.15f, Radius * 0.45f);
	Sheet.PointSpeed = FVector2f(Radius * 2.4f, Radius * 4.2f);
	Sheet.PointOrigin = FVector3f(0.f, 0.f, Low);
	Sheet.Tint = Tint;
	Sheet.OnceDuration = Burst;

	// 바람에 쓸려 튀는 잔 흙 알갱이.
	FSpriteLayer Grit{ TEXT("Grit"), SmokeMaterial, 1400.f, {0.4f, 0.8f}, {Radius * 0.012f, Radius * 0.012f}, {Radius * 0.03f, Radius * 0.03f}, {0.f, 0.f}, 0.f, -900.f, 0.6f, 0.f, 0.f,
		{ {0.f, 0.7f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.08f, 0.9f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Grit.SpawnOffset = FVector3f(0.f, 0.f, Low * 0.3f);
	Grit.RingRadius = FVector2f(Radius * 0.15f, Radius * 0.5f);
	Grit.PointSpeed = FVector2f(Radius * 1.5f, Radius * 3.f);
	Grit.PointOrigin = FVector3f(0.f, 0.f, -Low);
	Grit.Tint = Tint;
	Grit.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Sheet, Grit };
	const float Margin = Radius * 6.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Radius * 2.f), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildPawSlamEnergySystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* GlowMaterial, bool bRelease)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial || !GlowMaterial)
	{
		return nullptr;
	}

	// 발이 정점에 있는 동안 바깥에서 안으로 흐르고, 하강하는 순간 중심에서 한 번 터진다.
	FSpriteLayer Threads{ TEXT("Threads"), StrandMaterial, 120.f, {0.22f, 0.32f}, {3.f, 30.f}, {7.f, 62.f}, {0.f, 0.f},
		0.f, 0.f, 0.f, 0.f, 0.f, {{0.f, 0.65f}, {0.7f, 1.f}, {1.f, 0.5f}},
		{{0.f, 0.f}, {0.12f, 0.85f}, {0.76f, 0.95f}, {1.f, 0.f}}, {{0.f, 0.6f}, {0.45f, 1.f}, {1.f, 0.55f}},
		ENiagaraSpriteAlignment::VelocityAligned, 1 };
	Threads.bShell = true;
	Threads.RingRadius = FVector2f(90.f, 154.f);
	Threads.PointSpeed = FVector2f(-470.f, -390.f);
	Threads.Tint = FLinearColor(0.36f, 0.055f, 0.68f);
	if (bRelease)
	{
		Threads.Rate = 360.f;
		Threads.Life = FVector2f(0.12f, 0.21f);
		Threads.RingRadius = FVector2f(22.f, 48.f);
		Threads.PointSpeed = FVector2f(780.f, 1120.f);
		Threads.SizeMax = FVector2f(9.f, 90.f);
	}

	FSpriteLayer Glow = Threads;
	Glow.Name = TEXT("Glow");
	Glow.Material = GlowMaterial;
	Glow.Alignment = ENiagaraSpriteAlignment::Unaligned;
	Glow.SortOrder = 0;
	Glow.Rate = bRelease ? 110.f : 45.f;
	Glow.SizeMin = FVector2f(38.f, 38.f);
	Glow.SizeMax = FVector2f(78.f, 78.f);
	Glow.Tint = FLinearColor(0.17f, 0.015f, 0.34f);
	Glow.RingRadius *= 0.6f;
	Glow.PointSpeed *= 0.6f;
	const FSpriteLayer Layers[] = { Glow, Threads };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-360.f), FVector(360.f), bRelease ? 0.055f : 0.50f);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildWingInhaleDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial,
	float Radius, float Duration, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	const float Low = Radius * 0.06f;
	// 바깥 둘레 바닥에서 옅은 흙먼지가 일어 가운데로 끌려 들어간다(가운데 닿기 전에 사라진다).
	FSpriteLayer Draw{ TEXT("Draw"), SmokeMaterial, 260.f, {0.5f, 0.75f}, {Radius * 0.12f, Radius * 0.12f}, {Radius * 0.22f, Radius * 0.22f}, {0.f, 0.f}, 0.f, 15.f, 0.f, 20.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.3f, 0.45f}, {0.8f, 0.35f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.55f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Draw.SpawnOffset = FVector3f(0.f, 0.f, Low);
	Draw.RingRadius = FVector2f(Radius * 0.55f, Radius);
	Draw.PointSpeed = FVector2f(-Radius * 1.1f, -Radius * 0.7f);
	Draw.PointOrigin = FVector3f(0.f, 0.f, Low);
	Draw.Tint = Tint;
	Draw.OnceDuration = Duration;

	// 끌려 드는 잔 흙(속도 방향으로 늘인 알갱이): 바람이 어디로 빨리는지 보이게.
	FSpriteLayer Grit{ TEXT("Grit"), SmokeMaterial, 500.f, {0.35f, 0.55f}, {Radius * 0.008f, Radius * 0.02f}, {Radius * 0.015f, Radius * 0.05f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.8f}, {1.f, 0.8f} }, { {0.f, 0.f}, {0.15f, 0.8f}, {0.8f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::VelocityAligned, 1 };
	Grit.SpawnOffset = FVector3f(0.f, 0.f, Low * 0.4f);
	Grit.RingRadius = FVector2f(Radius * 0.4f, Radius * 0.9f);
	Grit.PointSpeed = FVector2f(-Radius * 1.6f, -Radius * 1.1f);
	Grit.PointOrigin = FVector3f(0.f, 0.f, Low * 0.4f);
	Grit.Tint = Tint;
	Grit.OnceDuration = Duration;

	const FSpriteLayer Layers[] = { Draw, Grit };
	const float Margin = Radius * 1.5f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Radius * 0.6f), Duration);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildWindHitDustSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial, float Height,
	FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.06f;
	const FVector3f Body(Height * 0.25f, Height * 0.35f, Height * 0.5f);
	// 몸에 부딪힌 바람이 몸 둘레의 흙먼지를 바람 쪽(+X)으로 확 쓸어 간다.
	FSpriteLayer Puff{ TEXT("Puff"), SmokeMaterial, 900.f, {0.5f, 0.9f}, {Height * 0.35f, Height * 0.35f}, {Height * 0.7f, Height * 0.7f}, {0.f, 0.f}, 0.f, 0.f, 2.4f, 40.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.85f} }, { {0.f, 0.f}, {0.06f, 0.8f}, {0.5f, 0.4f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.1f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Puff.BoxSize = Body;
	Puff.bUseVelocity = true;
	Puff.VelocityMin = FVector3f(Height * 6.f, -Height * 1.5f, -Height * 0.4f);
	Puff.VelocityMax = FVector3f(Height * 12.f, Height * 1.5f, Height * 1.2f);
	Puff.Tint = Tint;
	Puff.OnceDuration = Burst;

	// 바람에 실려 날아가는 잔 흙(속도 방향으로 늘인 알갱이).
	FSpriteLayer Grit{ TEXT("Grit"), SmokeMaterial, 1200.f, {0.3f, 0.55f}, {Height * 0.02f, Height * 0.08f}, {Height * 0.04f, Height * 0.2f}, {0.f, 0.f}, 0.f, -300.f, 0.8f, 0.f, 0.f,
		{ {0.f, 0.75f}, {1.f, 0.75f} }, { {0.f, 0.f}, {0.08f, 0.9f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::VelocityAligned, 1 };
	Grit.BoxSize = Body;
	Grit.bUseVelocity = true;
	Grit.VelocityMin = FVector3f(Height * 10.f, -Height * 2.f, -Height * 0.5f);
	Grit.VelocityMax = FVector3f(Height * 20.f, Height * 2.f, Height * 1.5f);
	Grit.Tint = Tint;
	Grit.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Puff, Grit };
	const float Margin = Height * 12.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin), FVector(Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkUltChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* BodyMaterial, float OwnerScale, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float InflowRadius)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	// 가슴에서 맥박처럼 달아오르는 불씨 빛.
	FSpriteLayer Glow{ TEXT("Glow"), GlowMaterial, 24.f, {0.35f, 0.55f}, {500.f, 500.f}, {800.f, 800.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.7f}, {0.5f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.25f, 0.9f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Glow.bUseVelocity = true;
	Glow.SpawnRadius = 60.f;

	// 몸을 감싸고 천천히 오르는 검은 불(기운).
	FSpriteLayer Aura{ TEXT("Aura"), BodyMaterial, 30.f, {0.8f, 1.2f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 250.f, 0.6f, 150.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.2f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Aura.bUseVelocity = true;
	Aura.VelocityMin = FVector3f(-60.f, -60.f, 0.f);
	Aura.VelocityMax = FVector3f(60.f, 60.f, 120.f);
	Aura.SpawnRadius = 400.f;

	// 둘레에서 가슴으로 빨려 드는 검은 연기 결과 불씨 줄기(재질을 넘길 때만). 바닥·벽·바위에서 실제로 끌려오는 잔돌·흙먼지가
	// 주인공이므로, 그 사이 허공을 채우는 정도로 옅고 성기게 둔다. 가운데에 닿을 즈음 수명이 끝나게 한다(속력 x 수명 = 반지름).
	const float InflowTime = 0.9f;
	const FVector2f InflowSpeed(-InflowRadius / InflowTime * 1.05f, -InflowRadius / InflowTime * 0.9f);
	FSpriteLayer Inflow{ TEXT("Inflow"), SmokeMaterial, 35.f, {InflowTime * 0.8f, InflowTime * 0.95f}, {450.f, 450.f}, {750.f, 750.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.08f}, {1.f, 0.05f} }, { {0.f, 0.f}, {0.3f, 0.3f}, {0.8f, 0.25f}, {1.f, 0.f} }, { {0.f, 1.4f}, {1.f, 0.4f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Inflow.RingRadius = FVector2f(InflowRadius * 0.75f, InflowRadius);
	Inflow.bShell = true;
	Inflow.PointSpeed = InflowSpeed;

	// 같은 길로 빨려 드는 가는 불씨 줄기(속도 방향으로 늘인다).
	FSpriteLayer Streaks{ TEXT("Streaks"), EmberMaterial, 70.f, {InflowTime * 0.8f, InflowTime * 0.95f}, {12.f, 300.f}, {24.f, 550.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.8f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.2f, 0.55f}, {0.85f, 0.55f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Streaks.RingRadius = FVector2f(InflowRadius * 0.6f, InflowRadius);
	Streaks.bShell = true;
	Streaks.PointSpeed = InflowSpeed;

	// 재질이 없는 레이어는 BuildLayeredSystem이 끈다.
	const FSpriteLayer Layers[] = { Inflow, Aura, Glow, Streaks };
	const float Margin = FMath::Max(3250.f, InflowRadius * 1.3f);
	return BuildLayeredSystem(PackagePath, Layers, 0.f, OwnerScale, FVector(-Margin), FVector(Margin));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockFormSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* GlowMaterial, float CoreRadius)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial || !GlowMaterial)
	{
		return nullptr;
	}
	// 가운데를 감아 도는 검은 불꽃(몸통)과 그 가장자리의 보랏빛 불 자락.
	FSpriteLayer Flames{ TEXT("CoreFlames"), BodyMaterial, 90.f, {0.45f, 0.7f}, {CoreRadius * 0.8f, CoreRadius * 0.8f}, {CoreRadius * 1.4f, CoreRadius * 1.4f},
		{0.f, 0.f}, 0.f, 180.f, 0.6f, 900.f, 0.006f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.2f, 0.9f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Flames.RingRadius = FVector2f(CoreRadius * 0.4f, CoreRadius);
	Flames.bShell = true;
	Flames.PointSpeed = FVector2f(-120.f, -60.f);
	FSpriteLayer Rim = Flames;
	Rim.Name = TEXT("CoreRim");
	Rim.Material = RimMaterial;
	Rim.Rate = 30.f;
	Rim.SizeMin = FVector2f(CoreRadius * 0.35f);
	Rim.SizeMax = FVector2f(CoreRadius * 0.7f);
	Rim.AlphaKeys = { {0.f, 0.f}, {0.15f, 0.5f}, {0.6f, 0.3f}, {1.f, 0.f} };
	Rim.SortOrder = 2;

	// 가운데 빛: 맥박처럼 달아올랐다 가라앉는다.
	FSpriteLayer Glow{ TEXT("CoreGlow"), GlowMaterial, 8.f, {0.3f, 0.45f}, {CoreRadius * 1.f, CoreRadius * 1.f}, {CoreRadius * 1.5f, CoreRadius * 1.5f},
		{0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.6f}, {0.5f, 1.f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.3f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 4 };
	Glow.bUseVelocity = true;
	Glow.SpawnRadius = 40.f;

	const FSpriteLayer Layers[] = { Flames, Rim, Glow };
	const float Margin = CoreRadius * 3.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin), FVector(Margin));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockReleaseSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* EmberMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 검은 연기 가닥: 바위 겉에서 실처럼 가늘게 뽑혀 감기며 오른다. 두꺼운 연기 덩어리는 쓰지 않는다.
	FSpriteLayer Strands{ TEXT("Strands"), BodyMaterial, 160.f, {1.2f, 1.8f}, {5.f, 150.f}, {10.f, 300.f}, {0.f, 0.f}, 0.f, 170.f, 0.8f, 320.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.15f, 0.8f}, {0.6f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::VelocityAligned, 0 };
	Strands.RingRadius = FVector2f(Radius * 0.6f, Radius);
	Strands.bShell = true;
	Strands.PointSpeed = FVector2f(60.f, 140.f);
	// 선 머티리얼(M_Heukgwan_Strand)은 파티클 색을 그대로 쓴다. 검게 칠한다.
	Strands.Tint = FLinearColor(0.02f, 0.015f, 0.03f);

	// 보랏빛 가닥: 검은 가닥 사이로 더 가늘게 빛나며 오른다.
	FSpriteLayer Rim = Strands;
	Rim.Name = TEXT("RimStrands");
	Rim.Material = RimMaterial;
	Rim.Rate = 100.f;
	Rim.Life = FVector2f(0.8f, 1.3f);
	Rim.SizeMin = FVector2f(3.f, 110.f);
	Rim.SizeMax = FVector2f(6.f, 230.f);
	Rim.AlphaKeys = { {0.f, 0.f}, {0.1f, 1.f}, {0.5f, 0.5f}, {1.f, 0.f} };
	Rim.SortOrder = 1;
	Rim.Tint = FLinearColor::White;

	// 작은 불티: 가닥을 따라 흩어지며 오른다.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 90.f, {0.8f, 1.4f}, {6.f, 6.f}, {14.f, 14.f}, {0.f, 0.f}, 0.f, 220.f, 0.6f, 260.f, 0.005f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.15f, 1.f}, {0.8f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Embers.RingRadius = FVector2f(Radius * 0.5f, Radius);
	Embers.bShell = true;
	Embers.PointSpeed = FVector2f(40.f, 120.f);

	const FSpriteLayer Layers[] = { Strands, Rim, Embers };
	const float Margin = Radius + 900.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Radius), FVector(Margin, Margin, Margin * 1.5f), 0.35f);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockDustSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* HazeMaterial, FLinearColor DustColor, float Scale)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.06f;
	// 흙 줄기: 바위가 날아온 방향(로컬 +X) 앞으로 부채꼴로 튀는 가늘고 짧은 흙 알갱이 줄기. 떨어지며 사라진다.
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 2600.f, {0.35f, 0.65f}, {4.f, 40.f}, {9.f, 130.f}, {0.f, 0.f}, 0.f, -1800.f, 1.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.9f}, {0.6f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Grit.SpawnRadius = 120.f;
	Grit.bUseVelocity = true;
	Grit.VelocityMin = FVector3f(900.f, -900.f, 300.f);
	Grit.VelocityMax = FVector3f(3200.f, 900.f, 1300.f);
	Grit.Tint = DustColor;
	Grit.OnceDuration = Burst;

	// 자갈: 더 무겁게 포물선을 그리며 튀어 떨어지는 작은 돌. 둘레로도 조금 튄다.
	FSpriteLayer Pebbles{ TEXT("Pebbles"), StrandMaterial, 500.f, {0.6f, 1.f}, {9.f, 9.f}, {24.f, 24.f}, {0.f, 0.f}, 0.f, -2600.f, 0.2f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Pebbles.SpawnRadius = 100.f;
	Pebbles.bUseVelocity = true;
	Pebbles.VelocityMin = FVector3f(-500.f, -700.f, 500.f);
	Pebbles.VelocityMax = FVector3f(1800.f, 700.f, 1400.f);
	Pebbles.Tint = FLinearColor(DustColor.R * 0.35f, DustColor.G * 0.35f, DustColor.B * 0.35f, 1.f);
	Pebbles.OnceDuration = Burst;

	// 먼지 막: 바닥에 눕혀 낮고 얇게 퍼지는 옅은 흙먼지(세운 덩어리 연기는 쓰지 않는다). 날아온 쪽 앞으로 조금 치우친다.
	FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 260.f, {0.8f, 1.2f}, {300.f, 300.f}, {520.f, 520.f}, {0.f, 0.f}, 0.f, 0.f, 2.2f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 0.16f}, {0.6f, 0.08f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.RingRadius = FVector2f(60.f, 260.f);
	Haze.PointSpeed = FVector2f(400.f, 900.f);
	Haze.bFaceUp = true;
	Haze.SpawnOffset = FVector3f(150.f, 0.f, 25.f);
	Haze.Tint = DustColor;
	Haze.OnceDuration = Burst * 2.f;

		// 크기 배율: 입자 크기·속도·퍼지는 범위를 함께 키운다(컴포넌트 스케일은 입자 크기를 키우지 못한다).
	for (FSpriteLayer* const Layer : { &Grit, &Pebbles, &Haze })
	{
		Layer->SizeMin *= Scale;
		Layer->SizeMax *= Scale;
		Layer->VelocityMin *= Scale;
		Layer->VelocityMax *= Scale;
		Layer->PointSpeed *= Scale;
		Layer->RingRadius *= Scale;
		Layer->SpawnRadius *= Scale;
		Layer->SpawnOffset *= Scale;
		Layer->Rise *= FMath::Sqrt(Scale);
	}
const FSpriteLayer Layers[] = { Haze, Grit, Pebbles };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-2000.f, -2000.f, -300.f) * Scale, FVector(4000.f, 2000.f, 1500.f) * Scale, Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockShakeDebrisSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	FLinearColor DirtColor, float Radius)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial)
	{
		return nullptr;
	}
	// 흙가루: 흔들리는 바위 겉에서 가늘게 우수수 떨어진다(속도 방향으로 늘인 짧은 줄기).
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 140.f, {0.5f, 0.8f}, {3.f, 25.f}, {6.f, 60.f}, {0.f, 0.f}, 0.f, -1400.f, 0.3f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 0.85f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::VelocityAligned, 0 };
	Grit.RingRadius = FVector2f(Radius * 0.5f, Radius);
	Grit.bShell = true;
	Grit.PointSpeed = FVector2f(30.f, 120.f);
	Grit.Tint = DirtColor;

	// 부스러기: 가끔 튕겨 나가 떨어지는 작은 돌조각.
	FSpriteLayer Chips{ TEXT("Chips"), StrandMaterial, 14.f, {0.7f, 1.1f}, {8.f, 8.f}, {18.f, 18.f}, {0.f, 0.f}, 0.f, -2200.f, 0.1f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Chips.RingRadius = FVector2f(Radius * 0.6f, Radius);
	Chips.bShell = true;
	Chips.PointSpeed = FVector2f(250.f, 600.f);
	Chips.Tint = FLinearColor(DirtColor.R * 0.35f, DirtColor.G * 0.35f, DirtColor.B * 0.35f, 1.f);

	const FSpriteLayer Layers[] = { Grit, Chips };
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Radius - 800.f, -Radius - 800.f, -2500.f), FVector(Radius + 800.f, Radius + 800.f, Radius + 300.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockTrailSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* HazeMaterial, FLinearColor DirtColor, float SegmentLength)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.05f;
	// 바위 굵기의 관 안에서(로컬 X가 진행 방향) 흙가루가 뒤로 흩날리며 떨어진다. 색 있는 선은 쓰지 않는다.
	const FVector3f Tube(SegmentLength, 220.f, 220.f);
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 1100.f, {0.4f, 0.7f}, {3.f, 50.f}, {7.f, 150.f}, {0.f, 0.f}, 0.f, -1300.f, 1.5f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.8f}, {0.6f, 0.5f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 1 };
	Grit.BoxSize = Tube;
	Grit.bUseVelocity = true;
	Grit.VelocityMin = FVector3f(-700.f, -160.f, -250.f);
	Grit.VelocityMax = FVector3f(-150.f, 160.f, 120.f);
	Grit.Tint = DirtColor;
	Grit.OnceDuration = Burst;

	// 잔돌: 꼬리에서 몇 개씩 떨어져 나간다.
	FSpriteLayer Pebbles{ TEXT("Pebbles"), StrandMaterial, 140.f, {0.5f, 0.8f}, {7.f, 7.f}, {16.f, 16.f}, {0.f, 0.f}, 0.f, -2200.f, 0.3f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Pebbles.BoxSize = Tube;
	Pebbles.bUseVelocity = true;
	Pebbles.VelocityMin = FVector3f(-500.f, -250.f, -100.f);
	Pebbles.VelocityMax = FVector3f(0.f, 250.f, 250.f);
	Pebbles.Tint = FLinearColor(DirtColor.R * 0.35f, DirtColor.G * 0.35f, DirtColor.B * 0.35f, 1.f);
	Pebbles.OnceDuration = Burst;

	// 아주 옅은 흙 안개: 지나간 길이 공기에 흐리게 남는다.
	FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 200.f, {0.5f, 0.8f}, {140.f, 140.f}, {240.f, 240.f}, {0.f, 0.f}, 0.f, 0.f, 2.f, 80.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 0.12f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.4f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.BoxSize = Tube;
	Haze.bUseVelocity = true;
	Haze.VelocityMin = FVector3f(-200.f, -60.f, -40.f);
	Haze.VelocityMax = FVector3f(-40.f, 60.f, 60.f);
	Haze.Tint = DirtColor;
	Haze.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Haze, Grit, Pebbles };
	const float Margin = SegmentLength + 1500.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -2500.f), FVector(Margin, Margin, Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockLaunchBurstSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* HazeMaterial, FLinearColor AirColor, float Radius)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.05f;
	// 공기 고리: 진행 방향(로컬 +Z)과 수직인 평면에서 바깥으로 터져 나가는 가는 바람결.
	FSpriteLayer Ring{ TEXT("AirRing"), StrandMaterial, 3600.f, {0.22f, 0.35f}, {4.f, 140.f}, {8.f, 320.f}, {0.f, 0.f}, 0.f, 0.f, 3.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.75f}, {0.5f, 0.4f}, {1.f, 0.f} }, { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 0.7f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Ring.RingRadius = FVector2f(Radius * 0.6f, Radius);
	Ring.PointSpeed = FVector2f(2000.f, 3200.f);
	Ring.Tint = AirColor;
	Ring.OnceDuration = Burst;

	// 먼지 고리: 같은 평면으로 밀려나는 옅은 먼지.
	FSpriteLayer Dust{ TEXT("DustRing"), HazeMaterial, 900.f, {0.5f, 0.8f}, {180.f, 180.f}, {320.f, 320.f}, {0.f, 0.f}, 0.f, 0.f, 2.6f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, 0.2f}, {0.6f, 0.1f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Dust.RingRadius = FVector2f(Radius * 0.4f, Radius * 0.8f);
	Dust.PointSpeed = FVector2f(700.f, 1300.f);
	Dust.Tint = AirColor;
	Dust.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Dust, Ring };
	const float Margin = Radius + 1800.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin), FVector(Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockWallCrumbleSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* HazeMaterial, FLinearColor DirtColor, float Radius)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial || !HazeMaterial)
	{
		return nullptr;
	}
	const float Pour = 0.7f;
	const FVector3f Patch(Radius * 0.3f, Radius, Radius * 0.7f);
	// 흙 줄기: 벽면에서 살짝 떨어져 나와 아래로 흘러내린다(속도 방향으로 늘인 가는 줄기).
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 260.f, {1.f, 1.6f}, {3.f, 30.f}, {7.f, 90.f}, {0.f, 0.f}, 0.f, -1300.f, 0.4f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, 0.9f}, {0.7f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.7f} },
		ENiagaraSpriteAlignment::VelocityAligned, 1 };
	Grit.BoxSize = Patch;
	Grit.bUseVelocity = true;
	Grit.VelocityMin = FVector3f(60.f, -60.f, -80.f);
	Grit.VelocityMax = FVector3f(260.f, 60.f, 60.f);
	Grit.Tint = DirtColor;
	Grit.OnceDuration = Pour;

	// 잔돌: 몇 개가 튕겨 나와 떨어진다.
	FSpriteLayer Chips{ TEXT("Chips"), StrandMaterial, 40.f, {1.2f, 1.8f}, {8.f, 8.f}, {22.f, 22.f}, {0.f, 0.f}, 0.f, -2400.f, 0.1f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Chips.BoxSize = Patch;
	Chips.bUseVelocity = true;
	Chips.VelocityMin = FVector3f(150.f, -150.f, 0.f);
	Chips.VelocityMax = FVector3f(500.f, 150.f, 250.f);
	Chips.Tint = FLinearColor(DirtColor.R * 0.35f, DirtColor.G * 0.35f, DirtColor.B * 0.35f, 1.f);
	Chips.OnceDuration = Pour * 0.6f;

	// 흙먼지: 뜯긴 자리에서 옅게 피어올라 벽을 타고 퍼진다.
	FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 18.f, {1.6f, 2.4f}, {Radius * 1.2f, Radius * 1.2f}, {Radius * 2.2f, Radius * 2.2f}, {0.f, 0.f}, 0.f, -60.f, 1.2f, 80.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.15f, 0.22f}, {0.6f, 0.12f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.BoxSize = Patch;
	Haze.bUseVelocity = true;
	Haze.VelocityMin = FVector3f(40.f, -40.f, -60.f);
	Haze.VelocityMax = FVector3f(140.f, 40.f, 20.f);
	Haze.Tint = DirtColor;
	Haze.OnceDuration = Pour;

	const FSpriteLayer Layers[] = { Haze, Grit, Chips };
	const float Margin = Radius * 3.f + 600.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -3500.f), FVector(Margin, Margin, Margin), Pour);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRockFormBurstSystem(const FString& PackagePath, UMaterialInterface* StrandMaterial,
	UMaterialInterface* HazeMaterial, UMaterialInterface* GlowMaterial, FLinearColor DirtColor, float Radius)
{
	using namespace knightMonsterFX;
	if (!StrandMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.05f;
	// 흙 줄기: 맞물리는 순간 가운데에서 사방으로 터져 나가는 가는 흙 알갱이.
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 3000.f, {0.3f, 0.5f}, {5.f, 80.f}, {10.f, 220.f}, {0.f, 0.f}, 0.f, -600.f, 3.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.9f}, {0.6f, 0.5f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Grit.RingRadius = FVector2f(Radius * 0.3f, Radius * 0.6f);
	Grit.bShell = true;
	Grit.PointSpeed = FVector2f(1500.f, 2800.f);
	Grit.Tint = DirtColor;
	Grit.OnceDuration = Burst;

	// 자갈: 무겁게 튀어 나가 떨어진다.
	FSpriteLayer Pebbles{ TEXT("Pebbles"), StrandMaterial, 500.f, {0.6f, 0.9f}, {9.f, 9.f}, {22.f, 22.f}, {0.f, 0.f}, 0.f, -2400.f, 0.3f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Pebbles.RingRadius = FVector2f(Radius * 0.3f, Radius * 0.6f);
	Pebbles.bShell = true;
	Pebbles.PointSpeed = FVector2f(600.f, 1300.f);
	Pebbles.Tint = FLinearColor(DirtColor.R * 0.35f, DirtColor.G * 0.35f, DirtColor.B * 0.35f, 1.f);
	Pebbles.OnceDuration = Burst;

	// 먼지 껍질: 옅은 흙먼지가 공처럼 퍼졌다 사라진다.
	FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 700.f, {0.6f, 0.9f}, {180.f, 180.f}, {340.f, 340.f}, {0.f, 0.f}, 0.f, 0.f, 2.6f, 120.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, 0.2f}, {0.6f, 0.08f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.RingRadius = FVector2f(Radius * 0.2f, Radius * 0.5f);
	Haze.bShell = true;
	Haze.PointSpeed = FVector2f(500.f, 900.f);
	Haze.Tint = DirtColor;
	Haze.OnceDuration = Burst;

	// 검보라 불티: 가늘고 짧게 튀는 빛.
	FSpriteLayer Sparks{ TEXT("Sparks"), GlowMaterial, 1600.f, {0.2f, 0.35f}, {3.f, 40.f}, {6.f, 120.f}, {0.f, 0.f}, 0.f, 0.f, 2.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.6f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Sparks.RingRadius = FVector2f(Radius * 0.3f, Radius * 0.5f);
	Sparks.bShell = true;
	Sparks.PointSpeed = FVector2f(1800.f, 3200.f);
	Sparks.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Haze, Grit, Pebbles, Sparks };
	const float Margin = Radius + 2500.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Margin), FVector(Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkUltFieldSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* EmberMaterial, float SegmentLength, int32 PointCount)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 반지름 4500 둘레 전체(36곳) 기준 생성량을 한 곳 몫으로 나눈다.
	const float Share = 36.f / FMath::Max(PointCount, 1);
	// 둘레 방향(로컬 X)으로 길고 바깥쪽으로는 얇은 띠에서 생긴다. 높이는 노티파이가 찾은 바닥 그대로다.
	const FVector3f Segment(SegmentLength, 140.f, 0.f);

	// 경계에 낮게 타오르는 불씨 빛.
	FSpriteLayer EdgeRim{ TEXT("EdgeRim"), RimMaterial, 320.f / 36.f * Share, {0.7f, 1.f}, {500.f, 500.f}, {800.f, 800.f}, {0.f, 0.f}, 0.f, 150.f, 0.8f, 120.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.15f, 1.f}, {0.6f, 0.6f}, {1.f, 0.f} }, { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	EdgeRim.BoxSize = Segment;
	EdgeRim.bUseVelocity = true;
	EdgeRim.VelocityMin = FVector3f(-40.f, -40.f, 80.f);
	EdgeRim.VelocityMax = FVector3f(40.f, 40.f, 420.f);

	// 띠 위의 검은 불.
	FSpriteLayer EdgeBody = EdgeRim;
	EdgeBody.Name = TEXT("EdgeBody");
	EdgeBody.Material = BodyMaterial;
	EdgeBody.Rate = 200.f / 36.f * Share;
	EdgeBody.SizeMin = FVector2f(550.f, 550.f);
	EdgeBody.SizeMax = FVector2f(850.f, 850.f);
	EdgeBody.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	EdgeBody.AlphaKeys = { {0.f, 0.f}, {0.4f, 0.4f}, {0.8f, 0.85f}, {1.f, 0.f} };
	EdgeBody.SortOrder = 2;

	// 경계에서 튀어 오르는 불티.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 200.f / 36.f * Share, {0.6f, 1.1f}, {14.f, 40.f}, {24.f, 80.f}, {0.f, 0.f}, 0.f, 0.f, 0.4f, 250.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Embers.BoxSize = Segment;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-150.f, -150.f, 300.f);
	Embers.VelocityMax = FVector3f(150.f, 150.f, 800.f);

	const FSpriteLayer Layers[] = { EdgeRim, EdgeBody, Embers };
	const float Margin = SegmentLength + 600.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -300.f), FVector(Margin, Margin, 1500.f), 0.f);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBlinkSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Radius, float GroundHazeTime)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.12f;

	// 몸을 감싸며 솟구치는 검은 불 연기(사라지는·나타나는 순간을 가린다).
	FSpriteLayer Column{ TEXT("Column"), BodyMaterial, 45.f, {0.5f, 0.8f}, {Radius * 0.28f, Radius * 0.28f}, {Radius * 0.42f, Radius * 0.42f}, {0.f, 0.f}, 0.f, 0.f, 1.5f, 200.f, 0.002f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, 0.5f}, {0.5f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Column.bUseVelocity = true;
	Column.VelocityMin = FVector3f(-700.f, -700.f, 300.f);
	Column.VelocityMax = FVector3f(700.f, 700.f, 1800.f);
	Column.BoxSize = FVector3f(Radius * 0.9f, Radius * 0.5f, Radius * 0.5f);
	Column.OnceDuration = Burst;

	// 연기 속 불씨 빛.
	FSpriteLayer ColumnRim = Column;
	ColumnRim.Name = TEXT("ColumnRim");
	ColumnRim.Material = RimMaterial;
	ColumnRim.Rate = 60.f;
	ColumnRim.SizeMin = FVector2f(Radius * 0.3f, Radius * 0.3f);
	ColumnRim.SizeMax = FVector2f(Radius * 0.5f, Radius * 0.5f);
	ColumnRim.ColorKeys = { {0.f, 1.3f}, {1.f, 0.4f} };
	ColumnRim.AlphaKeys = { {0.f, 0.f}, {0.05f, 1.f}, {0.4f, 0.4f}, {1.f, 0.f} };
	ColumnRim.SortOrder = 2;

	// 바닥을 따라 퍼지는 돌풍 고리(불씨 빛).
	FSpriteLayer Gust{ TEXT("Gust"), RimMaterial, 900.f, {0.35f, 0.5f}, {500.f, 500.f}, {800.f, 800.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.1f}, {1.f, 0.5f} }, { {0.f, 0.f}, {0.05f, 0.9f}, {0.7f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Gust.RingRadius = FVector2f(Radius * 0.3f, Radius * 0.4f);
	Gust.PointSpeed = FVector2f(Radius * 2.2f, Radius * 2.6f);
	Gust.PointOrigin = FVector3f(0.f, 0.f, 0.f);
	Gust.bFaceUp = true;
	Gust.OnceDuration = Burst * 0.5f;

	// 돌풍에 밀려 굴러 나가는 흙먼지·그을음.
	FSpriteLayer Roll{ TEXT("Roll"), SmokeMaterial, 80.f, {1.f, 1.6f}, {500.f, 500.f}, {900.f, 900.f}, {0.f, 0.f}, 0.f, 120.f, 1.6f, 150.f, 0.002f,
		{ {0.f, 0.1f}, {1.f, 0.06f} }, { {0.f, 0.f}, {0.1f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Roll.RingRadius = FVector2f(Radius * 0.3f, Radius * 0.5f);
	Roll.PointSpeed = FVector2f(Radius * 1.2f, Radius * 2.f);
	Roll.PointOrigin = FVector3f(0.f, 0.f, 0.f);
	Roll.OnceDuration = Burst;

	// 흩날리는 불티.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 220.f, {0.5f, 1.f}, {8.f, 24.f}, {14.f, 50.f}, {0.f, 0.f}, 0.f, 0.f, 1.2f, 120.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-600.f, -600.f, 150.f);
	Embers.VelocityMax = FVector3f(600.f, 600.f, 900.f);
	Embers.BoxSize = FVector3f(Radius * 0.9f, Radius * 0.5f, Radius * 0.3f);
	Embers.OnceDuration = Burst;

	// 사라진 자리 바닥에 낮게 깔렸다 천천히 흩어지는 검은 연기(GroundHazeTime > 0일 때만).
	FSpriteLayer Haze{ TEXT("Haze"), SmokeMaterial, GroundHazeTime > 0.f ? 220.f : 0.f, {GroundHazeTime * 0.7f, GroundHazeTime}, {700.f, 700.f}, {1300.f, 1300.f}, {0.f, 0.f}, 0.f, 30.f, 0.8f, 60.f, 0.002f,
		{ {0.f, 0.03f}, {1.f, 0.02f} }, { {0.f, 0.f}, {0.12f, 0.7f}, {0.6f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.RingRadius = FVector2f(Radius * 0.05f, Radius * 0.7f);
	Haze.PointSpeed = FVector2f(Radius * 0.08f, Radius * 0.25f);
	Haze.PointOrigin = FVector3f(0.f, 0.f, -200.f);
	Haze.OnceDuration = 0.25f;

	TArray<FSpriteLayer> Layers = { Gust, Roll, Column, ColumnRim, Embers };
	if (GroundHazeTime > 0.f && SmokeMaterial)
	{
		Layers.Insert(Haze, 0);
	}
	const float Margin = Radius * 2.5f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -300.f), FVector(Margin, Margin, Radius * 2.f), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBlinkVeilSystem(const FString& PackagePath, UMaterialInterface* SmokeMaterial,
	UMaterialInterface* GlowMaterial, UMaterialInterface* EmberMaterial, float Radius, FLinearColor SmokeTint)
{
	using namespace knightMonsterFX;
	if (!SmokeMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.15f;

	// 몸 둘레 구 껍질에서 한 번에 피어 천천히 부푸는 짙은 연기. 처음 절반은 거의 불투명해서 몸이 맺히는 동안을 가린다.
	// 어두운 결전장 바위 앞에서도 읽히도록 처음엔 밝은 보랏빛 회색으로 피었다가 식으며 어두워진다.
	FSpriteLayer Veil{ TEXT("Veil"), SmokeMaterial, 500.f, {1.0f, 1.4f}, {Radius * 0.35f, Radius * 0.35f}, {Radius * 0.55f, Radius * 0.55f}, {0.f, 0.f}, 0.f, 40.f, 1.6f, 120.f, 0.002f,
		{ {0.f, 1.1f}, {0.4f, 0.7f}, {1.f, 0.35f} }, { {0.f, 0.f}, {0.06f, 1.f}, {0.45f, 0.85f}, {1.f, 0.f} }, { {0.f, 0.7f}, {0.25f, 1.f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Veil.RingRadius = FVector2f(Radius * 0.15f, Radius * 0.45f);
	Veil.bShell = true;
	Veil.PointSpeed = FVector2f(Radius * 0.15f, Radius * 0.4f);
	Veil.Tint = SmokeTint;

	// 연기 속에서 비치는 보랏빛(영혼이 몸으로 바뀌는 자리). 연기보다 먼저 꺼진다.
	FSpriteLayer Glow{ TEXT("Glow"), GlowMaterial, 60.f, {0.35f, 0.5f}, {Radius * 0.25f, Radius * 0.25f}, {Radius * 0.4f, Radius * 0.4f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 2.f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.05f, 0.85f}, {0.4f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Glow.RingRadius = FVector2f(1.f, Radius * 0.2f);
	Glow.bShell = true;

	// 장막 가장자리에서 바깥으로 말려 나가는 잔연기.
	FSpriteLayer Wisps{ TEXT("Wisps"), SmokeMaterial, 200.f, {1.2f, 1.8f}, {Radius * 0.15f, Radius * 0.15f}, {Radius * 0.25f, Radius * 0.25f}, {0.f, 0.f}, 0.f, 60.f, 1.2f, 200.f, 0.003f,
		{ {0.f, 0.8f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.1f, 0.6f}, {0.6f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Wisps.RingRadius = FVector2f(Radius * 0.35f, Radius * 0.5f);
	Wisps.bShell = true;
	Wisps.PointSpeed = FVector2f(Radius * 0.8f, Radius * 1.4f);
	Wisps.Tint = SmokeTint;

	// 사방으로 튀었다 떠오르는 보랏빛 불티.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 300.f, {0.8f, 1.4f}, {8.f, 24.f}, {14.f, 50.f}, {0.f, 0.f}, 0.f, 150.f, 1.4f, 150.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 0.9f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Embers.RingRadius = FVector2f(Radius * 0.1f, Radius * 0.4f);
	Embers.bShell = true;
	Embers.PointSpeed = FVector2f(600.f, 1400.f);

	TArray<FSpriteLayer> Layers = { Wisps, Veil };
	if (GlowMaterial) Layers.Add(Glow);
	if (EmberMaterial) Layers.Add(Embers);
	const float Margin = Radius * 3.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin), FVector(Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkBlinkTrailSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* EmberMaterial, float SegmentLength)
{
	using namespace knightMonsterFX;
	if (!RimMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.06f;
	// 몸통 굵기의 가는 관 안에서 진행 방향(로컬 X)으로 생긴다.
	const FVector3f Tube(SegmentLength, 260.f, 320.f);

	// 진행 방향으로 길게 늘어진 가는 보랏빛 줄기(지나간 길이 선으로 읽힌다). 빠르게 나가다 끌려 멈추며 진행 방향으로 늘어진다.
	FSpriteLayer Streak{ TEXT("Streak"), EmberMaterial, 1000.f, {0.45f, 0.8f}, {5.f, 600.f}, {10.f, 1400.f}, {0.f, 0.f}, 0.f, 0.f, 1.2f, 0.f, 0.f,
		{ {0.f, 1.6f}, {1.f, 0.8f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.5f, 0.7f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.4f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Streak.BoxSize = Tube;
	Streak.bUseVelocity = true;
	Streak.VelocityMin = FVector3f(2500.f, -30.f, -20.f);
	Streak.VelocityMax = FVector3f(4500.f, 30.f, 30.f);
	Streak.OnceDuration = Burst;

	// 줄기를 감싸는 옅은 검은 불 자락.
	FSpriteLayer Wisp{ TEXT("Wisp"), BodyMaterial, 80.f, {0.4f, 0.7f}, {80.f, 80.f}, {160.f, 160.f}, {0.f, 0.f}, 0.f, 40.f, 1.5f, 60.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Wisp.BoxSize = Tube;
	Wisp.bUseVelocity = true;
	Wisp.VelocityMin = FVector3f(80.f, -40.f, -20.f);
	Wisp.VelocityMax = FVector3f(250.f, 40.f, 60.f);
	Wisp.OnceDuration = Burst;

	// 줄기 둘레에 남는 아주 작은 보랏빛 불티.
	FSpriteLayer Sparks{ TEXT("Sparks"), EmberMaterial, 220.f, {0.35f, 0.8f}, {3.f, 10.f}, {6.f, 24.f}, {0.f, 0.f}, 0.f, 0.f, 1.f, 80.f, 0.004f,
		{ {0.f, 1.2f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Sparks.BoxSize = Tube;
	Sparks.bUseVelocity = true;
	Sparks.VelocityMin = FVector3f(-100.f, -120.f, -60.f);
	Sparks.VelocityMax = FVector3f(400.f, 120.f, 160.f);
	Sparks.OnceDuration = Burst;

	const FSpriteLayer Layers[] = { Wisp, Streak, Sparks };
	const float Margin = SegmentLength + 1200.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Margin), FVector(Margin, Margin, Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkUltBlastSystem(const FString& PackagePath, UMaterialInterface* BodyMaterial,
	UMaterialInterface* RimMaterial, UMaterialInterface* CoreMaterial, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial,
	UMaterialInterface* ScorchMaterial, float Radius, float SpriteScale)
{
	using namespace knightMonsterFX;
	if (!BodyMaterial)
	{
		return nullptr;
	}
	// 판정은 한 순간에 반경 전체에 난다. 충격파가 Radius까지 WaveTime 안에 닿아야 멀리 있는 플레이어에게도 맞는 순간과 어긋나지 않는다.
	const float Burst = 0.1f;
	const float WaveTime = 0.45f;
	const float WaveSpeed = Radius / WaveTime;

	// 가운데서 한 번 번쩍이는 빛.
	FSpriteLayer Flash{ TEXT("Flash"), CoreMaterial, 120.f, {0.25f, 0.35f}, {Radius * 0.45f, Radius * 0.45f}, {Radius * 0.55f, Radius * 0.55f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.6f}, {1.f, 0.6f} }, { {0.f, 1.f}, {0.3f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.4f}, {1.f, 1.2f} },
		ENiagaraSpriteAlignment::Unaligned, 5 };
	Flash.bUseVelocity = true;
	Flash.SpawnRadius = 50.f;
	Flash.OnceDuration = 0.05f;

	// 바닥을 따라 반경 끝까지 내달리는 불씨 빛 충격파.
	FSpriteLayer WaveRim{ TEXT("WaveRim"), RimMaterial, 2600.f, {WaveTime * 1.05f, WaveTime * 1.25f}, {900.f, 900.f}, {1400.f, 1400.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.3f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.85f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	WaveRim.RingRadius = FVector2f(200.f, 400.f);
	WaveRim.PointSpeed = FVector2f(WaveSpeed * 0.95f, WaveSpeed * 1.05f);
	WaveRim.PointOrigin = FVector3f(0.f, 0.f, 0.f);
	WaveRim.OnceDuration = Burst;

	// 충격파를 뒤따르는 검은 불.
	FSpriteLayer WaveBody = WaveRim;
	WaveBody.Name = TEXT("WaveBody");
	WaveBody.Material = BodyMaterial;
	WaveBody.Rate = 1800.f;
	WaveBody.SizeMin = FVector2f(1000.f, 1000.f);
	WaveBody.SizeMax = FVector2f(1500.f, 1500.f);
	WaveBody.PointSpeed = FVector2f(WaveSpeed * 0.8f, WaveSpeed * 0.92f);
	WaveBody.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	WaveBody.AlphaKeys = { {0.f, 0.f}, {0.08f, 0.85f}, {0.8f, 0.7f}, {1.f, 0.f} };
	WaveBody.SortOrder = 3;

	// 바닥에 눕힌 빛 고리: 위에서 봐도 충격파 테두리가 선으로 보인다.
	FSpriteLayer WaveFlat = WaveRim;
	WaveFlat.Name = TEXT("WaveFlat");
	WaveFlat.Rate = 2200.f;
	WaveFlat.SizeMin = FVector2f(1100.f, 1100.f);
	WaveFlat.SizeMax = FVector2f(1600.f, 1600.f);
	WaveFlat.bFaceUp = true;
	WaveFlat.SortOrder = 1;

	// 충격파 앞에서 튀는 불티 줄기.
	FSpriteLayer WaveEmbers{ TEXT("WaveEmbers"), EmberMaterial, 1600.f, {WaveTime * 0.9f, WaveTime * 1.2f}, {50.f, 500.f}, {90.f, 1000.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.8f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.7f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	WaveEmbers.RingRadius = FVector2f(200.f, 400.f);
	WaveEmbers.PointSpeed = FVector2f(WaveSpeed * 1.f, WaveSpeed * 1.2f);
	WaveEmbers.PointOrigin = FVector3f(0.f, 0.f, -80.f);
	WaveEmbers.OnceDuration = Burst;

	// 지나간 자리에 남아 굴러가다 피어오르는 그을음.
	FSpriteLayer Roll{ TEXT("Roll"), SmokeMaterial, 300.f, {2.f, 3.f}, {800.f, 800.f}, {1400.f, 1400.f}, {0.f, 0.f}, 0.f, 150.f, 1.2f, 150.f, 0.002f,
		{ {0.f, 0.08f}, {1.f, 0.05f} }, { {0.f, 0.f}, {0.1f, 0.6f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Roll.RingRadius = FVector2f(300.f, 600.f);
	Roll.PointSpeed = FVector2f(Radius * 0.5f, Radius * 1.f);
	Roll.PointOrigin = FVector3f(0.f, 0.f, 0.f);
	Roll.OnceDuration = 0.2f;

	// 가운데서 솟구치는 검은 불기둥과 그 속의 불씨 빛.
	FSpriteLayer Column{ TEXT("Column"), BodyMaterial, 45.f, {0.6f, 0.9f}, {700.f, 700.f}, {1100.f, 1100.f}, {0.f, 0.f}, 0.f, 0.f, 1.2f, 200.f, 0.002f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.3f, 0.3f}, {0.6f, 0.65f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.8f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Column.bUseVelocity = true;
	Column.VelocityMin = FVector3f(-900.f, -900.f, 2500.f);
	Column.VelocityMax = FVector3f(900.f, 900.f, 5000.f);
	Column.SpawnRadius = 400.f;
	Column.OnceDuration = 0.3f;

	FSpriteLayer ColumnRim = Column;
	ColumnRim.Name = TEXT("ColumnRim");
	ColumnRim.Material = RimMaterial;
	ColumnRim.Rate = 260.f;
	ColumnRim.SizeMin = FVector2f(800.f, 800.f);
	ColumnRim.SizeMax = FVector2f(1250.f, 1250.f);
	ColumnRim.ColorKeys = { {0.f, 1.4f}, {1.f, 0.5f} };
	ColumnRim.AlphaKeys = { {0.f, 0.f}, {0.05f, 1.f}, {0.55f, 0.6f}, {1.f, 0.f} };
	ColumnRim.SortOrder = 2;

	// 범위 안에 잠깐 흩날리는 불티.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 260.f, {1.f, 2.f}, {10.f, 28.f}, {18.f, 56.f}, {0.f, 0.f}, 0.f, 0.f, 0.5f, 250.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 4 };
	Embers.RingRadius = FVector2f(300.f, Radius * 0.9f);
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-200.f, -200.f, 200.f);
	Embers.VelocityMax = FVector3f(200.f, 200.f, 900.f);
	Embers.OnceDuration = 1.f;

	// 내려앉은 자리의 큰 그을음 자국.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 20.f, {7.f, 8.f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.02f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	Scorch.bRandomColorSeed = true;
	Scorch.SpawnRadius = 1.f;
	Scorch.DecalSizeMin = FVector3f(600.f, Radius * 0.4f, Radius * 0.4f);
	Scorch.DecalSizeMax = FVector3f(600.f, Radius * 0.5f, Radius * 0.5f);
	Scorch.OnceDuration = 0.1f;

	// 그을음 재질이 없으면 바닥 자국 없이 만든다(기믹 바위 폭발: 다시 솟아나는 바위에 자국이 비치지 않게).
	TArray<FSpriteLayer> Layers = { WaveFlat, Roll, WaveRim, WaveBody, ColumnRim, Column, Flash, WaveEmbers, Embers };
	if (ScorchMaterial)
	{
		Layers.Insert(Scorch, 0);
	}
	for (FSpriteLayer& Layer : Layers)
	{
		Layer.SizeMin *= SpriteScale;
		Layer.SizeMax *= SpriteScale;
	}
	const float Margin = Radius * 1.3f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -500.f), FVector(Margin, Margin, Radius), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDarkUltShockSectorSystem(const FString& PackagePath, UMaterialInterface* HazeMaterial,
	UMaterialInterface* StrandMaterial, FLinearColor DustColor, float SectorDegrees, float WaveTime, float MaxReach)
{
	using namespace knightMonsterFX;
	if (!HazeMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.08f;
	// 끌림 k로 느려지는 입자는 처음 속력 v에서 v / k만큼만 간다. 속도는 "닿을 거리 1cm당" 값으로 굽고 User.Reach(cm)를 곱해 쓰므로,
	// 노티파이가 방향마다 Reach를 엄폐 바위 앞까지로 넘기면 그 앞에서 멈춘다. k = 2 / WaveTime이면 WaveTime에 닿을 거리의 86%까지 간다.
	const float Drag = 2.f / FMath::Max(WaveTime, 0.05f);
	// 부채꼴 반각 안으로 옆 퍼짐을 둔다(이웃 토막과 살짝 겹치게).
	const float Side = FMath::Tan(FMath::DegreesToRadians(SectorDegrees * 0.5f)) * 1.1f;
	const FVector3f Floor(250.f, 0.f, 60.f);

	// 흙먼지 벽: 바닥을 타고 바깥으로 밀려 나가며 부풀고, 멈춘 자리에서 피어올라 흩어진다. 빠른 입자는 앞머리, 느린 입자는 지나간 길에 남는다.
	FSpriteLayer Wall{ TEXT("DustWall"), HazeMaterial, 26.f / Burst, {1.6f, 2.4f}, {450.f, 450.f}, {800.f, 800.f}, {0.f, 0.f}, 0.f, 90.f, Drag, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.5f}, {0.4f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.2f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Wall.bUseVelocity = true;
	Wall.VelocityMin = FVector3f(0.15f * Drag, -Side * Drag, 0.f);
	Wall.VelocityMax = FVector3f(1.f * Drag, Side * Drag, 0.03f * Drag);
	Wall.BoxSize = FVector3f(300.f, 150.f, 40.f);
	Wall.SpawnOffset = Floor;
	Wall.Tint = DustColor;

	// 바닥에 눕힌 낮은 먼지 막: 위에서 봐도 쓸려 나간 자리가 읽힌다.
	FSpriteLayer Sheet = Wall;
	Sheet.Name = TEXT("DustSheet");
	Sheet.Rate = 14.f / Burst;
	Sheet.SizeMin = FVector2f(700.f, 700.f);
	Sheet.SizeMax = FVector2f(1100.f, 1100.f);
	Sheet.Rise = 0.f;
	Sheet.AlphaKeys = { {0.f, 0.f}, {0.05f, 0.35f}, {0.5f, 0.18f}, {1.f, 0.f} };
	Sheet.VelocityMin = FVector3f(0.3f * Drag, -Side * Drag, 0.f);
	Sheet.VelocityMax = FVector3f(1.f * Drag, Side * Drag, 0.f);
	Sheet.bFaceUp = true;
	Sheet.SpawnOffset = FVector3f(250.f, 0.f, 25.f);
	Sheet.SortOrder = 0;

	// 흙 줄기와 자갈: 앞머리에서 낮게 튀어 떨어진다(선 재질은 입자 색을 쓴다).
	FSpriteLayer Grit{ TEXT("Grit"), StrandMaterial, 30.f / Burst, {0.35f, 0.6f}, {4.f, 40.f}, {9.f, 120.f}, {0.f, 0.f}, 0.f, -1800.f, Drag, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 0.9f}, {0.6f, 0.6f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Grit.bUseVelocity = true;
	Grit.VelocityMin = FVector3f(0.4f * Drag, -Side * Drag, 0.01f * Drag);
	Grit.VelocityMax = FVector3f(1.f * Drag, Side * Drag, 0.04f * Drag);
	Grit.BoxSize = FVector3f(300.f, 150.f, 20.f);
	Grit.SpawnOffset = Floor;
	Grit.Tint = DustColor;

	FSpriteLayer Pebbles{ TEXT("Pebbles"), StrandMaterial, 14.f / Burst, {0.6f, 1.f}, {8.f, 8.f}, {22.f, 22.f}, {0.f, 0.f}, 0.f, -2600.f, Drag, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.85f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Pebbles.bUseVelocity = true;
	Pebbles.VelocityMin = FVector3f(0.25f * Drag, -Side * Drag, 0.02f * Drag);
	Pebbles.VelocityMax = FVector3f(0.9f * Drag, Side * Drag, 0.06f * Drag);
	Pebbles.BoxSize = FVector3f(300.f, 150.f, 20.f);
	Pebbles.SpawnOffset = Floor;
	Pebbles.Tint = FLinearColor(DustColor.R * 0.35f, DustColor.G * 0.35f, DustColor.B * 0.35f, 1.f);

	const FSpriteLayer Layers[] = { Sheet, Wall, Grit, Pebbles };
	const float Half = MaxReach * (Side + 0.1f) + 1200.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-1200.f, -Half, -300.f), FVector(MaxReach + 1500.f, Half, 1500.f), Burst);
	if (!System)
	{
		return nullptr;
	}
	FNiagaraVariable Reach(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Reach"));
	Reach.SetValue(MaxReach);
	System->GetExposedParameters().AddParameter(Reach);
	System->GetExposedParameters().SetParameterData(Reach.GetData(), Reach);
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		UNiagaraStatelessModule_AddVelocity* const Velocity = Emitter ? Get<UNiagaraStatelessModule_AddVelocity>(*Emitter) : nullptr;
		if (!Velocity)
		{
			continue;
		}
		Velocity->LinearVelocityScale.Mode = ENiagaraDistributionMode::Binding;
		Velocity->LinearVelocityScale.ParameterBinding = FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Reach"));
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildFireWarningSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	const FVector3f Base(Radius * 2.f, Radius * 2.f, 10.f);

	// 바닥에 낮게 깔려 깜빡이는 열빛. 거의 움직이지 않고 짧게 켜졌다 꺼진다.
	FSpriteLayer Glow{ TEXT("Glow"), GlowMaterial, 14.f, {0.3f, 0.5f}, {160.f, 160.f}, {240.f, 240.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 0.7f}, {0.5f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.3f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.8f}, {1.f, 1.1f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Glow.BoxSize = Base;
	Glow.bUseVelocity = true;
	Glow.VelocityMin = FVector3f(-10.f, -10.f, 10.f);
	Glow.VelocityMax = FVector3f(10.f, 10.f, 40.f);

	// 틈에서 가늘게 오르는 연기.
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 8.f, {1.f, 1.6f}, {90.f, 90.f}, {150.f, 150.f}, {0.f, 0.f}, 0.f, 120.f, 0.6f, 80.f, 0.01f,
		{ {0.f, 6.f}, {0.4f, 4.f}, {1.f, 4.f} }, { {0.f, 0.f}, {0.2f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.BoxSize = Base;
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-20.f, -20.f, 100.f);
	Smoke.VelocityMax = FVector3f(20.f, 20.f, 200.f);

	// 위로 튀는 불씨. 타격이 가까워 보이도록 빠르게 많이 오른다.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 30.f, {0.5f, 0.9f}, {6.f, 18.f}, {10.f, 34.f}, {0.f, 0.f}, 0.f, 150.f, 0.5f, 200.f, 0.01f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.BoxSize = Base;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-120.f, -120.f, 250.f);
	Embers.VelocityMax = FVector3f(120.f, 120.f, 600.f);

	const FSpriteLayer Layers[] = { Smoke, Glow, Embers };
	const float Spread = Radius + 400.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread, -Spread, -100.f), FVector(Spread, Spread, 900.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildFireWarningBeatSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* EmberMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	// 0.1초 동안 한꺼번에 나온다.
	const float Burst = 0.1f;
	const FVector3f Base(Radius * 2.f, Radius * 2.f, 10.f);

	FSpriteLayer Flash{ TEXT("Flash"), GlowMaterial, 40.f, {0.18f, 0.28f}, {200.f, 200.f}, {320.f, 320.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.4f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {1.f, 0.f} }, { {0.f, 0.7f}, {1.f, 1.3f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Flash.BoxSize = Base;
	Flash.bUseVelocity = true;
	Flash.VelocityMin = FVector3f(-10.f, -10.f, 30.f);
	Flash.VelocityMax = FVector3f(10.f, 10.f, 80.f);

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 260.f, {0.5f, 0.8f}, {8.f, 24.f}, {14.f, 44.f}, {0.f, 0.f}, 0.f, 150.f, 0.5f, 200.f, 0.01f,
		{ {0.f, 1.2f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.BoxSize = Base;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-200.f, -200.f, 500.f);
	Embers.VelocityMax = FVector3f(200.f, 200.f, 1100.f);

	const FSpriteLayer Layers[] = { Flash, Embers };
	const float Spread = Radius + 500.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread, -Spread, -100.f), FVector(Spread, Spread, 1200.f), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildAttackWarningGlintSystem(const FString& PackagePath, UMaterialInterface* GlintMaterial,
	UMaterialInterface* SparkMaterial, float Size)
{
	using namespace knightMonsterFX;
	if (!GlintMaterial)
	{
		return nullptr;
	}
	// 0.1초 동안 한꺼번에 나온다(십자 빛 한 장).
	const float Burst = 0.1f;

	// 확 커졌다가 줄며 사라지는 십자 빛. 밝게 넣어 블룸이 번지게 한다.
	FSpriteLayer Glint{ TEXT("Glint"), GlintMaterial, 10.f, {0.32f, 0.32f}, {Size, Size}, {Size, Size}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 4.f}, {0.3f, 2.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.4f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.35f}, {0.12f, 1.f}, {1.f, 0.55f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Glint.SpawnRadius = 0.f;

	// 부위에서 사방으로 짧게 튀는 불티.
	FSpriteLayer Sparks{ TEXT("Sparks"), SparkMaterial, 100.f, {0.2f, 0.35f}, {8.f, 40.f}, {14.f, 80.f}, {0.f, 0.f}, 0.f, 0.f, 4.f, 0.f, 0.f,
		{ {0.f, 2.5f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.4f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Sparks.SpawnRadius = 10.f;
	Sparks.bUseVelocity = true;
	Sparks.VelocityMin = FVector3f(-1600.f, -1600.f, -900.f);
	Sparks.VelocityMax = FVector3f(1600.f, 1600.f, 1600.f);

	const FSpriteLayer Layers[] = { Glint, Sparks };
	const float Spread = Size + 400.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread), FVector(Spread), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildHitSurfaceSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* ChipMaterial, FLinearColor GlowColor, FLinearColor ChipColor, int32 GlowCount, int32 ChipCount, float Speed, float ChipSize,
	int32 LingerCount, float LingerLife, bool bTwinkle)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial && !ChipMaterial)
	{
		return nullptr;
	}
	// 0.05초 동안 한꺼번에 나온다. 개수 = 생성률 x 시간.
	const float Burst = 0.05f;

	// 빛줄기: 맞은 면에서 원뿔로 빠르게 튀고 짧게 사라지는 가는 선(속도 방향으로 늘인다). 조금 떨어진다.
	FSpriteLayer Glow{ TEXT("Glow"), GlowCount > 0 ? GlowMaterial : nullptr, GlowCount / Burst, {0.12f, 0.26f}, {3.f, 18.f}, {6.f, 46.f},
		{0.f, 0.f}, 0.f, -1400.f, 3.f, 0.f, 0.f,
		{ {0.f, 6.f}, {0.4f, 3.f}, {1.f, 1.f} }, { {0.f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.35f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Glow.SpawnRadius = 6.f;
	Glow.bUseVelocity = true;
	Glow.VelocityMin = FVector3f(-Speed * 0.9f, -Speed * 0.9f, Speed * 0.35f);
	Glow.VelocityMax = FVector3f(Speed * 0.9f, Speed * 0.9f, Speed * 1.6f);
	Glow.Tint = GlowColor;

	// 조각: 더 느리게 튀어 포물선으로 떨어지며 돈다. 끝에서 흐려진다.
	FSpriteLayer Chips{ TEXT("Chips"), ChipCount > 0 ? ChipMaterial : nullptr, ChipCount / Burst, {0.35f, 0.6f}, {ChipSize * 0.6f, ChipSize * 0.6f},
		{ChipSize * 1.4f, ChipSize * 1.4f}, {0.f, 0.f}, 0.f, -2200.f, 1.2f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.8f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Chips.SpawnRadius = 8.f;
	Chips.bUseVelocity = true;
	Chips.VelocityMin = FVector3f(-Speed * 0.5f, -Speed * 0.5f, Speed * 0.3f);
	Chips.VelocityMax = FVector3f(Speed * 0.5f, Speed * 0.5f, Speed * 0.9f);
	Chips.Tint = ChipColor;

	// 남는 빛: 맞은 자리 둘레에서 천천히 흩어지며 떨어지는 작은 알갱이. 순간 섬광이 사라진 뒤에도 어느 재질을 쳤는지 남는다.
	// 깜빡임(bTwinkle)은 알파를 몇 번 오르내려 반짝이게 한다(결정 가루).
	TArray<TPair<float, float>> LingerAlpha = { {0.f, 0.f}, {0.06f, 1.f}, {0.7f, 0.7f}, {1.f, 0.f} };
	if (bTwinkle)
	{
		LingerAlpha = { {0.f, 0.f}, {0.06f, 1.f}, {0.2f, 0.25f}, {0.32f, 1.f}, {0.46f, 0.2f}, {0.6f, 0.9f}, {0.78f, 0.15f}, {1.f, 0.f} };
	}
	FSpriteLayer Linger{ TEXT("Linger"), LingerCount > 0 ? GlowMaterial : nullptr, LingerCount / Burst, {LingerLife * 0.7f, LingerLife * 1.2f},
		{8.f, 8.f}, {16.f, 16.f}, {0.f, 0.f}, 0.f, bTwinkle ? -60.f : -260.f, 2.5f, bTwinkle ? 60.f : 0.f, 0.02f,
		{ {0.f, 7.f}, {0.5f, 5.f}, {1.f, 2.5f} }, LingerAlpha, { {0.f, 1.f}, {1.f, 0.7f} },
		ENiagaraSpriteAlignment::Unaligned, 3 };
	Linger.SpawnRadius = 28.f;
	Linger.bUseVelocity = true;
	Linger.VelocityMin = FVector3f(-160.f, -160.f, bTwinkle ? 20.f : 0.f);
	Linger.VelocityMax = FVector3f(160.f, 160.f, bTwinkle ? 140.f : 120.f);
	Linger.Tint = GlowColor;

	const FSpriteLayer Layers[] = { Chips, Glow, Linger };
	const float Margin = Speed + 300.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Margin), FVector(Margin), Burst);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildAttackWarningEmberSystem(const FString& PackagePath, UMaterialInterface* EmberMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!EmberMaterial)
	{
		return nullptr;
	}
	// 부위 둘레에서 몇 개씩만 천천히 피어올라 흔들리다 사라진다. 몸을 가리지 않게 작고 옅게 둔다.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 18.f, {0.7f, 1.2f}, {9.f, 9.f}, {20.f, 20.f}, {0.f, 0.f}, 0.f, 0.f, 0.6f, 60.f, 0.01f,
		{ {0.f, 1.6f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.15f, 0.8f}, {0.7f, 0.5f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Embers.BoxSize = FVector3f(Radius * 2.f);
	Embers.SpawnRadius = 0.f;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-30.f, -30.f, 40.f);
	Embers.VelocityMax = FVector3f(30.f, 30.f, 120.f);

	const FSpriteLayer Layers[] = { Embers };
	const float Spread = Radius + 300.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread), FVector(Spread, Spread, Spread + 300.f));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDownContactSystem(const FString& PackagePath, UMaterialInterface* DustMaterial,
	UMaterialInterface* FireMaterial, UMaterialInterface* EmberMaterial, FVector BodyExtent, FLinearColor DustTint, UMaterialInterface* GlowDecalMaterial)
{
	using namespace knightMonsterFX;
	if (!DustMaterial)
	{
		return nullptr;
	}
	const FVector3f Box = FVector3f(BodyExtent) * 2.f;
	// 몸 밑에서 옆으로 번지며 낮게 깔리는 흙먼지. 거의 오르지 않아 몸이 바닥에 파묻힌 경계를 덮는다.
	FSpriteLayer Dust{ TEXT("Dust"), DustMaterial, 40.f, {2.2f, 3.2f}, {180.f, 180.f}, {300.f, 300.f}, {0.f, 0.f}, 0.f, 15.f, 0.6f, 20.f, 0.003f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.25f, 0.7f}, {0.7f, 0.45f}, {1.f, 0.f} }, { {0.f, 0.7f}, {1.f, 1.5f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Dust.BoxSize = FVector3f(Box.X, Box.Y, Box.Z);
	Dust.SpawnOffset = FVector3f(0.f, 0.f, 60.f);
	Dust.bUseVelocity = true;
	Dust.VelocityMin = FVector3f(-30.f, -70.f, 0.f);
	Dust.VelocityMax = FVector3f(30.f, 70.f, 20.f);
	Dust.Tint = DustTint;

	// 몸 밑 틈에서 낮게 일렁이는 잔불.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 40.f, {0.8f, 1.4f}, {5.f, 10.f}, {8.f, 18.f}, {0.f, 0.f}, 0.f, 80.f, 0.5f, 120.f, 0.02f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.BoxSize = FVector3f(Box.X, Box.Y * 1.2f, Box.Z);
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-60.f, -80.f, 40.f);
	Embers.VelocityMax = FVector3f(60.f, 80.f, 160.f);

	TArray<FSpriteLayer> Layers = { Dust, Embers };
	if (FireMaterial)
	{
		FSpriteLayer Flames{ TEXT("Flames"), FireMaterial, 28.f, {0.4f, 0.7f}, {60.f, 60.f}, {110.f, 110.f}, {0.f, 0.f}, 0.f, 120.f, 0.f, 80.f, 0.02f,
			{ {0.f, 1.1f}, {0.5f, 0.7f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.15f, 0.8f}, {0.6f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.3f} },
			ENiagaraSpriteAlignment::Unaligned, 1 };
		Flames.BoxSize = FVector3f(Box.X * 0.8f, Box.Y * 0.9f, Box.Z * 0.5f);
		Flames.bUseVelocity = true;
		Flames.VelocityMin = FVector3f(-20.f, -20.f, 30.f);
		Flames.VelocityMax = FVector3f(20.f, 20.f, 90.f);
		Layers.Add(Flames);
	}
	if (GlowDecalMaterial)
	{
		// 몸 밑 바닥의 달아오른 균열. 장판 공격으로 읽히지 않게 몸통 크기 안에만 깐다. 수명이 겹치게 천천히 새로 깔아 누워 있는 내내 이어지고, 꺼지면 남은 것이 식어 사라진다.
		FSpriteLayer Glow{ TEXT("Glow"), GlowDecalMaterial, 1.2f, {4.f, 5.f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.2f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
			ENiagaraSpriteAlignment::Unaligned, 0 };
		Glow.bUseVelocity = true;
		Glow.bDecal = true;
		Glow.bRandomColorSeed = true;
		Glow.BoxSize = FVector3f(Box.X * 0.3f, Box.Y * 0.1f, 0.f);
		Glow.DecalSizeMin = FVector3f(600.f, BodyExtent.X * 0.6f, BodyExtent.X * 0.6f);
		Glow.DecalSizeMax = FVector3f(600.f, BodyExtent.X * 0.75f, BodyExtent.X * 0.75f);
		Layers.Insert(Glow, 0);
	}
	const FVector Margin(400.f, 400.f, 400.f);
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, -BodyExtent - Margin, BodyExtent + Margin);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildBurnSystem(const FString& PackagePath, UMaterialInterface* FireMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, FVector BodyExtent, float FlameScale)
{
	using namespace knightMonsterFX;
	if (!FireMaterial)
	{
		return nullptr;
	}
	const FVector3f Box = FVector3f(BodyExtent) * 2.f;
	// 몸 곳곳에서 붙었다 꺼지는 작은 불꽃. 위로 날리며 금방 사라진다.
	FSpriteLayer Flames{ TEXT("Flames"), FireMaterial, 45.f, {0.35f, 0.6f}, {50.f, 50.f}, {95.f, 95.f}, {0.f, 0.f}, 0.f, 250.f, 0.f, 150.f, 0.02f,
		{ {0.f, 1.2f}, {0.5f, 0.8f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.6f, 0.8f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Flames.BoxSize = Box;
	Flames.bUseVelocity = true;
	Flames.VelocityMin = FVector3f(-30.f, -30.f, 60.f);
	Flames.VelocityMax = FVector3f(30.f, 30.f, 160.f);

	// 그을린 연기: 몸 위쪽에서 가늘게 피어오른다.
	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 8.f, {0.9f, 1.4f}, {50.f, 50.f}, {90.f, 90.f}, {0.f, 0.f}, 0.f, 120.f, 0.5f, 60.f, 0.02f,
		{ {0.f, 3.f}, {0.4f, 1.5f}, {1.f, 1.5f} }, { {0.f, 0.f}, {0.2f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.2f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Smoke.BoxSize = FVector3f(Box.X, Box.Y, Box.Z * 0.5f);
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-20.f, -20.f, 80.f);
	Smoke.VelocityMax = FVector3f(20.f, 20.f, 160.f);

	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 18.f, {0.5f, 0.9f}, {3.f, 8.f}, {5.f, 14.f}, {0.f, 0.f}, 0.f, 150.f, 0.5f, 150.f, 0.02f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 2 };
	Embers.BoxSize = Box;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-120.f, -120.f, 50.f);
	Embers.VelocityMax = FVector3f(120.f, 120.f, 250.f);

	for (FSpriteLayer* const Layer : { &Flames, &Smoke })
	{
		Layer->SizeMin *= FlameScale;
		Layer->SizeMax *= FlameScale;
		Layer->Rate *= FlameScale;
	}

	const FSpriteLayer Layers[] = { Smoke, Flames, Embers };
	const FVector Margin(200.f, 200.f, 400.f);
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, -BodyExtent - Margin, BodyExtent + Margin);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildScorchMarkSystem(const FString& PackagePath, UMaterialInterface* FireMaterial,
	UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial, UMaterialInterface* ScorchMaterial, float Radius)
{
	using namespace knightMonsterFX;
	if (!FireMaterial || !ScorchMaterial)
	{
		return nullptr;
	}
	const FVector3f Box(Radius * 1.6f, Radius * 1.6f, 20.f);
	// 크기는 Radius 기준이라 몸집이 큰 몬스터는 Radius만 키우면 된다.
	const FVector2f FlameSize(Radius * 1.1f, Radius * 1.1f);
	const FVector2f FlameSizeMax(Radius * 1.9f, Radius * 1.9f);

	// 지나간 자리의 그을음 두세 장(겹쳐 무늬가 한 장보다 덜 반복돼 보인다). 노란 균열이 붉게 식으며 사라진다.
	FSpriteLayer Scorch{ TEXT("Scorch"), ScorchMaterial, 25.f, {3.5f, 4.5f}, {350.f, 350.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.05f, 1.f}, {0.5f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.9f}, {0.1f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Scorch.bUseVelocity = true;
	Scorch.bDecal = true;
	Scorch.bRandomColorSeed = true;
	Scorch.SpawnRadius = Radius * 0.3f;
	Scorch.DecalSizeMin = FVector3f(300.f, Radius * 1.5f, Radius * 1.5f);
	Scorch.DecalSizeMax = FVector3f(300.f, Radius * 2.f, Radius * 2.f);
	
	// 바닥에 낮게 남은 작은 불꽃.
	FSpriteLayer Flames{ TEXT("Flames"), FireMaterial, 40.f, {0.5f, 1.f}, FlameSize, FlameSizeMax, {0.f, 0.f}, 0.f, 200.f, 0.f, 120.f, 0.02f,
		{ {0.f, 1.2f}, {0.5f, 0.8f}, {1.f, 0.3f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.6f, 0.7f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.4f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Flames.BoxSize = Box;
	Flames.bUseVelocity = true;
	Flames.VelocityMin = FVector3f(-40.f, -40.f, 100.f);
	Flames.VelocityMax = FVector3f(40.f, 40.f, 260.f);

	FSpriteLayer Smoke{ TEXT("Smoke"), SmokeMaterial, 12.f, {1.f, 1.5f}, FlameSize, FlameSizeMax, {0.f, 0.f}, 0.f, 100.f, 0.5f, 60.f, 0.02f,
		{ {0.f, 3.f}, {0.4f, 1.5f}, {1.f, 1.5f} }, { {0.f, 0.f}, {0.2f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Smoke.BoxSize = Box;
	Smoke.bUseVelocity = true;
	Smoke.VelocityMin = FVector3f(-20.f, -20.f, 60.f);
	Smoke.VelocityMax = FVector3f(20.f, 20.f, 140.f);

	// 바닥에서 천천히 날아오르는 불씨. 불꽃보다 조금 더 남는다.
	FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 50.f, {0.8f, 1.6f}, {6.f, 16.f}, {10.f, 28.f}, {0.f, 0.f}, 0.f, 120.f, 0.5f, 120.f, 0.02f,
		{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
		ENiagaraSpriteAlignment::VelocityAligned, 3 };
	Embers.BoxSize = Box;
	Embers.bUseVelocity = true;
	Embers.VelocityMin = FVector3f(-150.f, -150.f, 80.f);
	Embers.VelocityMax = FVector3f(150.f, 150.f, 400.f);
	
	const FSpriteLayer Layers[] = { Scorch, Smoke, Flames, Embers };
	const float Margin = Radius * 2.f + 300.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -300.f), FVector(Margin, Margin, 600.f), 1.f);
	if (!System)
	{
		return nullptr;
	}
	// 한 번에 터뜨린다. 일회성 이미터는 루프가 끝나면 남은 입자도 사라지므로, 생성률 대신 버스트로 놓고 루프를 각 레이어 수명만큼 둔다
	// (그을음 데칼이 4초 넘게 남아야 한다).
	const int32 MinCounts[] = { 2, 6, 16, 30 };
	const int32 MaxCounts[] = { 3, 8, 20, 40 };
	for (int32 Index = 0; Index < FMath::Min(System->GetEmitterHandles().Num(), int32(UE_ARRAY_COUNT(Layers))); ++Index)
	{
		if (UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter())
		{
			SetBurst(*Emitter, MinCounts[Index], MaxCounts[Index], Layers[Index].Life.Y);
			Emitter->PostEditChange();
		}
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDustAuraSystem(const FString& PackagePath, UMaterialInterface* DustMaterial,
	UMaterialInterface* GrainMaterial, UMaterialInterface* DecalMaterial, float Radius, float Interval, int32 DecalCount, float DecalLifeTime,
	FVector BodyExtent, FLinearColor DustTint, FLinearColor GrainTint)
{
	using namespace knightMonsterFX;
	if (!DustMaterial)
	{
		return nullptr;
	}
	// 바닥에 내려앉는 가루 자국: 0.1초 동안 한꺼번에 놓는다. 범위 안에 고르게 흩어 놓아 얼룩이 겹치고 끊기며 경계가 선으로 보이지 않는다.
	const float SettleBurst = 0.1f;
	FSpriteLayer Settle{ TEXT("Settle"), DecalMaterial, DecalCount / SettleBurst, {DecalLifeTime * 0.85f, DecalLifeTime * 1.15f}, {400.f, 400.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.3f, 1.f}, {0.6f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 1.f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Settle.RingRadius = FVector2f(Radius * 0.08f, Radius * 0.9f);
	Settle.bUseVelocity = true;
	Settle.bDecal = true;
	Settle.bRandomColorSeed = true;
	Settle.DecalSizeMin = FVector3f(300.f, 450.f, 450.f);
	Settle.DecalSizeMax = FVector3f(300.f, 760.f, 760.f);
	Settle.OnceDuration = SettleBurst;

	// 바닥에 낮게 깔리는 가루. 반지름의 절반부터 가장자리 바로 안쪽까지 뿌린다.
	// 발과 공격 예고를 가리지 않게 작은 조각을 낮게 깐다. 연기 재질은 바닥에 닿은 부분이 흐려지므로 스프라이트 반지름의 절반쯤 띄운다.
	FSpriteLayer Haze{ TEXT("Haze"), DustMaterial, 44.f, {3.5f, 5.f}, {120.f, 120.f}, {190.f, 190.f}, {0.f, 0.f}, 0.f, 0.f, 0.4f, 35.f, 0.002f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.25f, 0.5f}, {0.7f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.7f}, {1.f, 1.4f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Haze.RingRadius = FVector2f(Radius * 0.5f, Radius * 0.95f);
	Haze.SpawnOffset = FVector3f(0.f, 0.f, 80.f);
	Haze.PointSpeed = FVector2f(15.f, 50.f);
	Haze.Tint = DustTint;

	// 몸 가까이는 한 겹 더 깔아 짙게 한다. 바깥으로 갈수록 듬성듬성해져 경계가 선으로 보이지 않는다.
	FSpriteLayer HazeNear = Haze;
	HazeNear.Name = TEXT("HazeNear");
	HazeNear.Rate = 22.f;
	HazeNear.RingRadius = FVector2f(Radius * 0.1f, Radius * 0.6f);
	HazeNear.PointSpeed = FVector2f(30.f, 80.f);

	// 몸에서 흘러내리는 가루. 가루가 어디서 나오는지 보이게 몸 둘레에서 생겨 아래로 떨어진다.
	FSpriteLayer Shed{ TEXT("Shed"), DustMaterial, 20.f, {1.6f, 2.4f}, {120.f, 120.f}, {220.f, 220.f}, {0.f, 0.f}, 0.f, 0.f, 0.3f, 40.f, 0.004f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.2f, 0.8f}, {0.7f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Shed.BoxSize = FVector3f(BodyExtent.X * 2.f, BodyExtent.Y * 2.f, BodyExtent.Z);
	Shed.SpawnOffset = FVector3f(0.f, 0.f, BodyExtent.Z * 1.5f);
	Shed.bUseVelocity = true;
	Shed.VelocityMin = FVector3f(-60.f, -60.f, -220.f);
	Shed.VelocityMax = FVector3f(60.f, 60.f, -90.f);
	Shed.Tint = DustTint;

	// 가루 알갱이: 낮게 떠다니며 반짝이는 잔 입자. 연기가 아니라 가루로 읽히게 한다.
	FSpriteLayer Grains{ TEXT("Grains"), GrainMaterial, 90.f, {1.8f, 3.2f}, {5.f, 5.f}, {11.f, 11.f}, {0.f, 0.f}, 0.f, 0.f, 0.5f, 120.f, 0.004f,
		{ {0.f, 1.f}, {0.5f, 0.6f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.2f, 1.f}, {0.8f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Grains.RingRadius = FVector2f(Radius * 0.1f, Radius * 0.95f);
	Grains.SpawnOffset = FVector3f(0.f, 0.f, 40.f);
	Grains.bUseVelocity = true;
	Grains.VelocityMin = FVector3f(-40.f, -40.f, 10.f);
	Grains.VelocityMax = FVector3f(40.f, 40.f, 90.f);
	Grains.Tint = GrainTint;

	// 나머지 레이어는 Interval 동안만 생성한다. Interval마다 이어 놓으면 끊기지 않고, 놓인 가루는 그 자리에서 수명대로 진다.
	const FSpriteLayer Layers[] = { Settle, Haze, HazeNear, Shed, Grains };
	const float Spread = Radius + 800.f;
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Spread, -Spread, -400.f), FVector(Spread, Spread, BodyExtent.Z * 2.f + 500.f), Interval);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildDustClingSystem(const FString& PackagePath, UMaterialInterface* DustMaterial,
	UMaterialInterface* GrainMaterial, FVector BodyExtent, FLinearColor DustTint, FLinearColor GrainTint, float OnceDuration, float RateScale)
{
	using namespace knightMonsterFX;
	if (!DustMaterial)
	{
		return nullptr;
	}
	const FVector3f Box = FVector3f(BodyExtent) * 2.f;
	// 몸 둘레에 달라붙어 천천히 감기는 가루.
	FSpriteLayer Wisps{ TEXT("Wisps"), DustMaterial, 28.f * RateScale, {0.7f, 1.1f}, {45.f, 45.f}, {80.f, 80.f}, {0.f, 0.f}, 0.f, 0.f, 0.5f, 60.f, 0.02f,
		{ {0.f, 1.f}, {1.f, 0.9f} }, { {0.f, 0.f}, {0.25f, 0.9f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.4f} },
		ENiagaraSpriteAlignment::Unaligned, 0 };
	Wisps.BoxSize = Box;
	Wisps.bUseVelocity = true;
	Wisps.VelocityMin = FVector3f(-25.f, -25.f, -10.f);
	Wisps.VelocityMax = FVector3f(25.f, 25.f, 50.f);
	Wisps.Tint = DustTint;

	FSpriteLayer Grains{ TEXT("Grains"), GrainMaterial, 40.f * RateScale, {0.5f, 0.9f}, {2.5f, 2.5f}, {5.f, 5.f}, {0.f, 0.f}, 0.f, 0.f, 0.5f, 200.f, 0.02f,
		{ {0.f, 1.f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.15f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
		ENiagaraSpriteAlignment::Unaligned, 1 };
	Grains.BoxSize = Box;
	Grains.bUseVelocity = true;
	Grains.VelocityMin = FVector3f(-60.f, -60.f, -30.f);
	Grains.VelocityMax = FVector3f(60.f, 60.f, 80.f);
	Grains.Tint = GrainTint;

	const FSpriteLayer Layers[] = { Wisps, Grains };
	const FVector Margin(200.f, 200.f, 300.f);
	return BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, -BodyExtent - Margin, BodyExtent + Margin, OnceDuration);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildGroundDustSystem(const FString& PackagePath, UMaterialInterface* Material, float Radius)
{
	using namespace knightMonsterFX;
	bool bCreated = false;
	UNiagaraSystem* const System = Material ? LoadOrDuplicateTemplate(PackagePath, bCreated) : nullptr;
	if (!System)
	{
		return nullptr;
	}

	const float MaxLifetime = 2.f;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			continue;
		}
		EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
			UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_Drag::StaticClass(),
			UNiagaraStatelessModule_AccelerationForce::StaticClass(), UNiagaraStatelessModule_SpriteRotationRate::StaticClass(),
			UNiagaraStatelessModule_ScaleColor::StaticClass(), UNiagaraStatelessModule_ScaleSpriteSize::StaticClass() });

		// 한 번 터지고 끝난다. 루프 길이를 수명보다 길게 두어 마지막 입자까지 보이고 나서 시스템이 끝나게 한다.
		if (FNiagaraEmitterStateData* const State = GetProtected<FNiagaraEmitterStateData>(*Emitter, TEXT("EmitterState")))
		{
			State->LoopBehavior = ENiagaraLoopBehavior::Once;
			State->LoopDuration.InitConstant(MaxLifetime);
		}
		for (int32 Index = 0; Index < Emitter->GetNumSpawnInfos(); ++Index)
		{
			Emitter->GetSpawnInfoByIndex(Index)->bEnabled = false;
		}
		FNiagaraStatelessSpawnInfo& Spawn = *Emitter->GetSpawnInfoByIndex(0);
		Spawn.bEnabled = true;
		Spawn.Type = ENiagaraStatelessSpawnInfoType::Burst;
		Spawn.SpawnTime = 0.f;
		Spawn.Amount.Mode = ENiagaraDistributionMode::UniformRange;
		Spawn.Amount.Min = 32;
		Spawn.Amount.Max = 40;

		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
		{
			Init->LifetimeDistribution.InitRange(MaxLifetime * 0.6f, MaxLifetime);
			SetUniformRange(Init->SpriteSizeDistribution, Radius * 0.22f, Radius * 0.38f);
			Init->SpriteRotationDistribution.InitRange(-180.f, 180.f);
			Init->ColorDistribution = FNiagaraDistributionColor(FLinearColor(0.42f, 0.38f, 0.33f, 1.f));
		}
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
			Shape->RingRadius.InitRange(Radius * 0.1f, Radius * 0.3f);
		}
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			Velocity->VelocityType = ENSM_VelocityType::FromPoint;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->PointOrigin = FVector3f(0.f, 0.f, -Radius * 0.15f);
			Velocity->PointVelocityDistribution.InitRange(Radius * 1.6f, Radius * 2.4f);
		}
		// 빠르게 퍼졌다가 금방 멈추고 천천히 피어오른다.
		if (UNiagaraStatelessModule_Drag* const Drag = Get<UNiagaraStatelessModule_Drag>(*Emitter))
		{
			Drag->DragDistribution.InitConstant(3.f);
		}
		if (UNiagaraStatelessModule_AccelerationForce* const Rise = Get<UNiagaraStatelessModule_AccelerationForce>(*Emitter))
		{
			Rise->CoordinateSpace = ENiagaraCoordinateSpace::World;
			Rise->AccelerationDistribution.InitConstant(FVector3f(0.f, 0.f, Radius * 0.15f));
		}
		if (UNiagaraStatelessModule_SpriteRotationRate* const Spin = Get<UNiagaraStatelessModule_SpriteRotationRate>(*Emitter))
		{
			Spin->RotationRateDistribution.InitRange(-30.f, 30.f);
		}
		if (UNiagaraStatelessModule_ScaleColor* const Color = Get<UNiagaraStatelessModule_ScaleColor>(*Emitter))
		{
			FNiagaraDistributionColor& Curve = Color->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(4);
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], { {0.f, 1.f}, {1.f, 1.f} });
			}
			SetCurve(Curve.ChannelCurves[3], { {0.f, 0.f}, {0.08f, 0.6f}, {0.5f, 0.35f}, {1.f, 0.f} });
			Curve.UpdateValuesFromDistribution();
		}
		if (UNiagaraStatelessModule_ScaleSpriteSize* const Size = Get<UNiagaraStatelessModule_ScaleSpriteSize>(*Emitter))
		{
			FNiagaraDistributionVector2& Curve = Size->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(2);
			for (int32 Channel = 0; Channel < 2; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 2.2f} });
			}
			Curve.UpdateValuesFromDistribution();
		}
		SetSprite(*Emitter, Material);

		if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds"))) *Bounds = FBox(FVector(-Radius * 2.5f, -Radius * 2.5f, -Radius * 0.5f), FVector(Radius * 2.5f, Radius * 2.5f, Radius * 1.5f));
		Emitter->PostEditChange();
	}
	return Finish(System, bCreated);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildWindStreakSystem(const FString& PackagePath, UMaterialInterface* Material, FVector BoxCenter, FVector BoxExtent,
	float Speed, float StreakLength)
{
	using namespace knightMonsterFX;
	bool bCreated = false;
	UNiagaraSystem* const System = Material ? LoadOrDuplicateTemplate(PackagePath, bCreated) : nullptr;
	if (!System)
	{
		return nullptr;
	}

	// 줄기 하나가 몸 길이 정도를 지나가고 사라진다.
	const float Lifetime = FMath::Max(BoxExtent.X * 2.f / FMath::Max(Speed, 1.f), 0.1f);
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			continue;
		}
		EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
			UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_ScaleColor::StaticClass(),
			UNiagaraStatelessModule_ScaleSpriteSize::StaticClass() });

		for (int32 Index = 0; Index < Emitter->GetNumSpawnInfos(); ++Index)
		{
			Emitter->GetSpawnInfoByIndex(Index)->bEnabled = false;
		}
		FNiagaraStatelessSpawnInfo& Spawn = *Emitter->GetSpawnInfoByIndex(0);
		Spawn.bEnabled = true;
		Spawn.Type = ENiagaraStatelessSpawnInfoType::Rate;
		Spawn.Rate.InitConstant(120.f);

		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
		{
			Init->LifetimeDistribution.InitRange(Lifetime * 0.6f, Lifetime);
			// 속도 방향 정렬 스프라이트는 Y가 진행 방향이다. 가늘고 길게 둔다.
			Init->SpriteSizeDistribution.Mode = ENiagaraDistributionMode::NonUniformRange;
			Init->SpriteSizeDistribution.Min = FVector2f(16.f, StreakLength * 0.6f);
			Init->SpriteSizeDistribution.Max = FVector2f(30.f, StreakLength);
			Init->SpriteSizeDistribution.ChannelConstantsAndRanges = { 16.f, StreakLength * 0.6f, 30.f, StreakLength };
			Init->ColorDistribution = FNiagaraDistributionColor(FLinearColor(0.9f, 0.92f, 0.95f, 1.f));
		}
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Box;
			// 몸 속에서 나온 줄기는 메시에 가려지므로 상자 겉면에서만 나오게 한다.
			Shape->BoxSize.InitConstant(FVector3f(BoxExtent * 2.f));
			Shape->bBoxSurfaceOnly = true;
			Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(BoxCenter));
		}
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			const FVector3f Min(-Speed, -Speed * 0.03f, -Speed * 0.02f);
			const FVector3f Max(-Speed * 0.8f, Speed * 0.03f, Speed * 0.02f);
			Velocity->VelocityType = ENSM_VelocityType::Linear;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->LinearVelocityDistribution.Mode = ENiagaraDistributionMode::NonUniformRange;
			Velocity->LinearVelocityDistribution.Min = Min;
			Velocity->LinearVelocityDistribution.Max = Max;
			Velocity->LinearVelocityDistribution.ChannelConstantsAndRanges = { Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z };
			Velocity->LinearVelocityScale.InitConstant(1.f);
		}
		if (UNiagaraStatelessModule_ScaleColor* const Color = Get<UNiagaraStatelessModule_ScaleColor>(*Emitter))
		{
			FNiagaraDistributionColor& Curve = Color->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(4);
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], { {0.f, 1.f}, {1.f, 1.f} });
			}
			SetCurve(Curve.ChannelCurves[3], { {0.f, 0.f}, {0.2f, 0.6f}, {0.6f, 0.4f}, {1.f, 0.f} });
			Curve.UpdateValuesFromDistribution();
		}
		// 나타날 때 짧았다가 늘어난다.
		if (UNiagaraStatelessModule_ScaleSpriteSize* const Size = Get<UNiagaraStatelessModule_ScaleSpriteSize>(*Emitter))
		{
			FNiagaraDistributionVector2& Curve = Size->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(2);
			SetCurve(Curve.ChannelCurves[0], { {0.f, 1.f}, {1.f, 0.6f} });
			SetCurve(Curve.ChannelCurves[1], { {0.f, 0.3f}, {0.3f, 1.f}, {1.f, 1.2f} });
			Curve.UpdateValuesFromDistribution();
		}
		SetSprite(*Emitter, Material, ENiagaraSpriteAlignment::VelocityAligned);

		const FVector Margin(Speed * Lifetime + StreakLength, StreakLength, StreakLength);
		if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds"))) *Bounds = FBox(BoxCenter - BoxExtent - Margin, BoxCenter + BoxExtent + FVector(StreakLength));
		Emitter->PostEditChange();
	}
	return Finish(System, bCreated);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicWaveSystem(const FString& PackagePath, UStaticMesh* WaveMesh, UMaterialInterface* WaveMaterial,
	UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial, float WaveRadius, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!WaveMesh || !WaveMaterial)
	{
		return nullptr;
	}
	// 파면 메시(SM_Janhyang_SonicWave)는 테두리 반지름이 약 82cm다.
	const float MeshScale = WaveRadius / 82.f;
	constexpr float WaveLife = 2.f;

	// 첫 레이어는 자리만 잡는다(아래에서 메시 렌더러로 바꾼다). 나머지 둘은 테두리 링에서 나와 뒤로 흐른다.
	FSpriteLayer Layers[3];
	Layers[0].Name = TEXT("Wave");
	Layers[0].Material = WaveMaterial;
	Layers[0].Rate = 1.f;
	Layers[0].Life = FVector2f(WaveLife);
	Layers[0].SizeMin = Layers[0].SizeMax = FVector2f(1.f);
	Layers[0].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].AlphaKeys = { {0.f, 0.f}, {0.03f, 1.f}, {1.f, 1.f} };
	Layers[0].SizeKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].SortOrder = 0;

	// 바람결: 가늘고 긴 속도 정렬 줄기가 테두리에서 벗겨져 뒤로 짧게 흐른다.
	Layers[1].Name = TEXT("Streaks");
	Layers[1].Material = StreakMaterial;
	Layers[1].Rate = 150.f;
	Layers[1].Life = FVector2f(0.18f, 0.32f);
	Layers[1].SizeMin = FVector2f(4.f, 110.f);
	Layers[1].SizeMax = FVector2f(8.f, 260.f);
	Layers[1].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[1].AlphaKeys = { {0.f, 0.f}, {0.2f, 0.3f}, {0.6f, 0.15f}, {1.f, 0.f} };
	Layers[1].SizeKeys = { {0.f, 0.4f}, {0.35f, 1.f}, {1.f, 1.15f} };
	Layers[1].Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Layers[1].SortOrder = 1;

	// 흩날림: 바람결을 따라 천천히 벗겨지며 커지는 옅은 회색 연기 결(몸 주위 잔상과 같은 톤).
	Layers[2].Name = TEXT("Wisps");
	Layers[2].Material = WispMaterial;
	Layers[2].Rate = 30.f;
	Layers[2].Life = FVector2f(0.6f, 1.1f);
	Layers[2].SizeMin = FVector2f(100.f);
	Layers[2].SizeMax = FVector2f(220.f);
	Layers[2].CurlStrength = 300.f;
	Layers[2].CurlFrequency = 0.004f;
	Layers[2].Drag = 1.5f;
	Layers[2].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[2].AlphaKeys = { {0.f, 0.f}, {0.25f, 0.12f}, {1.f, 0.f} };
	Layers[2].SizeKeys = { {0.f, 0.6f}, {1.f, 2.5f} };
	Layers[2].SortOrder = 2;

	const FVector BoundsMin(-1500.f, -WaveRadius * 3.f, -WaveRadius * 3.f);
	const FVector BoundsMax(WaveRadius * 2.f, WaveRadius * 3.f, WaveRadius * 3.f);
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, BoundsMin, BoundsMax);
	if (!System)
	{
		return nullptr;
	}

	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		if (Index == 0)
		{
			// 파면 하나: 로컬 +X(날아가는 방향)로 볼록하게 붙어 날아가며 조금씩 커진다.
			EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
				UNiagaraStatelessModule_ScaleColor::StaticClass(), UNiagaraStatelessModule_ScaleMeshSize::StaticClass() });
			SetBurst(*Emitter, 1, 1, WaveLife);
			if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
			{
				Init->MeshScaleDistribution.InitConstant(FVector3f(MeshScale));
			}
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Sphere;
				Shape->SphereRadius.InitConstant(0.f);
			}
			if (UNiagaraStatelessModule_ScaleMeshSize* const Size = Get<UNiagaraStatelessModule_ScaleMeshSize>(*Emitter))
			{
				FNiagaraDistributionVector3& Curve = Size->ScaleDistribution;
				Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
				Curve.ChannelCurves.SetNum(3);
				for (int32 Channel = 0; Channel < 3; ++Channel)
				{
					SetCurve(Curve.ChannelCurves[Channel], { {0.f, 0.8f}, {0.3f, 1.f}, {1.f, 1.25f} });
				}
				Curve.UpdateValuesFromDistribution();
			}
			SetMeshRenderer(*Emitter, WaveMesh, WaveMaterial);
		}
		else
		{
			// 테두리 링(로컬 X축이 링의 축)에서 생겨, 파면 앞쪽 한 점에서 멀어지는 방향(뒤로, 조금 바깥으로)으로 흐른다.
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
				Shape->RingRadius.InitRange(WaveRadius * 0.9f, WaveRadius * 1.05f);
				Shape->DiscCoverage.InitConstant(0.f);
				Shape->ShapeRotation.InitConstant(FRotator3f(90.f, 0.f, 0.f));
			}
			if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
			{
				Velocity->VelocityType = ENSM_VelocityType::FromPoint;
				Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
				Velocity->PointOrigin = FVector3f(WaveRadius * (Index == 1 ? 3.3f : 5.f), 0.f, 0.f);
				Velocity->PointVelocityDistribution.InitRange(Index == 1 ? 1500.f : 500.f, Index == 1 ? 2500.f : 900.f);
				Velocity->PointVelocityScale.InitConstant(1.f);
			}
			if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
			{
				Init->ColorDistribution = FNiagaraDistributionColor(Tint);
			}
		}
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildResonanceSurface(const FString& PackagePath, UStaticMesh* Mesh, UMaterialInterface* Material,
	float HalfExtent, float Lifetime)
{
	using namespace knightMonsterFX;
	if (!Mesh || !Material || HalfExtent <= 0.f || Lifetime <= 0.f)
	{
		return nullptr;
	}
	const FVector MeshExtent = Mesh->GetBounds().BoxExtent;
	if (MeshExtent.X <= UE_SMALL_NUMBER || MeshExtent.Y <= UE_SMALL_NUMBER)
	{
		return nullptr;
	}
	FSpriteLayer Layer;
	Layer.Name = TEXT("Surface");
	Layer.Material = Material;
	Layer.Life = FVector2f(Lifetime);
	const FVector Extent(HalfExtent, HalfExtent, 100.f);
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, MakeArrayView(&Layer, 1), 0.f, 1.f, -Extent, Extent);
	if (!System)
	{
		return nullptr;
	}
	UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(0).GetStatelessEmitter();
	UNiagaraStatelessModule_InitializeParticle* const Init = Emitter ? Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter) : nullptr;
	if (!Init || Emitter->GetNumSpawnInfos() == 0)
	{
		return nullptr;
	}
	EnableOnly(*Emitter, {UNiagaraStatelessModule_InitializeParticle::StaticClass()});
	SetBurst(*Emitter, 1, 1, Lifetime);
	Init->MeshScaleDistribution.InitConstant(FVector3f(HalfExtent / MeshExtent.X, HalfExtent / MeshExtent.Y, 1.f));
	SetMeshRenderer(*Emitter, Mesh, Material);
	auto& Renderer = *CastChecked<UNiagaraMeshRendererProperties>(Emitter->GetRenderers()[0]);
	Renderer.MaterialParameters.AttributeBindings.Reset();
	auto Bind = [&](FNiagaraVariable& Parameter, FName MaterialParameter)
	{
		System->GetExposedParameters().AddParameter(Parameter);
		System->GetExposedParameters().SetParameterData(Parameter.GetData(), Parameter);
		FNiagaraMaterialAttributeBinding& Binding = Renderer.MaterialParameters.AttributeBindings.AddDefaulted_GetRef();
		Binding.MaterialParameterName = MaterialParameter;
		Binding.NiagaraVariable = Parameter;
		Binding.CacheValues(Emitter);
	};
	FNiagaraVariable Radius(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Radius"));
	Radius.SetValue(0.f);
	Bind(Radius, TEXT("Radius"));
	FNiagaraVariable Direction(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Direction"));
	Direction.SetValue(FLinearColor(1.f, 0.f, 0.f, 0.f));
	Bind(Direction, TEXT("Direction"));
	Emitter->PostEditChange();
	return Finish(System, false);
}

namespace knightMonsterFX
{
	/** 링(RingRotation으로 돌린 원)에서 생겨 PointOrigin에서 멀어지는 방향으로 나간다. Speed가 음수면 그 점으로 빨려 든다. */
	void SetRingFromPoint(UNiagaraStatelessEmitter& Emitter, FVector2f RingRadius, const FRotator3f& RingRotation, const FVector3f& PointOrigin,
		FVector2f Speed, const FVector3f& Offset = FVector3f::ZeroVector)
	{
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(Emitter))
		{
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
			Shape->RingRadius.InitRange(RingRadius.X, RingRadius.Y);
			Shape->DiscCoverage.InitConstant(0.f);
			Shape->ShapeRotation.InitConstant(RingRotation);
			Shape->TransformOffset = FNiagaraDistributionPosition(Offset);
		}
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(Emitter))
		{
			Velocity->VelocityType = ENSM_VelocityType::FromPoint;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->PointOrigin = PointOrigin;
			Velocity->PointVelocityDistribution.InitRange(Speed.X, Speed.Y);
			Velocity->PointVelocityScale.InitConstant(1.f);
		}
	}

	void SetTint(UNiagaraStatelessEmitter& Emitter, const FLinearColor& Tint)
	{
		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(Emitter))
		{
			Init->ColorDistribution = FNiagaraDistributionColor(Tint);
		}
	}
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicChargeSystem(const FString& PackagePath, UMaterialInterface* GlowMaterial,
	UMaterialInterface* StreakMaterial, UMaterialInterface* WispMaterial, float Radius, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!GlowMaterial)
	{
		return nullptr;
	}
	// 빛: 가슴에서 짧게 깜빡이며 겹치는 옅은 빛(발광을 낮게, 하얗게 날아가지 않게).
	FSpriteLayer Glow;
	Glow.Name = TEXT("Glow");
	Glow.Material = GlowMaterial;
	Glow.Rate = 24.f;
	Glow.Life = FVector2f(0.25f, 0.4f);
	Glow.SizeMin = FVector2f(Radius * 0.6f);
	Glow.SizeMax = FVector2f(Radius * 0.9f);
	Glow.ColorKeys = { {0.f, 0.6f}, {1.f, 0.6f} };
	Glow.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.45f}, {1.f, 0.f} };
	Glow.SizeKeys = { {0.f, 0.6f}, {1.f, 1.2f} };
	Glow.SpawnRadius = 15.f;
	Glow.SortOrder = 2;

	// 빨려 드는 바람결: 주위 링에서 생겨 가슴으로 모인다(속도 정렬, 수명 동안 거의 가슴까지 닿음).
	FSpriteLayer Streaks;
	Streaks.Name = TEXT("Inflow");
	Streaks.Material = StreakMaterial;
	Streaks.Rate = 150.f;
	Streaks.Life = FVector2f(0.28f, 0.38f);
	Streaks.SizeMin = FVector2f(5.f, 140.f);
	Streaks.SizeMax = FVector2f(10.f, 280.f);
	Streaks.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Streaks.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.45f}, {0.8f, 0.3f}, {1.f, 0.f} };
	Streaks.SizeKeys = { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 0.6f} };
	Streaks.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Streaks.SortOrder = 1;

	// 빨려 드는 연기 결: 같은 링보다 조금 바깥에서 천천히 모여든다.
	FSpriteLayer Wisps;
	Wisps.Name = TEXT("Wisps");
	Wisps.Material = WispMaterial;
	Wisps.Rate = 18.f;
	Wisps.Life = FVector2f(0.8f, 1.1f);
	Wisps.SizeMin = FVector2f(140.f);
	Wisps.SizeMax = FVector2f(240.f);
	Wisps.CurlStrength = 200.f;
	Wisps.CurlFrequency = 0.004f;
	Wisps.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Wisps.AlphaKeys = { {0.f, 0.f}, {0.4f, 0.14f}, {1.f, 0.f} };
	Wisps.SizeKeys = { {0.f, 1.2f}, {1.f, 0.5f} };
	Wisps.SortOrder = 0;

	const FSpriteLayer Layers[] = { Wisps, Streaks, Glow };
	const FVector Bounds(Radius * 1.6f);
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, -Bounds, Bounds);
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		if (Index == 0)
		{
			// 수평 링 둘레에서 위아래로 조금 흩어진 자리. 수명 동안 링 반지름의 70%쯤 들어온다.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.8f, Radius * 1.2f), FRotator3f(0.f, 0.f, 0.f), FVector3f::ZeroVector, FVector2f(-450.f, -650.f));
		}
		else if (Index == 1)
		{
			// 비스듬히 기운 링(가슴을 감싸는 여러 각도)에서 가슴으로 곧장 빨려 든다.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.7f, Radius), FRotator3f(0.f, 0.f, 0.f), FVector3f::ZeroVector, FVector2f(-1500.f, -2000.f));
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				FNiagaraDistributionRangeRotator& Tilt = Shape->ShapeRotation;
				Tilt.Mode = ENiagaraDistributionMode::NonUniformRange;
				Tilt.Min = FRotator3f(-60.f, 0.f, -60.f);
				Tilt.Max = FRotator3f(60.f, 180.f, 60.f);
				Tilt.ChannelConstantsAndRanges = { -60.f, 0.f, -60.f, 60.f, 180.f, 60.f };
			}
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicInflowSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial,
	UMaterialInterface* WispMaterial, float Radius, float Height, bool bWater, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!WispMaterial || !StreakMaterial)
	{
		return nullptr;
	}
	// 먼지(물안개): 바닥 링에서 피어 가슴 쪽으로 모이며 오른다. 수명 동안 높이의 절반쯤 올라가고 위로 갈수록 옅어진다.
	FSpriteLayer Lift;
	Lift.Name = TEXT("Lift");
	Lift.Material = WispMaterial;
	Lift.Rate = 60.f;
	Lift.Life = FVector2f(0.9f, 1.3f);
	Lift.SizeMin = FVector2f(Radius * 0.5f);
	Lift.SizeMax = FVector2f(Radius * 0.9f);
	Lift.CurlStrength = 250.f;
	Lift.CurlFrequency = 0.003f;
	Lift.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Lift.AlphaKeys = { {0.f, 0.f}, {0.25f, bWater ? 0.3f : 0.35f}, {0.7f, 0.15f}, {1.f, 0.f} };
	Lift.SizeKeys = { {0.f, 0.7f}, {1.f, 1.4f} };
	Lift.SortOrder = 0;

	// 바람결: 바닥 둘레에서 가슴으로 곧게 빨려 오르는 가는 줄기(속도 정렬).
	FSpriteLayer Streaks;
	Streaks.Name = TEXT("Streaks");
	Streaks.Material = StreakMaterial;
	Streaks.Rate = 90.f;
	Streaks.Life = FVector2f(0.35f, 0.5f);
	Streaks.SizeMin = FVector2f(7.f, 200.f);
	Streaks.SizeMax = FVector2f(12.f, 400.f);
	Streaks.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Streaks.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.3f}, {0.8f, 0.15f}, {1.f, 0.f} };
	Streaks.SizeKeys = { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 0.7f} };
	Streaks.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Streaks.SortOrder = 1;

	// 알갱이(물방울): 바닥이 떨리듯 낮게 튀었다 떨어지는 작은 점들.
	FSpriteLayer Grains;
	Grains.Name = TEXT("Grains");
	Grains.Material = bWater ? StreakMaterial : WispMaterial;
	Grains.Rate = bWater ? 220.f : 90.f;
	Grains.Life = FVector2f(0.25f, 0.4f);
	Grains.SizeMin = bWater ? FVector2f(6.f, 14.f) : FVector2f(35.f);
	Grains.SizeMax = bWater ? FVector2f(12.f, 30.f) : FVector2f(70.f);
	Grains.Rise = -1200.f;
	Grains.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Grains.AlphaKeys = { {0.f, 0.f}, {0.15f, bWater ? 0.55f : 0.3f}, {1.f, 0.f} };
	Grains.SizeKeys = { {0.f, 1.f}, {1.f, bWater ? 0.7f : 1.5f} };
	Grains.Alignment = bWater ? ENiagaraSpriteAlignment::VelocityAligned : ENiagaraSpriteAlignment::Unaligned;
	Grains.SortOrder = 2;

	const FSpriteLayer Layers[] = { Lift, Streaks, Grains };
	const float Margin = Radius * 1.6f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -100.f), FVector(Margin, Margin, Height * 1.2f));
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		if (Index == 2)
		{
			// 바닥 원판 안에서 거의 곧장 위로 낮게(최고 50~150cm) 튄다.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.1f, Radius), FRotator3f(0.f, 0.f, 0.f), FVector3f(0.f, 0.f, -Radius * 2.f),
				FVector2f(350.f, 600.f), FVector3f(0.f, 0.f, 5.f));
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->DiscCoverage.InitConstant(1.f);
			}
		}
		else
		{
			// 바닥 링에서 가슴(위 Height) 쪽 한 점으로 빨려 든다. 먼지는 넓게, 바람결은 그 안쪽에서.
			const bool bStreaks = Index == 1;
			SetRingFromPoint(*Emitter, bStreaks ? FVector2f(Radius * 0.5f, Radius * 0.9f) : FVector2f(Radius * 0.6f, Radius * 1.1f), FRotator3f(0.f, 0.f, 0.f),
				FVector3f(0.f, 0.f, Height), bStreaks ? FVector2f(-Height * 1.4f, -Height * 1.9f) : FVector2f(-Height * 0.4f, -Height * 0.55f),
				FVector3f(0.f, 0.f, bStreaks ? 40.f : 60.f));
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicPillarSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial,
	UMaterialInterface* WispMaterial, float Radius, float Length, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!StreakMaterial)
	{
		return nullptr;
	}
	// 바람결: 기둥 안 여러 높이에서 생겨 아래로, 조금 바깥으로 쏟아진다. 수명 동안 기둥 높이의 절반쯤 내려간다.
	FSpriteLayer Streaks;
	Streaks.Name = TEXT("Streaks");
	Streaks.Material = StreakMaterial;
	Streaks.Rate = 160.f;
	Streaks.Life = FVector2f(0.22f, 0.34f);
	Streaks.SizeMin = FVector2f(5.f, 160.f);
	Streaks.SizeMax = FVector2f(9.f, 360.f);
	Streaks.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Streaks.AlphaKeys = { {0.f, 0.f}, {0.2f, 0.14f}, {0.7f, 0.08f}, {1.f, 0.f} };
	Streaks.SizeKeys = { {0.f, 0.4f}, {0.35f, 1.f}, {1.f, 1.2f} };
	Streaks.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Streaks.SortOrder = 1;

	// 연기 결: 기둥 둘레에서 천천히 내려오며 커지고 흩어진다.
	FSpriteLayer Wisps;
	Wisps.Name = TEXT("Wisps");
	Wisps.Material = WispMaterial;
	Wisps.Rate = 30.f;
	Wisps.Life = FVector2f(0.6f, 1.f);
	Wisps.SizeMin = FVector2f(Radius * 0.5f);
	Wisps.SizeMax = FVector2f(Radius * 0.9f);
	Wisps.CurlStrength = 300.f;
	Wisps.CurlFrequency = 0.003f;
	Wisps.Drag = 1.f;
	Wisps.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Wisps.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.1f}, {1.f, 0.f} };
	Wisps.SizeKeys = { {0.f, 0.6f}, {1.f, 1.8f} };
	Wisps.SortOrder = 0;

	const FSpriteLayer Layers[] = { Wisps, Streaks };
	const float Margin = Radius * 2.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -Length - Margin), FVector(Margin, Margin, Margin));
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 1)].Material)
		{
			continue;
		}
		const bool bStreaks = Index == 1;
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			// 위 끝(0)부터 Length 아래까지의 원기둥 겉면 근처. 아래로 갈수록 기둥이 넓어지는 것은 퍼지는 속도로 맞춘다.
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Cylinder;
			Shape->CylinderHeight.InitConstant(Length * (bStreaks ? 0.85f : 0.9f));
			Shape->CylinderRadius.InitRange(Radius * (bStreaks ? 0.35f : 0.5f), Radius * (bStreaks ? 0.7f : 0.8f));
			Shape->CylinderHeightMidpoint.InitConstant(0.5f);
			Shape->bCylinderSurfaceOnly = false;
			Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(0.f, 0.f, -Length * (bStreaks ? 0.45f : 0.5f)));
		}
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			// 기둥 위쪽 높은 한 점에서 멀어지는 방향: 아래로 쏟아지며 조금 바깥으로 벌어진다.
			Velocity->VelocityType = ENSM_VelocityType::FromPoint;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->PointOrigin = FVector3f(0.f, 0.f, Length * 1.5f);
			Velocity->PointVelocityDistribution.InitRange(bStreaks ? Length * 1.6f : Length * 0.2f, bStreaks ? Length * 2.2f : Length * 0.35f);
			Velocity->PointVelocityScale.InitConstant(1.f);
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicGroundSystem(const FString& PackagePath, UMaterialInterface* StreakMaterial,
	UMaterialInterface* WispMaterial, float Radius, bool bTrail, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!WispMaterial)
	{
		return nullptr;
	}
	// 바람결: 닿는 자리 링에서 바닥을 따라 바깥으로, 아주 조금 위로 쓸려 나간다.
	FSpriteLayer Streaks;
	Streaks.Name = TEXT("Streaks");
	Streaks.Material = bTrail ? nullptr : StreakMaterial;
	Streaks.Rate = 120.f;
	Streaks.Life = FVector2f(0.22f, 0.36f);
	Streaks.SizeMin = FVector2f(5.f, 90.f);
	Streaks.SizeMax = FVector2f(9.f, 200.f);
	Streaks.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Streaks.AlphaKeys = { {0.f, 0.f}, {0.2f, 0.16f}, {0.7f, 0.08f}, {1.f, 0.f} };
	Streaks.SizeKeys = { {0.f, 0.4f}, {0.35f, 1.f}, {1.f, 1.2f} };
	Streaks.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Streaks.SortOrder = 1;

	// 연기 결: 바닥에서 피어올라 바깥으로 흩어진다. 자국(bTrail)은 더 오래, 더 옅게 남는다.
	FSpriteLayer Wisps;
	Wisps.Name = TEXT("Wisps");
	Wisps.Material = WispMaterial;
	Wisps.Rate = bTrail ? 60.f : 35.f;
	Wisps.Life = bTrail ? FVector2f(1.2f, 1.8f) : FVector2f(0.6f, 1.f);
	Wisps.SizeMin = FVector2f(Radius * 0.45f);
	Wisps.SizeMax = FVector2f(Radius * 0.8f);
	Wisps.CurlStrength = 300.f;
	Wisps.CurlFrequency = 0.003f;
	Wisps.Drag = 1.5f;
	Wisps.Rise = bTrail ? 60.f : 0.f;
	Wisps.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Wisps.AlphaKeys = { {0.f, 0.f}, {0.2f, bTrail ? 0.06f : 0.1f}, {1.f, 0.f} };
	Wisps.SizeKeys = { {0.f, 0.6f}, {1.f, 2.4f} };
	Wisps.SortOrder = 0;

	const FSpriteLayer Layers[] = { Wisps, Streaks };
	const float Margin = Radius * 3.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Radius * 2.f),
		bTrail ? 0.1f : 0.f);
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 1)].Material)
		{
			continue;
		}
		const bool bStreaks = Index == 1;
		// 바닥 아래 한 점에서 멀어지는 방향: 바깥으로, 조금 위로.
		SetRingFromPoint(*Emitter, bStreaks ? FVector2f(Radius * 0.4f, Radius * 0.8f) : FVector2f(Radius * 0.3f, Radius * 0.9f), FRotator3f(0.f, 0.f, 0.f),
			FVector3f(0.f, 0.f, bStreaks ? -Radius * 0.25f : -Radius * 0.8f), bStreaks ? FVector2f(1500.f, 2400.f) : FVector2f(350.f, 700.f),
			FVector3f(0.f, 0.f, bStreaks ? 30.f : 60.f));
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicWaterSpraySystem(const FString& PackagePath, UMaterialInterface* SprayMaterial,
	UMaterialInterface* MistMaterial, float Width, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SprayMaterial)
	{
		return nullptr;
	}
	// 물보라 막: 가는 물줄기(속도 정렬)가 닿는 자리 양옆에서 비스듬히 솟았다가 중력으로 떨어진다. 촘촘해서 막처럼 읽힌다.
	// 부드러운 결(MistMaterial)을 속도 방향으로 길게 늘여 물이 찢겨 나가는 막처럼 보이게 한다.
	FSpriteLayer Sheet;
	Sheet.Name = TEXT("Sheet");
	Sheet.Material = MistMaterial ? MistMaterial : SprayMaterial;
	Sheet.Rate = 160.f;
	Sheet.Life = FVector2f(0.4f, 0.65f);
	Sheet.SizeMin = FVector2f(50.f, 140.f);
	Sheet.SizeMax = FVector2f(90.f, 280.f);
	Sheet.Rise = -1800.f;
	Sheet.Drag = 0.6f;
	Sheet.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Sheet.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.3f}, {0.6f, 0.2f}, {1.f, 0.f} };
	Sheet.SizeKeys = { {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 1.3f} };
	Sheet.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Sheet.SortOrder = 1;

	// 물방울: 막보다 높이, 멀리 튀는 작고 짧은 점들.
	FSpriteLayer Drops = Sheet;
	Drops.Name = TEXT("Drops");
	Drops.Material = SprayMaterial;
	Drops.Rate = 90.f;
	Drops.Life = FVector2f(0.5f, 0.8f);
	Drops.SizeMin = FVector2f(5.f, 10.f);
	Drops.SizeMax = FVector2f(9.f, 22.f);
	Drops.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.35f}, {0.7f, 0.25f}, {1.f, 0.f} };
	Drops.SizeKeys = { {0.f, 1.f}, {1.f, 0.7f} };
	Drops.SortOrder = 2;

	// 물안개: 갈라진 물 위로 낮게 퍼지며 남는 옅은 안개.
	FSpriteLayer Mist;
	Mist.Name = TEXT("Mist");
	Mist.Material = MistMaterial;
	Mist.Rate = 40.f;
	Mist.Life = FVector2f(0.8f, 1.3f);
	Mist.SizeMin = FVector2f(Width * 0.5f);
	Mist.SizeMax = FVector2f(Width * 0.9f);
	Mist.CurlStrength = 200.f;
	Mist.CurlFrequency = 0.003f;
	Mist.Drag = 1.2f;
	Mist.Rise = 40.f;
	Mist.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Mist.AlphaKeys = { {0.f, 0.f}, {0.2f, 0.12f}, {1.f, 0.f} };
	Mist.SizeKeys = { {0.f, 0.6f}, {1.f, 2.2f} };
	Mist.SortOrder = 0;

	const FSpriteLayer Layers[] = { Mist, Sheet, Drops };
	const float Margin = Width * 3.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Width * 2.5f));
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		const bool bMist = Index == 0;
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			// 지나가는 방향(X)으로 얇고 옆(Y)으로 긴 띠. 가운데 아래 한 점에서 멀어지므로 +Y 쪽은 +Y로, -Y 쪽은 -Y로 갈라진다.
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Box;
			Shape->BoxSize.InitConstant(FVector3f(Width * 0.4f, Width * (bMist ? 1.6f : 1.2f), 10.f));
			Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(-Width * 0.1f, 0.f, 10.f));
		}
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			Velocity->VelocityType = ENSM_VelocityType::FromPoint;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			// 원점이 깊을수록 위로 곧게 솟고, 얕을수록 옆으로 눕는다.
			Velocity->PointOrigin = FVector3f(Width * 0.3f, 0.f, bMist ? -Width * 0.3f : (Index == 1 ? -Width * 0.55f : -Width * 0.35f));
			Velocity->PointVelocityDistribution.InitRange(bMist ? 300.f : (Index == 1 ? 900.f : 1100.f), bMist ? 600.f : (Index == 1 ? 1500.f : 1900.f));
			Velocity->PointVelocityScale.InitConstant(1.f);
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildTornadoSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial,
	UMaterialInterface* MistMaterial, float Radius, float Height, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SprayMaterial || !MistMaterial)
	{
		return nullptr;
	}
	// 밑동 물안개: 수면에서 바깥으로 낮게 퍼지며 부푼다. 기둥 밑동을 감싸는 치마처럼 보인다.
	FSpriteLayer Skirt;
	Skirt.Name = TEXT("Skirt");
	Skirt.Material = MistMaterial;
	Skirt.Rate = 60.f;
	Skirt.Life = FVector2f(0.9f, 1.4f);
	Skirt.SizeMin = FVector2f(Radius * 0.7f);
	Skirt.SizeMax = FVector2f(Radius * 1.2f);
	Skirt.CurlStrength = 250.f;
	Skirt.CurlFrequency = 0.003f;
	Skirt.Drag = 1.2f;
	Skirt.Rise = 80.f;
	Skirt.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Skirt.AlphaKeys = { {0.f, 0.f}, {0.2f, 0.4f}, {0.7f, 0.2f}, {1.f, 0.f} };
	Skirt.SizeKeys = { {0.f, 0.6f}, {1.f, 1.8f} };
	Skirt.SortOrder = 1;

	// 물보라 막: 밑동에서 비스듬히 솟았다가 중력으로 떨어지는 물줄기. 부드러운 결을 속도 방향으로 늘여 막처럼 보이게 한다.
	FSpriteLayer Sheet;
	Sheet.Name = TEXT("Sheet");
	Sheet.Material = MistMaterial;
	Sheet.Rate = 180.f;
	Sheet.Life = FVector2f(0.5f, 0.8f);
	Sheet.SizeMin = FVector2f(50.f, 140.f);
	Sheet.SizeMax = FVector2f(90.f, 280.f);
	Sheet.Rise = -1600.f;
	Sheet.Drag = 0.5f;
	Sheet.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Sheet.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.35f}, {0.6f, 0.2f}, {1.f, 0.f} };
	Sheet.SizeKeys = { {0.f, 0.4f}, {0.3f, 1.f}, {1.f, 1.3f} };
	Sheet.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Sheet.SortOrder = 2;

	// 물방울: 막보다 높이, 멀리 튀는 작은 점.
	FSpriteLayer Drops = Sheet;
	Drops.Name = TEXT("Drops");
	Drops.Material = SprayMaterial;
	Drops.Rate = 70.f;
	Drops.Life = FVector2f(0.6f, 1.f);
	Drops.SizeMin = FVector2f(4.f, 8.f);
	Drops.SizeMax = FVector2f(7.f, 16.f);
	Drops.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.22f}, {0.7f, 0.14f}, {1.f, 0.f} };
	Drops.SizeKeys = { {0.f, 1.f}, {1.f, 0.7f} };
	Drops.SortOrder = 3;

	// 기둥 물안개: 깔때기 안을 감아 오르는 옅은 물안개(컴포넌트 회전으로 돈다).
	FSpriteLayer Column;
	Column.Name = TEXT("Column");
	Column.Material = MistMaterial;
	Column.Rate = 45.f;
	Column.Life = FVector2f(0.8f, 1.2f);
	Column.SizeMin = FVector2f(Radius * 0.7f);
	Column.SizeMax = FVector2f(Radius * 1.1f);
	Column.CurlStrength = 150.f;
	Column.CurlFrequency = 0.004f;
	Column.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Column.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.22f}, {1.f, 0.f} };
	Column.SizeKeys = { {0.f, 0.7f}, {1.f, 1.3f} };
	Column.SortOrder = 0;

	// 꼭대기 물안개: 깔때기 위 끝에서 바깥으로 천천히 흩어진다.
	FSpriteLayer Top;
	Top.Name = TEXT("Top");
	Top.Material = MistMaterial;
	Top.Rate = 16.f;
	Top.Life = FVector2f(1.2f, 1.8f);
	Top.SizeMin = FVector2f(Radius * 0.9f);
	Top.SizeMax = FVector2f(Radius * 1.5f);
	Top.CurlStrength = 200.f;
	Top.CurlFrequency = 0.002f;
	Top.Drag = 0.8f;
	Top.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Top.AlphaKeys = { {0.f, 0.f}, {0.3f, 0.12f}, {1.f, 0.f} };
	Top.SizeKeys = { {0.f, 0.7f}, {1.f, 1.6f} };
	Top.SortOrder = 0;

	// 감아 오르는 물줄기: 밑동 둘레에서 위로 세차게 치솟는 긴 물줄기(속도 정렬). 컴포넌트 회전으로 기둥을 따라 돈다.
	FSpriteLayer Climb;
	Climb.Name = TEXT("Climb");
	Climb.Material = MistMaterial;
	Climb.Rate = 70.f;
	Climb.Life = FVector2f(0.5f, 0.8f);
	Climb.SizeMin = FVector2f(40.f, 260.f);
	Climb.SizeMax = FVector2f(80.f, 520.f);
	Climb.Rise = -400.f;
	Climb.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Climb.AlphaKeys = { {0.f, 0.f}, {0.15f, 0.3f}, {0.7f, 0.18f}, {1.f, 0.f} };
	Climb.SizeKeys = { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 1.2f} };
	Climb.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Climb.SortOrder = 2;

	// 떨어져 나가는 물: 기둥 겉에서 바깥으로 내던져져 떨어지는 물방울. 힘이 실린 회오리처럼 보이게 한다.
	FSpriteLayer Shed = Drops;
	Shed.Name = TEXT("Shed");
	Shed.Rate = 140.f;
	Shed.Life = FVector2f(0.6f, 1.f);
	Shed.Rise = -1400.f;
	Shed.SizeMin = FVector2f(5.f, 12.f);
	Shed.SizeMax = FVector2f(9.f, 24.f);
	Shed.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.3f}, {0.7f, 0.18f}, {1.f, 0.f} };

	const FSpriteLayer Layers[] = { Skirt, Sheet, Drops, Column, Top, Climb, Shed };
	const float Margin = Radius * 3.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Height * 1.4f));
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 6)].Material)
		{
			continue;
		}
		switch (Index)
		{
		case 5:
			// 밑동 링에서 아주 깊은 한 점에서 멀어지는 방향: 거의 곧장 위로, 수명 동안 기둥 높이의 40~70%를 오른다.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.35f, Radius * 0.6f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Height * 3.f),
				FVector2f(Height * 0.9f, Height * 1.3f), FVector3f(0.f, 0.f, 40.f));
			break;
		case 6:
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Cylinder;
				Shape->CylinderHeight.InitConstant(Height * 0.7f);
				Shape->CylinderRadius.InitRange(Radius * 0.45f, Radius * 0.65f);
				Shape->CylinderHeightMidpoint.InitConstant(0.5f);
				Shape->bCylinderSurfaceOnly = false;
				Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(0.f, 0.f, Height * 0.4f));
			}
			if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
			{
				// 기둥 가운데 아래 한 점에서 멀어지는 방향: 바깥으로, 조금 위로 내던져진다.
				Velocity->VelocityType = ENSM_VelocityType::FromPoint;
				Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
				Velocity->PointOrigin = FVector3f(0.f, 0.f, Height * 0.2f);
				Velocity->PointVelocityDistribution.InitRange(700.f, 1200.f);
				Velocity->PointVelocityScale.InitConstant(1.f);
			}
			break;
		case 0:
			// 밑동 링에서 바깥으로, 조금 위로.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.4f, Radius * 0.9f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 0.6f),
				FVector2f(300.f, 600.f), FVector3f(0.f, 0.f, 30.f));
			break;
		case 1:
		case 2:
			// 원점이 깊을수록 위로 곧게 솟는다. 물방울이 막보다 높고 멀리 간다.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.3f, Radius * 0.6f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 0.7f),
				Index == 1 ? FVector2f(800.f, 1200.f) : FVector2f(700.f, 1100.f), FVector3f(0.f, 0.f, 20.f));
			break;
		case 3:
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				// 깔때기 아래 70% 높이, 판정 반지름 절반 안쪽.
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Cylinder;
				Shape->CylinderHeight.InitConstant(Height * 0.7f);
				Shape->CylinderRadius.InitRange(Radius * 0.15f, Radius * 0.45f);
				Shape->CylinderHeightMidpoint.InitConstant(0.5f);
				Shape->bCylinderSurfaceOnly = false;
				Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(0.f, 0.f, Height * 0.4f));
			}
			if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
			{
				// 깊은 아래 한 점에서 멀어지는 방향: 거의 위로, 위로 갈수록 조금 벌어진다.
				Velocity->VelocityType = ENSM_VelocityType::FromPoint;
				Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
				Velocity->PointOrigin = FVector3f(0.f, 0.f, -Height);
				Velocity->PointVelocityDistribution.InitRange(Height * 0.3f, Height * 0.5f);
				Velocity->PointVelocityScale.InitConstant(1.f);
			}
			break;
		default:
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.8f, Radius * 1.3f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, Height * 0.8f),
				FVector2f(150.f, 300.f), FVector3f(0.f, 0.f, Height));
			break;
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildTornadoFormSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial,
	UMaterialInterface* MistMaterial, float Radius, FLinearColor Tint)
{
	using namespace knightMonsterFX;
	if (!SprayMaterial || !MistMaterial)
	{
		return nullptr;
	}
	// 물보라 고리: 소용돌이 둘레에서 낮게 솟았다 떨어지는 물 벽(컴포넌트 회전으로 고리가 돈다).
	FSpriteLayer Ring;
	Ring.Name = TEXT("Ring");
	Ring.Material = MistMaterial;
	Ring.Rate = 300.f;
	Ring.Life = FVector2f(0.5f, 0.8f);
	Ring.SizeMin = FVector2f(70.f, 150.f);
	Ring.SizeMax = FVector2f(120.f, 300.f);
	Ring.Rise = -1400.f;
	Ring.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Ring.AlphaKeys = { {0.f, 0.f}, {0.15f, 0.35f}, {0.7f, 0.2f}, {1.f, 0.f} };
	Ring.SizeKeys = { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 1.2f} };
	Ring.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Ring.SortOrder = 1;

	// 물방울: 고리에서 튀는 작은 점.
	FSpriteLayer Drops = Ring;
	Drops.Name = TEXT("Drops");
	Drops.Material = SprayMaterial;
	Drops.Rate = 90.f;
	Drops.SizeMin = FVector2f(4.f, 8.f);
	Drops.SizeMax = FVector2f(7.f, 16.f);
	Drops.AlphaKeys = { {0.f, 0.f}, {0.1f, 0.3f}, {0.7f, 0.15f}, {1.f, 0.f} };
	Drops.SizeKeys = { {0.f, 1.f}, {1.f, 0.7f} };
	Drops.SortOrder = 2;

	// 빨려 드는 물안개: 바깥에서 소용돌이 가운데로 수면을 따라 모인다.
	FSpriteLayer Inflow;
	Inflow.Name = TEXT("Inflow");
	Inflow.Material = MistMaterial;
	Inflow.Rate = 40.f;
	Inflow.Life = FVector2f(0.8f, 1.1f);
	Inflow.SizeMin = FVector2f(Radius * 0.5f);
	Inflow.SizeMax = FVector2f(Radius * 0.9f);
	Inflow.CurlStrength = 150.f;
	Inflow.CurlFrequency = 0.003f;
	Inflow.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Inflow.AlphaKeys = { {0.f, 0.f}, {0.4f, 0.3f}, {1.f, 0.f} };
	Inflow.SizeKeys = { {0.f, 1.2f}, {1.f, 0.6f} };
	Inflow.SortOrder = 0;

	const FSpriteLayer Layers[] = { Inflow, Ring, Drops };
	const float Margin = Radius * 3.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Radius * 2.f));
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		if (Index == 0)
		{
			SetRingFromPoint(*Emitter, FVector2f(Radius * 1.3f, Radius * 1.8f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, 20.f),
				FVector2f(-Radius * 1.0f, -Radius * 1.4f), FVector3f(0.f, 0.f, 30.f));
		}
		else
		{
			// 고리 둘레의 깊은 한 점에서 멀어지는 방향: 거의 위로 낮게. 물방울은 조금 더 높이.
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.7f, Radius * 1.0f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 1.5f),
				Index == 1 ? FVector2f(450.f, 750.f) : FVector2f(650.f, 1000.f), FVector3f(0.f, 0.f, 10.f));
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildTornadoBurstSystem(const FString& PackagePath, UMaterialInterface* SprayMaterial,
	UMaterialInterface* MistMaterial, float Radius, float Height, bool bCollapse, FLinearColor Tint, bool bSoftMist)
{
	using namespace knightMonsterFX;
	if (!SprayMaterial || !MistMaterial)
	{
		return nullptr;
	}
	// 물 막: 터짐은 밑동에서 바깥·위로 크게 솟구치고, 쏟아짐은 기둥 높이에서 바깥으로 벌어지며 떨어진다.
	FSpriteLayer Sheet;
	Sheet.Name = TEXT("Sheet");
	Sheet.Material = MistMaterial;
	Sheet.Rate = bCollapse ? 300.f : 1000.f;
	Sheet.Life = bCollapse ? FVector2f(0.8f, 1.3f) : FVector2f(0.8f, 1.2f);
	Sheet.SizeMin = FVector2f(80.f, 220.f);
	Sheet.SizeMax = FVector2f(160.f, 480.f);
	Sheet.Rise = -1800.f;
	Sheet.Drag = 0.4f;
	Sheet.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Sheet.AlphaKeys = { {0.f, 0.f}, {0.08f, 0.4f}, {0.6f, 0.22f}, {1.f, 0.f} };
	Sheet.SizeKeys = { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.3f} };
	Sheet.Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Sheet.SortOrder = 1;

	FSpriteLayer Drops = Sheet;
	Drops.Name = TEXT("Drops");
	Drops.Material = SprayMaterial;
	Drops.Rate = bCollapse ? 500.f : 900.f;
	Drops.SizeMin = FVector2f(6.f, 12.f);
	Drops.SizeMax = FVector2f(10.f, 26.f);
	Drops.AlphaKeys = { {0.f, 0.f}, {0.08f, 0.35f}, {0.7f, 0.2f}, {1.f, 0.f} };
	Drops.SizeKeys = { {0.f, 1.f}, {1.f, 0.7f} };
	Drops.SortOrder = 2;

	// 물안개: 낮게 넓게 퍼지며 오래 남는다.
	FSpriteLayer Mist;
	Mist.Name = TEXT("Mist");
	Mist.Material = MistMaterial;
	Mist.Rate = bCollapse ? 160.f : 260.f;
	Mist.Life = FVector2f(1.6f, 2.4f);
	Mist.SizeMin = FVector2f(Radius * 1.3f);
	Mist.SizeMax = FVector2f(Radius * 2.f);
	Mist.CurlStrength = 200.f;
	Mist.CurlFrequency = 0.002f;
	Mist.Drag = 1.2f;
	Mist.Rise = 40.f;
	Mist.ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Mist.AlphaKeys = { {0.f, 0.f}, {0.15f, 0.25f}, {1.f, 0.f} };
	Mist.SizeKeys = { {0.f, 0.6f}, {1.f, 2.f} };
	Mist.SortOrder = 0;
	if (bSoftMist)
	{
		// 가운데부터 채우면 느린 입자가 가운데에 겹쳐 하얀 덩어리가 되므로 양과 진하기를 낮춘다.
		Mist.Rate *= 0.4f;
		Mist.AlphaKeys = { {0.f, 0.f}, {0.15f, 0.12f}, {1.f, 0.f} };
	}

	const FSpriteLayer Layers[] = { Mist, Sheet, Drops };
	const float Margin = Radius * 5.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin, -Margin, -200.f), FVector(Margin, Margin, Height * 1.3f),
		bCollapse ? 0.35f : 0.1f);
	if (!System)
	{
		return nullptr;
	}
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[FMath::Min(Index, 2)].Material)
		{
			continue;
		}
		if (Index == 0)
		{
			// 고리는 모두 같은 속도로 밖으로 밀려 바깥 가장자리가 선명한 원이 된다. 부드럽게 하려면 가운데부터 속도를 넓게 흩는다.
			if (bSoftMist)
			{
				SetRingFromPoint(*Emitter, FVector2f(Radius * 0.2f, Radius * 0.9f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 0.3f),
					FVector2f(150.f, 900.f), FVector3f(0.f, 0.f, 60.f));
			}
			else
			{
				SetRingFromPoint(*Emitter, FVector2f(Radius * 0.5f, Radius * 1.2f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 0.3f),
					FVector2f(500.f, 900.f), FVector3f(0.f, 0.f, 60.f));
			}
		}
		else if (!bCollapse)
		{
			SetRingFromPoint(*Emitter, FVector2f(Radius * 0.3f, Radius * 0.7f), FRotator3f::ZeroRotator, FVector3f(0.f, 0.f, -Radius * 0.8f),
				Index == 1 ? FVector2f(1800.f, 2800.f) : FVector2f(2000.f, 3200.f), FVector3f(0.f, 0.f, 30.f));
		}
		else
		{
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				// 기둥 높이 전체에서 쏟아진다.
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Cylinder;
				Shape->CylinderHeight.InitConstant(Height * 0.8f);
				Shape->CylinderRadius.InitRange(Radius * 0.3f, Radius * 0.7f);
				Shape->CylinderHeightMidpoint.InitConstant(0.5f);
				Shape->bCylinderSurfaceOnly = false;
				Shape->TransformOffset = FNiagaraDistributionPosition(FVector3f(0.f, 0.f, Height * 0.45f));
			}
			if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
			{
				Velocity->VelocityType = ENSM_VelocityType::FromPoint;
				Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
				Velocity->PointOrigin = FVector3f(0.f, 0.f, Height * 0.5f);
				Velocity->PointVelocityDistribution.InitRange(200.f, 500.f);
				Velocity->PointVelocityScale.InitConstant(1.f);
			}
		}
		SetTint(*Emitter, Tint);
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildSonicImpactSystem(const FString& PackagePath, UStaticMesh* WaveMesh, UMaterialInterface* RingMaterial,
	UMaterialInterface* ShardMaterial, UMaterialInterface* GustMaterial, UMaterialInterface* FlashMaterial, float Radius, int32 ShardCount,
	int32 GustCount, float RingGrow, bool bSideways)
{
	using namespace knightMonsterFX;
	if (!WaveMesh || !RingMaterial)
	{
		return nullptr;
	}
	constexpr float RingLife = 0.35f;

	FSpriteLayer Layers[4];
	// 파면 링: 부딪힌 파면이 납작하게 퍼지며 사라진다(배경을 한 번 크게 일그러뜨리는 충격파).
	Layers[0].Name = TEXT("Ring");
	Layers[0].Material = RingMaterial;
	Layers[0].Life = FVector2f(RingLife);
	Layers[0].SizeMin = Layers[0].SizeMax = FVector2f(1.f);
	Layers[0].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].AlphaKeys = { {0.f, 1.f}, {0.5f, 0.6f}, {1.f, 0.f} };
	Layers[0].SizeKeys = { {0.f, 1.f}, {1.f, 1.f} };

	// 파편: 테두리가 깨져 바깥으로 튀는 짧고 밝은 줄기. 금방 느려지며 사라진다.
	Layers[1].Name = TEXT("Shards");
	Layers[1].Material = ShardCount > 0 ? ShardMaterial : nullptr;
	Layers[1].Life = FVector2f(0.2f, 0.35f);
	Layers[1].SizeMin = FVector2f(10.f, 120.f);
	Layers[1].SizeMax = FVector2f(20.f, 300.f);
	Layers[1].Drag = 6.f;
	Layers[1].ColorKeys = { {0.f, 3.f}, {1.f, 1.5f} };
	Layers[1].AlphaKeys = { {0.f, 1.f}, {0.5f, 0.7f}, {1.f, 0.f} };
	Layers[1].SizeKeys = { {0.f, 1.f}, {1.f, 0.6f} };
	Layers[1].Alignment = ENiagaraSpriteAlignment::VelocityAligned;
	Layers[1].SortOrder = 2;

	// 돌풍: 파편 뒤로 회색 바람이 사방으로 터지며 퍼진다.
	Layers[2].Name = TEXT("Gust");
	Layers[2].Material = GustCount > 0 ? GustMaterial : nullptr;
	Layers[2].Life = FVector2f(0.45f, 0.8f);
	Layers[2].SizeMin = FVector2f(160.f);
	Layers[2].SizeMax = FVector2f(320.f);
	Layers[2].Drag = 3.f;
	Layers[2].CurlStrength = 400.f;
	Layers[2].CurlFrequency = 0.004f;
	Layers[2].ColorKeys = { {0.f, 2.f}, {1.f, 1.5f} };
	Layers[2].AlphaKeys = { {0.f, 0.f}, {0.15f, 0.35f}, {1.f, 0.f} };
	Layers[2].SizeKeys = { {0.f, 0.5f}, {1.f, 2.6f} };
	Layers[2].SortOrder = 1;

	Layers[3].Name = TEXT("Flash");
	Layers[3].Material = FlashMaterial;
	Layers[3].Life = FVector2f(0.1f, 0.12f);
	Layers[3].SizeMin = FVector2f(Radius * 2.2f);
	Layers[3].SizeMax = FVector2f(Radius * 2.6f);
	Layers[3].SpawnRadius = 0.f;
	Layers[3].ColorKeys = { {0.f, 3.f}, {1.f, 3.f} };
	Layers[3].AlphaKeys = { {0.f, 1.f}, {1.f, 0.f} };
	Layers[3].SizeKeys = { {0.f, 0.8f}, {1.f, 1.2f} };
	Layers[3].SortOrder = 3;

	const FVector Extent(Radius * 6.f);
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, -Extent, Extent, 1.f);
	if (!System)
	{
		return nullptr;
	}
	const int32 Counts[4] = { 1, ShardCount, GustCount, 1 };
	for (int32 Index = 0; Index < FMath::Min(System->GetEmitterHandles().Num(), 4); ++Index)
	{
		UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(Index).GetStatelessEmitter();
		if (!Emitter || !Layers[Index].Material)
		{
			continue;
		}
		SetBurst(*Emitter, Counts[Index], Counts[Index], Layers[Index].Life.Y);
		if (Index == 0)
		{
			EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
				UNiagaraStatelessModule_ScaleColor::StaticClass(), UNiagaraStatelessModule_ScaleMeshSize::StaticClass() });
			if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
			{
				// 파면 메시(SM_Janhyang_SonicWave)는 테두리 반지름이 약 82cm다.
				Init->MeshScaleDistribution.InitConstant(FVector3f(Radius / 82.f));
			}
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Sphere;
				Shape->SphereRadius.InitConstant(0.f);
			}
			if (UNiagaraStatelessModule_ScaleMeshSize* const Size = Get<UNiagaraStatelessModule_ScaleMeshSize>(*Emitter))
			{
				// 앞뒤(X)로는 납작해지고 옆으로 빠르게 퍼진다.
				FNiagaraDistributionVector3& Curve = Size->ScaleDistribution;
				Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
				Curve.ChannelCurves.SetNum(3);
				SetCurve(Curve.ChannelCurves[0], { {0.f, 1.f}, {1.f, 0.35f} });
				for (int32 Channel = 1; Channel < 3; ++Channel)
				{
					SetCurve(Curve.ChannelCurves[Channel], { {0.f, 1.f}, {0.3f, 1.f + (RingGrow - 1.f) * 0.7f}, {1.f, RingGrow} });
				}
				Curve.UpdateValuesFromDistribution();
			}
			SetMeshRenderer(*Emitter, WaveMesh, RingMaterial);
		}
		else if (Index == 1 || Index == 2)
		{
			// 맞은 자리 둘레에서 생겨, 조금 뒤의 한 점에서 멀어지는 방향(바깥으로, 조금 앞으로)으로 튄다.
			// 기본은 날아온 축에 수직인 링(위아래·좌우 모두), bSideways면 좌우로 눌린 링이라 옆으로만 갈라진다.
			if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
			{
				Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
				Shape->RingRadius.InitRange(Radius * 0.25f, Radius * 0.45f);
				Shape->DiscCoverage.InitConstant(0.f);
				Shape->ShapeRotation.InitConstant(bSideways ? FRotator3f::ZeroRotator : FRotator3f(90.f, 0.f, 0.f));
				Shape->ShapeScale.InitConstant(bSideways ? FVector3f(0.25f, 1.f, 1.f) : FVector3f::OneVector);
			}
			if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
			{
				Velocity->VelocityType = ENSM_VelocityType::FromPoint;
				Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
				Velocity->PointOrigin = FVector3f(-Radius * 0.6f, 0.f, 0.f);
				Velocity->PointVelocityDistribution.InitRange(Index == 1 ? 1800.f : 800.f, Index == 1 ? 3200.f : 1400.f);
				Velocity->PointVelocityScale.InitConstant(1.f);
			}
		}
		Emitter->PostEditChange();
	}
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildFireBurstSystem(const FString& PackagePath, UMaterialInterface* Material, float Height)
{
	using namespace knightMonsterFX;
	bool bCreated = false;
	UNiagaraSystem* const System = Material ? LoadOrDuplicateTemplate(PackagePath, bCreated) : nullptr;
	if (!System)
	{
		return nullptr;
	}

	const float MaxLifetime = 0.8f;
	const float Speed = Height / (MaxLifetime * 0.6f);
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			continue;
		}
		EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
			UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_Drag::StaticClass(),
			UNiagaraStatelessModule_SpriteRotationRate::StaticClass(), UNiagaraStatelessModule_ScaleColor::StaticClass(),
			UNiagaraStatelessModule_ScaleSpriteSize::StaticClass() });
		SetBurst(*Emitter, 36, 44, MaxLifetime);

		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
		{
			Init->LifetimeDistribution.InitRange(MaxLifetime * 0.5f, MaxLifetime);
			SetUniformRange(Init->SpriteSizeDistribution, Height * 0.15f, Height * 0.3f);
			Init->SpriteRotationDistribution.InitRange(-180.f, 180.f);
			Init->ColorDistribution = FNiagaraDistributionColor(FLinearColor::White);
		}
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Sphere;
			Shape->SphereRadius.InitConstant(Height * 0.2f);
		}
		// 위로 솟으며 옆으로 조금 퍼진다. 공기 저항으로 금방 느려진다.
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			const FVector3f Min(-Speed * 0.3f, -Speed * 0.3f, Speed * 0.5f);
			const FVector3f Max(Speed * 0.3f, Speed * 0.3f, Speed);
			Velocity->VelocityType = ENSM_VelocityType::Linear;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->LinearVelocityDistribution.Mode = ENiagaraDistributionMode::NonUniformRange;
			Velocity->LinearVelocityDistribution.Min = Min;
			Velocity->LinearVelocityDistribution.Max = Max;
			Velocity->LinearVelocityDistribution.ChannelConstantsAndRanges = { Min.X, Min.Y, Min.Z, Max.X, Max.Y, Max.Z };
			Velocity->LinearVelocityScale.InitConstant(1.f);
		}
		if (UNiagaraStatelessModule_Drag* const Drag = Get<UNiagaraStatelessModule_Drag>(*Emitter))
		{
			Drag->DragDistribution.InitConstant(2.f);
		}
		if (UNiagaraStatelessModule_SpriteRotationRate* const Spin = Get<UNiagaraStatelessModule_SpriteRotationRate>(*Emitter))
		{
			Spin->RotationRateDistribution.InitRange(-120.f, 120.f);
		}
		SetFade(*Emitter, 0.08f, 1.f);
		if (UNiagaraStatelessModule_ScaleSpriteSize* const Size = Get<UNiagaraStatelessModule_ScaleSpriteSize>(*Emitter))
		{
			FNiagaraDistributionVector2& Curve = Size->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(2);
			for (int32 Channel = 0; Channel < 2; ++Channel)
			{
				SetCurve(Curve.ChannelCurves[Channel], { {0.f, 0.6f}, {0.3f, 1.f}, {1.f, 0.4f} });
			}
			Curve.UpdateValuesFromDistribution();
		}
		SetSprite(*Emitter, Material);

		if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds"))) *Bounds = FBox(FVector(-Height, -Height, -Height * 0.5f), FVector(Height, Height, Height * 2.f));
		Emitter->PostEditChange();
	}
	return Finish(System, bCreated);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildShockwaveSystem(const FString& PackagePath, UMaterialInterface* Material, float Radius)
{
	using namespace knightMonsterFX;
	bool bCreated = false;
	UNiagaraSystem* const System = Material ? LoadOrDuplicateTemplate(PackagePath, bCreated) : nullptr;
	if (!System)
	{
		return nullptr;
	}

	const float MaxLifetime = 0.3f;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			continue;
		}
		EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
			UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_Drag::StaticClass(),
			UNiagaraStatelessModule_ScaleColor::StaticClass(), UNiagaraStatelessModule_ScaleSpriteSize::StaticClass() });
		SetBurst(*Emitter, 26, 32, MaxLifetime);

		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
		{
			Init->LifetimeDistribution.InitRange(MaxLifetime * 0.6f, MaxLifetime);
			// 속도 방향 정렬 스프라이트는 Y가 진행 방향이다.
			Init->SpriteSizeDistribution.Mode = ENiagaraDistributionMode::NonUniformRange;
			Init->SpriteSizeDistribution.Min = FVector2f(Radius * 0.04f, Radius * 0.2f);
			Init->SpriteSizeDistribution.Max = FVector2f(Radius * 0.07f, Radius * 0.35f);
			Init->SpriteSizeDistribution.ChannelConstantsAndRanges = { Radius * 0.04f, Radius * 0.2f, Radius * 0.07f, Radius * 0.35f };
			Init->ColorDistribution = FNiagaraDistributionColor(FLinearColor(1.f, 0.85f, 0.65f, 1.f));
		}
		if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*Emitter))
		{
			Shape->ShapePrimitive = ENSM_ShapePrimitive::Ring;
			Shape->RingRadius.InitRange(Radius * 0.05f, Radius * 0.1f);
		}
		// 착탄점에서 수평으로 빠르게 퍼졌다가 멈춘다.
		if (UNiagaraStatelessModule_AddVelocity* const Velocity = Get<UNiagaraStatelessModule_AddVelocity>(*Emitter))
		{
			Velocity->VelocityType = ENSM_VelocityType::FromPoint;
			Velocity->CoordinateSpace = ENiagaraCoordinateSpace::Local;
			Velocity->PointOrigin = FVector3f(0.f, 0.f, -Radius * 0.02f);
			Velocity->PointVelocityDistribution.InitRange(Radius * 4.f, Radius * 6.f);
		}
		if (UNiagaraStatelessModule_Drag* const Drag = Get<UNiagaraStatelessModule_Drag>(*Emitter))
		{
			Drag->DragDistribution.InitConstant(6.f);
		}
		SetFade(*Emitter, 0.1f, 0.9f);
		if (UNiagaraStatelessModule_ScaleSpriteSize* const Size = Get<UNiagaraStatelessModule_ScaleSpriteSize>(*Emitter))
		{
			FNiagaraDistributionVector2& Curve = Size->ScaleDistribution;
			Curve.Mode = ENiagaraDistributionMode::NonUniformCurve;
			Curve.ChannelCurves.SetNum(2);
			SetCurve(Curve.ChannelCurves[0], { {0.f, 1.f}, {1.f, 0.5f} });
			SetCurve(Curve.ChannelCurves[1], { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 0.7f} });
			Curve.UpdateValuesFromDistribution();
		}
		SetSprite(*Emitter, Material, ENiagaraSpriteAlignment::VelocityAligned);

		if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds"))) *Bounds = FBox(FVector(-Radius * 2.f, -Radius * 2.f, -Radius * 0.5f), FVector(Radius * 2.f, Radius * 2.f, Radius * 0.5f));
		Emitter->PostEditChange();
	}
	return Finish(System, bCreated);
}

UStaticMesh* UknightMonsterFXBuilder::BuildScaleChipMesh(const FString& PackagePath, int32 Shape, float Length)
{
	constexpr int32 Segments = 14;
	const float Half = Length * 0.5f;

	// 외곽선(뿌리 -X, 끝 +X). 끝으로 갈수록 폭이 좁아지고, 깨진형은 끝 쪽 점을 번갈아 안으로 물려 이가 빠진 모서리를 만든다.
	TArray<FVector2f> Outline;
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const float Angle = 2.f * PI * Index / Segments;
		float X = FMath::Cos(Angle);
		float Y = FMath::Sin(Angle) * (Shape == 1 ? 0.5f : 0.78f);
		if (X > 0.f)
		{
			Y *= 1.f - (Shape == 1 ? 0.75f : 0.55f) * FMath::Pow(X, 1.4f);
		}
		if (Shape == 2 && X > 0.1f)
		{
			const float Bite = Index % 2 == 0 ? 0.7f : 0.95f;
			X *= Bite;
			Y *= Bite;
		}
		Outline.Add(FVector2f(X * Half, Y * Half));
	}

	// 높이: 폭 방향으로 위로 볼록(가운데가 높음), 가운데 낮은 용골. 두께는 뿌리가 두껍고 끝으로 얇아진다.
	const float WidthRef = Half * 0.8f;
	auto Height = [&](const FVector2f& P)
	{
		const float Across = FMath::Clamp(1.f - FMath::Square(P.Y / WidthRef), 0.f, 1.f);
		const float Along = 0.6f + 0.4f * (1.f - FMath::Abs(P.X) / Half);
		const float Keel = FMath::Max(0.f, 1.f - FMath::Abs(P.Y) / (0.18f * Half));
		return Length * (0.12f * Across * Along + 0.04f * Keel);
	};
	auto Thickness = [&](const FVector2f& P)
	{
		const float Tip = FMath::Clamp((P.X / Half + 1.f) * 0.5f, 0.f, 1.f);
		return Length * (0.07f - 0.045f * Tip);
	};

	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	UVs.SetNumChannels(1);
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Chip");

	// 윗면·아랫면·옆면은 정점을 따로 둬서 면 사이 모서리가 딱딱하게(법선이 섞이지 않게) 보이게 한다.
	struct FPoint
	{
		FVertexID Vertex;
		FVector3f Position;
		FVector4f Color;
	};
	auto MakePoint = [&](const FVector3f& Position, const FVector4f& Color)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = Position;
		return FPoint{ Vertex, Position, Color };
	};
	auto AddTriangle = [&](const FPoint& A, const FPoint& B, const FPoint& C)
	{
		TArray<FVertexInstanceID, TInlineAllocator<3>> Instances;
		for (const FPoint* const Point : { &A, &B, &C })
		{
			const FVertexInstanceID Instance = Description.CreateVertexInstance(Point->Vertex);
			UVs.Set(Instance, 0, FVector2f(Point->Position.X / Length + 0.5f, Point->Position.Y / Length + 0.5f));
			Colors[Instance] = Point->Color;
			Instances.Add(Instance);
		}
		Description.CreateTriangle(Group, Instances);
	};
	auto Top = [&](const FVector2f& P) { return FVector3f(P.X, P.Y, Height(P) + Thickness(P) * 0.5f); };
	auto Bottom = [&](const FVector2f& P) { return FVector3f(P.X, P.Y, Height(P) - Thickness(P) * 0.5f); };

	// 윗면: 가운데 점, 중간 고리(0.55), 외곽선. 정점 색 R은 가장자리로 갈수록 1, G는 아랫면(속살) 1, 옆면 0.5.
	const FPoint TopCenter = MakePoint(Top(FVector2f::ZeroVector), FVector4f(0.f, 0.f, 0.f, 1.f));
	TArray<FPoint> TopMid, TopEdge, BottomEdge, SideTop, SideBottom;
	for (const FVector2f& P : Outline)
	{
		TopMid.Add(MakePoint(Top(P * 0.55f), FVector4f(0.3f, 0.f, 0.f, 1.f)));
		TopEdge.Add(MakePoint(Top(P), FVector4f(1.f, 0.f, 0.f, 1.f)));
		BottomEdge.Add(MakePoint(Bottom(P), FVector4f(0.f, 1.f, 0.f, 1.f)));
		SideTop.Add(MakePoint(Top(P), FVector4f(1.f, 0.5f, 0.f, 1.f)));
		SideBottom.Add(MakePoint(Bottom(P), FVector4f(1.f, 0.5f, 0.f, 1.f)));
	}
	const FPoint BottomCenter = MakePoint(Bottom(FVector2f::ZeroVector), FVector4f(0.f, 1.f, 0.f, 1.f));
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const int32 Next = (Index + 1) % Segments;
		AddTriangle(TopCenter, TopMid[Next], TopMid[Index]);
		AddTriangle(TopMid[Index], TopMid[Next], TopEdge[Next]);
		AddTriangle(TopMid[Index], TopEdge[Next], TopEdge[Index]);
		AddTriangle(BottomCenter, BottomEdge[Index], BottomEdge[Next]);
		AddTriangle(SideTop[Index], SideTop[Next], SideBottom[Next]);
		AddTriangle(SideTop[Index], SideBottom[Next], SideBottom[Index]);
	}

	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *(PackagePath + TEXT(".") + AssetName));
	const bool bCreated = !Mesh;
	if (!Mesh)
	{
		Mesh = NewObject<UStaticMesh>(CreatePackage(*PackagePath), *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	}
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Chip"), TEXT("Chip")));
	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& Build = Mesh->GetSourceModel(0).BuildSettings;
	Build.bRecomputeNormals = true;
	Build.bRecomputeTangents = true;
	Build.bGenerateLightmapUVs = false;
	Build.bRemoveDegenerates = true;
	Mesh->CreateMeshDescription(0, MoveTemp(Description));
	Mesh->CommitMeshDescription(0);
	Mesh->Build(true);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(Mesh);
	}
	return Mesh;
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildScaleChipSystem(const FString& PackagePath, const TArray<UStaticMesh*>& Meshes,
	UMaterialInterface* ChipMaterial, UMaterialInterface* DustMaterial, FLinearColor ScaleColor, FLinearColor DustColor, int32 MinCount,
	int32 MaxCount, float Speed, float ChipScale)
{
	using namespace knightMonsterFX;
	TArray<UStaticMesh*> ValidMeshes;
	for (UStaticMesh* const Mesh : Meshes)
	{
		if (Mesh)
		{
			ValidMeshes.Add(Mesh);
		}
	}
	const bool bChips = !ValidMeshes.IsEmpty() && ChipMaterial;
	if (!bChips && !DustMaterial)
	{
		return nullptr;
	}
	const float Burst = 0.05f;
	constexpr float ChipLife = 1.f;

	// 비늘: 자리만 잡고 아래에서 메시 렌더러로 바꾼다. 맞은 면 쪽 원뿔로 튀어 회전하며 떨어진다.
	FSpriteLayer Layers[2];
	Layers[0].Name = TEXT("Scales");
	Layers[0].Material = bChips ? ChipMaterial : nullptr;
	Layers[0].Rate = 1.f;
	Layers[0].Life = FVector2f(0.7f, ChipLife);
	Layers[0].SizeMin = Layers[0].SizeMax = FVector2f(1.f);
	Layers[0].Rise = -1800.f;
	Layers[0].Drag = 0.6f;
	Layers[0].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].AlphaKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].SizeKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[0].SpawnRadius = 6.f;
	Layers[0].bUseVelocity = true;
	Layers[0].VelocityMin = FVector3f(-Speed * 0.6f, -Speed * 0.6f, Speed * 0.5f);
	Layers[0].VelocityMax = FVector3f(Speed * 0.6f, Speed * 0.6f, Speed * 1.1f);
	Layers[0].Tint = ScaleColor;
	Layers[0].SortOrder = 1;

	// 먼지: 몸 색 가루가 맞은 자리에 1초 남짓 머물며 천천히 퍼진다(순간 섬광이 사라진 뒤에도 몸을 친 것이 남는다).
	Layers[1].Name = TEXT("Dust");
	Layers[1].Material = DustMaterial;
	Layers[1].Rate = 18.f / Burst;
	Layers[1].Life = FVector2f(1.2f, 1.8f);
	Layers[1].SizeMin = FVector2f(30.f);
	Layers[1].SizeMax = FVector2f(70.f);
	Layers[1].Drag = 4.f;
	Layers[1].ColorKeys = { {0.f, 1.f}, {1.f, 1.f} };
	Layers[1].AlphaKeys = { {0.f, 0.f}, {0.08f, 0.75f}, {0.55f, 0.5f}, {1.f, 0.f} };
	Layers[1].SizeKeys = { {0.f, 0.6f}, {1.f, 2.2f} };
	Layers[1].SpawnRadius = 10.f;
	Layers[1].bUseVelocity = true;
	Layers[1].VelocityMin = FVector3f(-Speed * 0.35f, -Speed * 0.35f, Speed * 0.1f);
	Layers[1].VelocityMax = FVector3f(Speed * 0.35f, Speed * 0.35f, Speed * 0.5f);
	Layers[1].Tint = DustColor;
	Layers[1].SortOrder = 0;
	Layers[1].OnceDuration = Burst;

	const float Margin = Speed + 400.f;
	UNiagaraSystem* const System = BuildLayeredSystem(PackagePath, Layers, 0.f, 1.f, FVector(-Margin), FVector(Margin), Burst);
	if (!System || !bChips)
	{
		return System;
	}
	UNiagaraStatelessEmitter* const Emitter = System->GetEmitterHandle(0).GetStatelessEmitter();
	if (!Emitter)
	{
		return System;
	}
	EnableOnly(*Emitter, { UNiagaraStatelessModule_InitializeParticle::StaticClass(), UNiagaraStatelessModule_ShapeLocation::StaticClass(),
		UNiagaraStatelessModule_AddVelocity::StaticClass(), UNiagaraStatelessModule_AccelerationForce::StaticClass(),
		UNiagaraStatelessModule_Drag::StaticClass(), UNiagaraStatelessModule_ScaleColor::StaticClass(),
		UNiagaraStatelessModule_MeshIndex::StaticClass(), UNiagaraStatelessModule_MeshRotationRate::StaticClass(),
		UNiagaraStatelessModule_InitialMeshOrientation::StaticClass() });
	SetBurst(*Emitter, MinCount, MaxCount, ChipLife);
	if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
	{
		FNiagaraDistributionRangeVector3& Scale = Init->MeshScaleDistribution;
		Scale.Mode = ENiagaraDistributionMode::UniformRange;
		Scale.Min = FVector3f(ChipScale * 0.7f);
		Scale.Max = FVector3f(ChipScale * 1.3f);
		Scale.ChannelConstantsAndRanges = { ChipScale * 0.7f, ChipScale * 1.3f };
	}
	if (UNiagaraStatelessModule_MeshIndex* const Index = Get<UNiagaraStatelessModule_MeshIndex>(*Emitter))
	{
		Index->MeshIndex.Mode = ENiagaraDistributionMode::UniformRange;
		Index->MeshIndex.Min = 0;
		Index->MeshIndex.Max = ValidMeshes.Num() - 1;
	}
	if (UNiagaraStatelessModule_MeshRotationRate* const Rotation = Get<UNiagaraStatelessModule_MeshRotationRate>(*Emitter))
	{
		SetVectorRange(Rotation->RotationRateDistribution, FVector3f(-540.f), FVector3f(540.f));
	}
	if (UNiagaraStatelessModule_InitialMeshOrientation* const Orientation = Get<UNiagaraStatelessModule_InitialMeshOrientation>(*Emitter))
	{
		Orientation->MeshOrientationMode = ENSMInitialMeshOrientationMode::Random;
	}
	SetMeshRenderer(*Emitter, ValidMeshes[0], ChipMaterial);
	for (UNiagaraRendererProperties* const Renderer : Emitter->GetRenderers())
	{
		if (UNiagaraMeshRendererProperties* const MeshRenderer = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			MeshRenderer->Meshes.SetNum(ValidMeshes.Num());
			for (int32 MeshIndex = 0; MeshIndex < ValidMeshes.Num(); ++MeshIndex)
			{
				MeshRenderer->Meshes[MeshIndex].Mesh = ValidMeshes[MeshIndex];
			}
			// 작은 조각이라 그림자는 그리지 않는다(그림자 패스 비용을 아낀다).
			MeshRenderer->bCastShadows = false;
		}
	}
	Emitter->PostEditChange();
	return Finish(System, false);
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildRoarWaveSystem(const FString& PackagePath, UMaterialInterface* AirMaterial,
	UMaterialInterface* HazeMaterial, UMaterialInterface* DustMaterial, float Reach, float OwnerScale, float RingRate, bool bGround)
{
	using namespace knightMonsterFX;
	if (!AirMaterial)
	{
		return nullptr;
	}
	// AirMaterial의 고리는 스프라이트 반 크기의 0.8 자리에 있다: 고리 반지름 = 크기 x 0.4.
	const float RingLife = bGround ? 0.9f : 0.7f;
	const float EndSize = bGround ? Reach / 0.4f : Reach * 0.8f;
	// 굴절은 약하게: 머리 고리는 몸에 겹쳐 흑관 모습이 일그러지지 않을 만큼만, 바닥 고리는 바닥 무늬가 살짝 흔들릴 만큼만.
	const float Peak = bGround ? 0.45f : 0.25f;
	FSpriteLayer Rings{ TEXT("Rings"), AirMaterial, RingRate, {RingLife * 0.9f, RingLife}, {300.f, 300.f}, {360.f, 360.f}, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, 0.f,
		{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.08f, Peak}, {0.6f, Peak * 0.6f}, {1.f, 0.f} }, { {0.f, 0.3f}, {1.f, EndSize / 330.f} },
		ENiagaraSpriteAlignment::Unaligned, 2 };
	Rings.bUseVelocity = true;
	Rings.SpawnRadius = 5.f;
	Rings.bFaceUp = bGround;
	// 바닥 고리는 바닥에 붙어 있고, 머리 고리는 포효 방향(로컬 +X)으로 조금 밀려 나간다.
	Rings.VelocityMax = bGround ? FVector3f::ZeroVector : FVector3f(Reach * 0.3f, 0.f, 0.f);
	Rings.VelocityMin = Rings.VelocityMax;
	Rings.SpawnOffset = bGround ? FVector3f(0.f, 0.f, 30.f) : FVector3f::ZeroVector;

	TArray<FSpriteLayer> Layers;
	if (bGround)
	{
		// 발밑에서 바깥으로 밀려 나가는 낮은 흙먼지 자락.
		FSpriteLayer Dust{ TEXT("Dust"), DustMaterial, 70.f, {1.f, 1.5f}, {300.f, 300.f}, {600.f, 600.f}, {0.f, 0.f}, 0.f, 30.f, 1.6f, 120.f, 0.003f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 0.35f}, {0.6f, 0.18f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 2.2f} },
			ENiagaraSpriteAlignment::Unaligned, 1 };
		Dust.RingRadius = FVector2f(Reach * 0.15f, Reach * 0.3f);
		Dust.PointSpeed = FVector2f(Reach * 0.9f, Reach * 1.5f);
		Dust.PointOrigin = FVector3f(0.f, 0.f, 0.f);
		Dust.SpawnOffset = FVector3f(0.f, 0.f, 80.f);
		// 바닥에서 일어난 흙이라 바닥 색에 가깝게 밝다(어두우면 멀리서 검은 연기 뭉치로 보인다).
		Dust.Tint = FLinearColor(0.66f, 0.6f, 0.62f);
		Layers = { Dust, Rings };
	}
	else
	{
		// 입에서 번지는 공기 일렁임(굴절만 함). 겹칠수록 비싸서 적게 내고 크기로 덮는다.
		FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 8.f, {0.6f, 0.9f}, {300.f, 300.f}, {460.f, 460.f}, {0.4f, 0.8f}, 0.5f, 0.f, 1.f, 0.f, 0.f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.15f, 0.5f}, {0.6f, 0.35f}, {1.f, 0.f} }, { {0.f, 0.5f}, {1.f, 3.2f} },
			ENiagaraSpriteAlignment::Unaligned, 0 };
		Haze.SpawnRadius = 40.f;
		Layers = { Haze, Rings };
	}
	const float Side = Reach * 1.2f + 600.f;
	const float Speed = Reach / RingLife;
	return bGround
		? BuildLayeredSystem(PackagePath, Layers, Speed, OwnerScale, FVector(-Side, -Side, -300.f), FVector(Side, Side, 1200.f))
		: BuildLayeredSystem(PackagePath, Layers, Speed, OwnerScale, FVector(-Side), FVector(Reach * 1.5f + 600.f, Side, Side));
}

UNiagaraSystem* UknightMonsterFXBuilder::BuildEnrageBodySystem(const FString& PackagePath, UMaterialInterface* FlameMaterial,
	UMaterialInterface* EmberMaterial, UMaterialInterface* HazeMaterial, float BodyRadius, float OwnerScale, bool bBurst)
{
	using namespace knightMonsterFX;
	if (!FlameMaterial)
	{
		return nullptr;
	}
	// 소켓 축과 상관없게 몸 둘레 구 껍질에서 생기고, 바깥으로 밀리거나 월드 위로 오른다.
	const FVector2f Shell(BodyRadius * 0.45f, BodyRadius);
	TArray<FSpriteLayer> Layers;
	if (bBurst)
	{
		// 몸에서 바깥으로 한 번 터져 나가는 검은 불.
		FSpriteLayer Flame{ TEXT("Flame"), FlameMaterial, 420.f, {0.7f, 1.1f}, {320.f, 320.f}, {560.f, 560.f}, {0.f, 0.f}, 0.f, 260.f, 2.6f, 200.f, 0.003f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.06f, 0.9f}, {0.5f, 0.6f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.3f, 1.f}, {1.f, 1.9f} },
			ENiagaraSpriteAlignment::Unaligned, 2 };
		Flame.RingRadius = Shell;
		Flame.bShell = true;
		Flame.PointSpeed = FVector2f(1100.f, 2000.f);
		Flame.OnceDuration = 0.15f;

		// 사방으로 튀었다 떠오르는 불티.
		FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 900.f, {0.9f, 1.7f}, {14.f, 40.f}, {26.f, 80.f}, {0.f, 0.f}, 0.f, 380.f, 1.6f, 260.f, 0.003f,
			{ {0.f, 1.4f}, {1.f, 0.7f} }, { {0.f, 0.f}, {0.04f, 1.f}, {0.7f, 0.9f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.6f} },
			ENiagaraSpriteAlignment::VelocityAligned, 3 };
		Embers.RingRadius = Shell;
		Embers.bShell = true;
		Embers.PointSpeed = FVector2f(1600.f, 3400.f);
		Embers.OnceDuration = 0.15f;

		// 함께 밀려 나가는 공기 일렁임.
		FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 160.f, {0.6f, 0.9f}, {420.f, 420.f}, {700.f, 700.f}, {0.f, 0.f}, 0.f, 0.f, 2.f, 0.f, 0.f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.1f, 1.f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.2f} },
			ENiagaraSpriteAlignment::Unaligned, 0 };
		Haze.RingRadius = Shell;
		Haze.bShell = true;
		Haze.PointSpeed = FVector2f(1300.f, 2200.f);
		Haze.OnceDuration = 0.15f;
		Layers = { Haze, Flame, Embers };
	}
	else
	{
		// 몸에서 천천히 피어올라 흩어지는 옅은 검은 불결.
		FSpriteLayer Wisps{ TEXT("Wisps"), FlameMaterial, 16.f, {1.2f, 1.8f}, {240.f, 240.f}, {420.f, 420.f}, {0.f, 0.f}, 0.f, 160.f, 0.8f, 120.f, 0.004f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.25f, 0.5f}, {0.7f, 0.3f}, {1.f, 0.f} }, { {0.f, 0.5f}, {0.4f, 1.f}, {1.f, 1.7f} },
			ENiagaraSpriteAlignment::Unaligned, 1 };
		Wisps.RingRadius = Shell;
		Wisps.bShell = true;
		Wisps.bUseVelocity = true;
		Wisps.VelocityMin = FVector3f(-50.f, -50.f, 40.f);
		Wisps.VelocityMax = FVector3f(50.f, 50.f, 160.f);

		// 몸에서 떨어져 나와 떠오르는 불티.
		FSpriteLayer Embers{ TEXT("Embers"), EmberMaterial, 70.f, {1.4f, 2.4f}, {8.f, 20.f}, {16.f, 44.f}, {0.f, 0.f}, 0.f, 220.f, 0.6f, 220.f, 0.003f,
			{ {0.f, 1.3f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.08f, 1.f}, {0.7f, 0.8f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
			ENiagaraSpriteAlignment::VelocityAligned, 2 };
		Embers.RingRadius = Shell;
		Embers.bShell = true;
		Embers.bUseVelocity = true;
		Embers.VelocityMin = FVector3f(-80.f, -80.f, 60.f);
		Embers.VelocityMax = FVector3f(80.f, 80.f, 260.f);

		// 몸 위로 오르는 열기 일렁임.
		FSpriteLayer Haze{ TEXT("Haze"), HazeMaterial, 7.f, {1.2f, 1.6f}, {380.f, 380.f}, {560.f, 560.f}, {0.f, 0.f}, 0.f, 120.f, 0.f, 100.f, 0.004f,
			{ {0.f, 1.f}, {1.f, 1.f} }, { {0.f, 0.f}, {0.25f, 0.8f}, {0.7f, 0.5f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 1.6f} },
			ENiagaraSpriteAlignment::Unaligned, 0 };
		Haze.RingRadius = FVector2f(BodyRadius * 0.2f, BodyRadius * 0.7f);
		Haze.bShell = true;
		Haze.bUseVelocity = true;
		Haze.VelocityMin = FVector3f(-30.f, -30.f, 150.f);
		Haze.VelocityMax = FVector3f(30.f, 30.f, 320.f);
		Layers = { Haze, Wisps, Embers };
	}
	const float Margin = BodyRadius + (bBurst ? 3500.f : 1500.f);
	return BuildLayeredSystem(PackagePath, Layers, 0.f, OwnerScale, FVector(-Margin), FVector(Margin, Margin, Margin + 1000.f), bBurst ? 0.15f : 0.f);
}

UNiagaraEffectType* UknightMonsterFXBuilder::BuildMonsterEffectType(const FString& PackagePath, float LowScale, float MediumScale,
	float HighScale, float EpicScale)
{
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
	bool bCreated = false;
	UNiagaraEffectType* EffectType = LoadObject<UNiagaraEffectType>(nullptr, *(PackagePath + TEXT(".") + AssetName));
	if (!EffectType)
	{
		EffectType = NewObject<UNiagaraEffectType>(CreatePackage(*PackagePath), *AssetName, RF_Public | RF_Standalone);
		bCreated = EffectType != nullptr;
	}
	if (!EffectType)
	{
		return nullptr;
	}

	EffectType->bAllowCullingForLocalPlayers = false;
	EffectType->UpdateFrequency = ENiagaraScalabilityUpdateFrequency::Medium;
	EffectType->CullReaction = ENiagaraCullReaction::Deactivate;
	EffectType->EmitterScalabilitySettings.Settings.Reset();

	const TPair<int32, float> Tiers[] = {
		{ (1 << 0), LowScale },
		{ (1 << 1), MediumScale },
		{ (1 << 2), HighScale },
		{ (1 << 3) | (1 << 4), EpicScale },
	};
	for (const TPair<int32, float>& Tier : Tiers)
	{
		FNiagaraEmitterScalabilitySettings Setting;
		Setting.Platforms = FNiagaraPlatformSet(Tier.Key);
		Setting.bScaleSpawnCount = true;
		Setting.SpawnCountScale = FMath::Max(0.f, Tier.Value);
		EffectType->EmitterScalabilitySettings.Settings.Add(Setting);
	}

	EffectType->PostEditChange();
	EffectType->MarkPackageDirty();
	if (bCreated)
	{
		FAssetRegistryModule::AssetCreated(EffectType);
	}
	return EffectType;
}

bool UknightMonsterFXBuilder::ConfigureEmitterScalability(UNiagaraSystem* System, UNiagaraEffectType* EffectType, FName EmitterName,
	int32 MinQualityLevel, float LowScale, float MediumScale, float HighScale, float EpicScale)
{
	if (!System)
	{
		return false;
	}
	if (EffectType)
	{
		System->SetEffectType(EffectType);
	}

	const int32 ClampedMin = FMath::Clamp(MinQualityLevel, 0, 3);
	const float Scales[4] = {
		FMath::Max(0.f, LowScale),
		FMath::Max(0.f, MediumScale),
		FMath::Max(0.f, HighScale),
		FMath::Max(0.f, EpicScale),
	};
	const int32 Masks[4] = {
		(1 << 0),
		(1 << 1),
		(1 << 2),
		(1 << 3) | (1 << 4),
	};

	bool bModifiedAny = false;
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled() || (!EmitterName.IsNone() && Handle.GetName() != EmitterName))
		{
			continue;
		}

		FNiagaraPlatformSet* TargetPlatforms = nullptr;
		FNiagaraEmitterScalabilityOverrides* TargetOverrides = nullptr;
		UNiagaraStatelessEmitter* const Stateless = Handle.GetStatelessEmitter();
		FVersionedNiagaraEmitterData* const Standard = Handle.GetEmitterData();
		if (Stateless)
		{
			TargetPlatforms = &Stateless->GetPlatformSet();
			TargetOverrides = &Stateless->GetScalabilityOverrides();
		}
		else if (Standard)
		{
			TargetPlatforms = &Standard->Platforms;
			TargetOverrides = &Standard->ScalabilityOverrides;
		}
		if (!TargetPlatforms || !TargetOverrides)
		{
			continue;
		}

		*TargetPlatforms = FNiagaraPlatformSet();
		for (int32 Q = 0; Q <= 4; ++Q)
		{
			TargetPlatforms->SetEnabledForEffectQuality(Q, Q >= ClampedMin);
		}
		TargetOverrides->Overrides.Reset();
		for (int32 Q = 0; Q < 4; ++Q)
		{
			if (Q >= ClampedMin)
			{
				FNiagaraEmitterScalabilityOverride Override;
				Override.Platforms = FNiagaraPlatformSet(Masks[Q]);
				Override.bOverrideSpawnCountScale = true;
				Override.bScaleSpawnCount = true;
				Override.SpawnCountScale = Scales[Q];
				TargetOverrides->Overrides.Add(Override);
			}
		}

		if (Stateless)
		{
			Stateless->PostEditChange();
		}
		else if (UNiagaraEmitter* const Emitter = Handle.GetInstance().Emitter)
		{
			Emitter->PostEditChange();
		}
		bModifiedAny = true;
	}

	if (!bModifiedAny)
	{
		return false;
	}

	System->PostEditChange();
	System->RequestCompile(false);
	System->WaitForCompilationComplete();
	System->UpdateScalability();
	System->MarkPackageDirty();
	return true;
}

UMaterialInterface* UknightMonsterFXBuilder::GetFirstRendererMaterial(UNiagaraSystem* System)
{
	if (!System)
	{
		return nullptr;
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled())
		{
			continue;
		}
		if (const UNiagaraStatelessEmitter* const Stateless = Handle.GetStatelessEmitter())
		{
			for (const UNiagaraRendererProperties* const Renderer : Stateless->GetRenderers())
			{
				if (const UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
				{
					if (Sprite->Material)
					{
						return Sprite->Material;
					}
				}
			}
		}
		else if (const FVersionedNiagaraEmitterData* const Standard = Handle.GetEmitterData())
		{
			for (const UNiagaraRendererProperties* const Renderer : Standard->GetRenderers())
			{
				if (const UNiagaraSpriteRendererProperties* const Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
				{
					if (Sprite->Material)
					{
						return Sprite->Material;
					}
				}
			}
		}
	}
	return nullptr;
}

FString UknightMonsterFXBuilder::DescribeSystemScalability(UNiagaraSystem* System)
{
	if (!System)
	{
		return TEXT("Invalid System");
	}
	FString Out = FString::Printf(TEXT("%s (EffectType=%s):"), *System->GetName(), *GetNameSafe(System->GetEffectType()));
	for (int32 Q = 0; Q <= 3; ++Q)
	{
		FNiagaraPlatformSet::SetNiagaraQualityLevelOverride(Q);
		FNiagaraPlatformSet::InvalidateCachedData();
		System->UpdateScalability();

		TArray<FString> Parts;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (!Handle.GetIsEnabled())
			{
				continue;
			}
			const bool bAllowed = Handle.IsAllowedByScalability();
			if (const UNiagaraStatelessEmitter* const Stateless = Handle.GetStatelessEmitter())
			{
				const FNiagaraStatelessEmitterDataPtr Data = Stateless->GetEmitterData();
				const bool bExec = Data.IsValid() && Data->bCanEverExecute;
				const float Scale = Data.IsValid() ? Data->SpawnCountScale : -1.f;
				Parts.Add(FString::Printf(TEXT("%s(allowed=%d,exec=%d,scale=%.2f)"), *Handle.GetName().ToString(), bAllowed ? 1 : 0, bExec ? 1 : 0, Scale));
			}
			else if (const FVersionedNiagaraEmitterData* const Standard = Handle.GetEmitterData())
			{
				Parts.Add(FString::Printf(TEXT("%s(allowed=%d,scale=%.2f)"), *Handle.GetName().ToString(), bAllowed ? 1 : 0, Standard->GetScalabilitySettings().SpawnCountScale));
			}
			else
			{
				Parts.Add(FString::Printf(TEXT("%s(allowed=%d)"), *Handle.GetName().ToString(), bAllowed ? 1 : 0));
			}
		}
		Out += FString::Printf(TEXT(" [Q%d: %s]"), Q, *FString::Join(Parts, TEXT(", ")));
	}
	FNiagaraPlatformSet::ClearNiagaraQualityLevelOverride();
	FNiagaraPlatformSet::InvalidateCachedData();
	System->UpdateScalability();
	return Out;
}

bool UknightMonsterFXBuilder::AddBreathGroundContactLayers(UNiagaraSystem* System, UMaterialInterface* SmokeMaterial, UMaterialInterface* EmberMaterial)
{
	using namespace knightMonsterFX;
	if (!System)
	{
		return false;
	}

	FVector3f BoxSize(1200.f, 600.f, 20.f);
	float ActiveTime = 1.85f;
	int32 FlameIndex = INDEX_NONE;
	for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
	{
		const FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(Index);
		if (Handle.GetName() == TEXT("GroundFlames"))
		{
			FlameIndex = Index;
			if (UNiagaraStatelessEmitter* const FlameEmitter = Handle.GetStatelessEmitter())
			{
				if (UNiagaraStatelessModule_ShapeLocation* const Shape = Get<UNiagaraStatelessModule_ShapeLocation>(*FlameEmitter))
				{
					const TArray<float>& Values = Shape->BoxSize.ChannelConstantsAndRanges;
					if (Values.Num() >= 3 && Values[0] > 0.f && Values[1] > 0.f)
					{
						BoxSize = FVector3f(Values[0], Values[1], FMath::Max(Values[2], 20.f));
					}
					else if (Shape->BoxSize.Min.X > 0.f && Shape->BoxSize.Min.Y > 0.f)
					{
						BoxSize = FVector3f(Shape->BoxSize.Min.X, Shape->BoxSize.Min.Y, FMath::Max(Shape->BoxSize.Min.Z, 20.f));
					}
				}
				if (const FNiagaraEmitterStateData* const State = GetProtected<FNiagaraEmitterStateData>(*FlameEmitter, TEXT("EmitterState")))
				{
					if (State->LoopDuration.Min > 0.f)
					{
						ActiveTime = State->LoopDuration.Min;
					}
				}
			}
			break;
		}
	}
	if (FlameIndex == INDEX_NONE)
	{
		return false;
	}

	const auto EnsureContactLayer = [&](const FSpriteLayer& Layer) -> bool
	{
		if (!Layer.Material)
		{
			return false;
		}
		int32 HandleIndex = INDEX_NONE;
		for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
		{
			if (System->GetEmitterHandle(Index).GetName() == Layer.Name)
			{
				HandleIndex = Index;
				break;
			}
		}
		if (HandleIndex == INDEX_NONE)
		{
			const FNiagaraEmitterHandle Added = System->DuplicateEmitterHandle(System->GetEmitterHandle(FlameIndex), Layer.Name);
			for (int32 Index = 0; Index < System->GetEmitterHandles().Num(); ++Index)
			{
				if (System->GetEmitterHandle(Index).GetId() == Added.GetId())
				{
					HandleIndex = Index;
					break;
				}
			}
		}
		if (!System->GetEmitterHandles().IsValidIndex(HandleIndex))
		{
			return false;
		}
		FNiagaraEmitterHandle& Handle = System->GetEmitterHandle(HandleIndex);
		Handle.SetIsEnabled(true, *System, false);
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			return false;
		}
		ApplySpriteLayer(*Emitter, Layer, 0.f, 1.f);
		if (FNiagaraEmitterStateData* const State = GetProtected<FNiagaraEmitterStateData>(*Emitter, TEXT("EmitterState")))
		{
			State->LoopBehavior = ENiagaraLoopBehavior::Once;
			State->LoopDuration.InitConstant(ActiveTime);
			State->InactiveResponse = ENiagaraEmitterInactiveResponse::Complete;
		}
		const float Margin = 600.f;
		if (FBox* const Bounds = GetProtected<FBox>(*Emitter, TEXT("FixedBounds")))
		{
			*Bounds = FBox(FVector(-BoxSize.X * 0.5f - Margin, -BoxSize.Y * 0.5f - Margin, -300.f),
				FVector(BoxSize.X * 0.5f + Margin, BoxSize.Y * 0.5f + Margin, 1200.f));
		}
		Emitter->PostEditChange();
		return true;
	};

	bool bAnyModified = false;
	if (SmokeMaterial)
	{
		FSpriteLayer GroundSmoke{ TEXT("GroundSmoke"), SmokeMaterial, 28.f, {0.75f, 1.25f}, {200.f, 200.f}, {360.f, 360.f}, {0.f, 0.f}, 0.f, 280.f, 0.6f, 180.f, 0.006f,
			{ {0.f, 5.f}, {0.5f, 3.5f}, {1.f, 2.5f} }, { {0.f, 0.f}, {0.15f, 0.48f}, {1.f, 0.f} }, { {0.f, 0.6f}, {1.f, 2.1f} },
			ENiagaraSpriteAlignment::Unaligned, 0 };
		GroundSmoke.BoxSize = FVector3f(BoxSize.X, BoxSize.Y * 0.9f, 30.f);
		GroundSmoke.bUseVelocity = true;
		GroundSmoke.VelocityMin = FVector3f(-60.f, -90.f, 120.f);
		GroundSmoke.VelocityMax = FVector3f(140.f, 90.f, 280.f);
		bAnyModified |= EnsureContactLayer(GroundSmoke);
	}
	if (EmberMaterial)
	{
		FSpriteLayer GroundEmbers{ TEXT("GroundEmbers"), EmberMaterial, 55.f, {0.4f, 0.75f}, {5.f, 14.f}, {10.f, 28.f}, {0.f, 0.f}, 0.f, 240.f, 0.5f, 220.f, 0.008f,
			{ {0.f, 1.f}, {1.f, 0.6f} }, { {0.f, 0.f}, {0.1f, 1.f}, {0.7f, 1.f}, {1.f, 0.f} }, { {0.f, 1.f}, {1.f, 0.5f} },
			ENiagaraSpriteAlignment::VelocityAligned, 2 };
		GroundEmbers.BoxSize = BoxSize;
		GroundEmbers.bUseVelocity = true;
		GroundEmbers.VelocityMin = FVector3f(-80.f, -150.f, 200.f);
		GroundEmbers.VelocityMax = FVector3f(220.f, 150.f, 520.f);
		bAnyModified |= EnsureContactLayer(GroundEmbers);
	}
	if (!bAnyModified)
	{
		return false;
	}
	Finish(System, false);
	return true;
}

bool UknightMonsterFXBuilder::TightenBreathHeatSystem(UNiagaraSystem* System)
{
	using namespace knightMonsterFX;
	if (!System)
	{
		return false;
	}
	bool bModified = false;
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled() || Handle.GetName() != TEXT("Heat"))
		{
			continue;
		}
		UNiagaraStatelessEmitter* const Emitter = Handle.GetStatelessEmitter();
		if (!Emitter)
		{
			continue;
		}
		if (UNiagaraStatelessModule_InitializeParticle* const Init = Get<UNiagaraStatelessModule_InitializeParticle>(*Emitter))
		{
			FNiagaraDistributionRangeVector2& Size = Init->SpriteSizeDistribution;
			Size.Mode = ENiagaraDistributionMode::UniformRange;
			Size.Min = FVector2f(220.f, 220.f);
			Size.Max = FVector2f(340.f, 340.f);
			Size.ChannelConstantsAndRanges = { 220.f, 340.f };
		}
		if (UNiagaraStatelessModule_ScaleSpriteSize* const ScaleSize = Get<UNiagaraStatelessModule_ScaleSpriteSize>(*Emitter))
		{
			ScaleSize->ScaleDistribution.Mode = ENiagaraDistributionMode::UniformCurve;
			ScaleSize->ScaleDistribution.ChannelCurves.SetNum(1);
			SetCurve(ScaleSize->ScaleDistribution.ChannelCurves[0], { {0.f, 0.5f}, {0.3f, 0.9f}, {1.f, 1.35f} });
			ScaleSize->ScaleDistribution.UpdateValuesFromDistribution();
		}
		Emitter->PostEditChange();
		bModified = true;
	}
	if (!bModified)
	{
		return false;
	}
	Finish(System, false);
	return true;
}
