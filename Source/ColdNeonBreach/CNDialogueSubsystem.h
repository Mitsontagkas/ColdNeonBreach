// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "CNDialogueSubsystem.generated.h"

class UAudioComponent;
class USoundBase;
class UCNCompanionSubsystem;
class UCNWhisperOpsComponent;

/** Who says a dialogue line. Whisper lines go through the radio FX on the PC. */
UENUM(BlueprintType)
enum class ECNSpeaker : uint8
{
	Whisper,
	Kaelen,
	/** Anyone else (Ministry PA, an Enforcer, Theron). Set SpeakerName on the row. */
	Other
};

/**
 * One line of DT_Dialogue (GDD 12, step 4). Row name = line id (used by CN.Dialogue.Play and the phone).
 *
 * A trigger (GameplayTag) asks for a line; every row with that Trigger, or with a parent of it, is a
 * candidate. Candidates must pass the conditions and their cooldown; the highest Priority wins, rows
 * with the exact tag beat parent-tag rows, and ties are random.
 */
USTRUCT(BlueprintType)
struct COLDNEONBREACH_API FCNDialogueRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue")
	ECNSpeaker Speaker = ECNSpeaker::Whisper;

	/** Name shown above the subtitle. Empty = WHISPER / KAELEN from Speaker. Needed for Speaker Other. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue")
	FText SpeakerName;

	/** What asks for this line, e.g. Dialogue.Event.cam_alert (see Config/DefaultGameplayTags.ini). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue", meta = (Categories = "Dialogue"))
	FGameplayTag Trigger;

	/** Kaelen's heart rate must be at least this. 0 = no minimum. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (ClampMin = "0"))
	float MinBPM = 0.0f;

	/** Kaelen's heart rate must be at most this. 0 = no maximum. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (ClampMin = "0"))
	float MaxBPM = 0.0f;

	/** Whisper's Trace (0-100) must be in [MinTrace, MaxTrace]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (ClampMin = "0", ClampMax = "100"))
	float MinTrace = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (ClampMin = "0", ClampMax = "100"))
	float MaxTrace = 100.0f;

	/** Only while at least one enemy is hunting Kaelen. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions")
	bool bRequireEnemyAlert = false;

	/** Higher wins. A playing line is only cut by a line with a higher Priority. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions")
	int32 Priority = 1;

	/** Seconds before this row can play again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (ClampMin = "0"))
	float Cooldown = 20.0f;

	/** Plays at most once per level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions")
	bool bOnce = false;

	/**
	 * Voice on the PC. Whisper: a SoundWave goes through the radio MetaSound (RadioVoiceSound on
	 * UCNWhisperOpsComponent); anything else plays as it is. Kaelen / Other: plays dry.
	 * Leave empty for a subtitle-only line (e.g. Kaelen's own lines, which the phone plays).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> PCSound = nullptr;

	/**
	 * File in <Project>/CompanionAudio/ that the phone plays (step 5), e.g. K_CamAlert_01.mp3.
	 * Empty = "<RowName>.mp3". Whisper rows are never played on the phone (it is the phone player's own voice).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	FString PhoneAudioFile;

	/** Shown on BOTH screens (PC HUD and phone) with the speaker's name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue", meta = (MultiLine = "true"))
	FText Subtitle;

	/** Seconds the subtitle stays. 0 = sound length, or a reading-time estimate without sound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dialogue", meta = (ClampMin = "0"))
	float SubtitleDuration = 0.0f;
};

/** A line started: show SpeakerName + Text. Duration is how long it lasts (Finished follows). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCNDialogueLineStarted, ECNSpeaker, Speaker, FText, SpeakerName, FText, Text, float, Duration);
/** The line ended or was cut: hide the subtitle. Not fired when a new line replaces it (Started is). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCNDialogueLineFinished);

/**
 * Dynamic dialogue between Kaelen and Whisper (GDD 12, step 4).
 *
 *  - TriggerDialogue(Tag) picks a line from DT_Dialogue (conditions, cooldowns, priority).
 *  - Every phone companion event triggers Dialogue.Event.<type> (and Dialogue.Event.<type>.<text> first
 *    when the text is a word, e.g. hack_result.breached). Built-in triggers: Dialogue.Level.Start,
 *    Dialogue.Player.HighBPM, Dialogue.Ambient.Idle.
 *  - A line plays its PC voice (Whisper through the radio MetaSound: Voice, Static = Trace, Interference =
 *    Goliath nearby, Cut on blackout), fires OnLineStarted for the HUD subtitle and pushes a phone event
 *    "say" so the phone shows the same subtitle with the speaker's name.
 *  - One line at a time. A higher Priority cuts the current line; otherwise the line waits in a 1-slot
 *    queue (higher Priority replaces it) or is dropped. Whisper is silent during a blackout.
 *
 * The table and the radio MetaSound are set on UCNWhisperOpsComponent (player pawn), which passes them here.
 * Console: CN.Dialogue.Play <Row>, CN.Dialogue.Trigger <Tag>, CN.Dialogue.Reset.
 */
