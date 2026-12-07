// Fill out your copyright notice in the Description page of Project Settings.


#include "BiometricsHUDWidget.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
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
	return PlayerBiometrics && PlayerTactical && MessageSubsystem;
}

void UBiometricsHUDWidget::TryBind()
{
	TryBindToPlayerComponents();
	TryBindToMessageSubsystem();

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
	if (PlayerBiometrics && PlayerTactical) return;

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

			// Push the current/default state so the Blueprint can initialise its widgets.
			HandleAmmoChanged(PlayerTactical->CurrentAmmo, PlayerTactical->MaxAmmo);
			HandleEMPCountChanged(PlayerTactical->EMPChips);
			HandleInteractionPromptChanged(false, FText::GetEmpty());
			HandleHackMinigameUpdated(false, FText::GetEmpty(), TArray<int32>(), 0);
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
	}
	PlayerTactical = nullptr;

	if (IsValid(MessageSubsystem))
	{
		MessageSubsystem->OnHUDMessage.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
	}
	MessageSubsystem = nullptr;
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

void UBiometricsHUDWidget::HandleHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration)
{
	BP_OnHUDMessage(Message, Severity, Duration);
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
