// Fill out your copyright notice in the Description page of Project Settings.

#include "CNLogSubsystem.h"
#include "CNCompanionSubsystem.h"
#include "CNDialogueSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "ColdNeonBreach.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"

#define LOCTEXT_NAMESPACE "ColdNeonLogs"

namespace CNLogUtil
{
	/** Default table for CN.Logs.Give (Content/DataT/DT_Logs). */
	static const TCHAR* DefaultLogTablePath = TEXT("/Game/DataT/DT_Logs.DT_Logs");

	/** Maps that start a fresh run (found logs are forgotten). */
	static const TCHAR* FrontEndMapName = TEXT("L_MainMenu");

	/** A wrong answer is rejected faster than this (phone double taps). */
	static constexpr double DecryptMinIntervalSeconds = 0.4;

	/** Built-in decoy fragments: Ministry vocabulary. */
	static const TCHAR* const MinistryDecoys[] =
	{
		TEXT("loyalty"), TEXT("compliance"), TEXT("citizen"), TEXT("archive"), TEXT("silence"),
		TEXT("protocol"), TEXT("overseer"), TEXT("sector"), TEXT("record"), TEXT("obedience")
	};

	static const TCHAR* StateCode(ECNLogState State)
	{
		switch (State)
		{
		case ECNLogState::Decrypted: return TEXT("decrypted");
		case ECNLogState::InCodex:   return TEXT("codex");
		default:                     return TEXT("locked");
		}
	}

	static UCNLogSubsystem* FromWorld(UWorld* World)
	{
		return World ? UCNLogSubsystem::Get(World) : nullptr;
	}

	static FDataTableRowHandle MakeDefaultHandle(const FString& RowName)
	{
		FDataTableRowHandle Handle;
		Handle.DataTable = LoadObject<UDataTable>(nullptr, DefaultLogTablePath);
		Handle.RowName = FName(*RowName);
		return Handle;
	}

	static FAutoConsoleCommandWithWorld CmdList(
		TEXT("CN.Logs.List"),
		TEXT("Lists found logs: id, row, state."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNLogSubsystem* Logs = FromWorld(World)) Logs->DebugList();
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdGive(
		TEXT("CN.Logs.Give"),
		TEXT("Finds a DT_Logs row as if picked up. Usage: CN.Logs.Give <RowName>, or All  (table: /Game/DataT/DT_Logs)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNLogSubsystem* Logs = FromWorld(World);
			if (!Logs || Args.Num() < 1) return;
			const FDataTableRowHandle Handle = MakeDefaultHandle(Args[0]);
			if (!Handle.DataTable)
			{
				UE_LOG(LogCNLogs, Warning, TEXT("CN.Logs.Give: no table at %s"), DefaultLogTablePath);
				return;
			}
			if (Args[0].Equals(TEXT("All"), ESearchCase::IgnoreCase))
			{
				for (const FName& RowName : Handle.DataTable->GetRowNames())
				{
					Logs->DiscoverLog(MakeDefaultHandle(RowName.ToString()));
				}
				return;
			}
			const bool bAdded = Logs->DiscoverLog(Handle);
			UE_LOG(LogCNLogs, Display, TEXT("CN.Logs.Give %s: %s"), *Args[0], bAdded ? TEXT("found") : TEXT("unknown row or already found"));
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdDecrypt(
		TEXT("CN.Logs.Decrypt"),
		TEXT("Decrypts a found log without the puzzle or Trace. Usage: CN.Logs.Decrypt <Id>  (ids: CN.Logs.List)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNLogSubsystem* Logs = FromWorld(World);
			if (!Logs || Args.Num() < 1) return;
			const bool bDone = Logs->DebugDecrypt(FCString::Atoi(*Args[0]));
			UE_LOG(LogCNLogs, Display, TEXT("CN.Logs.Decrypt %s: %s"), *Args[0], bDone ? TEXT("decrypted") : TEXT("no locked log with that id"));
		}));

	static FAutoConsoleCommandWithWorld CmdReset(
		TEXT("CN.Logs.Reset"),
		TEXT("Forgets every found log."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNLogSubsystem* Logs = FromWorld(World)) Logs->ResetLogs();
		}));

	/** One piece of a log body while building the puzzle: plain text, or a word that may be redacted. */
	struct FSegment
	{
		FString Text;
		bool bCandidate = false;
	};

