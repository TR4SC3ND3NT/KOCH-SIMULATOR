// See KochFXEditorLibrary.h. Writes the same store the Niagara stack UI writes (UNiagaraScript::RapidIterationParameters).

#include "Combat/KochFXEditorLibrary.h"

#if WITH_EDITOR

#include "Materials/MaterialInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"

namespace
{
	/** The emitter's spawn/update scripts, with a stage label each. */
	TArray<TPair<const TCHAR*, UNiagaraScript*>> FXEditorScripts(UNiagaraSystem* System, FName EmitterName)
	{
		TArray<TPair<const TCHAR*, UNiagaraScript*>> Scripts;
		if (!System)
		{
			return Scripts;
		}
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			FVersionedNiagaraEmitterData* Data = Handle.GetName() == EmitterName ? Handle.GetEmitterData() : nullptr;
			if (Data)
			{
				Scripts.Emplace(TEXT("EmitterSpawn"), Data->EmitterSpawnScriptProps.Script);
				Scripts.Emplace(TEXT("EmitterUpdate"), Data->EmitterUpdateScriptProps.Script);
				Scripts.Emplace(TEXT("ParticleSpawn"), Data->SpawnScriptProps.Script);
				Scripts.Emplace(TEXT("ParticleUpdate"), Data->UpdateScriptProps.Script);
			}
		}
		return Scripts;
	}
}

int32 UKochFXEditorLibrary::SetEmitterParameter(UNiagaraSystem* System, FName EmitterName, FName ParameterName, const TArray<float>& Values)
{
	int32 Written = 0;
	for (const TPair<const TCHAR*, UNiagaraScript*>& Entry : FXEditorScripts(System, EmitterName))
	{
		UNiagaraScript* Script = Entry.Value;
		if (!Script)
		{
			continue;
		}

		FNiagaraParameterStore& Store = Script->RapidIterationParameters;
		TArray<FNiagaraVariable> Parameters;
		Store.GetParameters(Parameters);
		for (const FNiagaraVariable& Parameter : Parameters)
		{
			if (Parameter.GetName() != ParameterName)
			{
				continue;
			}
			const int32 Offset = Store.IndexOf(Parameter);
			const FNiagaraTypeDefinition& Type = Parameter.GetType();
			if (Offset == INDEX_NONE || Values.Num() == 0)
			{
				continue;
			}

			if (Type == FNiagaraTypeDefinition::GetBoolDef())
			{
				const FNiagaraBool Value(Values[0] != 0.0f);
				Store.SetParameterData(reinterpret_cast<const uint8*>(&Value), Offset, sizeof(FNiagaraBool));
			}
			else if (Type == FNiagaraTypeDefinition::GetIntDef() || Type.IsEnum())
			{
				const int32 Value = FMath::RoundToInt32(Values[0]);
				Store.SetParameterData(reinterpret_cast<const uint8*>(&Value), Offset, sizeof(int32));
			}
			else if (Type.GetSize() == Values.Num() * static_cast<int32>(sizeof(float)))
			{
				// float, Vector2D, vector, vector4 and linear colour are plain float arrays
				Store.SetParameterData(reinterpret_cast<const uint8*>(Values.GetData()), Offset, Type.GetSize());
			}
			else
			{
				continue;
			}
			++Written;
		}
	}

	if (Written > 0)
	{
		System->Modify();
		System->MarkPackageDirty();
	}
	return Written;
}

int32 UKochFXEditorLibrary::SetupSpriteRenderers(UNiagaraSystem* System, UMaterialInterface* SpriteMaterial)
{
	int32 Changed = 0;
	if (!System)
	{
		return Changed;
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data)
		{
			continue;
		}
		for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Sprite->Modify();
				Sprite->Material = SpriteMaterial;
				Sprite->PostEditChange();
				++Changed;
			}
			else if (Renderer && Renderer->IsA<UNiagaraRibbonRendererProperties>() && Renderer->GetIsEnabled())
			{
				// the template's ribbon trails: unwanted on a mist
				Renderer->Modify();
				Renderer->SetIsEnabled(false);
				++Changed;
			}
		}
	}
	if (Changed > 0)
	{
		System->Modify();
		System->MarkPackageDirty();
	}
	return Changed;
}

int32 UKochFXEditorLibrary::SetSpriteVelocityAligned(UNiagaraSystem* System, bool bVelocityAligned)
{
	int32 Changed = 0;
	if (!System)
	{
		return Changed;
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data)
		{
			continue;
		}
		for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
			{
				Sprite->Modify();
				Sprite->Alignment = bVelocityAligned ? ENiagaraSpriteAlignment::VelocityAligned : ENiagaraSpriteAlignment::Automatic;
				Sprite->PostEditChange();
				++Changed;
			}
		}
	}
	if (Changed > 0)
	{
		System->Modify();
		System->MarkPackageDirty();
	}
	return Changed;
}

TArray<FString> UKochFXEditorLibrary::ListEmitterParameters(UNiagaraSystem* System, FName EmitterName)
{
	TArray<FString> Lines;
	for (const TPair<const TCHAR*, UNiagaraScript*>& Entry : FXEditorScripts(System, EmitterName))
	{
		if (!Entry.Value)
		{
			continue;
		}
		const FNiagaraParameterStore& Store = Entry.Value->RapidIterationParameters;
		TArray<FNiagaraVariable> Parameters;
		Store.GetParameters(Parameters);
		for (const FNiagaraVariable& Parameter : Parameters)
		{
			const FNiagaraTypeDefinition& Type = Parameter.GetType();
			const uint8* Data = Store.GetParameterData(Parameter);
			FString Value;
			if (Data && !(Type == FNiagaraTypeDefinition::GetBoolDef()) && !(Type == FNiagaraTypeDefinition::GetIntDef()) && !Type.IsEnum()
				&& Type.GetSize() % sizeof(float) == 0 && Type.GetSize() <= 16)
			{
				const float* Floats = reinterpret_cast<const float*>(Data);
				for (int32 Index = 0; Index < Type.GetSize() / static_cast<int32>(sizeof(float)); ++Index)
				{
					Value += FString::Printf(TEXT("%s%g"), Index > 0 ? TEXT(", ") : TEXT(""), Floats[Index]);
				}
			}
			else if (Data && Type.GetSize() == sizeof(int32))
			{
				Value = FString::Printf(TEXT("%d"), *reinterpret_cast<const int32*>(Data));
			}
			Lines.Add(FString::Printf(TEXT("%s %s (%s) = %s"), Entry.Key, *Parameter.GetName().ToString(), *Type.GetName(), *Value));
		}
	}
	return Lines;
}

#endif
