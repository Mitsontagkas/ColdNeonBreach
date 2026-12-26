// Fill out your copyright notice in the Description page of Project Settings.

#include "CNDialogueSubsystem.h"
#include "BiometricsComponent.h"
#include "CNCheckpointSubsystem.h"
#include "CNCompanionSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "ColdNeonBreach.h"
#include "StateAIController.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"

#define LOCTEXT_NAMESPACE "ColdNeonDialogue"

namespace CNDialogue
{
	// MetaSound inputs of MS_RadioVoice (see guides/whisper-ops-step4-editor.md).
	static const FName ParamVoice(TEXT("Voice"));
	static const FName ParamStatic(TEXT("Static"));
	static const FName ParamInterference(TEXT("Interference"));
	static const FName ParamCut(TEXT("Cut"));

	// Seconds the radio fades out after a cut (blackout), with Static and Interference at 1.
	static constexpr float CutTail = 0.3f;

	static FGameplayTag Tag(const TCHAR* Name)
	{
		return FGameplayTag::RequestGameplayTag(FName(Name), false);
	}

	static const TCHAR* SpeakerCode(ECNSpeaker Speaker)
	{
		switch (Speaker)
		{
		case ECNSpeaker::Kaelen: return TEXT("kaelen");
		case ECNSpeaker::Other:  return TEXT("other");
		default:                 return TEXT("whisper");
		}
	}

	/** Event text that can extend the tag: a short lower-case word ("breached", "online", "loop"). */
	static bool IsTagWord(const FString& Text)
	{
		if (Text.IsEmpty() || Text.Len() > 24) return false;
		for (const TCHAR Char : Text)
		{
			if (!((Char >= TEXT('a') && Char <= TEXT('z')) || Char == TEXT('_'))) return false;
		}
		return true;
	}

	/** Reading time for a subtitle without sound. */
	static float EstimateDuration(const FText& Text)
	{
		const FString String = Text.ToString();
		int32 Words = String.IsEmpty() ? 0 : 1;
		for (const TCHAR Char : String)
		{
			if (Char == TEXT(' ')) ++Words;
		}
		return FMath::Clamp(1.2f + 0.33f * static_cast<float>(Words), 2.0f, 9.0f);
	}

	/** Reading time for a long custom line (a log read on the radio). */
	static float EstimateLongDuration(const FText& Text)
	{
		const FString String = Text.ToString();
		int32 Words = String.IsEmpty() ? 0 : 1;
		for (const TCHAR Char : String)
		{
			if (Char == TEXT(' ')) ++Words;
		}
		return FMath::Clamp(1.5f + 0.36f * static_cast<float>(Words), 3.0f, 30.0f);
	}

	/** The phone splits "say" on '|', so the free-text fields must not contain one. */
	static FString Clean(const FString& Text)
	{
		return Text.Replace(TEXT("|"), TEXT("/")).Replace(TEXT("\n"), TEXT(" ")).Replace(TEXT("\r"), TEXT(""));
	}

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdPlay(
		TEXT("CN.Dialogue.Play"),
		TEXT("Plays a DT_Dialogue row now, ignoring conditions and cooldowns. Usage: CN.Dialogue.Play <RowName>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNDialogueSubsystem* Dialogue = UCNDialogueSubsystem::Get(World);
			if (Dialogue && Args.Num() > 0)
			{
				const bool bPlayed = Dialogue->PlayDialogueRow(FName(*Args[0]));
				UE_LOG(LogCNDialogue, Display, TEXT("CN.Dialogue.Play %s: %s"), *Args[0], bPlayed ? TEXT("playing") : TEXT("no such row / no table"));
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdTrigger(
		TEXT("CN.Dialogue.Trigger"),
		TEXT("Fires a dialogue trigger. Usage: CN.Dialogue.Trigger <Tag>  (a bare event name, e.g. cam_alert, means Dialogue.Event.cam_alert)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UCNDialogueSubsystem* Dialogue = UCNDialogueSubsystem::Get(World);
			if (!Dialogue || Args.Num() == 0) return;

			const FString TagName = Args[0].Contains(TEXT(".")) ? Args[0] : FString(TEXT("Dialogue.Event.")) + Args[0];
			const FGameplayTag Trigger = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
			if (!Trigger.IsValid())
			{
				UE_LOG(LogCNDialogue, Warning, TEXT("CN.Dialogue.Trigger: tag %s is not registered (Config/DefaultGameplayTags.ini)"), *TagName);
				return;
			}
			const FName Row = Dialogue->TriggerDialogue(Trigger);
			UE_LOG(LogCNDialogue, Display, TEXT("CN.Dialogue.Trigger %s -> %s"), *TagName, Row.IsNone() ? TEXT("no line fits") : *Row.ToString());
		}));

	static FAutoConsoleCommandWithWorld CmdReset(
		TEXT("CN.Dialogue.Reset"),
		TEXT("Stops the current line and forgets cooldowns and play-once history."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNDialogueSubsystem* Dialogue = UCNDialogueSubsystem::Get(World))
			{
				Dialogue->StopDialogue();
				Dialogue->ResetDialogueHistory();
			}
		}));
#endif
}

