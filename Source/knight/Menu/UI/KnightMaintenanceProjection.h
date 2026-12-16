#pragma once

#include "Components/Widget.h"
#include "KnightMaintenanceProjection.generated.h"

class UCommonButtonBase;
class UImage;

/** Hit-test transparent instrumentation painted underneath the existing weapon or socket artwork. */
UCLASS()
class UKnightMaintenanceProjection : public UWidget
{
	GENERATED_BODY()

public:
	UKnightMaintenanceProjection();
	void ObserveWeapon(UImage* Image);
	void ObserveSocket(UCommonButtonBase* Button, bool bHasArt, int32 SlotIndex);
	void SetCarrier();
	/** bPanelEdges: the side glass draws its own edges, so the flat rules and the floor line stay off. */
	void SetArmory(bool bHangar, UWidget* Credit, bool bPanelEdges = false);
	void SetListEntry(UCommonButtonBase* Button);
	void SetTurntable(float Rotation);
	void Locate(FVector2f CenterPoint, FVector2f Readout, float Alpha);
	void SetChance(double Value);

	struct FDisplay
	{
		enum class EMode : uint8 { Forge, Socket, Carrier, Turntable, Locator, Armory, ListEntry };
		EMode Mode = EMode::Forge;
		TWeakObjectPtr<UImage> Weapon;
		TWeakObjectPtr<UWidget> Credit;
		TWeakObjectPtr<UCommonButtonBase> Button;
		bool bHasArt = false;
		bool bHangar = false;
		bool bPanelEdges = false;
		int32 SlotIndex = 0;
		float Chance = -1.f;
		float Rotation = 0.f;
		FVector2f Target = FVector2f::ZeroVector;
		FVector2f Readout = FVector2f::ZeroVector;
		float Strength = 0.f;
	};

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<FDisplay> Display;
};
