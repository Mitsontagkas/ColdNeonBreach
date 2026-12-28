// Cold Neon: Breach - Enforcer interrogation (vertical slice build order, S3).

#include "CNInterrogationSubsystem.h"
#include "BiometricsComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CNCheckpointSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Sound/SoundBase.h"
#include "StateAIController.h"
#include "TacticalComponent.h"

#define LOCTEXT_NAMESPACE "ColdNeonInterrogation"

namespace CNInterrogationUtil
{
	constexpr float InputLockSeconds = 0.5f;
	constexpr float ThawSeconds = 2.0f;

	/** The Enforcer waits this long after the voice, and never longer than the maximum for the voice itself. */
	constexpr float PauseAfterVoice = 0.3f;
	constexpr float MaxVoiceSeconds = 6.0f;

	constexpr float BlendInSeconds = 0.5f;
	constexpr float BlendOutSeconds = 0.4f;

	/** Space kept between the camera and the player, who stands behind it. */
	constexpr float CameraToPlayer = 60.0f;
	constexpr float MinCameraToFace = 40.0f;

	/** The camera stands a little to the side, so it is not a flat front view. */
	constexpr float CameraSideOffset = 20.0f;
}

// -------------------------------------------------------------------------------------------------
// Subsystem
// -------------------------------------------------------------------------------------------------

UCNInterrogationSubsystem* UCNInterrogationSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		return World->GetSubsystem<UCNInterrogationSubsystem>();
	}
	return nullptr;
}

bool UCNInterrogationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UCNInterrogationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCNInterrogationSubsystem, STATGROUP_Tickables);
}

// -------------------------------------------------------------------------------------------------
// Conversation
// -------------------------------------------------------------------------------------------------

bool UCNInterrogationSubsystem::CanStart(const APawn* InSuspect) const
{
	if (bActive || !InSuspect || GetWorld()->GetTimeSeconds() < NextAllowedTime) return false;

	const UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(InSuspect);
	if (!Suspicion || Suspicion->IsAlerted() || !Suspicion->IsWatched()) return false;

	const UBiometricsComponent* Bio = InSuspect->FindComponentByClass<UBiometricsComponent>();
	return Bio && !Bio->bHasPassedOut && !Bio->bIsHiding && Cast<APlayerController>(InSuspect->GetController()) != nullptr;
}

bool UCNInterrogationSubsystem::StartInterrogation(UCNInterrogatorComponent* InInterrogator, AStateAIController* InController, APawn* InSuspect)
{
	if (!InInterrogator || !InController || !CanStart(InSuspect)) return false;

	InInterrogator->GetQuestionRows(Rows);
	if (Rows.Num() == 0)
	{
		UE_LOG(LogCNAI, Warning, TEXT("Interrogation: %s has no valid row in Questions"), *GetNameSafe(InController->GetPawn()));
		NextAllowedTime = GetWorld()->GetTimeSeconds() + InInterrogator->CooldownSeconds;
		return false;
	}

	Interrogator = InInterrogator;
	InterrogatorAI = InController;
	Suspect = InSuspect;
	SuspectPC = Cast<APlayerController>(InSuspect->GetController());
	SuspectBio = InSuspect->FindComponentByClass<UBiometricsComponent>();
	SuspectSuspicion = UCNSuspicionComponent::FindOn(InSuspect);
	bActive = true;
	SpokenAnswer = 0;
	ThawLeft = 0.0f;

	// Set before StopMovement, which can fire OnMoveCompleted at once.
	InController->bInterrogating = true;
	InController->StopMovement();

	// The player: hands off everything except breathing.
	if (UTacticalComponent* Tactical = InSuspect->FindComponentByClass<UTacticalComponent>())
	{
		Tactical->StopInteract();
		if (SuspectBio->bIsHacking) Tactical->StopHacking();
	}
	SuspectBio->bIsInterrogated = true;
	SuspectSuspicion->SetFrozen(true);
	SuspectPC->SetIgnoreMoveInput(true);
	SuspectPC->SetIgnoreLookInput(true);

	StartCloseUp();

	UE_LOG(LogCNAI, Log, TEXT("Interrogation: %s stops the player at %.0f BPM, %d question(s), limit %.0f BPM"),
		*GetNameSafe(InController->GetPawn()), SuspectBio->CurrentBPM, Rows.Num(), InInterrogator->MaxBPM);

	AskQuestion(0);
	return true;
}

