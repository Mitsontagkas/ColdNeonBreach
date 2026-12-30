// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/DataTable.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "CNLogSubsystem.generated.h"

class UCNWhisperOpsComponent;
class USoundBase;

/** What a log is for (GDD 12.4b). */
UENUM(BlueprintType)
enum class ECNLogKind : uint8
{
	/** Door codes, interrogation answers, coolant line positions. */
	Progression,
	/** Vesna, the Kaelen series, Whisper's past. */
	Lore
};

/** Where a found log is. */
UENUM(BlueprintType)
enum class ECNLogState : uint8
{
	/** Encrypted, on Whisper's phone, waiting for the Redaction puzzle. */
	Locked,
	/** Decrypted on the phone. Only Whisper can read it until she sends it to Kaelen. */
	Decrypted,
	/** In Kaelen's Archive Codex (open logs go here straight away). */
	InCodex
};

/**
 * One row of DT_Logs. Shared by the encrypted logs (Whisper Ops step 5b) and the open logs / Archive Codex (slice S9).
 *
 * Body: put the words the Ministry may black out in [brackets], e.g.
 *   "Six, if you're hearing this, you went [quiet] again."
 * The brackets never show. RedactionLevel picks how many of them become black bars on the phone.
 * A body without brackets falls back to its long words (5+ letters).
 */
USTRUCT(BlueprintType)
struct COLDNEONBREACH_API FCNLogRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Log")
	FText Title;

	/** Who wrote / recorded it, e.g. "WHISPER (RECORDER)", "MINISTRY OPS". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Log")
	FText Author;

	/** Words in [brackets] can be redacted on the phone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Log", meta = (MultiLine = "true"))
	FText Body;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Log")
	ECNLogKind Kind = ECNLogKind::Lore;

	/** True = goes to Whisper's phone and must be decrypted there. False = open log, straight to Kaelen's Codex. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption")
	bool bEncrypted = false;

	/** 1 / 2 / 3 = 2 / 3 / 4 black bars and as many decoy fragments. [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption", meta = (ClampMin = "1", ClampMax = "3", EditCondition = "bEncrypted"))
	int32 RedactionLevel = 1;

	/** Extra wrong fragments for this log, on top of the built-in Ministry words. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption", meta = (EditCondition = "bEncrypted"))
	TArray<FString> Decoys;

	/** Trace added when Whisper decrypts it. Each wrong attempt adds UCNLogSubsystem::WrongAttemptTrace. [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption", meta = (ClampMin = "0", EditCondition = "bEncrypted"))
	float TraceCost = 15.0f;

	/** Whisper may send it to Kaelen's Archive Codex once decrypted. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption", meta = (EditCondition = "bEncrypted"))
	bool bAllowCodexPush = true;

	/** No phone linked: the AI Whisper decrypts it after this many seconds and reads it on the radio. 0 = never. [TUNE] */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Encryption", meta = (ClampMin = "0", EditCondition = "bEncrypted"))
	float AutoDecryptSeconds = 30.0f;

	/** Optional recording, played from Kaelen's Codex. Set it in the DataTable: a CSV reimport clears it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex")
	TObjectPtr<USoundBase> Voice = nullptr;
};

/** A log the player has found. */
USTRUCT(BlueprintType)
struct COLDNEONBREACH_API FCNLogEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	TObjectPtr<UDataTable> Table = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	FName RowName;

	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	ECNLogState State = ECNLogState::Locked;

	/** Wrong Redaction attempts. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	int32 Mistakes = 0;

	/** Solo fallback countdown (runs only while no phone is linked). */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	float AutoDecryptLeft = 0.0f;

	/** Decrypted by the AI Whisper (no phone). */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	bool bAutoDecrypted = false;

	/** Index into the found logs, for MarkRead. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	int32 Id = INDEX_NONE;

	/** Opened in Kaelen's Codex at least once. */
	UPROPERTY(BlueprintReadOnly, Category = "ColdNeon|Logs")
	bool bRead = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNLogChanged, const FCNLogEntry&, Log);