// -------------------------------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------------------------------

UCNDialogueSubsystem* UCNDialogueSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		return World->GetSubsystem<UCNDialogueSubsystem>();
	}
	return nullptr;
}

bool UCNDialogueSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UCNDialogueSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UCNDialogueSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (UCNCompanionSubsystem* Subsystem = UCNCompanionSubsystem::Get(&InWorld))
	{
		Companion = Subsystem;
		CompanionEventHandle = Subsystem->OnEventPushed.AddUObject(this, &UCNDialogueSubsystem::HandleCompanionEvent);
	}

	// A retry reloads the map: the level start line plays only on a fresh start. This runs before any
	// checkpoint of the new world can activate, and a checkpoint of another map is already cleared.
	const UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(&InWorld);
	LevelStartTimeLeft = (Checkpoints && Checkpoints->HasCheckpoint()) ? -1.0f : LevelStartDelay;
	LastLineEndedAt = GetNow();
	bHighBPMArmed = true;
}

void UCNDialogueSubsystem::Deinitialize()
{
	if (UCNCompanionSubsystem* Subsystem = Companion.Get())
	{
		Subsystem->OnEventPushed.Remove(CompanionEventHandle);
	}
	CompanionEventHandle.Reset();
	Companion.Reset();

	StopVoice();
	Super::Deinitialize();
}

TStatId UCNDialogueSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCNDialogueSubsystem, STATGROUP_Tickables);
}

void UCNDialogueSubsystem::Configure(UDataTable* InDialogueTable, USoundBase* InRadioVoiceSound)
{
	DialogueTable = nullptr;
	if (InDialogueTable)
	{
		if (InDialogueTable->GetRowStruct() == FCNDialogueRow::StaticStruct())
		{
			DialogueTable = InDialogueTable;
		}
		else
		{
			UE_LOG(LogCNDialogue, Warning, TEXT("Dialogue: %s does not use row struct CNDialogueRow, ignored"), *InDialogueTable->GetName());
		}
	}
	RadioVoiceSound = InRadioVoiceSound;

	UE_LOG(LogCNDialogue, Log, TEXT("Dialogue: table %s (%d rows), radio voice %s"),
		DialogueTable ? *DialogueTable->GetName() : TEXT("none"),
		DialogueTable ? DialogueTable->GetRowMap().Num() : 0,
		RadioVoiceSound ? *RadioVoiceSound->GetName() : TEXT("none"));
}

// -------------------------------------------------------------------------------------------------
// Picking a line
// -------------------------------------------------------------------------------------------------

float UCNDialogueSubsystem::GetNow() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0f;
}

const FCNDialogueRow* UCNDialogueSubsystem::FindRow(FName RowName) const
{
	return (DialogueTable && !RowName.IsNone()) ? DialogueTable->FindRow<FCNDialogueRow>(RowName, TEXT("Dialogue"), false) : nullptr;
}

bool UCNDialogueSubsystem::PassesConditions(FName RowName, const FCNDialogueRow& Row) const
{
	if (Row.bOnce && PlayedOnce.Contains(RowName)) return false;

	if (const float* Last = LastPlayedAt.Find(RowName))
	{
		if (GetNow() - *Last < Row.Cooldown) return false;
	}

	if (Row.Speaker == ECNSpeaker::Whisper && IsWhisperBlackedOut()) return false;

	if (Row.MinBPM > 0.0f || Row.MaxBPM > 0.0f)
	{
		const float BPM = GetPlayerBPM();
		if (Row.MinBPM > 0.0f && BPM < Row.MinBPM) return false;
		if (Row.MaxBPM > 0.0f && BPM > Row.MaxBPM) return false;
	}

	if (Row.MinTrace > 0.0f || Row.MaxTrace < 100.0f)
	{
		const float Trace = GetTrace();
		if (Trace < Row.MinTrace || Trace > Row.MaxTrace) return false;
	}

	if (Row.bRequireEnemyAlert && !IsAnyEnemyAlerted()) return false;

	return true;
}

