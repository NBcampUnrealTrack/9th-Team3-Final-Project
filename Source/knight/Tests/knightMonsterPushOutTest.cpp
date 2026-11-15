#include "Misc/AutomationTest.h"
#include "Monster/knightMonsterPushOutMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterSurfaceVelocityTest, "Knight.Monster.PushOut.SurfaceVelocity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterSurfaceVelocityTest::RunTest(const FString& Parameters)
{
	using namespace knightMonsterPushOut;
	FVector Velocity;
	const FTransform Identity = FTransform::Identity;
	const FTransform Translated(FQuat::Identity, FVector(10.f, 0.f, 0.f));
	TestTrue(TEXT("Translation sample is valid"), TrySurfaceVelocity(Identity, Translated, FVector(110.f, 0.f, 0.f), 0.05f, Velocity));
	TestTrue(TEXT("10 cm in 50 ms is 200 cm/s"), Velocity.Equals(FVector(200.f, 0.f, 0.f), 0.001f));

	const FTransform Rotated(FQuat(FVector::UpVector, FMath::DegreesToRadians(30.f)));
	const FVector Point = Rotated.TransformPosition(FVector(100.f, 0.f, 0.f));
	TestTrue(TEXT("Rotating body is valid"), TrySurfaceVelocity(Identity, Rotated, Point, 0.05f, Velocity));
	TestTrue(TEXT("Rotation tracks the same material point, not body origin"),
		Velocity.Equals(FVector(-267.9492f, 1000.f, 0.f), 0.01f));
	TestTrue(TEXT("Stationary pose is valid"), TrySurfaceVelocity(Rotated, Rotated, Point, 0.05f, Velocity));
	TestTrue(TEXT("Stationary surface has no velocity"), Velocity.IsNearlyZero(0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterSurfaceDiscontinuityTest, "Knight.Monster.PushOut.Discontinuities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterSurfaceDiscontinuityTest::RunTest(const FString& Parameters)
{
	using namespace knightMonsterPushOut;
	FVector Velocity;
	const FTransform Identity = FTransform::Identity;
	TestFalse(TEXT("Zero time rejected"), TrySurfaceVelocity(Identity, Identity, FVector::ZeroVector, 0.f, Velocity));
	TestFalse(TEXT("Long frame rejected"), TrySurfaceVelocity(Identity, Identity, FVector::ZeroVector, 0.2f, Velocity));
	TestFalse(TEXT("Teleport rejected"), TrySurfaceVelocity(Identity,
		FTransform(FVector(201.f, 0.f, 0.f)), FVector::ZeroVector, 1.f / 60.f, Velocity));
	TestFalse(TEXT("Pose rotation discontinuity rejected"), TrySurfaceVelocity(Identity,
		FTransform(FQuat(FVector::UpVector, FMath::DegreesToRadians(120.f))), FVector::ZeroVector, 1.f / 60.f, Velocity));
	TestFalse(TEXT("Scale change rejected"), TrySurfaceVelocity(Identity,
		FTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.f)), FVector::ZeroVector, 1.f / 60.f, Velocity));
	TestTrue(TEXT("Invalid sample does not retain velocity"), Velocity.IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterContactDistanceTest, "Knight.Monster.PushOut.ContactDistance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterContactDistanceTest::RunTest(const FString& Parameters)
{
	using namespace knightMonsterPushOut;
	TestEqual(TEXT("No overlap means no movement even at high speed"), ContactMoveDistance(0.f, 1000.f, 0.02f, 1500.f, 0.1f, 20.f), 0.f);
	TestEqual(TEXT("Static contact preserves phase one"), ContactMoveDistance(10.f, 0.f, 0.02f, 1500.f, 0.1f, 20.f), 10.f);
	TestEqual(TEXT("Receding surface cannot pull player"), ContactMoveDistance(10.f, -100.f, 0.02f, 1500.f, 0.1f, 20.f), 10.f);
	TestEqual(TEXT("Slow approaching surface uses residual correction"), ContactMoveDistance(10.f, 50.f, 0.02f, 1500.f, 0.1f, 20.f), 3.f, 0.001f);
	TestEqual(TEXT("Faster approach produces faster response"), ContactMoveDistance(10.f, 200.f, 0.02f, 1500.f, 0.1f, 20.f), 6.f, 0.001f);
	TestEqual(TEXT("Never move beyond separation distance"), ContactMoveDistance(2.f, 1000.f, 0.02f, 1500.f, 0.1f, 20.f), 2.f);
	TestEqual(TEXT("Speed cap still applies"), ContactMoveDistance(19.f, 5000.f, 0.01f, 1500.f, 0.1f, 20.f), 15.f);
	TestEqual(TEXT("Deep overlap retains fast escape"), ContactMoveDistance(40.f, 50.f, 0.02f, 1500.f, 0.1f, 20.f), 30.f);
	TestEqual(TEXT("Zero recovery time disables soft correction"), ContactMoveDistance(10.f, 50.f, 0.02f, 1500.f, 0.f, 20.f), 10.f);
	TestEqual(TEXT("Legacy unbounded escape stays capped"), ContactMoveDistance(UE_BIG_NUMBER, 0.f, 0.02f, 1500.f, 0.1f, 20.f), 30.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FknightMonsterContactFrameRateTest, "Knight.Monster.PushOut.FrameRates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FknightMonsterContactFrameRateTest::RunTest(const FString& Parameters)
{
	// 100 cm/s로 다가오는 평면과 처음 10cm 겹친 상태. 1초 후 약 110cm 이동해야 한다.
	for (const int32 FPS : {30, 60, 120})
	{
		const float DeltaTime = 1.f / FPS;
		float Penetration = 10.f;
		float TotalMove = 0.f;
		for (int32 Frame = 0; Frame < FPS; ++Frame)
		{
			Penetration += 100.f * DeltaTime;
			const float Move = knightMonsterPushOut::ContactMoveDistance(Penetration, 100.f, DeltaTime, 1500.f, 0.1f, 20.f);
			Penetration -= Move;
			TotalMove += Move;
			TestTrue(TEXT("No frame overshoots the contact"), Penetration >= -0.001f);
		}
		TestTrue(FString::Printf(TEXT("%d fps: residual penetration clears"), FPS), Penetration < 0.1f);
		TestEqual(FString::Printf(TEXT("%d fps: movement follows surface without double counting"), FPS), TotalMove, 110.f, 0.1f);
	}
	return true;
}

#endif
