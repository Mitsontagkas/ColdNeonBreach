// Fill out your copyright notice in the Description page of Project Settings.


#include "BiometricsHUDWidget.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
#include "CNCompanionSubsystem.h"
#include "CNDialogueSubsystem.h"
#include "CNInterrogationSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

void UBiometricsHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	TryBind();

	// The pawn or its components may not exist yet (e.g. widget created before possession).
	// Retry on a light timer instead of ticking the whole widget every frame.
	if (!IsFullyBound())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(BindRetryTimer, this, &UBiometricsHUDWidget::TryBind, BindRetryInterval, true);
		}
	}
}

void UBiometricsHUDWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BindRetryTimer);
	}

	UnbindAll();

	Super::NativeDestruct();
}

bool UBiometricsHUDWidget::IsFullyBound() const
{
	return PlayerBiometrics && PlayerTactical && MessageSubsystem && CompanionSubsystem && DialogueSubsystem && CheckpointSubsystem;
}

void UBiometricsHUDWidget::TryBind()
{
	TryBindToPlayerComponents();
	TryBindToMessageSubsystem();
	TryBindToCompanionSubsystem();
	TryBindToDialogueSubsystem();
	TryBindToCheckpointSubsystem();
	TryBindToInterrogationSubsystem();

	if (IsFullyBound())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(BindRetryTimer);
		}
	}
}

void UBiometricsHUDWidget::TryBindToPlayerComponents()
{
	if (PlayerBiometrics && PlayerTactical && PlayerSuspicion) return;

	APawn* PlayerPawn = GetOwningPlayerPawn();
	if (!PlayerPawn)
	{
		PlayerPawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	}
	if (!PlayerPawn) return;

	if (!PlayerBiometrics)
	{
		PlayerBiometrics = PlayerPawn->FindComponentByClass<UBiometricsComponent>();
		if (PlayerBiometrics)
		{
			PlayerBiometrics->OnBPMChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleBPMChanged);
			PlayerBiometrics->OnPlayerPassedOut.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandlePlayerPassedOut);

			// Push the current state so the Blueprint can initialise its widgets.
			HandleBPMChanged(PlayerBiometrics->CurrentBPM, PlayerBiometrics->bIsExhausted);
		}
	}

	if (!PlayerTactical)
	{
		PlayerTactical = PlayerPawn->FindComponentByClass<UTacticalComponent>();
		if (PlayerTactical)
		{
			PlayerTactical->OnInteractionPromptChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleInteractionPromptChanged);
			PlayerTactical->OnAmmoChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleAmmoChanged);
			PlayerTactical->OnEMPCountChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleEMPCountChanged);
			PlayerTactical->OnHackMinigameUpdated.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleHackMinigameUpdated);
			PlayerTactical->OnExtractionUpdated.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleExtractionUpdated);

			// Push the current/default state so the Blueprint can initialise its widgets.
			HandleAmmoChanged(PlayerTactical->CurrentAmmo, PlayerTactical->MaxAmmo);
			HandleEMPCountChanged(PlayerTactical->EMPChips);
			HandleInteractionPromptChanged(false, FText::GetEmpty());
			HandleHackMinigameUpdated(false, FText::GetEmpty(), TArray<int32>(), 0);
			HandleExtractionUpdated(false, 0.0f);
		}
	}

	// Optional: not part of IsFullyBound, so a pawn without the component does not keep the retry timer alive.
	if (!PlayerSuspicion)
	{
		PlayerSuspicion = PlayerPawn->FindComponentByClass<UCNSuspicionComponent>();
		if (PlayerSuspicion)
		{
			PlayerSuspicion->OnSuspicionChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleSuspicionChanged);
			PlayerSuspicion->OnWatchedChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleWatchedChanged);

			HandleSuspicionChanged(PlayerSuspicion->GetSuspicion(), PlayerSuspicion->GetLevel());
			HandleWatchedChanged(PlayerSuspicion->IsWatched());
		}
	}
}

void UBiometricsHUDWidget::TryBindToMessageSubsystem()
{
	if (MessageSubsystem) return;

	MessageSubsystem = UCNMessageSubsystem::Get(this);
	if (MessageSubsystem)
	{
		MessageSubsystem->OnHUDMessage.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
	}
}