FName UCNDialogueSubsystem::PickRow(const FGameplayTag& Trigger) const
{
	if (!DialogueTable || !Trigger.IsValid()) return NAME_None;

	int32 BestPriority = MIN_int32;
	bool bBestExact = false;
	TArray<FName> Best;

	DialogueTable->ForeachRow<FCNDialogueRow>(TEXT("Dialogue"), [&](const FName& RowName, const FCNDialogueRow& Row)
	{
		// Trigger a.b.c matches rows tagged a.b.c (exact) and a.b / a (parents).
		if (!Row.Trigger.IsValid() || !Trigger.MatchesTag(Row.Trigger)) return;
		if (!PassesConditions(RowName, Row)) return;

		const bool bExact = Trigger.MatchesTagExact(Row.Trigger);
		const bool bBetter = Row.Priority > BestPriority || (Row.Priority == BestPriority && bExact && !bBestExact);
		if (bBetter)
		{
			BestPriority = Row.Priority;
			bBestExact = bExact;
			Best.Reset();
		}
		if (Row.Priority == BestPriority && bExact == bBestExact)
		{
			Best.Add(RowName);
		}
	});

	return Best.Num() > 0 ? Best[FMath::RandRange(0, Best.Num() - 1)] : NAME_None;
}

FName UCNDialogueSubsystem::TriggerDialogue(FGameplayTag Trigger)
{
	const FName RowName = PickRow(Trigger);
	const FCNDialogueRow* Row = FindRow(RowName);
	if (!Row)
	{
		UE_LOG(LogCNDialogue, Verbose, TEXT("Dialogue: %s -> no line fits"), *Trigger.ToString());
		return NAME_None;
	}

	// Free, or this line outranks the one playing: play now.
	if (CurrentRow.IsNone() || Row->Priority > CurrentPriority)
	{
		StartLine(RowName, *Row);
		return RowName;
	}

	// Otherwise wait in the 1-slot queue, if it is empty or holds a lower-priority line.
	const FCNDialogueRow* Queued = FindRow(QueuedRow);
	if (!Queued || Row->Priority > Queued->Priority)
	{
		QueuedRow = RowName;
		QueuedAt = GetNow();
		return RowName;
	}

	UE_LOG(LogCNDialogue, Verbose, TEXT("Dialogue: %s -> %s dropped (busy)"), *Trigger.ToString(), *RowName.ToString());
	return NAME_None;
}

bool UCNDialogueSubsystem::PlayDialogueRow(FName RowName)
{
	const FCNDialogueRow* Row = FindRow(RowName);
	if (!Row) return false;
	if (Row->Speaker == ECNSpeaker::Whisper && IsWhisperBlackedOut()) return false;

	StartLine(RowName, *Row);
	return true;
}

bool UCNDialogueSubsystem::PlayCustomLine(ECNSpeaker Speaker, FText SpeakerName, FText Text, float Duration, int32 Priority)
{
	if (Text.IsEmpty()) return false;
	if (Speaker == ECNSpeaker::Whisper && IsWhisperBlackedOut()) return false;

	// Not a table row: a temporary row (no sound, no cooldown) under the id "Custom".
	FCNDialogueRow Row;
	Row.Speaker = Speaker;
	Row.SpeakerName = SpeakerName;
	Row.Subtitle = Text;
	Row.Priority = Priority;
	Row.Cooldown = 0.0f;
	Row.SubtitleDuration = Duration > 0.0f ? Duration : CNDialogue::EstimateLongDuration(Text);

	StartLine(FName(TEXT("Custom")), Row);
	return true;
}

