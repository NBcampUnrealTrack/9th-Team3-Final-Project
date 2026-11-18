#include "Monster/knightClawGouge.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace knightClawGouge
{
	/** 고랑 점 간격(월드 cm). 발톱이 한 프레임에 1m 가까이 움직여도 이 간격으로 메운다. */
	constexpr float Spacing = 45.f;
	constexpr float PebbleGravity = 1960.f;

	/**
	 * 가로 단면: 바깥 테두리(묻힘) → 솟은 가장자리 → 안쪽 비탈 → 바닥 → … 반대쪽. Offset은 폭의 절반 기준 비율.
	 * 바닥 메시 아래로 파면 바닥에 가려 보이지 않으므로(바위 크레이터도 같다), 안쪽은 바닥 바로 위에 두고
	 * 정점 색 그늘(R)과 가장자리 비탈의 법선으로 파인 것처럼 보이게 한다.
	 */
	struct FColumn
	{
		float Offset;
		/** RimHeight 배율. 0 = 묻힌 테두리 높이(-Sink). */
		float Height;
		FColor Color;
	};
	const FColumn Columns[] = {
		{ -1.30f, 0.0f,  FColor(255,   0,  0, 255) },
		{ -1.00f, 1.0f,  FColor(245, 110,  0, 255) },
		{ -0.82f, 0.45f, FColor(170, 200, 40, 255) },
		{ -0.50f, 0.12f, FColor( 90, 255, 90, 255) },
		{  0.00f, 0.08f, FColor( 70, 255, 110, 255) },
		{  0.50f, 0.12f, FColor( 90, 255, 90, 255) },
		{  0.82f, 0.45f, FColor(170, 200, 40, 255) },
		{  1.00f, 1.0f,  FColor(245, 110,  0, 255) },
		{  1.30f, 0.0f,  FColor(255,   0,  0, 255) },
	};
	constexpr int32 NumColumns = UE_ARRAY_COUNT(Columns);

	TAutoConsoleVariable<int32> CVarFlipWinding(TEXT("knight.ClawGouge.FlipWinding"), 0,
		TEXT("1이면 발톱 고랑 메시의 삼각형 방향을 뒤집는다(위에서 안 보일 때 확인용)."),
		ECVF_Cheat);
}

AknightClawGouge::AknightClawGouge()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);

	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->bUseAsyncCooking = true;
	RootComponent = Mesh;

	Pebbles = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Pebbles"));
	Pebbles->SetupAttachment(Mesh);
	Pebbles->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pebbles->SetCastShadow(false);
	Pebbles->SetUsingAbsoluteLocation(true);
	Pebbles->SetUsingAbsoluteRotation(true);
	Pebbles->SetUsingAbsoluteScale(true);
}

AknightClawGouge* AknightClawGouge::SpawnGouge(UWorld* World, const FSettings& InSettings)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AknightClawGouge* const Gouge = World->SpawnActor<AknightClawGouge>(AknightClawGouge::StaticClass(), FTransform::Identity, Params);
	if (!Gouge)
	{
		return nullptr;
	}
	Gouge->Settings = InSettings;
	if (InSettings.Material)
	{
		Gouge->MID = UMaterialInstanceDynamic::Create(InSettings.Material, Gouge);
		Gouge->Mesh->SetMaterial(0, Gouge->MID);
	}
	if (InSettings.PebbleMesh)
	{
		Gouge->Pebbles->SetStaticMesh(InSettings.PebbleMesh);
	}
	return Gouge;
}

float AknightClawGouge::Now() const
{
	const UWorld* const World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.f;
}

