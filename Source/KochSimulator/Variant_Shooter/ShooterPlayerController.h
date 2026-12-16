// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ShooterPlayerController.generated.h"

class UInputMappingContext;
class AShooterCharacter;
class UShooterBulletCounterUI;
class UKochKillFeedWidget;
class UKochReviewMarksComponent;
class UKochHUDWidget;
class UKochPauseMenuWidget;
class UKochCardWidget;
struct FKochKillInfo;
enum class EKochStoryCard : uint8;

/**
 *  Simple PlayerController for a first person shooter game
 *  Manages input mappings (look keys get the player's sensitivity/invert, see UKochLookInputModifier)
 *  Owns the KOCH HUD, the pause menu (Esc / P), story cards (intro, prologue end) and the death screen
 *  Respawns the player pawn when it's destroyed
 */
UCLASS(abstract, config="Game")
class KOCHSIMULATOR_API AShooterPlayerController : public APlayerController
{
	GENERATED_BODY()
	
protected:

	/** Input mapping contexts for this player */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> MobileExcludedMappingContexts;

	/** Mobile controls widget to spawn */
	UPROPERTY(EditAnywhere, Category="Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	/** Pointer to the mobile controls widget */
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	/** If true, the player will use UMG touch controls even if not playing on mobile platforms */
	UPROPERTY(EditAnywhere, Config, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

	/** Character class to respawn when the possessed pawn is destroyed */
	UPROPERTY(EditAnywhere, Category="Shooter|Respawn")
	TSubclassOf<AShooterCharacter> CharacterClass;

	/** Type of bullet counter UI widget to spawn */
	UPROPERTY(EditAnywhere, Category="Shooter|UI")
	TSubclassOf<UShooterBulletCounterUI> BulletCounterUIClass;

	/** Tag to grant the possessed pawn to flag it as the player */
	UPROPERTY(EditAnywhere, Category="Shooter|Player")
	FName PlayerPawnTag = FName("Player");

	/** Player name for the kill feed; empty = OS login name. Config so the settings menu can save it. */
	UPROPERTY(EditAnywhere, Config, Category="Shooter|Player")
	FString PlayerDisplayName;

	/** CS-style kill feed (top right); defaults to the plain C++ widget when unset */
	UPROPERTY(EditAnywhere, Category="Shooter|UI")
	TSubclassOf<UKochKillFeedWidget> KillFeedClass;

	UPROPERTY()
	TObjectPtr<UKochKillFeedWidget> KillFeed;

	/** Pointer to the bullet counter UI widget */
	UPROPERTY()
	TObjectPtr<UShooterBulletCounterUI> BulletCounterUI;

	/** Also spawn the template's bullet counter widget; off: the KOCH HUD shows health and ammo */
	UPROPERTY(EditAnywhere, Category="Shooter|UI")
	bool bUseLegacyBulletCounter = false;

	/** Objective, security meter, subtitles, health, ammo, death screen */
	UPROPERTY()
	TObjectPtr<UKochHUDWidget> HUDWidget;

	UPROPERTY()
	TObjectPtr<UKochPauseMenuWidget> PauseMenu;

	/** Marker over the next route checkpoint */
	UPROPERTY()
	TObjectPtr<class UKochWaypointWidget> WaypointWidget;

	UPROPERTY()
	TObjectPtr<UKochCardWidget> Card;

	/** Mapping contexts as added (look keys carry the settings modifier); transient copies of the assets */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputMappingContext>> TunedMappingContexts;

	/** Opening scene (LS_Opening) while it plays */
	UPROPERTY()
	TObjectPtr<class ULevelSequencePlayer> OpeningPlayer;

	UPROPERTY()
	TObjectPtr<class ALevelSequenceActor> OpeningActor;

	UPROPERTY()
	TObjectPtr<class UKochOpeningWidget> OpeningWidget;

	/** Which card is showing (valid while Card is set) */
	EKochStoryCard ShownCard{};

	/** Player.Died already handled for the current pawn */
	bool bDeathHandled = false;

	/** Cause of the player's last death from the kill feed, for the death screen */
	FText LastDeathCause;

	/** Review marks (playtest aid): LMB with no weapon drawn drops a mark, RMB removes the last one */
	UPROPERTY(VisibleAnywhere, Category="Review")
	TObjectPtr<UKochReviewMarksComponent> ReviewMarks;

	/** Team ID for this player */
	uint8 TeamByte = 0;

	/** Tags that identify each team for PlayerStart selection upon respawning */
	UPROPERTY(EditAnywhere, Category="Shooter|Team")
	TArray<FName> TeamTags;

public:

	AShooterPlayerController();

protected:

	/** Gameplay Initialization */
	virtual void BeginPlay() override;

	/** Initialize input bindings */
	virtual void SetupInputComponent() override;

	/** Pawn initialization */
	virtual void OnPossess(APawn* InPawn) override;

	/** Called if the possessed pawn is destroyed */
	UFUNCTION()
	void OnPawnDestroyed(AActor* DestroyedActor);

	/** Called when the bullet count on the possessed pawn is updated */
	UFUNCTION()
	void OnBulletCountUpdated(int32 MagazineSize, int32 Bullets);

	/** Called when the possessed pawn is damaged */
	UFUNCTION()
	void OnPawnDamaged(float LifePercent);

public:
	/** One of the pawn's rounds landed (AShooterCharacter::NotifyDamageDealt): the HUD's hit marker, red for a kill. */
	void ShowHitMarker(bool bKill);

protected:

	/** Returns true if the player should use UMG touch controls */
	bool ShouldUseTouchControls() const;

	/** LMB: a review mark, unless the pawn has a weapon drawn (then LMB fires) */
	void OnReviewClick();

	/** E: uses what the interaction prompt shows */
	void OnInteractKey();

	/** Right mouse: removes the last review mark unless a weapon is drawn (then it aims) */
	void OnReviewRightClick();

	/** Gameplay cleanup */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Esc / P: opens or closes the pause menu */
	void TogglePause();
	void OpenPauseMenu();
	void ClosePauseMenu();

	/** Leaves the session for the main menu map */
	void ReturnToMainMenu();

	/** Shows a full-screen story card, pausing the game until it closes */
	void ShowStoryCard(EKochStoryCard StoryCard);
	void OnStoryCardFinished();

	/** Plays the opening scene; false if the sequence asset is missing (the intro card shows instead) */
	bool PlayOpening();

	/** Opening scene ended or was skipped: back to play, first objective */
	UFUNCTION()
	void OnOpeningFinished();

	/** Back to mouse-look play: game-only input, no cursor */
	void RestoreGameInput();

	/** An in-game cutscene (UKochCinematicSubsystem) started or ended: the HUD hides meanwhile */
	void OnCinematicStateChanged(bool bPlaying, FName TriggerEvent);

	FDelegateHandle CinematicHandle;

	UFUNCTION()
	void OnStoryEvent(FName EventName);

	UFUNCTION()
	void OnKillReported(const FKochKillInfo& Kill);

	/** Shows the death screen once per death (and reports Player.Died if nobody did) */
	void HandlePlayerDeath(bool bNotifyStory);

public:

	/** Assigns a team ID to this player */
	void SetTeam(uint8 Team);
};