	/** Splits on [bracketed] words. */
	static TArray<FSegment> SplitBrackets(const FString& Body)
	{
		TArray<FSegment> Segments;
		FString Current;
		int32 Index = 0;
		while (Index < Body.Len())
		{
			const TCHAR Char = Body[Index];
			if (Char == TEXT('['))
			{
				const int32 Close = Body.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index + 1);
				if (Close != INDEX_NONE && Close > Index + 1)
				{
					Segments.Add(FSegment{ Current, false });
					Current.Reset();
					Segments.Add(FSegment{ Body.Mid(Index + 1, Close - Index - 1), true });
					Index = Close + 1;
					continue;
				}
			}
			Current.AppendChar(Char);
			++Index;
		}
		Segments.Add(FSegment{ Current, false });
		return Segments;
	}

	/** Fallback without brackets: every run of 5+ letters is a candidate. */
	static TArray<FSegment> SplitLongWords(const FString& Body)
	{
		TArray<FSegment> Segments;
		FString Current;
		int32 Index = 0;
		while (Index < Body.Len())
		{
			int32 End = Index;
			while (End < Body.Len() && FChar::IsAlpha(Body[End])) ++End;
			if (End - Index >= 5)
			{
				Segments.Add(FSegment{ Current, false });
				Current.Reset();
				Segments.Add(FSegment{ Body.Mid(Index, End - Index), true });
				Index = End;
				continue;
			}
			if (End > Index)
			{
				Current += Body.Mid(Index, End - Index);
				Index = End;
				continue;
			}
			Current.AppendChar(Body[Index]);
			++Index;
		}
		Segments.Add(FSegment{ Current, false });
		return Segments;
	}

	template <typename T>
	static void Shuffle(TArray<T>& Array, FRandomStream& Stream)
	{
		for (int32 I = Array.Num() - 1; I > 0; --I)
		{
			Array.Swap(I, Stream.RandRange(0, I));
		}
	}
}

// -------------------------------------------------------------------------------------------------
// Lifecycle
// -------------------------------------------------------------------------------------------------

void UCNLogSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UCNLogSubsystem::Tick));
	PostWorldInitHandle = FWorldDelegates::OnPostWorldInitialization.AddUObject(this, &UCNLogSubsystem::HandlePostWorldInit);
}

void UCNLogSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	FWorldDelegates::OnPostWorldInitialization.Remove(PostWorldInitHandle);
	Super::Deinitialize();
}

UCNLogSubsystem* UCNLogSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (const UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UCNLogSubsystem>();
		}
	}
	return nullptr;
}

void UCNLogSubsystem::HandlePostWorldInit(UWorld* World, const UWorld::InitializationValues IVS)
{
	if (!World || !World->IsGameWorld() || !GEngine || !GEngine->GetWorldContextFromWorld(World)) return;
	const FString MapName = UWorld::RemovePIEPrefix(World->GetMapName());
	if (MapName == CNLogUtil::FrontEndMapName && Entries.Num() > 0)
	{
		UE_LOG(LogCNLogs, Log, TEXT("Logs: front-end map %s loaded, found logs cleared"), *MapName);
		ResetLogs();
	}
}

bool UCNLogSubsystem::Tick(float DeltaTime)
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UWorld* World = GameInstance ? GameInstance->GetWorld() : nullptr;
	if (!World || World->IsPaused() || IsPhoneLinked()) return true;

	// Solo fallback: no phone, so the AI Whisper works through the locked logs.
	for (int32 Id = 0; Id < Entries.Num(); ++Id)
	{
		FCNLogEntry& Entry = Entries[Id];
		if (Entry.State != ECNLogState::Locked || Entry.AutoDecryptLeft <= 0.0f) continue;

		Entry.AutoDecryptLeft -= DeltaTime;
		if (Entry.AutoDecryptLeft <= 0.0f)
		{
			Entry.AutoDecryptLeft = 0.0f;
			MarkDecrypted(Id, true);
		}
	}
	return true;
}

// -------------------------------------------------------------------------------------------------
// Finding logs
// -------------------------------------------------------------------------------------------------