void AknightClawGouge::AddPoint(const FVector& Ground, const FVector& Normal, const FVector& Dir)
{
	if (bFinished)
	{
		return;
	}
	if (Points.Num() == 0)
	{
		AppendPoint(Ground, Normal, Dir);
		return;
	}
	const FPoint Last = Points.Last();
	const float Dist = FVector::Dist(Last.Location, Ground);
	if (Dist < knightClawGouge::Spacing)
	{
		return;
	}
	// 한 프레임에 크게 움직였으면 사이를 같은 간격으로 메운다(꺾이지 않게).
	const int32 Steps = FMath::Clamp(FMath::FloorToInt(Dist / knightClawGouge::Spacing), 1, 24);
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const float Alpha = static_cast<float>(Step) / Steps;
		AppendPoint(FMath::Lerp(Last.Location, Ground, Alpha), FMath::Lerp(Last.Normal, Normal, Alpha).GetSafeNormal(),
			FMath::Lerp(Last.Dir, Dir, Alpha).GetSafeNormal());
	}
}

void AknightClawGouge::AppendPoint(const FVector& Ground, const FVector& Normal, const FVector& Dir)
{
	FPoint Point;
	Point.Location = Ground;
	Point.Normal = Normal.IsNearlyZero() ? FVector::UpVector : Normal;
	Point.Dir = FVector::VectorPlaneProject(Dir, Point.Normal).GetSafeNormal();
	if (Point.Dir.IsNearlyZero())
	{
		Point.Dir = Points.Num() > 0 ? Points.Last().Dir : FVector::ForwardVector;
	}
	Point.Time = Now();
	const float Step = Points.Num() > 0 ? FVector::Dist(Points.Last().Location, Ground) : 0.f;
	Point.Distance = Points.Num() > 0 ? Points.Last().Distance + Step : 0.f;
	Points.Add(Point);
	bMeshDirty = true;
	if (Points.Num() == 1)
	{
		SetActorLocation(Ground);
	}
	SpawnPebbles(Point, Points.Num() > 1 ? Step : knightClawGouge::Spacing);
}

void AknightClawGouge::SpawnPebbles(const FPoint& Point, float Length)
{
	if (!Settings.PebbleMesh || Settings.PebblesPerMeter <= 0.f)
	{
		return;
	}
	// 소수 부분은 확률로 처리해 간격이 일정하지 않게 한다.
	const float Expected = Settings.PebblesPerMeter * Length / 100.f;
	int32 Count = FMath::FloorToInt(Expected);
	if (FMath::FRand() < Expected - Count)
	{
		++Count;
	}
	const FVector Side = FVector::CrossProduct(Point.Normal, Point.Dir).GetSafeNormal();
	const float HalfWidth = Settings.Width * 0.5f;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FPebble Pebble;
		Pebble.Location = Point.Location + Side * FMath::FRandRange(-0.6f, 0.6f) * HalfWidth + Point.Normal * 15.f;
		const float Speed = FMath::FRandRange(Settings.PebbleSpeed.X, Settings.PebbleSpeed.Y);
		// 긁는 방향으로, 양옆으로는 조금만 흩어지게.
		const FVector Out = (Point.Dir + Side * FMath::FRandRange(-0.35f, 0.35f)).GetSafeNormal();
		Pebble.Velocity = Out * Speed + Point.Normal * Speed * Settings.PebbleUp * FMath::FRandRange(0.6f, 1.2f);
		Pebble.Rotation = FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
		Pebble.Spin = FRotator(FMath::FRandRange(-720.f, 720.f), FMath::FRandRange(-720.f, 720.f), FMath::FRandRange(-720.f, 720.f));
		Pebble.GroundZ = Point.Location.Z;
		Pebble.Scale = FMath::FRandRange(Settings.PebbleScale.X, Settings.PebbleScale.Y);
		Pebble.Born = Now();
		Pebble.Life = Settings.PebbleLife * FMath::FRandRange(0.8f, 1.2f);
		Pebble.Instance = Pebbles->AddInstance(FTransform(Pebble.Rotation, Pebble.Location, FVector(Pebble.Scale)), true);
		Flying.Add(Pebble);
	}
}