void UCNInterrogationSubsystem::AskQuestion(int32 Index)
{
	QuestionIndex = Index;
	const FCNInterrogationRow& Row = Rows[Index];

	// Shuffled, so the key is not worth remembering after a retry.
	struct FShownAnswer
	{
		FText Text;
		USoundBase* Voice = nullptr;
		bool bCorrect = false;
	};
	TArray<FShownAnswer> Shown;
	const FText* RowAnswers[] = { &Row.Answer1, &Row.Answer2, &Row.Answer3 };
	USoundBase* const RowVoices[] = { Row.Voice1.Get(), Row.Voice2.Get(), Row.Voice3.Get() };
	const int32 CorrectNumber = FMath::Clamp(Row.CorrectAnswer, 1, 3);
	for (int32 i = 0; i < 3; ++i)
	{
		if (RowAnswers[i]->IsEmpty()) continue;
		FShownAnswer& Entry = Shown.AddDefaulted_GetRef();
		Entry.Text = *RowAnswers[i];
		Entry.Voice = RowVoices[i];
		Entry.bCorrect = (i + 1 == CorrectNumber);
	}
	for (int32 i = Shown.Num() - 1; i > 0; --i)
	{
		Shown.Swap(i, FMath::RandRange(0, i));
	}

	ShownAnswers.Reset();
	ShownVoices.Reset();
	ShownCorrect = 0;
	for (int32 i = 0; i < 3; ++i)
	{
		const bool bExists = Shown.IsValidIndex(i);
		ShownAnswers.Add(bExists ? Shown[i].Text : FText::GetEmpty());
		ShownVoices.Add(bExists ? Shown[i].Voice : nullptr);
		if (bExists && Shown[i].bCorrect) ShownCorrect = i + 1;
	}
	if (ShownCorrect == 0)
	{
		UE_LOG(LogCNAI, Warning, TEXT("Interrogation: question '%s' points to an empty answer, nobody can pass it"), *Row.Question.ToString());
	}

	TimeLeft = Interrogator->AnswerSeconds;
	InputLockLeft = CNInterrogationUtil::InputLockSeconds;

	UE_LOG(LogCNAI, Log, TEXT("Interrogation: question %d/%d '%s', right key %d"), Index + 1, Rows.Num(), *Row.Question.ToString(), ShownCorrect);
	InterrogatorAI->TriggerPawnCombatEvent(FName("OnInterrogationQuestion"));
	BroadcastQuestion();
}

void UCNInterrogationSubsystem::BroadcastQuestion() const
{
	const UCNInterrogatorComponent* Source = Interrogator.Get();
	if (!Source || !Rows.IsValidIndex(QuestionIndex)) return;

	OnInterrogationUpdated.Broadcast(true, Rows[QuestionIndex].Question, ShownAnswers,
		FMath::Clamp(TimeLeft / FMath::Max(Source->AnswerSeconds, 0.1f), 0.0f, 1.0f), Source->MaxBPM, Source->bShowCodexHint && !bPassedOnce);
}

void UCNInterrogationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bActive)
	{
		if (ThawLeft > 0.0f)
		{
			ThawLeft -= DeltaTime;
			if (ThawLeft <= 0.0f && SuspectSuspicion.IsValid())
			{
				SuspectSuspicion->SetFrozen(false);
			}
		}
		return;
	}

	const AStateAIController* AI = InterrogatorAI.Get();
	if (!Interrogator.IsValid() || !AI || !AI->GetPawn() || !Suspect.IsValid() || !SuspectBio.IsValid()
		|| !AI->bSuspectAttention || AI->TargetPlayer != nullptr || SuspectBio->bHasPassedOut)
	{
		UE_LOG(LogCNAI, Log, TEXT("Interrogation: cut short"));
		EndInterrogation(true);
		return;
	}

	if (SpokenAnswer > 0)
	{
		SpeakTimeLeft -= DeltaTime;
		if (SpeakTimeLeft <= 0.0f)
		{
			const int32 Answer = SpokenAnswer;
			SpokenAnswer = 0;
			ResolveAnswer(Answer, SpokenBPM);
		}
		return;
	}

	InputLockLeft = FMath::Max(0.0f, InputLockLeft - DeltaTime);
	TimeLeft -= DeltaTime;
	if (TimeLeft <= 0.0f)
	{
		Arrest(LOCTEXT("NoAnswer", "NO ANSWER. YOU ARE UNDER ARREST"), TEXT("no answer"));
		return;
	}
	BroadcastQuestion();
}