bool UCNLogSubsystem::DiscoverLog(FDataTableRowHandle Log)
{
	const FCNLogRow* Row = Log.GetRow<FCNLogRow>(TEXT("DiscoverLog"));
	if (!Row)
	{
		if (!Log.IsNull())
		{
			UE_LOG(LogCNLogs, Warning, TEXT("Logs: row %s not found in %s"), *Log.RowName.ToString(), *GetNameSafe(Log.DataTable.Get()));
		}
		return false;
	}
	if (HasLog(Log)) return false;

	FCNLogEntry Entry;
	Entry.Table = const_cast<UDataTable*>(Log.DataTable.Get());
	Entry.RowName = Log.RowName;
	Entry.State = Row->bEncrypted ? ECNLogState::Locked : ECNLogState::InCodex;
	Entry.AutoDecryptLeft = Row->bEncrypted ? Row->AutoDecryptSeconds : 0.0f;

	const int32 Id = Entries.Add(Entry);
	Entries[Id].Id = Id;
	Puzzles.Add(Row->bEncrypted ? BuildPuzzle(Log.RowName, *Row) : FPuzzle());
	Changed();

	UE_LOG(LogCNLogs, Log, TEXT("Logs: found %s (%s, id %d)"), *Log.RowName.ToString(), Row->bEncrypted ? TEXT("encrypted") : TEXT("open"), Id);
	OnLogDiscovered.Broadcast(Entries[Id]);

	if (!Row->bEncrypted)
	{
		UCNMessageSubsystem::SendHUD(GetGameInstance(),
			FText::Format(LOCTEXT("LogOpen", "LOG ARCHIVED // {0} // [I] CODEX"), Row->Title), ECNMessageSeverity::Info, 4.0f);
		OnLogAddedToCodex.Broadcast(Entries[Id]);
		return true;
	}

	const bool bPhone = IsPhoneLinked() || Row->AutoDecryptSeconds <= 0.0f; // 0 = waits for the phone
	UCNMessageSubsystem::SendHUD(GetGameInstance(),
		bPhone ? LOCTEXT("LogEncryptedPhone", "ENCRYPTED SHARD // RELAYED TO WHISPER")
			   : FText::Format(LOCTEXT("LogEncryptedSolo", "ENCRYPTED SHARD // WHISPER DECRYPTING ({0} s)"), FText::AsNumber(FMath::CeilToInt(Row->AutoDecryptSeconds))),
		ECNMessageSeverity::Info, 4.0f);
	Push(TEXT("log_new"), Row->Title.ToString());
	return true;
}

bool UCNLogSubsystem::HasLog(FDataTableRowHandle Log) const
{
	for (const FCNLogEntry& Entry : Entries)
	{
		if (Entry.Table.Get() == Log.DataTable.Get() && Entry.RowName == Log.RowName) return true;
	}
	return false;
}

TArray<FCNLogEntry> UCNLogSubsystem::GetCodexLogs() const
{
	TArray<FCNLogEntry> Result;
	for (const FCNLogEntry& Entry : Entries)
	{
		if (Entry.State == ECNLogState::InCodex) Result.Add(Entry);
	}
	return Result;
}

bool UCNLogSubsystem::GetLogRow(const FCNLogEntry& Log, FCNLogRow& OutRow)
{
	if (!Log.Table) return false;
	if (const FCNLogRow* Row = Log.Table->FindRow<FCNLogRow>(Log.RowName, TEXT("GetLogRow"), false))
	{
		OutRow = *Row;
		return true;
	}
	return false;
}

FText UCNLogSubsystem::GetReadableBody(const FCNLogEntry& Log)
{
	FCNLogRow Row;
	return GetLogRow(Log, Row) ? FText::FromString(StripBrackets(Row.Body.ToString())) : FText::GetEmpty();
}

int32 UCNLogSubsystem::GetUnreadCount() const
{
	int32 Count = 0;
	for (const FCNLogEntry& Entry : Entries)
	{
		if (Entry.State == ECNLogState::InCodex && !Entry.bRead) ++Count;
	}
	return Count;
}

void UCNLogSubsystem::MarkRead(int32 Id)
{
	// Only the PC shows this, so the phone revision stays as it is.
	if (Entries.IsValidIndex(Id) && Entries[Id].State == ECNLogState::InCodex) Entries[Id].bRead = true;
}

void UCNLogSubsystem::ResetLogs()
{
	Entries.Reset();
	Puzzles.Reset();
	Changed();
}

const FCNLogRow* UCNLogSubsystem::FindRow(int32 Id) const
{
	if (!IsValidId(Id) || !Entries[Id].Table) return nullptr;
	return Entries[Id].Table->FindRow<FCNLogRow>(Entries[Id].RowName, TEXT("Logs"), false);
}

// -------------------------------------------------------------------------------------------------
// Redaction puzzle
// -------------------------------------------------------------------------------------------------

FString UCNLogSubsystem::StripBrackets(const FString& Body)
{
	FString Result;
	for (const CNLogUtil::FSegment& Segment : CNLogUtil::SplitBrackets(Body))
	{
		Result += Segment.Text;
	}
	return Result;
}

