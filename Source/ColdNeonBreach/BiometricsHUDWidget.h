// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CNMessageSubsystem.h"
#include "CNDialogueSubsystem.h"
#include "CNCheckpointSubsystem.h"
#include "CNSuspicionComponent.h"
#include "BiometricsHUDWidget.generated.h"

class UBiometricsComponent;
class UTacticalComponent;
class UCNCompanionSubsystem;
class UCNInterrogationSubsystem;

/**
 * Thin C++ bridge for the player HUD (WBP_BiometricsHUD).
 *
 * C++ owns only the fragile part: finding the player's UBiometricsComponent / UTacticalComponent and
 * the UCNMessageSubsystem, binding/unbinding their delegates, and retrying until the pawn exists.
 * It has NO widget references (no BindWidget) and does no formatting, colouring or visibility work.
 *
 * Every gameplay change is forwarded to a BlueprintImplementableEvent. The Widget Blueprint decides
 * which widgets exist, how values are formatted and how they animate, so designers can restyle the
 * HUD without touching code.
 */
UCLASS()
class COLDNEONBREACH_API UBiometricsHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * Restores Game Only input, hides the cursor and reloads the current level (fail screen Retry button).
	 * Since S0 the player respawns at the last checkpoint, not at the start of the level.
	 */
	UFUNCTION(BlueprintCallable, Category = "HUD|Actions")
	void RestartCurrentLevel();

	/** True once both player components and the message, companion, dialogue and checkpoint subsystems are bound. */
	UFUNCTION(BlueprintPure, Category = "HUD|References")
	bool IsFullyBound() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// ---------------------------------------------------------------------------------------------
	// References (read-only for the Widget Blueprint, e.g. for extra queries)
	// ---------------------------------------------------------------------------------------------

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UBiometricsComponent> PlayerBiometrics = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UTacticalComponent> PlayerTactical = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNMessageSubsystem> MessageSubsystem = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNCompanionSubsystem> CompanionSubsystem = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNDialogueSubsystem> DialogueSubsystem = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNCheckpointSubsystem> CheckpointSubsystem = nullptr;

	/** Optional (S1): only bound if the player pawn has a CNSuspicionComponent. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNSuspicionComponent> PlayerSuspicion = nullptr;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "HUD|References")
	TObjectPtr<UCNInterrogationSubsystem> InterrogationSubsystem = nullptr;

	/** How often (seconds) to retry binding while the pawn/components are not available yet. */
	UPROPERTY(EditDefaultsOnly, Category = "HUD|Binding", meta = (ClampMin = "0.05"))
	float BindRetryInterval = 0.25f;

	// ---------------------------------------------------------------------------------------------
	// Blueprint events: implement these in WBP_BiometricsHUD (Event Graph -> Add Event)
	// ---------------------------------------------------------------------------------------------

	/** Heart rate changed. Also fired once right after binding with the current value. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On BPM Updated"))
	void BP_OnBPMUpdated(float BPM, bool bExhausted, bool bCalibrating, bool bHoldingBreath);

	/** Ammo changed. Also fired once right after binding. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Ammo Updated"))
	void BP_OnAmmoUpdated(int32 CurrentAmmo, int32 MaxAmmo);

	/** EMP chip count changed. Also fired once right after binding. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On EMP Updated"))
	void BP_OnEMPUpdated(int32 EMPChips);

	/** Focused interactable changed. Fired once with bCanInteract = false right after binding. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Interaction Prompt Changed"))
	void BP_OnInteractionPromptChanged(bool bCanInteract, const FText& PromptText);

	/** Hacking minigame started / advanced / ended. Fired once with bIsActive = false right after binding. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Hack Minigame Updated"))
	void BP_OnHackMinigameUpdated(bool bIsActive, const FText& ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex);

	/**
	 * C7 extraction: every frame while the player holds it, once with bIsActive = false when it stops, and once
	 * right after binding. Progress is 0-1.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Extraction Updated"))
	void BP_OnExtractionUpdated(bool bIsActive, float Progress);

	/**
	 * Legacy: player passed out (BPM too high). Since S0 a blackout also fires On Fail State (Cause = Blackout).
	 * Move the blackout panel to On Fail State and leave this event empty, or the panel shows twice.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Player Passed Out"))
	void BP_OnPlayerPassedOut();

	/** Player-facing gameplay message from UCNMessageSubsystem (doors, hacks, ammo, AI alerts). */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On HUD Message"))
	void BP_OnHUDMessage(const FText& Message, ECNMessageSeverity Severity, float Duration);

	/**
	 * Phone companion server status (UCNCompanionSubsystem). Fired once right after binding, then
	 * whenever the phone links or drops. Show Url + PairCode so the player can connect the phone.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Companion Status Changed"))
	void BP_OnCompanionStatusChanged(bool bListening, const FText& Url, const FText& PairCode, bool bPhoneConnected);

	/**
	 * A dialogue line started (UCNDialogueSubsystem). Show "SpeakerName: Text" in Txt_Subtitle.
	 * A new line simply replaces the old one; On Dialogue Line Finished hides it.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Dialogue Line"))
	void BP_OnDialogueLine(ECNSpeaker Speaker, const FText& SpeakerName, const FText& Text, float Duration);

	/** The dialogue line ended or was cut (blackout): hide the subtitle. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Dialogue Line Finished"))
	void BP_OnDialogueLineFinished();

	/**
	 * The run ended: Arrest (Enforcer grab), Terminated (Goliath) or Blackout (BPM overload). Show the fail
	 * panel with Title/Subtitle, switch to UI input, and call Restart Current Level from its Retry button.
	 * FailCount = how many times this cause happened since the current checkpoint (1 = first time), for hints.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Fail State"))
	void BP_OnFailState(ECNFailState Cause, const FText& Title, const FText& Subtitle, int32 FailCount);

	/**
	 * Suspicion meter changed (S1). Suspicion is 0-100. Level: Calm, Suspicious (an Enforcer stares),
	 * Alert (they engage). Also fired once right after binding.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Suspicion Changed"))
	void BP_OnSuspicionChanged(float Suspicion, ECNSuspicionLevel Level);

	/** Entered (true) or left (false) a Watched area (S1). Show WATCHED / ALONE. Also fired once after binding. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Watched Changed"))
	void BP_OnWatchedChanged(bool bWatched);

	/**
	 * An Enforcer asks a question (S3): every frame while it waits, once with bIsActive = false at the end, and once
	 * after binding. Answers: with bIsActive always three texts for the keys 1-3, an empty one means no such answer.
	 * TimeFraction runs from 1 to 0. BPM at MaxBPM or above fails even the right answer.
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events", meta = (DisplayName = "On Interrogation Updated"))
	void BP_OnInterrogationUpdated(bool bIsActive, const FText& Question, const TArray<FText>& Answers, float TimeFraction, float MaxBPM, bool bShowCodexHint);

private:
	FTimerHandle BindRetryTimer;

	void TryBind();
	void TryBindToPlayerComponents();
	void TryBindToMessageSubsystem();
	void TryBindToCompanionSubsystem();
	void TryBindToDialogueSubsystem();
	void TryBindToCheckpointSubsystem();
	void TryBindToInterrogationSubsystem();
	void UnbindAll();

	// Delegate handlers (UFUNCTION so AddDynamic can bind them). They only forward to the BP events.
	UFUNCTION()
	void HandleBPMChanged(float NewBPM, bool bExhausted);

	UFUNCTION()
	void HandlePlayerPassedOut();

	UFUNCTION()
	void HandleInteractionPromptChanged(bool bCanInteract, FText PromptText);

	UFUNCTION()
	void HandleAmmoChanged(int32 CurrentAmmo, int32 MaxAmmo);

	UFUNCTION()
	void HandleEMPCountChanged(int32 NewEMPCount);

	UFUNCTION()
	void HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex);

	UFUNCTION()
	void HandleExtractionUpdated(bool bIsActive, float Progress);

	UFUNCTION()
	void HandleHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration);

	UFUNCTION()
	void HandleCompanionStatusChanged(bool bListening, FText Url, FText PairCode, bool bPhoneConnected);

	UFUNCTION()
	void HandleDialogueLineStarted(ECNSpeaker Speaker, FText SpeakerName, FText Text, float Duration);

	UFUNCTION()
	void HandleDialogueLineFinished();

	UFUNCTION()
	void HandleFailState(ECNFailState Cause, FText Title, FText Subtitle, int32 FailCount);

	UFUNCTION()
	void HandleSuspicionChanged(float Suspicion, ECNSuspicionLevel Level);

	UFUNCTION()
	void HandleWatchedChanged(bool bWatched);

	UFUNCTION()
	void HandleInterrogationUpdated(bool bIsActive, FText Question, const TArray<FText>& Answers, float TimeFraction, float MaxBPM, bool bShowCodexHint);
};
