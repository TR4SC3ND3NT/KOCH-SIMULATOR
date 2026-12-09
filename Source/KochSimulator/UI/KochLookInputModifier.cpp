// See KochLookInputModifier.h.

#include "UI/KochLookInputModifier.h"
#include "UI/KochGameUserSettings.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"

bool UKochLookInputModifier::IsLookKey(const FKey& Key)
{
	return Key == EKeys::Mouse2D || Key == EKeys::MouseX || Key == EKeys::MouseY
		|| Key == EKeys::Gamepad_Right2D || Key == EKeys::Gamepad_RightX || Key == EKeys::Gamepad_RightY;
}

UInputMappingContext* UKochLookInputModifier::MakeTunedCopy(const UInputMappingContext* Source, UObject* Owner)
{
	if (!Source)
	{
		return nullptr;
	}
	bool bHasLook = false;
	for (const FEnhancedActionKeyMapping& Mapping : Source->GetMappings())
	{
		bHasLook |= IsLookKey(Mapping.Key);
	}
	if (!bHasLook)
	{
		return const_cast<UInputMappingContext*>(Source);
	}

	// DuplicateObject deep-copies the instanced triggers/modifiers, so the asset itself stays untouched
	UInputMappingContext* Copy = DuplicateObject<UInputMappingContext>(Source, Owner);
	for (int32 Index = 0; Index < Copy->GetMappings().Num(); ++Index)
	{
		FEnhancedActionKeyMapping& Mapping = Copy->GetMapping(Index);
		if (IsLookKey(Mapping.Key))
		{
			Mapping.Modifiers.Add(NewObject<UKochLookInputModifier>(Copy));
		}
	}
	return Copy;
}

FInputActionValue UKochLookInputModifier::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime)
{
	if (CurrentValue.GetValueType() == EInputActionValueType::Boolean)
	{
		return CurrentValue;
	}
	// runs last on the mapping (after any swizzle), so Y is pitch here
	const UKochGameUserSettings* Settings = UKochGameUserSettings::Get();
	const float Scale = Settings->GetLookSensitivity();
	return CurrentValue.Get<FVector>() * FVector(Scale, Settings->GetInvertLookY() ? -Scale : Scale, Scale);
}