void UBiometricsHUDWidget::TryBindToCompanionSubsystem()
{
	if (CompanionSubsystem) return;

	CompanionSubsystem = UCNCompanionSubsystem::Get(this);
	if (CompanionSubsystem)
	{
		CompanionSubsystem->OnCompanionStatusChanged.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleCompanionStatusChanged);

		// Push the current status so the Blueprint can show the URL and pairing code.
		HandleCompanionStatusChanged(CompanionSubsystem->IsListening(), CompanionSubsystem->GetCompanionUrl(),
			CompanionSubsystem->GetPairCode(), CompanionSubsystem->IsPhoneConnected());
	}
}

void UBiometricsHUDWidget::TryBindToDialogueSubsystem()
{
	if (DialogueSubsystem) return;

	DialogueSubsystem = UCNDialogueSubsystem::Get(this);
	if (DialogueSubsystem)
	{
		DialogueSubsystem->OnLineStarted.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleDialogueLineStarted);
		DialogueSubsystem->OnLineFinished.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleDialogueLineFinished);
	}
}

void UBiometricsHUDWidget::TryBindToCheckpointSubsystem()
{
	if (CheckpointSubsystem) return;

	CheckpointSubsystem = UCNCheckpointSubsystem::Get(this);
	if (CheckpointSubsystem)
	{
		CheckpointSubsystem->OnFailStateTriggered.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleFailState);
	}
}

void UBiometricsHUDWidget::TryBindToInterrogationSubsystem()
{
	if (InterrogationSubsystem) return;

	InterrogationSubsystem = UCNInterrogationSubsystem::Get(this);
	if (InterrogationSubsystem)
	{
		InterrogationSubsystem->OnInterrogationUpdated.AddUniqueDynamic(this, &UBiometricsHUDWidget::HandleInterrogationUpdated);

		// Push the idle state so the Blueprint can hide its panel.
		HandleInterrogationUpdated(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
	}
}

void UBiometricsHUDWidget::UnbindAll()
{
	if (IsValid(PlayerBiometrics))
	{
		PlayerBiometrics->OnBPMChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleBPMChanged);
		PlayerBiometrics->OnPlayerPassedOut.RemoveDynamic(this, &UBiometricsHUDWidget::HandlePlayerPassedOut);
	}
	PlayerBiometrics = nullptr;

	if (IsValid(PlayerTactical))
	{
		PlayerTactical->OnInteractionPromptChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleInteractionPromptChanged);
		PlayerTactical->OnAmmoChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleAmmoChanged);
		PlayerTactical->OnEMPCountChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleEMPCountChanged);
		PlayerTactical->OnHackMinigameUpdated.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHackMinigameUpdated);
		PlayerTactical->OnExtractionUpdated.RemoveDynamic(this, &UBiometricsHUDWidget::HandleExtractionUpdated);
	}
	PlayerTactical = nullptr;

	if (IsValid(PlayerSuspicion))
	{
		PlayerSuspicion->OnSuspicionChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleSuspicionChanged);
		PlayerSuspicion->OnWatchedChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleWatchedChanged);
	}
	PlayerSuspicion = nullptr;

	if (IsValid(MessageSubsystem))
	{
		MessageSubsystem->OnHUDMessage.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
	}
	MessageSubsystem = nullptr;

	if (IsValid(CompanionSubsystem))
	{
		CompanionSubsystem->OnCompanionStatusChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleCompanionStatusChanged);
	}
	CompanionSubsystem = nullptr;

	if (IsValid(DialogueSubsystem))
	{
		DialogueSubsystem->OnLineStarted.RemoveDynamic(this, &UBiometricsHUDWidget::HandleDialogueLineStarted);
		DialogueSubsystem->OnLineFinished.RemoveDynamic(this, &UBiometricsHUDWidget::HandleDialogueLineFinished);
	}
	DialogueSubsystem = nullptr;

	if (IsValid(CheckpointSubsystem))
	{
		CheckpointSubsystem->OnFailStateTriggered.RemoveDynamic(this, &UBiometricsHUDWidget::HandleFailState);
	}
	CheckpointSubsystem = nullptr;

	if (IsValid(InterrogationSubsystem))
	{
		InterrogationSubsystem->OnInterrogationUpdated.RemoveDynamic(this, &UBiometricsHUDWidget::HandleInterrogationUpdated);
	}
	InterrogationSubsystem = nullptr;
}

