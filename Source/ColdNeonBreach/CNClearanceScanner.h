// Cold Neon: Breach - face scanner of the Zone A checkpoint gates (A2).

#pragma once

#include "CoreMinimal.h"
#include "CNEnforcerCall.h"
#include "CNInterrogatorComponent.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "CNClearanceScanner.generated.h"

class APawn;
class UBiometricsComponent;
class UBoxComponent;
class UCNSuspicionComponent;
class UPointLightComponent;
class UPrimitiveComponent;
class USceneComponent;
class USoundBase;
class UStaticMeshComponent;

/**
 * One gate of the checkpoint. The player walks in, the scanner holds them and asks for their clearance (one row of
 * DT_Interrogation, keys 1-3, same HUD panel as an Enforcer's question). Right answer with a pulse under MaxBPM = the
 * bar opens.
 *
 * Wrong answer, no answer or a high pulse is not an arrest: the nearest Enforcer that asks questions
 * (UCNInterrogatorComponent) walks over, and the player has to wait for him. If the player passes that interrogation, the gates open. If nobody comes in
 * AlarmSeconds, the scanner asks again, so the player can never get stuck.
 *
 * Place the actor on the floor at the platform side of the gate, with its arrow (X) in the walking direction. The bar
 * blocks only pawns: Enforcers see and talk through it, and it lets them pass.
 */
UCLASS()
class COLDNEONBREACH_API ACNClearanceScanner : public AActor
{
	GENERATED_BODY()

public:
	ACNClearanceScanner();

	virtual void Tick(float DeltaTime) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scanner|Components")
	TObjectPtr<USceneComponent> Root;

	/** The scan starts when the player steps in here. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scanner|Components")
	TObjectPtr<UBoxComponent> Trigger;

	/** Invisible, as high as the gate, so nobody jumps over the bar. Size it to the gate. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scanner|Components")
	TObjectPtr<UBoxComponent> Blocker;

	/** Only the look. Place it closed, it moves by OpenOffset. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scanner|Components")
	TObjectPtr<UStaticMeshComponent> BarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scanner|Components")
	TObjectPtr<UPointLightComponent> ScannerLight;

	// --- Question ---

	/** Row of DT_Interrogation. Empty = the gate stays open (with a warning in the log). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner", meta = (RowType = "/Script/ColdNeonBreach.CNInterrogationRow"))
	FDataTableRowHandle Question;

	/** At this BPM or above even the right answer is rejected. Read when the key is pressed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner", meta = (ClampMin = "60"))
	float MaxBPM = 90.0f;

	/** Strobe before the question. Time to calm the pulse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner", meta = (ClampMin = "0", Units = "s"))
	float ScanSeconds = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner", meta = (ClampMin = "1", Units = "s"))
	float AnswerSeconds = 8.0f;

	// --- Alarm ---

	/** The suspicion meter goes up to this, so the Enforcer comes to ask. Keep it between 50 and 99. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Alarm", meta = (ClampMin = "50", ClampMax = "99"))
	float AlarmSuspicion = 60.0f;

	/** After this long without an interrogation the scanner is ready to ask again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Alarm", meta = (ClampMin = "5", Units = "s"))
	float AlarmSeconds = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Alarm", meta = (ClampMin = "0", Units = "cm"))
	float ResponderRadius = 8000.0f;

	// --- Bar ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Bar")
	FVector OpenOffset = FVector(0.0f, 0.0f, -150.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Bar", meta = (ClampMin = "10"))
	float OpenSpeed = 250.0f;

	/** The bar opens for an Enforcer this close to it, and closes behind him. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Bar", meta = (ClampMin = "60", Units = "cm"))
	float EnforcerOpenDistance = 90.0f;

	// --- Light ---

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Light")
	FLinearColor ScanColor = FLinearColor(0.45f, 0.1f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Light")
	FLinearColor AlarmColor = FLinearColor(1.0f, 0.05f, 0.03f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Light")
	FLinearColor OpenColor = FLinearColor(0.1f, 1.0f, 0.3f);

	/** Flashes per second during the scan and the alarm. Above 3 is a risk for photosensitive players. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scanner|Light", meta = (ClampMin = "0", ClampMax = "3"))
	float StrobeHz = 2.0f;

	// --- API ---

	/** Key 1, 2 or 3. Comes through UCNInterrogationSubsystem::SubmitAnswer. */
	void SubmitAnswer(int32 AnswerNumber);

	UFUNCTION(BlueprintPure, Category = "Scanner")
	bool IsOpen() const { return State == EState::Open; }

	/** Opens the gate for good (scripted beats, cheats). */
	UFUNCTION(BlueprintCallable, Category = "Scanner")
	void OpenGate();

	// --- Events for the Blueprint child (sound) ---

	/** The player stepped in, the strobe starts. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Scanner")
	void OnScanStarted();

	/** The scanner's voice goes here. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Scanner")
	void OnQuestionAsked();

	UFUNCTION(BlueprintImplementableEvent, Category = "Scanner")
	void OnAlarmRaised();

	/** Right answer here, or the Enforcer let the player go. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Scanner")
	void OnGateOpened();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EState : uint8
	{
		Idle,
		Scanning,
		Asking,
		/** The player's voice is playing, the result follows. */
		Answering,
		/** An Enforcer is on the way, the player waits for him (FCNEnforcerCall). */
		Alarm,
		Open
	};

	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	UFUNCTION()
	void HandleInterrogationFinished(bool bPassed);

	bool IsHoldingPlayer() const { return State == EState::Scanning || State == EState::Asking || State == EState::Answering; }

	/** Another gate is scanning, or waits for its Enforcer. */
	bool IsAnotherGateBusy() const;

	bool TryStartScan();
	void AskQuestion();
	void BroadcastQuestion() const;
	void ResolveAnswer();
	void RaiseAlarm(const FText& HUDReason, const TCHAR* LogReason);

	/** Gives the controls back and hides the panel. */
	void ReleasePlayer();

	void UpdateBar(float DeltaTime);
	bool IsEnforcerAtBar() const;
	bool IsPlayerInBar() const;
	void UpdateLight() const;

	EState State = EState::Idle;
	FCNEnforcerCall EnforcerCall;
	float TimeLeft = 0.0f;
	/** Keys are ignored for a moment after the question appears. */
	float InputLockLeft = 0.0f;

	/** Inside the trigger right now. */
	TWeakObjectPtr<APawn> PlayerInside;

	/** The player that is being scanned, or that raised the alarm. */
	TWeakObjectPtr<APawn> Player;
	TWeakObjectPtr<UBiometricsComponent> PlayerBio;
	TWeakObjectPtr<UCNSuspicionComponent> PlayerSuspicion;

	UPROPERTY(Transient)
	FCNInterrogationRow Row;
	TArray<FText> ShownAnswers;
	int32 ShownCorrect = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> ShownVoices;

	int32 GivenAnswer = 0;
	float GivenBPM = 0.0f;

	bool bBarOpen = false;
	FVector BarClosedLocation = FVector::ZeroVector;
	float LightIntensity = 0.0f;
};
