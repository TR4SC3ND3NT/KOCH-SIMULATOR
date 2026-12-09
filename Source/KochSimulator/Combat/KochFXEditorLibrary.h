// Editor-only helpers for Scripts/Unreal/Combat/setup_kills.py: typed writes of Niagara module inputs (rapid-iteration
// parameters) of any width, including the Vector2D sprite sizes that VibeUE's string setter cannot parse. Not used at runtime.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "KochFXEditorLibrary.generated.h"

class UMaterialInterface;
class UNiagaraSystem;

UCLASS()
class KOCHSIMULATOR_API UKochFXEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

#if WITH_EDITOR
	/**
	 * Sets every rapid-iteration parameter named ParameterName (e.g. "Constants.Emitter.InitializeParticle.Sprite Size Min")
	 * in the emitter's four scripts. Values: one per component (float, int, bool, enum: 1; Vector2D: 2; vector: 3; colour: 4).
	 * @return number of scripts written; 0 when the name or the component count does not match
	 */
	UFUNCTION(BlueprintCallable, Category="Koch|Editor")
	static int32 SetEmitterParameter(UNiagaraSystem* System, FName EmitterName, FName ParameterName, const TArray<float>& Values);

	/** Puts SpriteMaterial on every sprite renderer and switches every ribbon renderer off. Returns the renderers changed. */
	UFUNCTION(BlueprintCallable, Category="Koch|Editor")
	static int32 SetupSpriteRenderers(UNiagaraSystem* System, UMaterialInterface* SpriteMaterial);

	/** Sprites stretch along their velocity (sparks, streaking debris) or face the camera freely. Returns the sprite renderers changed. */
	UFUNCTION(BlueprintCallable, Category="Koch|Editor")
	static int32 SetSpriteVelocityAligned(UNiagaraSystem* System, bool bVelocityAligned);

	/** "Stage Name (Type) = values" for every rapid-iteration parameter of the emitter, for the setup log. */
	UFUNCTION(BlueprintCallable, Category="Koch|Editor")
	static TArray<FString> ListEmitterParameters(UNiagaraSystem* System, FName EmitterName);
#endif
};