UCLASS()
class COLDNEONBREACH_API UCNDialogueSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCNDialogueSubsystem* Get(const UObject* WorldContextObject);

	/** Called by UCNWhisperOpsComponent::BeginPlay. Either may be null. */
	void Configure(UDataTable* InDialogueTable, USoundBase* InRadioVoiceSound);

	/** Ask for a line. Returns the row that started or was queued (None if nothing fits). */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Dialogue")
	FName TriggerDialogue(FGameplayTag Trigger);

	/** Play a row now, ignoring conditions and cooldowns (still cut by a blackout for Whisper). */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Dialogue")
	bool PlayDialogueRow(FName RowName);

	/**
	 * Play a line that is not in DT_Dialogue, e.g. the AI Whisper reading a decrypted log (step 5b).
	 * Cuts the current line. Empty SpeakerName = WHISPER / KAELEN. Duration 0 = reading time (up to 30 s).
	 * Refused for Whisper during a blackout.
	 */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Dialogue")
	bool PlayCustomLine(ECNSpeaker Speaker, FText SpeakerName, FText Text, float Duration = 0.0f, int32 Priority = 5);

	/** Stop the current line and clear the queue. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Dialogue")
	void StopDialogue();

	/** Forget cooldowns and bOnce history. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Dialogue")
	void ResetDialogueHistory();

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Dialogue")
	bool IsLinePlaying() const { return !CurrentRow.IsNone(); }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Dialogue")
	FName GetCurrentRow() const { return CurrentRow; }

	/** WHISPER / KAELEN, or the row's SpeakerName. */
	static FText GetSpeakerDisplayName(const FCNDialogueRow& Row);

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Dialogue")
	FOnCNDialogueLineStarted OnLineStarted;

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Dialogue")
	FOnCNDialogueLineFinished OnLineFinished;

	// --- Built-in triggers [TUNE] ---

	/** Dialogue.Player.HighBPM fires when BPM rises past this, and re-arms below HighBPMRearm. */
	float HighBPMThreshold = 130.0f;
	float HighBPMRearm = 110.0f;

	/** Dialogue.Ambient.Idle after this many seconds without a line and with no enemy alerted. */
	float IdleSeconds = 75.0f;

	/** Dialogue.Level.Start this many seconds after the level begins. */
	float LevelStartDelay = 2.5f;

	/** Goliath distance (cm) at which radio Interference reaches 0. */
	float InterferenceRange = 2500.0f;

	/** A queued line older than this is dropped. */
	float QueueMaxWait = 4.0f;

	// --- UTickableWorldSubsystem ---
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UDataTable> DialogueTable = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> RadioVoiceSound = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> VoiceComponent = nullptr;

	TWeakObjectPtr<UCNCompanionSubsystem> Companion;
	FDelegateHandle CompanionEventHandle;

	FName CurrentRow;
	ECNSpeaker CurrentSpeaker = ECNSpeaker::Whisper;
	int32 CurrentPriority = 0;
	float CurrentTimeLeft = 0.0f;
	bool bCurrentUsesRadio = false;
	float CutTimeLeft = 0.0f;

	FName QueuedRow;
	float QueuedAt = 0.0f;

	TMap<FName, float> LastPlayedAt;
	TSet<FName> PlayedOnce;

	float LastLineEndedAt = 0.0f;
	float LevelStartTimeLeft = -1.0f;
	bool bHighBPMArmed = true;

	float GetNow() const;
	const FCNDialogueRow* FindRow(FName RowName) const;
	bool PassesConditions(FName RowName, const FCNDialogueRow& Row) const;
	FName PickRow(const FGameplayTag& Trigger) const;
	void StartLine(FName RowName, const FCNDialogueRow& Row);
	void FinishLine(bool bBroadcast);
	void CutWhisper();
	void StopVoice();

	void HandleCompanionEvent(FName Type, const FString& Text, AActor* Subject);

	APawn* GetPlayerPawn() const;
	UCNWhisperOpsComponent* GetWhisperOps() const;
	float GetPlayerBPM() const;
	float GetTrace() const;
	bool IsWhisperBlackedOut() const;
	bool IsAnyEnemyAlerted() const;
	float GetGoliathInterference() const;
};
