#include "Camera/knightCameraVolume.h"

#include "Components/BoxComponent.h"

AknightCameraVolume::AknightCameraVolume()
{
	PrimaryActorTick.bCanEverTick = false;
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetBoxExtent(FVector(500.f, 500.f, 300.f));
	// 모양만 쓴다. 충돌·오버랩 이벤트가 필요 없고, 게임 화면에도 그리지 않는다(에디터에서는 선으로 보인다).
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetGenerateOverlapEvents(false);
	Box->SetHiddenInGame(true);
	Box->ShapeColor = FColor(80, 200, 255);
	RootComponent = Box;
}

bool AknightCameraVolume::ContainsPoint(const FVector& Point) const
{
	if (!Box)
	{
		return false;
	}
	// 상자 공간으로 옮겨 Extent와 비교한다(회전·배율 반영).
	const FVector Local = Box->GetComponentTransform().InverseTransformPosition(Point);
	const FVector Extent = Box->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z;
}