// -------------------------------------------------------------------------------------------------
// Delegate handlers: forward only, no presentation logic here.
// -------------------------------------------------------------------------------------------------

void UBiometricsHUDWidget::HandleBPMChanged(float NewBPM, bool bExhausted)
{
	const bool bCalibrating = PlayerBiometrics && PlayerBiometrics->bIsCalibrating;
	const bool bHoldingBreath = PlayerBiometrics && PlayerBiometrics->bIsHoldingBreath;
	BP_OnBPMUpdated(NewBPM, bExhausted, bCalibrating, bHoldingBreath);
}

void UBiometricsHUDWidget::HandlePlayerPassedOut()
{
	BP_OnPlayerPassedOut();
}

void UBiometricsHUDWidget::HandleFailState(ECNFailState Cause, FText Title, FText Subtitle, int32 FailCount)
{
	BP_OnFailState(Cause, Title, Subtitle, FailCount);
}

void UBiometricsHUDWidget::HandleSuspicionChanged(float Suspicion, ECNSuspicionLevel Level)
{
	BP_OnSuspicionChanged(Suspicion, Level);
}

void UBiometricsHUDWidget::HandleWatchedChanged(bool bWatched)
{
	BP_OnWatchedChanged(bWatched);
}

void UBiometricsHUDWidget::HandleInterrogationUpdated(bool bIsActive, FText Question, const TArray<FText>& Answers, float TimeFraction, float MaxBPM, bool bShowCodexHint)
{
	BP_OnInterrogationUpdated(bIsActive, Question, Answers, TimeFraction, MaxBPM, bShowCodexHint);
}

void UBiometricsHUDWidget::HandleInteractionPromptChanged(bool bCanInteract, FText PromptText)
{
	BP_OnInteractionPromptChanged(bCanInteract, PromptText);
}

void UBiometricsHUDWidget::HandleAmmoChanged(int32 CurrentAmmo, int32 MaxAmmo)
{
	BP_OnAmmoUpdated(CurrentAmmo, MaxAmmo);
}

void UBiometricsHUDWidget::HandleEMPCountChanged(int32 NewEMPCount)
{
	BP_OnEMPUpdated(NewEMPCount);
}

void UBiometricsHUDWidget::HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex)
{
	BP_OnHackMinigameUpdated(bIsActive, ProtocolTitle, TargetSequence, CurrentStepIndex);
}

void UBiometricsHUDWidget::HandleExtractionUpdated(bool bIsActive, float Progress)
{
	BP_OnExtractionUpdated(bIsActive, Progress);
}

void UBiometricsHUDWidget::HandleHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration)
{
	BP_OnHUDMessage(Message, Severity, Duration);
}

void UBiometricsHUDWidget::HandleCompanionStatusChanged(bool bListening, FText Url, FText PairCode, bool bPhoneConnected)
{
	BP_OnCompanionStatusChanged(bListening, Url, PairCode, bPhoneConnected);
}

void UBiometricsHUDWidget::HandleDialogueLineStarted(ECNSpeaker Speaker, FText SpeakerName, FText Text, float Duration)
{
	BP_OnDialogueLine(Speaker, SpeakerName, Text, Duration);
}

void UBiometricsHUDWidget::HandleDialogueLineFinished()
{
	BP_OnDialogueLineFinished();
}

// -------------------------------------------------------------------------------------------------
// Actions
// -------------------------------------------------------------------------------------------------

void UBiometricsHUDWidget::RestartCurrentLevel()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->bShowMouseCursor = false;
		FInputModeGameOnly GameInputMode;
		PC->SetInputMode(GameInputMode);
	}

	const FString LevelName = UGameplayStatics::GetCurrentLevelName(GetWorld(), true);
	UGameplayStatics::OpenLevel(GetWorld(), FName(*LevelName));
}