UCNLogSubsystem::FPuzzle UCNLogSubsystem::BuildPuzzle(FName RowName, const FCNLogRow& Row)
{
	// Same row = same puzzle every run (stable for testing and for the phone after a reload).
	FRandomStream Stream(static_cast<int32>(GetTypeHash(RowName.ToString())));

	const FString Body = Row.Body.ToString();
	TArray<CNLogUtil::FSegment> Segments = CNLogUtil::SplitBrackets(Body);

	TArray<int32> Candidates;
	for (int32 I = 0; I < Segments.Num(); ++I)
	{
		if (Segments[I].bCandidate) Candidates.Add(I);
	}
	if (Candidates.Num() == 0)
	{
		Segments = CNLogUtil::SplitLongWords(Body);
		for (int32 I = 0; I < Segments.Num(); ++I)
		{
			if (Segments[I].bCandidate) Candidates.Add(I);
		}
		UE_LOG(LogCNLogs, Warning, TEXT("Logs: %s has no [bracketed] words, redacting long words instead"), *RowName.ToString());
	}

	// Level 1-3 -> 2-4 bars.
	const int32 Wanted = FMath::Clamp(Row.RedactionLevel, 1, 3) + 1;
	CNLogUtil::Shuffle(Candidates, Stream);
	Candidates.SetNum(FMath::Min(Wanted, Candidates.Num()));
	Candidates.Sort();

	FPuzzle Puzzle;
	FString Current;
	int32 Next = 0;
	for (int32 I = 0; I < Segments.Num(); ++I)
	{
		if (Next < Candidates.Num() && Candidates[Next] == I)
		{
			Puzzle.Parts.Add(Current);
			Current.Reset();
			Puzzle.Answers.Add(Segments[I].Text);
			++Next;
		}
		else
		{
			Current += Segments[I].Text;
		}
	}
	Puzzle.Parts.Add(Current);

	// Decoys: the row's own first, then Ministry words; never one of the answers.
	TArray<FString> Pool;
	TArray<FString> BuiltIn;
	for (const TCHAR* Word : CNLogUtil::MinistryDecoys) BuiltIn.Add(Word);
	CNLogUtil::Shuffle(BuiltIn, Stream);
	TArray<FString> RowDecoys = Row.Decoys;
	CNLogUtil::Shuffle(RowDecoys, Stream);
	Pool.Append(RowDecoys);
	Pool.Append(BuiltIn);

	Puzzle.Fragments = Puzzle.Answers;
	const int32 DecoyCount = Puzzle.Answers.Num();
	for (const FString& Decoy : Pool)
	{
		if (Puzzle.Fragments.Num() >= Puzzle.Answers.Num() + DecoyCount) break;
		const FString Trimmed = Decoy.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) continue;
		const bool bClash = Puzzle.Fragments.ContainsByPredicate([&Trimmed](const FString& Existing)
		{
			return Existing.Equals(Trimmed, ESearchCase::IgnoreCase);
		});
		if (!bClash) Puzzle.Fragments.Add(Trimmed);
	}
	CNLogUtil::Shuffle(Puzzle.Fragments, Stream);
	return Puzzle;
}

bool UCNLogSubsystem::TryDecrypt(int32 Id, const FString& Answer, FString& OutReason)
{
	if (!IsValidId(Id) || !FindRow(Id))
	{
		OutReason = TEXT("id");
		return false;
	}
	if (Entries[Id].State != ECNLogState::Locked)
	{
		OutReason = TEXT("state");
		return false;
	}

	UCNWhisperOpsComponent* Ops = GetWhisperOps();
	if (Ops && (Ops->GetLinkState() == ECNWhisperLinkState::ReverseHack || Ops->GetLinkState() == ECNWhisperLinkState::Blackout))
	{
		OutReason = TEXT("busy");
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now - LastDecryptTime < CNLogUtil::DecryptMinIntervalSeconds)
	{
		OutReason = TEXT("busy");
		return false;
	}
	LastDecryptTime = Now;

	// Answer = fragment indices in bar order, e.g. "3,0,5".
	const FPuzzle& Puzzle = Puzzles[Id];
	TArray<FString> Picked;
	Answer.ParseIntoArray(Picked, TEXT(","), true);

	bool bCorrect = Picked.Num() == Puzzle.Answers.Num() && Picked.Num() <= 16;
	for (int32 I = 0; bCorrect && I < Picked.Num(); ++I)
	{
		const FString Index = Picked[I].TrimStartAndEnd();
		const int32 FragmentIndex = Index.IsNumeric() ? FCString::Atoi(*Index) : INDEX_NONE;
		bCorrect = Puzzle.Fragments.IsValidIndex(FragmentIndex) && Puzzle.Fragments[FragmentIndex].Equals(Puzzle.Answers[I], ESearchCase::IgnoreCase);
	}

	const FCNLogRow* Row = FindRow(Id);
	if (!bCorrect)
	{
		++Entries[Id].Mistakes;
		if (Ops) Ops->AddTrace(WrongAttemptTrace);
		Changed();
		UE_LOG(LogCNLogs, Log, TEXT("Logs: %s wrong Redaction (%d mistakes)"), *Entries[Id].RowName.ToString(), Entries[Id].Mistakes);
		Push(TEXT("log_fail"), Row->Title.ToString());
		OutReason = TEXT("wrong");
		return false;
	}

	if (Ops) Ops->AddTrace(Row->TraceCost);
	MarkDecrypted(Id, false);
	return true;
}