void UCNInterrogationSubsystem::SubmitAnswer(int32 AnswerNumber)
{
	if (!bActive || SpokenAnswer > 0 || InputLockLeft > 0.0f || !Interrogator.IsValid() || !InterrogatorAI.IsValid() || !SuspectBio.IsValid()) return;
	if (!ShownAnswers.IsValidIndex(AnswerNumber - 1) || ShownAnswers[AnswerNumber - 1].IsEmpty()) return;

	const float BPM = SuspectBio->CurrentBPM;
	UE_LOG(LogCNAI, Log, TEXT("Interrogation: answer %d (right one %d) at %.0f BPM, limit %.0f"), AnswerNumber, ShownCorrect, BPM, Interrogator->MaxBPM);

	if (USoundBase* Voice = ShownVoices[AnswerNumber - 1])
	{
		SpeakAnswer(AnswerNumber, BPM, Voice);
	}
	else
	{
		ResolveAnswer(AnswerNumber, BPM);
	}
}

void UCNInterrogationSubsystem::SpeakAnswer(int32 AnswerNumber, float BPM, USoundBase* Voice)
{
	SpokenAnswer = AnswerNumber;
	SpokenBPM = BPM;
	// A looping sound reports a huge duration.
	SpeakTimeLeft = FMath::Clamp(Voice->GetDuration(), 0.0f, CNInterrogationUtil::MaxVoiceSeconds) + CNInterrogationUtil::PauseAfterVoice;
	AnswerVoice = UGameplayStatics::SpawnSound2D(this, Voice);

	// The question panel goes away, the spoken line stays as a subtitle.
	OnInterrogationUpdated.Broadcast(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
	UCNMessageSubsystem::SendHUD(this, ShownAnswers[AnswerNumber - 1], ECNMessageSeverity::Info, SpeakTimeLeft);
}

void UCNInterrogationSubsystem::ResolveAnswer(int32 AnswerNumber, float BPM)
{
	if (AnswerNumber != ShownCorrect)
	{
		Arrest(LOCTEXT("WrongAnswer", "WRONG ANSWER. YOU ARE UNDER ARREST"), TEXT("wrong answer"));
	}
	else if (BPM >= Interrogator->MaxBPM)
	{
		Arrest(FText::Format(LOCTEXT("HighPulse", "PULSE {0} BPM: YOU ARE LYING"), FMath::RoundToInt(BPM)), TEXT("pulse too high"));
	}
	else if (Rows.IsValidIndex(QuestionIndex + 1))
	{
		AskQuestion(QuestionIndex + 1);
	}
	else
	{
		Pass();
	}
}

void UCNInterrogationSubsystem::Pass()
{
	UE_LOG(LogCNAI, Log, TEXT("Interrogation: passed, no new one for %.0f s"), Interrogator->CooldownSeconds);

	bPassedOnce = true;
	NextAllowedTime = GetWorld()->GetTimeSeconds() + Interrogator->CooldownSeconds;
	InterrogatorAI->TriggerPawnCombatEvent(FName("OnInterrogationPassed"));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Passed", "CLEARED. MOVE ALONG"), ECNMessageSeverity::Success, 3.0f);

	EndInterrogation(true);

	// Calm sends every Enforcer that was staring back to its patrol.
	if (SuspectSuspicion.IsValid())
	{
		SuspectSuspicion->SetSuspicion(0.0f);
		SuspectSuspicion->SetFrozen(true);
		ThawLeft = CNInterrogationUtil::ThawSeconds;
	}
	OnInterrogationFinished.Broadcast(true);
}

void UCNInterrogationSubsystem::Arrest(const FText& HUDReason, const TCHAR* LogReason)
{
	UE_LOG(LogCNAI, Log, TEXT("Interrogation: failed (%s)"), LogReason);

	AStateAIController* AI = InterrogatorAI.Get();
	const float Cooldown = Interrogator.IsValid() ? Interrogator->CooldownSeconds : 0.0f;

	UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this);
	const bool bArrested = Checkpoints && Checkpoints->TriggerFail(ECNFailState::Arrest, AI ? AI->GetPawn() : nullptr);
	UCNMessageSubsystem::SendHUD(this, HUDReason, ECNMessageSeverity::Alert, 4.0f);

	EndInterrogation(!bArrested);

	if (bArrested)
	{
		if (AI) AI->TriggerPawnCombatEvent(FName("OnArrest"));
	}
	else
	{
		// God mode: nothing ends, so do not ask again at once.
		NextAllowedTime = GetWorld()->GetTimeSeconds() + Cooldown;
		if (SuspectSuspicion.IsValid()) SuspectSuspicion->SetSuspicion(0.0f);
	}
	OnInterrogationFinished.Broadcast(false);
}

