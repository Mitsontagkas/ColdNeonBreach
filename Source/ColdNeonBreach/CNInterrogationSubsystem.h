// Cold Neon: Breach - Enforcer interrogation (vertical slice build order, S3).

#pragma once

#include "CoreMinimal.h"
#include "CNInterrogatorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "CNInterrogationSubsystem.generated.h"

class ACameraActor;
class APawn;
class APlayerController;
class ACNClearanceScanner;
class AStateAIController;
class UAudioComponent;
class UBiometricsComponent;
class UCNIdentifyComponent;
class UCNSuspicionComponent;
class USoundBase;

/** Every frame while a question is open, once with bIsActive = false after an answer with a voice and at the end. Answers always holds three texts. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_SixParams(FOnCNInterrogationUpdated, bool, bIsActive, FText, Question, const TArray<FText>&, Answers,
	float, TimeFraction, float, MaxBPM, bool, bShowCodexHint);
/** false = arrest. Not fired when the conversation is cut short (the Enforcer was stunned). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNInterrogationFinished, bool, bPassed);

/**
 * Runs the conversation between an Enforcer (UCNInterrogatorComponent) and the player, one at a time.
 *
 * The player cannot move, shoot or look around, but can still calm the pulse. Keys 1-3 answer, through
 * UTacticalComponent::SubmitHackInput. Right answer with a BPM under the limit = next question or a pass (meter to 0).
 * Wrong answer, high BPM or no answer = Arrest. The suspicion meter is frozen while it lasts.
 * An answer with a voice in DT_Interrogation is spoken first, and the Enforcer reacts when it ends. The pulse counts at
 * the moment of the key press.
 *
 * Optional custom events on the Enforcer's Blueprint, without inputs: OnInterrogationQuestion, OnInterrogationPassed,
 * and OnArrest as in a grab.
 */
UCLASS()
class COLDNEONBREACH_API UCNInterrogationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCNInterrogationSubsystem* Get(const UObject* WorldContextObject);

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Interrogation")
	FOnCNInterrogationUpdated OnInterrogationUpdated;

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Interrogation")
	FOnCNInterrogationFinished OnInterrogationFinished;

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Interrogation")
	bool IsActive() const { return bActive; }

	/** Nobody is being questioned, the pause after the last pass is over, and the suspect can be stopped. */
	bool CanStart(const APawn* InSuspect) const;

	/** An alarm called the Enforcer: he asks even if the last interrogation was a moment ago. */
	void EndCooldown() { NextAllowedTime = 0.0; }

	bool StartInterrogation(UCNInterrogatorComponent* InInterrogator, AStateAIController* InController, APawn* InSuspect);

	/** Key 1, 2 or 3. Other numbers are ignored. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Interrogation")
	void SubmitAnswer(int32 AnswerNumber);

	/** S8: a terminal asks instead of an Enforcer. It gets the keys and uses OnInterrogationUpdated for the HUD. Null = done. */
	void SetActiveIdentify(UCNIdentifyComponent* InIdentify);

	/** A2: the same for a face scanner of the checkpoint gates. */
	void SetActiveScanner(ACNClearanceScanner* InScanner);

	// --- UTickableWorldSubsystem ---
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void AskQuestion(int32 Index);
	void BroadcastQuestion() const;

	/** Plays the voice and hides the question. The result follows from Tick. */
	void SpeakAnswer(int32 AnswerNumber, float BPM, USoundBase* Voice);
	void ResolveAnswer(int32 AnswerNumber, float BPM);

	void Pass();
	void Arrest(const FText& HUDReason, const TCHAR* LogReason);

	/** Gives the controls and the meter back. bRestoreCamera false = the close-up stays behind the fail screen. */
	void EndInterrogation(bool bRestoreCamera);

	void StartCloseUp();
	void StopCloseUp();

	bool bActive = false;
	TWeakObjectPtr<UCNIdentifyComponent> ActiveIdentify;
	TWeakObjectPtr<ACNClearanceScanner> ActiveScanner;

	TWeakObjectPtr<UCNInterrogatorComponent> Interrogator;
	TWeakObjectPtr<AStateAIController> InterrogatorAI;
	TWeakObjectPtr<APawn> Suspect;
	TWeakObjectPtr<APlayerController> SuspectPC;
	TWeakObjectPtr<UBiometricsComponent> SuspectBio;
	TWeakObjectPtr<UCNSuspicionComponent> SuspectSuspicion;
	TWeakObjectPtr<ACameraActor> CloseUpCamera;

	UPROPERTY(Transient)
	TArray<FCNInterrogationRow> Rows;
	int32 QuestionIndex = 0;

	/** What the player sees, already shuffled. Always three texts, empty ones have no answer. */
	TArray<FText> ShownAnswers;
	int32 ShownCorrect = 1;

	/** Same order as ShownAnswers. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> ShownVoices;

	/** The answer being spoken, 0 = none. */
	int32 SpokenAnswer = 0;
	float SpokenBPM = 0.0f;
	float SpeakTimeLeft = 0.0f;
	TWeakObjectPtr<UAudioComponent> AnswerVoice;

	float TimeLeft = 0.0f;
	/** Keys are ignored for a moment after each question appears. */
	float InputLockLeft = 0.0f;

	double NextAllowedTime = 0.0;
	/** After a pass the meter stays frozen a little longer, because the player still looks the Enforcer in the face. */
	float ThawLeft = 0.0f;
	bool bPassedOnce = false;
};