FText UCNDialogueSubsystem::GetSpeakerDisplayName(const FCNDialogueRow& Row)
{
	if (!Row.SpeakerName.IsEmpty()) return Row.SpeakerName;

	switch (Row.Speaker)
	{
	case ECNSpeaker::Kaelen: return LOCTEXT("SpeakerKaelen", "KAELEN");
	case ECNSpeaker::Other:  return LOCTEXT("SpeakerUnknown", "UNKNOWN");
	default:                 return LOCTEXT("SpeakerWhisper", "WHISPER");
	}
}

// -------------------------------------------------------------------------------------------------
// Playing a line
// -------------------------------------------------------------------------------------------------

void UCNDialogueSubsystem::StartLine(FName RowName, const FCNDialogueRow& Row)
{
	StopVoice();

	if (QueuedRow == RowName) QueuedRow = NAME_None;

	CurrentRow = RowName;
	CurrentSpeaker = Row.Speaker;
	CurrentPriority = Row.Priority;
	bCurrentUsesRadio = false;

	LastPlayedAt.Add(RowName, GetNow());
	if (Row.bOnce) PlayedOnce.Add(RowName);

	// PC voice.
	float SoundLength = 0.0f;
	if (Row.PCSound)
	{
		USoundWave* Wave = Cast<USoundWave>(Row.PCSound);
		USoundBase* ToPlay = Row.PCSound;
		if (Row.Speaker == ECNSpeaker::Whisper && RadioVoiceSound && Wave)
		{
			ToPlay = RadioVoiceSound;
			bCurrentUsesRadio = true;
		}

		VoiceComponent = UGameplayStatics::CreateSound2D(GetWorld(), ToPlay, 1.0f, 1.0f, 0.0f, nullptr, false, true);
		if (VoiceComponent)
		{
			if (bCurrentUsesRadio)
			{
				VoiceComponent->SetWaveParameter(CNDialogue::ParamVoice, Wave);
				VoiceComponent->SetFloatParameter(CNDialogue::ParamStatic, GetTrace() / 100.0f);
				VoiceComponent->SetFloatParameter(CNDialogue::ParamInterference, GetGoliathInterference());
				VoiceComponent->SetBoolParameter(CNDialogue::ParamCut, false);
			}
			VoiceComponent->Play();
		}

		SoundLength = Row.PCSound->GetDuration();
		if (SoundLength <= 0.0f || SoundLength > 60.0f) SoundLength = 0.0f; // looping / unknown
	}

	const float Duration = Row.SubtitleDuration > 0.0f ? Row.SubtitleDuration
		: (SoundLength > 0.0f ? SoundLength + 0.4f : CNDialogue::EstimateDuration(Row.Subtitle));
	CurrentTimeLeft = Duration;

	const FText SpeakerName = GetSpeakerDisplayName(Row);
	const TCHAR* Code = CNDialogue::SpeakerCode(Row.Speaker);

	UE_LOG(LogCNDialogue, Log, TEXT("Dialogue: %s [%s] p%d %.1fs \"%s\""),
		*RowName.ToString(), Code, Row.Priority, Duration, *Row.Subtitle.ToString());

	// PC subtitle (HUD binds this).
	OnLineStarted.Broadcast(Row.Speaker, SpeakerName, Row.Subtitle, Duration);

	// Phone subtitle: "speaker|NAME|seconds|audiofile|text" (text last, it may be long).
	if (UCNCompanionSubsystem* Subsystem = Companion.Get())
	{
		// Phone audio (step 5): the phone plays Kaelen and the PA, never Whisper (the phone player
		// is Whisper; her voice is heard on the PC). Empty PhoneAudioFile = "<RowName>.mp3".
		FString PhoneAudio;
		if (Row.Speaker != ECNSpeaker::Whisper && RowName != FName(TEXT("Custom"))) // PlayCustomLine has no file
		{
			PhoneAudio = Row.PhoneAudioFile.TrimStartAndEnd();
			if (PhoneAudio.IsEmpty())
			{
				PhoneAudio = RowName.ToString() + TEXT(".mp3");
			}
		}

		const FString Payload = FString::Printf(TEXT("%s|%s|%.1f|%s|%s"), Code,
			*CNDialogue::Clean(SpeakerName.ToString()), Duration,
			*CNDialogue::Clean(PhoneAudio), *CNDialogue::Clean(Row.Subtitle.ToString()));
		Subsystem->PushEvent(FName("say"), Payload);
	}
}