void UCNInterrogationSubsystem::EndInterrogation(bool bRestoreCamera)
{
	bActive = false;
	SpokenAnswer = 0;

	// Still playing only when the conversation is cut short.
	if (UAudioComponent* Voice = AnswerVoice.Get()) Voice->Stop();
	AnswerVoice.Reset();

	if (AStateAIController* AI = InterrogatorAI.Get()) AI->bInterrogating = false;
	if (SuspectBio.IsValid()) SuspectBio->bIsInterrogated = false;
	if (SuspectSuspicion.IsValid()) SuspectSuspicion->SetFrozen(false);
	if (APlayerController* PC = SuspectPC.Get())
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
	}
	if (bRestoreCamera)
	{
		StopCloseUp();

		// While it was asking, the Enforcer ignored losing sight of the player. Perception reports only changes, so check now.
		AStateAIController* AI = InterrogatorAI.Get();
		if (AI && AI->AIPerceptionComp && Suspect.IsValid()
			&& !AI->AIPerceptionComp->HasActiveStimulus(*Suspect, UAISense::GetSenseID<UAISense_Sight>()))
		{
			AI->StopWatchingSuspect(true);
		}
	}

	OnInterrogationUpdated.Broadcast(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
}

// -------------------------------------------------------------------------------------------------
// Close-up
// -------------------------------------------------------------------------------------------------

void UCNInterrogationSubsystem::StartCloseUp()
{
	if (!Interrogator->bCloseUp) return;

	const FVector Face = Interrogator->GetFaceLocation();
	const FVector ToPlayer = Suspect->GetActorLocation() - Face;
	const FVector Direction = ToPlayer.GetSafeNormal2D();
	if (Direction.IsNearlyZero()) return;

	const float RoomLeft = static_cast<float>(ToPlayer.Size2D()) - CNInterrogationUtil::CameraToPlayer;
	const float Distance = FMath::Max(CNInterrogationUtil::MinCameraToFace, FMath::Min(Interrogator->CloseUpDistance, RoomLeft));
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction) * CNInterrogationUtil::CameraSideOffset;
	const FVector Location = Face + Direction * Distance + Side;

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(Location, (Face - Location).Rotation(), SpawnParams);
	if (!Camera) return;

	Camera->GetCameraComponent()->SetFieldOfView(Interrogator->CloseUpFOV);
	Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
	CloseUpCamera = Camera;
	SuspectPC->SetViewTargetWithBlend(Camera, CNInterrogationUtil::BlendInSeconds, VTBlend_Cubic);
}

void UCNInterrogationSubsystem::StopCloseUp()
{
	ACameraActor* Camera = CloseUpCamera.Get();
	CloseUpCamera.Reset();
	if (!Camera) return;

	if (SuspectPC.IsValid() && Suspect.IsValid())
	{
		SuspectPC->SetViewTargetWithBlend(Suspect.Get(), CNInterrogationUtil::BlendOutSeconds, VTBlend_Cubic);
	}
	// The blend still reads the old camera.
	Camera->SetLifeSpan(CNInterrogationUtil::BlendOutSeconds + 1.0f);
}

#undef LOCTEXT_NAMESPACE
