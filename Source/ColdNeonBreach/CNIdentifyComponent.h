// Cold Neon: Breach - interrogator-bot on the Data-Hub terminal (vertical slice build order, S8).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CNInterrogatorComponent.h"
#include "CNIdentifyComponent.generated.h"

class APawn;
class UBiometricsComponent;
class UCNWhisperOpsComponent;
class USoundBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCNIdentifyStarted);
/** PromptNumber starts at 1. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNIdentifyPrompt, int32, PromptNumber);
/** Not fired when the run ends in the middle of the scan (blackout). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNIdentifyFinished, bool, bPassed);

/**
 * Goes on a terminal. When Kaelen finishes hacking it, the terminal locks and a bot asks who he is, one prompt after
 * the other (DT_Interrogation rows, keys 1-3, same HUD panel as an Enforcer's question).
 *
 * He cannot disconnect. The scan raises his pulse and Whisper's Trace all the time, so he has to breathe between the
 * answers. Wrong answer, no answer or a pulse over MaxBPM = silent alarm: the Enforcers come to the terminal and the
 * next checkpoint starts with FailTrace. The run goes on.
 *
 * Without Questions it does nothing, so it can sit on BP_Terminal and be set up on one terminal of the level.
 */
UCLASS(ClassGroup = (ColdNeon), meta = (BlueprintSpawnableComponent, DisplayName = "CN Identify"))
class COLDNEONBREACH_API UCNIdentifyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCNIdentifyComponent();

	/** Rows of DT_Interrogation, asked in this order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify", meta = (RowType = "/Script/ColdNeonBreach.CNInterrogationRow"))
	TArray<FDataTableRowHandle> Questions;

	/** Length of each prompt. An early answer does not shorten it: the pulse has to stay down until the end. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify", meta = (ClampMin = "2", Units = "s"))
	float PromptSeconds = 10.0f;

	/** Time between the hack and the first prompt. The pulse does not count yet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify", meta = (ClampMin = "0", Units = "s"))
	float ConnectSeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Pulse", meta = (ClampMin = "60"))
	float MaxBPM = 100.0f;

	/** The pulse may stay at MaxBPM or above for this long in a row. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Pulse", meta = (ClampMin = "0", Units = "s"))
	float OverLimitSeconds = 2.0f;

	/** The pulse drops by 4 BPM/s on its own, so less than that means no pressure at all. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Pulse", meta = (ClampMin = "0"))
	float StressBPMPerSecond = 6.0f;

	/** Whisper's Trace during the scan. It does not decay meanwhile. A right code on the phone holds it for a while. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Trace", meta = (ClampMin = "0"))
	float TracePerSecond = 2.0f;

	/** Trace at the next checkpoint after a failed scan. Prints on the terminal are not added on top. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Fail", meta = (ClampMin = "0", ClampMax = "99"))
	float FailTrace = 30.0f;

	/** After a failed scan the Enforcers within this distance, on the same level, walk to the terminal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identify|Fail", meta = (ClampMin = "0", Units = "cm"))
	float AlarmRadius = 8000.0f;

	/** For sound and screen effects. */
	UPROPERTY(BlueprintAssignable, Category = "Identify")
	FOnCNIdentifyStarted OnIdentifyStarted;

	/** The bot asks: its voice goes here. */
	UPROPERTY(BlueprintAssignable, Category = "Identify")
	FOnCNIdentifyPrompt OnIdentifyPrompt;

	UPROPERTY(BlueprintAssignable, Category = "Identify")
	FOnCNIdentifyFinished OnIdentifyFinished;

	/** False = this terminal is an ordinary one. */
	bool HasQuestions() const { return Questions.Num() > 0; }

	/** Locks the player at the terminal. False without questions or without a player that can answer. */
	bool StartIdentify(APawn* InPlayer);

	/** Key 1, 2 or 3. Comes through UCNInterrogationSubsystem::SubmitAnswer. */
	void SubmitAnswer(int32 AnswerNumber);

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void AskPrompt(int32 Index);
	/** 0-99: the scan never gets to 100. */
	int32 GetScanPercent() const;
	void BroadcastPrompt() const;

	void Pass();
	void Fail(const FText& HUDReason, const TCHAR* LogReason);
	void CallEnforcers(APawn* InPlayer) const;

	UCNWhisperOpsComponent* GetWhisperOps() const;

	/** Gives the controls back and hides the panel. ScanResult goes to the phone: passed, failed or cut. */
	void EndIdentify(const TCHAR* ScanResult);

	bool bActive = false;
	TWeakObjectPtr<APawn> Player;
	TWeakObjectPtr<UBiometricsComponent> PlayerBio;

	UPROPERTY(Transient)
	TArray<FCNInterrogationRow> Rows;
	int32 PromptIndex = 0;

	TArray<FText> ShownAnswers;
	int32 ShownCorrect = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> ShownVoices;

	/** The right answer is in, the prompt only runs out. */
	bool bAccepted = false;
	float ConnectLeft = 0.0f;
	float PromptLeft = 0.0f;
	/** Keys are ignored for a moment after each prompt appears. */
	float InputLockLeft = 0.0f;
	float OverLimitTime = 0.0f;
};