void UCNLogSubsystem::MarkDecrypted(int32 Id, bool bByAI)
{
	const FCNLogRow* Row = FindRow(Id);
	if (!Row || Entries[Id].State != ECNLogState::Locked) return;

	FCNLogEntry& Entry = Entries[Id];
	Entry.State = ECNLogState::Decrypted;
	Entry.bAutoDecrypted = bByAI;
	Entry.AutoDecryptLeft = 0.0f;
	Changed();

	UE_LOG(LogCNLogs, Log, TEXT("Logs: %s decrypted %s"), *Entry.RowName.ToString(), bByAI ? TEXT("by the AI Whisper (no phone)") : TEXT("by Whisper"));
	Push(TEXT("log_decrypted"), Row->Title.ToString());
	OnLogDecrypted.Broadcast(Entries[Id]);

	if (bByAI)
	{
		// Solo: Whisper reads it on the radio and files it for Kaelen.
		ReadOnRadio(*Row);
		if (Row->bAllowCodexPush) AddToCodex(Id);
	}
	else
	{
		UCNMessageSubsystem::SendHUD(GetGameInstance(),
			FText::Format(LOCTEXT("LogDecrypted", "WHISPER CRACKED A SHARD // {0}"), Row->Title), ECNMessageSeverity::Success, 4.0f);
	}
}

bool UCNLogSubsystem::TrySendToCodex(int32 Id, FString& OutReason)
{
	const FCNLogRow* Row = FindRow(Id);
	if (!Row)
	{
		OutReason = TEXT("id");
		return false;
	}
	if (Entries[Id].State != ECNLogState::Decrypted)
	{
		OutReason = TEXT("state");
		return false;
	}
	if (!Row->bAllowCodexPush)
	{
		OutReason = TEXT("denied");
		return false;
	}
	AddToCodex(Id);
	return true;
}

void UCNLogSubsystem::AddToCodex(int32 Id)
{
	const FCNLogRow* Row = FindRow(Id);
	if (!Row || Entries[Id].State == ECNLogState::InCodex) return;

	Entries[Id].State = ECNLogState::InCodex;
	Changed();

	UE_LOG(LogCNLogs, Log, TEXT("Logs: %s added to Kaelen's Codex"), *Entries[Id].RowName.ToString());
	UCNMessageSubsystem::SendHUD(GetGameInstance(),
		FText::Format(LOCTEXT("LogSent", "WHISPER SENT A LOG // {0} // [I] CODEX"), Row->Title), ECNMessageSeverity::Success, 5.0f);
	Push(TEXT("log_sent"), Row->Title.ToString());
	OnLogAddedToCodex.Broadcast(Entries[Id]);
}

void UCNLogSubsystem::ReadOnRadio(const FCNLogRow& Row) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	UCNDialogueSubsystem* Dialogue = GameInstance ? UCNDialogueSubsystem::Get(GameInstance->GetWorld()) : nullptr;
	if (!Dialogue) return;

	const FText Line = FText::Format(LOCTEXT("LogRadio", "Cracked it. {0}: \"{1}\""), Row.Title, FText::FromString(StripBrackets(Row.Body.ToString())));
	Dialogue->PlayCustomLine(ECNSpeaker::Whisper, FText::GetEmpty(), Line, 0.0f, 5);
}