/**
 * Found logs and Whisper's encrypted logs (GDD 12.4b, Whisper Ops step 5b).
 *
 * Flow: a data shard (ACNDataShard) or a hacked terminal (ATerminal::LogOnHack) calls DiscoverLog.
 *  - Open log: straight to Kaelen's Archive Codex (OnLogAddedToCodex).
 *  - Encrypted log: appears on Whisper's phone (GET /logs). She solves the Redaction puzzle
 *    (POST /decrypt), which costs Trace, and may send it on to Kaelen (POST /codex).
 *  - No phone: the AI Whisper decrypts it after AutoDecryptSeconds, reads it on the radio
 *    (subtitle) and files it in the Codex.
 * The phone never receives the redacted words before the puzzle is solved; the server checks the answer.
 *
 * GameInstance subsystem, so found logs survive checkpoint reloads; cleared on the main menu map.
 * Console: CN.Logs.List, CN.Logs.Give <RowName|All>, CN.Logs.Decrypt <Id>, CN.Logs.Reset.
 */
UCLASS()
class COLDNEONBREACH_API UCNLogSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UCNLogSubsystem* Get(const UObject* WorldContextObject);

	/** Adds a found log. False if the handle is empty or the log was already found. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Logs")
	bool DiscoverLog(FDataTableRowHandle Log);

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	bool HasLog(FDataTableRowHandle Log) const;

	/** Every found log, oldest first. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	TArray<FCNLogEntry> GetLogs() const { return Entries; }

	/** Logs in Kaelen's Archive Codex, oldest first (shown by UCNCodexWidget). */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	TArray<FCNLogEntry> GetCodexLogs() const;

	/** Row of a found log. False if its table or row is gone. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	static bool GetLogRow(const FCNLogEntry& Log, FCNLogRow& OutRow);

	/** The body as the reader sees it (no brackets). */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	static FText GetReadableBody(const FCNLogEntry& Log);

	/** Codex logs that Kaelen has not opened yet. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Logs")
	int32 GetUnreadCount() const;

	/** Kaelen opened this Codex log. Id = FCNLogEntry::Id. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Logs")
	void MarkRead(int32 Id);

	/** Forgets every found log. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Logs")
	void ResetLogs();

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Logs")
	FOnCNLogChanged OnLogDiscovered;

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Logs")
	FOnCNLogChanged OnLogDecrypted;

	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Logs")
	FOnCNLogChanged OnLogAddedToCodex;

	/** Trace added per wrong Redaction attempt (GO 5b: B1). [TUNE] */
	float WrongAttemptTrace = 3.0f;

	// --- Phone (called by UCNCompanionSubsystem) ---

	/** Grows on every change; the phone re-reads GET /logs when it changes (sent in /state as "logRev"). */
	int32 GetRevision() const { return Revision; }

	/** GET /logs body: the logs on Whisper's phone (encrypted ones). */
	FString BuildPhoneJson() const;

	/** POST /decrypt?id=&answer=<fragment indices, comma separated>. Reason: id, state, busy, wrong. */
	bool TryDecrypt(int32 Id, const FString& Answer, FString& OutReason);

	/** POST /codex?id=. Reason: id, state, denied. */
	bool TrySendToCodex(int32 Id, FString& OutReason);

	/** Debug: decrypt without the puzzle and without Trace (CN.Logs.Decrypt). */
	bool DebugDecrypt(int32 Id);
	void DebugList() const;

private:
	/** Redaction puzzle of one encrypted log, built once when it is found. Not shown to the phone in full. */
	struct FPuzzle
	{
		/** Text around the bars: Parts.Num() == Answers.Num() + 1. */
		TArray<FString> Parts;
		/** The blacked-out words, in reading order. */
		TArray<FString> Answers;
		/** Answers + decoys, shuffled. The phone answers with indices into this. */
		TArray<FString> Fragments;
	};

	UPROPERTY()
	TArray<FCNLogEntry> Entries;

	/** Parallel to Entries. */
	TArray<FPuzzle> Puzzles;

	int32 Revision = 1;
	double LastDecryptTime = -1000.0;

	FTSTicker::FDelegateHandle TickerHandle;
	FDelegateHandle PostWorldInitHandle;

	bool Tick(float DeltaTime);
	void HandlePostWorldInit(UWorld* World, const UWorld::InitializationValues IVS);

	static FPuzzle BuildPuzzle(FName RowName, const FCNLogRow& Row);
	static FString StripBrackets(const FString& Body);

	void MarkDecrypted(int32 Id, bool bByAI);
	void AddToCodex(int32 Id);
	void ReadOnRadio(const FCNLogRow& Row) const;

	bool IsValidId(int32 Id) const { return Entries.IsValidIndex(Id) && Puzzles.IsValidIndex(Id); }
	const FCNLogRow* FindRow(int32 Id) const;
	bool IsPhoneLinked() const;
	UCNWhisperOpsComponent* GetWhisperOps() const;
	void Push(const TCHAR* Type, const FString& Text) const;
	void Changed() { ++Revision; }
};
