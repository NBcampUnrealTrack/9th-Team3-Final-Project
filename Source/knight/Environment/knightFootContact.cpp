#include "Environment/knightFootContact.h"

#include "Components/DecalComponent.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInterface.h"

namespace
{
	// Radii in mesh space. A toe joint sits closer to the sole than the ankle.
	struct FSupportPair
	{
		FName Left;
		FName Right;
		float Radius;
		float Depth;
	};
}

void AddKnightFootContacts(ACharacter& Character)
{
	USkeletalMeshComponent* Mesh = Character.GetMesh();
	if (!Mesh || Character.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	static const FSupportPair Pairs[] = {
		{ TEXT("ball_l"), TEXT("ball_r"), 52.f, 42.f },
		{ TEXT("Bip001-L-Toe0"), TEXT("Bip001-R-Toe0"), 55.f, 40.f },
		{ TEXT("front_toes_L"), TEXT("front_toes_R"), 27.f, 14.f },
		{ TEXT("hind_toes_L"), TEXT("hind_toes_R"), 18.f, 12.f },
		{ TEXT("toe3_02_L"), TEXT("toe3_02_R"), 25.f, 16.f },
		{ TEXT("front_toe_02_01_L"), TEXT("front_toe_02_01_R"), 21.f, 10.f },
		{ TEXT("hind_toe_02_01_L"), TEXT("hind_toe_02_01_R"), 17.f, 10.f },
	};
	const FString Map = UWorld::RemovePIEPrefix(Character.GetWorld()->GetOutermost()->GetName());
	const bool bWaterArena = Map == TEXT("/Game/Knight/Maps/L_Raid02");
	UMaterialInterface* Contact = LoadObject<UMaterialInterface>(nullptr, bWaterArena
		? TEXT("/Game/Knight/Environment/Water/M_WaterContact.M_WaterContact")
		: TEXT("/Game/Knight/Creatures/Shared/Effects/M_GroundContact.M_GroundContact"));
	if (!Contact)
	{
		return;
	}

	const float Scale = Mesh->GetComponentScale().GetAbsMax();
	for (const FSupportPair& Pair : Pairs)
	{
		for (FName Bone : {Pair.Left, Pair.Right})
		{
			if (Mesh->GetBoneIndex(Bone) == INDEX_NONE)
			{
				continue;
			}
			const float Radius = Pair.Radius * Scale;
			const float Depth = Pair.Depth * Scale;
			USceneComponent* Projection;
			if (bWaterArena)
			{
				// SingleLayerWater bypasses DBuffer decals. Project onto scene depth
				// after the water pass, including where water meets the exposed bank.
				const float Height = FMath::Max(Depth, 90.f);
				const float Extent = FMath::Max(Height, Radius);
				auto* Sprite = NewObject<UMaterialBillboardComponent>(&Character, NAME_None, RF_Transient);
				Sprite->AddElement(Contact, nullptr, false, Extent, Extent, nullptr);
				Sprite->SetCustomPrimitiveDataFloat(0, Radius);
				Sprite->SetCustomPrimitiveDataFloat(1, Height);
				Sprite->SetTranslucentSortPriority(-1);
				Projection = Sprite;
			}
			else
			{
				auto* Decal = NewObject<UDecalComponent>(&Character, NAME_None, RF_Transient);
				Decal->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
				Decal->DecalSize = FVector(Depth, Radius, Radius);
				Decal->SetDecalMaterial(Contact);
				Decal->SetSortOrder(-1);
				Projection = Decal;
			}
			// Both materials fade in XYZ as the foot lifts. Socket attachment
			// follows the animation even while the raid holds gameplay ticks.
			Projection->SetupAttachment(Mesh, Bone);
			Projection->SetAbsolute(false, true, true);
			Projection->RegisterComponent();
		}
	}
}
