#include "Input/KnightActionBindings.h"

#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UserSettings/EnhancedInputUserSettings.h"

namespace
{
	FKnightActionBindings ReadBindings(const UEnhancedInputLocalPlayerSubsystem* Input, const UInputAction* Action, FName SettingsRow)
	{
		FKnightActionBindings Result;
		if (!Input || !Action) return Result;
		const TArray<FKey> Active = Input->QueryKeysMappedToAction(Action);
		const auto* Settings = Input->GetUserSettings();
		const auto* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
		TMap<FKey, FKey> DirectionKeys;
		if (Profile)
		{
			for (const auto& Row : Profile->GetPlayerMappingRows())
			{
				for (const auto& Mapping : Row.Value.Mappings)
				{
					const FKey Key = Mapping.GetCurrentKey();
					if (Mapping.GetAssociatedInputAction() != Action || !Key.IsValid()) continue;
					if (Key.IsGamepadKey())
					{
						if (Active.Contains(Key) || (!SettingsRow.IsNone() && Active.IsEmpty())) Result.Gamepad.AddUnique(Key);
						continue;
					}
					if (SettingsRow.IsNone() && !Active.Contains(Key)) continue;
					if (!SettingsRow.IsNone() && Row.Key != SettingsRow) continue;
					if (Mapping.GetSlot() == EPlayerMappableKeySlot::Second) Result.Secondary.AddUnique(Key);
					if (Mapping.GetSlot() == EPlayerMappableKeySlot::First)
					{
						Result.Primary.AddUnique(Key);
						DirectionKeys.Add(Mapping.GetDefaultKey(), Key);
					}
				}
			}
		}
		// Directional rows use the authored WASD ordering, including their remapped equivalents.
		TArray<FKey> Ordered;
		for (const FKey& Direction : {EKeys::W, EKeys::A, EKeys::S, EKeys::D})
		{
			const FKey* Key = DirectionKeys.Find(Direction);
			if (Key) Ordered.AddUnique(*Key);
			else if (SettingsRow.IsNone() && Active.Contains(Direction)) Ordered.AddUnique(Direction);
		}
		// Static arrow-key aliases also drive movement. Four authored directions already describe it.
		const bool bFullMovementSet = Action->ValueType == EInputActionValueType::Axis2D && Ordered.Num() == 4;
		if (!bFullMovementSet)
			for (const FKey& Key : Result.Primary) Ordered.AddUnique(Key);
		Result.Primary = MoveTemp(Ordered);
		for (const FKey& Key : Active)
		{
			if (!Key.IsValid()) continue;
			if (Key.IsGamepadKey()) Result.Gamepad.AddUnique(Key);
			else if (SettingsRow.IsNone() && !bFullMovementSet && !Result.Secondary.Contains(Key)) Result.Primary.AddUnique(Key);
		}
		if (!SettingsRow.IsNone() && Result.Gamepad.IsEmpty() && Settings)
			for (const auto& Context : Settings->GetRegisteredInputMappingContexts())
				for (const auto& Mapping : Context->GetMappings())
					if (Mapping.Action == Action && Mapping.Key.IsGamepadKey()) Result.Gamepad.AddUnique(Mapping.Key);
		return Result;
	}
}

FKnightActionBindings FKnightActionBindings::Resolve(const UEnhancedInputLocalPlayerSubsystem* Input, const UInputAction* Action)
{
	return ReadBindings(Input, Action, NAME_None);
}

FKnightActionBindings FKnightActionBindings::ForSettingsRow(const UEnhancedInputLocalPlayerSubsystem* Input, const UInputAction* Action, FName Row)
{
	return ReadBindings(Input, Action, Row);
}