void UCNDialogueSubsystem::FinishLine(bool bBroadcast)
{
	CurrentRow = NAME_None;
	CurrentPriority = 0;
	CurrentTimeLeft = 0.0f;
	bCurrentUsesRadio = false;
	LastLineEndedAt = GetNow();

	if (bBroadcast)
	{
		OnLineFinished.Broadcast();
	}
}

void UCNDialogueSubsystem::StopVoice()
{
	CutTimeLeft = 0.0f;
	if (VoiceComponent)
	{
		VoiceComponent->Stop();
		VoiceComponent = nullptr;
	}
}

void UCNDialogueSubsystem::CutWhisper()
{
	// Drop a queued Whisper line too: she is off the air.
	if (const FCNDialogueRow* Queued = FindRow(QueuedRow))
	{
		if (Queued->Speaker == ECNSpeaker::Whisper) QueuedRow = NAME_None;
	}

	if (CurrentRow.IsNone() || CurrentSpeaker != ECNSpeaker::Whisper) return;

	UE_LOG(LogCNDialogue, Log, TEXT("Dialogue: %s cut (blackout)"), *CurrentRow.ToString());

	// Radio: a burst of full static while it fades (works even if MS_RadioVoice has no Cut input).
	if (VoiceComponent)
	{
		if (bCurrentUsesRadio)
		{
			VoiceComponent->SetBoolParameter(CNDialogue::ParamCut, true);
			VoiceComponent->SetFloatParameter(CNDialogue::ParamStatic, 1.0f);
			VoiceComponent->SetFloatParameter(CNDialogue::ParamInterference, 1.0f);
		}
		VoiceComponent->FadeOut(CNDialogue::CutTail, 0.0f);
		CutTimeLeft = CNDialogue::CutTail + 0.05f;
	}

	FinishLine(true);
	if (UCNCompanionSubsystem* Subsystem = Companion.Get())
	{
		Subsystem->PushEvent(FName("say_cut"));
	}
}

void UCNDialogueSubsystem::StopDialogue()
{
	QueuedRow = NAME_None;
	StopVoice();
	if (!CurrentRow.IsNone())
	{
		FinishLine(true);
		if (UCNCompanionSubsystem* Subsystem = Companion.Get())
		{
			Subsystem->PushEvent(FName("say_cut"));
		}
	}
}

void UCNDialogueSubsystem::ResetDialogueHistory()
{
	LastPlayedAt.Reset();
	PlayedOnce.Reset();
}

// -------------------------------------------------------------------------------------------------
// Tick: line timing, radio parameters, built-in triggers
// -------------------------------------------------------------------------------------------------

void UCNDialogueSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const float Now = GetNow();

	if (LevelStartTimeLeft > 0.0f)
	{
		LevelStartTimeLeft -= DeltaTime;
		if (LevelStartTimeLeft <= 0.0f)
		{
			TriggerDialogue(CNDialogue::Tag(TEXT("Dialogue.Level.Start")));
		}
	}

	if (CutTimeLeft > 0.0f)
	{
		CutTimeLeft -= DeltaTime;
		if (CutTimeLeft <= 0.0f) StopVoice();
	}

	if (!CurrentRow.IsNone())
	{
		if (bCurrentUsesRadio && VoiceComponent)
		{
			VoiceComponent->SetFloatParameter(CNDialogue::ParamStatic, GetTrace() / 100.0f);
			VoiceComponent->SetFloatParameter(CNDialogue::ParamInterference, GetGoliathInterference());
		}

		CurrentTimeLeft -= DeltaTime;
		if (CurrentTimeLeft <= 0.0f)
		{
			// The queued line follows straight on (its Started replaces the subtitle), else hide it.
			const FName Next = QueuedRow;
			QueuedRow = NAME_None;
			const FCNDialogueRow* NextRow = FindRow(Next);
			const bool bPlayNext = NextRow && Now - QueuedAt <= QueueMaxWait && PassesConditions(Next, *NextRow);

			// The radio MetaSound may keep its noise bed running, so stop it with the line.
			if (bCurrentUsesRadio) StopVoice();
			FinishLine(!bPlayNext);
			if (bPlayNext) StartLine(Next, *NextRow);
		}
	}
	else if (!QueuedRow.IsNone() && Now - QueuedAt > QueueMaxWait)
	{
		QueuedRow = NAME_None;
	}

	// Dialogue.Player.HighBPM on the rising edge, with hysteresis.
	const float BPM = GetPlayerBPM();
	if (bHighBPMArmed && BPM >= HighBPMThreshold)
	{
		bHighBPMArmed = false;
		TriggerDialogue(CNDialogue::Tag(TEXT("Dialogue.Player.HighBPM")));
	}
	else if (!bHighBPMArmed && BPM < HighBPMRearm)
	{
		bHighBPMArmed = true;
	}

	// Dialogue.Ambient.Idle after a long quiet stretch (checked once per IdleSeconds).
	if (CurrentRow.IsNone() && IdleSeconds > 0.0f && Now - LastLineEndedAt >= IdleSeconds)
	{
		LastLineEndedAt = Now;
		if (!IsAnyEnemyAlerted())
		{
			TriggerDialogue(CNDialogue::Tag(TEXT("Dialogue.Ambient.Idle")));
		}
	}
}