void AknightClawGouge::Finish()
{
	if (!bFinished)
	{
		bFinished = true;
		FinishTime = Now();
		bMeshDirty = true;
	}
}

void AknightClawGouge::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Time = Now();

	// 파이는 중이거나 점이 늘었으면 다시 만든다.
	if (bMeshDirty || (Points.Num() > 0 && Time - Points.Last().Time < Settings.RiseTime + 0.05f))
	{
		RebuildMesh();
		bMeshDirty = false;
	}
	UpdatePebbles(DeltaSeconds);

	if (bFinished)
	{
		const float Elapsed = Time - FinishTime;
		if (MID && Elapsed > Settings.Lifetime)
		{
			MID->SetScalarParameterValue(TEXT("Fade"), FMath::Clamp(1.f - (Elapsed - Settings.Lifetime) / FMath::Max(Settings.FadeTime, 0.01f), 0.f, 1.f));
		}
		if (Elapsed > Settings.Lifetime + Settings.FadeTime && Flying.Num() == 0)
		{
			Destroy();
		}
	}
}

void AknightClawGouge::RebuildMesh()
{
	using namespace knightClawGouge;
	const int32 Num = Points.Num();
	if (Num < 2)
	{
		return;
	}
	const float Time = Now();
	const float Total = Points.Last().Distance;
	const float HalfWidth = Settings.Width * 0.5f;
	const bool bFlip = CVarFlipWinding.GetValueOnGameThread() != 0;

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;
	Vertices.Reserve(Num * NumColumns);
	Normals.Reserve(Num * NumColumns);
	UVs.Reserve(Num * NumColumns);
	Colors.Reserve(Num * NumColumns);
	Tangents.Reserve(Num * NumColumns);

	const FVector Origin = GetActorLocation();
	for (int32 i = 0; i < Num; ++i)
	{
		const FPoint& P = Points[i];
		// 방향은 앞뒤 점으로 매끈하게.
		const FVector Along = (Points[FMath::Min(i + 1, Num - 1)].Location - Points[FMath::Max(i - 1, 0)].Location).GetSafeNormal();
		const FVector Dir = Along.IsNearlyZero() ? P.Dir : FVector::VectorPlaneProject(Along, P.Normal).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(P.Normal, Dir).GetSafeNormal();
		// 양 끝은 좁고 얕게(긁는 중인 앞쪽 끝도 둥글게).
		const float Head = FMath::SmoothStep(0.f, Settings.EndTaper, P.Distance);
		const float Tail = FMath::SmoothStep(0.f, Settings.EndTaper, Total - P.Distance);
		const float Taper = Head * Tail;
		const float Rise = FMath::SmoothStep(0.f, 1.f, Settings.RiseTime > 0.f ? (Time - P.Time) / Settings.RiseTime : 1.f);
		const float Width = HalfWidth * (0.35f + 0.65f * Taper);
		const float Shape = Taper * Rise;
		for (int32 k = 0; k < NumColumns; ++k)
		{
			const FColumn& Column = Columns[k];
			float Height;
			if (k == 0 || k == NumColumns - 1)
			{
				Height = -Settings.Sink;
			}
			else
			{
				Height = FMath::Lerp(-Settings.Sink, Column.Height * Settings.RimHeight, Shape);
			}
			Vertices.Add(P.Location - Origin + Side * Column.Offset * Width + P.Normal * Height);
			UVs.Add(FVector2D(P.Distance / 100.f, Column.Offset));
			// 덜 파인 곳은 바닥과 같은 색(R=1, G=0)으로 섞는다.
			const FLinearColor Full = FLinearColor::FromSRGBColor(Column.Color);
			const FLinearColor Plain(1.f, 0.f, 0.f, 1.f);
			Colors.Add(FMath::Lerp(Plain, Full, Shape).ToFColor(false));
			Normals.Add(P.Normal);
			Tangents.Add(FProcMeshTangent(Dir, false));
		}
	}

	// 단면 기울기로 법선을 고친다(가장자리 비탈이 빛을 받게).
	for (int32 i = 0; i < Num; ++i)
	{
		for (int32 k = 0; k < NumColumns; ++k)
		{
			const FVector& Left = Vertices[i * NumColumns + FMath::Max(k - 1, 0)];
			const FVector& Right = Vertices[i * NumColumns + FMath::Min(k + 1, NumColumns - 1)];
			const FVector& Back = Vertices[FMath::Max(i - 1, 0) * NumColumns + k];
			const FVector& Front = Vertices[FMath::Min(i + 1, Num - 1) * NumColumns + k];
			FVector N = FVector::CrossProduct(Front - Back, Right - Left).GetSafeNormal();
			if (FVector::DotProduct(N, Points[i].Normal) < 0.f)
			{
				N = -N;
			}
			if (!N.IsNearlyZero())
			{
				Normals[i * NumColumns + k] = N;
			}
		}
	}

	Triangles.Reserve((Num - 1) * (NumColumns - 1) * 6);
	for (int32 i = 0; i < Num - 1; ++i)
	{
		for (int32 k = 0; k < NumColumns - 1; ++k)
		{
			const int32 A = i * NumColumns + k;
			const int32 B = A + 1;
			const int32 C = A + NumColumns;
			const int32 D = C + 1;
			// 위에서 보이는 면이 앞면이 되도록 감는 방향을 정한다(언리얼 앞면은 (C-A)x(B-A)가 바닥 법선 반대쪽인 순서).
			const FVector Face = FVector::CrossProduct(Vertices[C] - Vertices[A], Vertices[B] - Vertices[A]);
			const bool bAligned = (FVector::DotProduct(Face, Points[i].Normal) <= 0.f) != bFlip;
			if (bAligned)
			{
				Triangles.Append({ A, C, B, B, C, D });
			}
			else
			{
				Triangles.Append({ A, B, C, B, D, C });
			}
		}
	}

	if (!bMeshCreated)
	{
		Mesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
		bMeshCreated = true;
	}
	else
	{
		// 점이 늘면 정점 수가 바뀌므로 구간을 새로 만든다.
		Mesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
	}
}

