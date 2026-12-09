// Pain and death voices: a voice set per character (DA_KochVoice_*), played from the head by UKochVoiceSubsystem, which caps
// how many voices sound at once and lets a scream cut a grunt. Used by AShooterNPC (hits, deaths) and UKochDyingComponent.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "KochVoice.generated.h"

class UAudioComponent;
class USoundBase;

/** What the character is voicing. Order is priority: a later entry may interrupt an earlier one. */
UENUM(BlueprintType)
enum class EKochVoiceCue : uint8
{
	Pain,         // short grunt on a light hit
	Cough,        // pepper spray, blood in the throat
	DyingBreath,  // weak, wet breathing while bleeding out
	CallForHelp,  // calling a comrade (dying)
	Surrender,    // "don't shoot" (kneeling, hands up)
	Choke,        // shot in the throat, gurgling
	PainHeavy,    // scream: leg shot, knife, gun knocked away, going down
	Death         // the last cry of an instant death
};

USTRUCT(BlueprintType)
struct FKochVoiceLines
{
	GENERATED_BODY()

	/** One is picked at random, never the same one twice in a row when there are several. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Voice")
	TArray<TObjectPtr<USoundBase>> Sounds;
};

/** One character's voice. Several characters may share a set; each gets its own pitch inside PitchRange. */
UCLASS(BlueprintType)
class KOCHSIMULATOR_API UKochVoiceSet : public UDataAsset
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Voice")
	TMap<EKochVoiceCue, FKochVoiceLines> Lines;

	/** Per-character pitch, random in [X, Y], so a squad sharing a set does not sound like one man. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Voice")
	FVector2D PitchRange = FVector2D(0.93, 1.07);

	/** Volume of the whole set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Voice", meta=(ClampMin=0))
	float Volume = 1.0f;
};

UCLASS()
class KOCHSIMULATOR_API UKochVoiceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	/**
	 * Voices Cue from Set at Speaker's head (pitch: the speaker's own). His current line is cut when Cue outranks it, else Cue is
	 * dropped; when MaxVoices already sound, the lowest-ranked other voice below Cue is cut, else Cue is dropped.
	 * @return seconds the line lasts (0: not played)
	 */
	float Speak(AActor* Speaker, const UKochVoiceSet* Set, EKochVoiceCue Cue, float Pitch = 1.0f);

	/** Cuts Speaker's line (a headshot ends a scream mid-breath). */
	void Silence(const AActor* Speaker);

	/** Voices currently sounding (for koch.CombatStats). */
	int32 GetNumActive();

	/** Voices at once in the whole world; more is mush, not drama. */
	static constexpr int32 MaxVoices = 4;

protected:

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:

	struct FVoice
	{
		TWeakObjectPtr<const AActor> Speaker;
		TWeakObjectPtr<UAudioComponent> Audio;
		EKochVoiceCue Cue = EKochVoiceCue::Pain;
		double EndTime = 0.0;
		TWeakObjectPtr<USoundBase> Sound;
	};

	void Prune();

	TArray<FVoice> Active;

	/** Last line per speaker, so the same grunt does not repeat back to back. */
	TMap<TWeakObjectPtr<const AActor>, TWeakObjectPtr<USoundBase>> LastLine;
};