// -------------------------------------------------------------------------------------------------
// Phone companion events -> Dialogue.Event.<type>
// -------------------------------------------------------------------------------------------------

void UCNDialogueSubsystem::HandleCompanionEvent(FName Type, const FString& Text, AActor* Subject)
{
	const FString TypeString = Type.ToString();
	if (TypeString.StartsWith(TEXT("say"))) return; // our own subtitles

	// Cut Whisper before picking, so a Kaelen line ("Whisper? ...") can answer the blackout.
	if (Type == FName("blackout_start"))
	{
		CutWhisper();
	}

	FGameplayTag Trigger;
	if (CNDialogue::IsTagWord(Text))
	{
		Trigger = FGameplayTag::RequestGameplayTag(FName(*FString::Printf(TEXT("Dialogue.Event.%s.%s"), *TypeString, *Text)), false);
	}
	if (!Trigger.IsValid())
	{
		Trigger = FGameplayTag::RequestGameplayTag(FName(*(FString(TEXT("Dialogue.Event.")) + TypeString)), false);
	}
	if (Trigger.IsValid())
	{
		TriggerDialogue(Trigger);
	}
}

// -------------------------------------------------------------------------------------------------
// World queries
// -------------------------------------------------------------------------------------------------

APawn* UCNDialogueSubsystem::GetPlayerPawn() const
{
	return UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
}

UCNWhisperOpsComponent* UCNDialogueSubsystem::GetWhisperOps() const
{
	const APawn* Pawn = GetPlayerPawn();
	return Pawn ? Pawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
}

float UCNDialogueSubsystem::GetPlayerBPM() const
{
	const APawn* Pawn = GetPlayerPawn();
	const UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
	return Bio ? Bio->CurrentBPM : 70.0f;
}

float UCNDialogueSubsystem::GetTrace() const
{
	const UCNWhisperOpsComponent* Ops = GetWhisperOps();
	return Ops ? Ops->GetTrace() : 0.0f;
}

bool UCNDialogueSubsystem::IsWhisperBlackedOut() const
{
	const UCNWhisperOpsComponent* Ops = GetWhisperOps();
	return Ops && Ops->GetLinkState() == ECNWhisperLinkState::Blackout;
}

bool UCNDialogueSubsystem::IsAnyEnemyAlerted() const
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AStateAIController> It(World); It; ++It)
		{
			const AStateAIController* Controller = *It;
			if (Controller && Controller->TargetPlayer && Controller->GetPawn() && !Controller->IsPawnIncapacitated())
			{
				return true;
			}
		}
	}
	return false;
}

float UCNDialogueSubsystem::GetGoliathInterference() const
{
	UWorld* World = GetWorld();
	const APawn* Player = GetPlayerPawn();
	if (!World || !Player || InterferenceRange <= 0.0f) return 0.0f;

	float Nearest = TNumericLimits<float>::Max();
	for (TActorIterator<AStateAIController> It(World); It; ++It)
	{
		const AStateAIController* Controller = *It;
		const APawn* Enemy = Controller ? Controller->GetPawn() : nullptr;
		if (!Enemy || Controller->EnemyArchetype != EEnemyArchetype::HeavyGoliath) continue;

		Nearest = FMath::Min(Nearest, static_cast<float>(FVector::Dist(Enemy->GetActorLocation(), Player->GetActorLocation())));
	}
	return Nearest < InterferenceRange ? 1.0f - Nearest / InterferenceRange : 0.0f;
}

#undef LOCTEXT_NAMESPACE