bool UCNLogSubsystem::DebugDecrypt(int32 Id)
{
	if (!IsValidId(Id) || Entries[Id].State != ECNLogState::Locked) return false;
	MarkDecrypted(Id, false);
	return true;
}

void UCNLogSubsystem::DebugList() const
{
	UE_LOG(LogCNLogs, Display, TEXT("Logs: %d found, revision %d"), Entries.Num(), Revision);
	for (int32 Id = 0; Id < Entries.Num(); ++Id)
	{
		const FCNLogEntry& Entry = Entries[Id];
		UE_LOG(LogCNLogs, Display, TEXT("  [%d] %s %s mistakes=%d auto=%.1f"), Id, *Entry.RowName.ToString(),
			CNLogUtil::StateCode(Entry.State), Entry.Mistakes, Entry.AutoDecryptLeft);
	}
}

// -------------------------------------------------------------------------------------------------
// Phone
// -------------------------------------------------------------------------------------------------

FString UCNLogSubsystem::BuildPhoneJson() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("rev"), Revision);

	TArray<TSharedPtr<FJsonValue>> LogsJson;
	for (int32 Id = 0; Id < Entries.Num(); ++Id)
	{
		const FCNLogRow* Row = FindRow(Id);
		if (!Row || !Row->bEncrypted) continue; // open logs are Kaelen's, not Whisper's

		const FCNLogEntry& Entry = Entries[Id];
		const FPuzzle& Puzzle = Puzzles[Id];

		const TSharedRef<FJsonObject> EntryJson = MakeShared<FJsonObject>();
		EntryJson->SetNumberField(TEXT("id"), Id);
		EntryJson->SetStringField(TEXT("title"), Row->Title.ToString());
		EntryJson->SetStringField(TEXT("author"), Row->Author.ToString());
		EntryJson->SetStringField(TEXT("kind"), Row->Kind == ECNLogKind::Progression ? TEXT("progression") : TEXT("lore"));
		EntryJson->SetStringField(TEXT("state"), CNLogUtil::StateCode(Entry.State));
		EntryJson->SetNumberField(TEXT("level"), FMath::Clamp(Row->RedactionLevel, 1, 3));
		EntryJson->SetNumberField(TEXT("cost"), FMath::RoundToInt(Row->TraceCost));
		EntryJson->SetNumberField(TEXT("mistakes"), Entry.Mistakes);
		EntryJson->SetBoolField(TEXT("canSend"), Row->bAllowCodexPush);
		EntryJson->SetBoolField(TEXT("ai"), Entry.bAutoDecrypted);

		if (Entry.State == ECNLogState::Locked)
		{
			// Only the text around the bars, the bar lengths and the shuffled fragments.
			TArray<TSharedPtr<FJsonValue>> PartsJson;
			for (const FString& Part : Puzzle.Parts) PartsJson.Add(MakeShared<FJsonValueString>(Part));
			TArray<TSharedPtr<FJsonValue>> BarsJson;
			for (const FString& Word : Puzzle.Answers) BarsJson.Add(MakeShared<FJsonValueNumber>(Word.Len()));
			TArray<TSharedPtr<FJsonValue>> FragmentsJson;
			for (const FString& Fragment : Puzzle.Fragments) FragmentsJson.Add(MakeShared<FJsonValueString>(Fragment));

			EntryJson->SetArrayField(TEXT("parts"), PartsJson);
			EntryJson->SetArrayField(TEXT("bars"), BarsJson);
			EntryJson->SetArrayField(TEXT("frags"), FragmentsJson);
		}
		else
		{
			EntryJson->SetStringField(TEXT("body"), StripBrackets(Row->Body.ToString()));
		}
		LogsJson.Add(MakeShared<FJsonValueObject>(EntryJson));
	}
	Root->SetArrayField(TEXT("logs"), LogsJson);

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);
	return Json;
}

// -------------------------------------------------------------------------------------------------
// Helpers
// -------------------------------------------------------------------------------------------------

bool UCNLogSubsystem::IsPhoneLinked() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UCNCompanionSubsystem* Companion = GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr;
	return Companion && Companion->IsPhoneConnected();
}

UCNWhisperOpsComponent* UCNLogSubsystem::GetWhisperOps() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const APlayerController* PC = GameInstance ? GameInstance->GetFirstLocalPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return Pawn ? Pawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
}

void UCNLogSubsystem::Push(const TCHAR* Type, const FString& Text) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	if (UCNCompanionSubsystem* Companion = GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr)
	{
		Companion->PushEvent(FName(Type), Text);
	}
}

#undef LOCTEXT_NAMESPACE