void AknightClawGouge::UpdatePebbles(float DeltaSeconds)
{
	if (Flying.Num() == 0)
	{
		return;
	}
	const float Time = Now();
	TArray<FTransform> Transforms;
	bool bAllDone = true;
	for (FPebble& Pebble : Flying)
	{
		const float Age = Time - Pebble.Born;
		float Scale = 0.f;
		if (Age < Pebble.Life)
		{
			bAllDone = false;
			Pebble.Velocity.Z -= knightClawGouge::PebbleGravity * DeltaSeconds;
			Pebble.Location += Pebble.Velocity * DeltaSeconds;
			if (Pebble.Location.Z < Pebble.GroundZ && Pebble.Velocity.Z < 0.f)
			{
				// 바닥에 떨어지면 조금 튀고 미끄러지다 멈춘다.
				Pebble.Location.Z = Pebble.GroundZ;
				Pebble.Velocity = FVector(Pebble.Velocity.X * 0.35f, Pebble.Velocity.Y * 0.35f, -Pebble.Velocity.Z * 0.25f);
				Pebble.Spin *= 0.4f;
			}
			Pebble.Rotation += Pebble.Spin * DeltaSeconds;
			// 마지막 30% 동안 작아지며 사라진다.
			Scale = Pebble.Scale * FMath::Clamp((Pebble.Life - Age) / (Pebble.Life * 0.3f), 0.f, 1.f);
		}
		Transforms.Add(FTransform(Pebble.Rotation, Pebble.Location, FVector(FMath::Max(Scale, 0.0001f))));
	}
	Pebbles->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
	if (bAllDone)
	{
		Pebbles->ClearInstances();
		Flying.Reset();
	}
}
