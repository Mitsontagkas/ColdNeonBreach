// Fill out your copyright notice in the Description page of Project Settings.


#include "BiometricsHUDWidget.h"
#include "BiometricsComponent.h"
#include "TacticalComponent.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "Styling/SlateColor.h"
#include "TimerManager.h"

void UBiometricsHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (Panel_Blackout) Panel_Blackout->SetVisibility(ESlateVisibility::Hidden);
	if (Panel_HackMinigame) Panel_HackMinigame->SetVisibility(ESlateVisibility::Hidden);
	if (Txt_InteractionPrompt) Txt_InteractionPrompt->SetVisibility(ESlateVisibility::Hidden);
	if (Img_StressVignette) Img_StressVignette->SetRenderOpacity(0.0f);
	if (Txt_Notification) Txt_Notification->SetVisibility(ESlateVisibility::Hidden);

	if (Btn_Restart)
	{
		Btn_Restart->OnClicked.RemoveDynamic(this, &UBiometricsHUDWidget::HandleRestartClicked);
		Btn_Restart->OnClicked.AddDynamic(this, &UBiometricsHUDWidget::HandleRestartClicked);
	}

	TryBindToPlayerComponents();
	TryBindToMessageSubsystem();
}

void UBiometricsHUDWidget::NativeDestruct()
{
	if (MessageSubsystem)
	{
		MessageSubsystem->OnHUDMessage.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
		MessageSubsystem = nullptr;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NotificationHideTimer);
	}

	Super::NativeDestruct();
}

void UBiometricsHUDWidget::TryBindToMessageSubsystem()
{
	if (MessageSubsystem) return;

	MessageSubsystem = UCNMessageSubsystem::Get(this);
	if (MessageSubsystem)
	{
		MessageSubsystem->OnHUDMessage.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
		MessageSubsystem->OnHUDMessage.AddDynamic(this, &UBiometricsHUDWidget::HandleHUDMessage);
	}
}

void UBiometricsHUDWidget::HandleHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration)
{
	if (Txt_Notification)
	{
		FLinearColor Color = InfoColor;
		switch (Severity)
		{
		case ECNMessageSeverity::Success: Color = SuccessColor; break;
		case ECNMessageSeverity::Warning: Color = WarningColor; break;
		case ECNMessageSeverity::Alert:   Color = AlertColor;   break;
		default: break;
		}

		Txt_Notification->SetText(Message);
		Txt_Notification->SetColorAndOpacity(FSlateColor(Color));
		Txt_Notification->SetVisibility(ESlateVisibility::HitTestInvisible);

		// Newest message wins: restart the hide timer.
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(NotificationHideTimer, this, &UBiometricsHUDWidget::HideNotification, Duration, false);
		}
	}

	BP_OnHUDMessage(Message, Severity, Duration);
}

void UBiometricsHUDWidget::HideNotification()
{
	if (Txt_Notification)
	{
		Txt_Notification->SetVisibility(ESlateVisibility::Hidden);
	}
}

void UBiometricsHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!PlayerBiometrics || !PlayerTactical)
	{
		TryBindToPlayerComponents();
	}

	if (!MessageSubsystem)
	{
		TryBindToMessageSubsystem();
	}
}

void UBiometricsHUDWidget::TryBindToPlayerComponents()
{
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
			PlayerBiometrics->OnBPMChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleBPMChanged);
			PlayerBiometrics->OnBPMChanged.AddDynamic(this, &UBiometricsHUDWidget::HandleBPMChanged);

			PlayerBiometrics->OnPlayerPassedOut.RemoveDynamic(this, &UBiometricsHUDWidget::HandlePlayerPassedOut);
			PlayerBiometrics->OnPlayerPassedOut.AddDynamic(this, &UBiometricsHUDWidget::HandlePlayerPassedOut);

			HandleBPMChanged(PlayerBiometrics->CurrentBPM, PlayerBiometrics->bIsExhausted);
		}
	}

	if (!PlayerTactical)
	{
		PlayerTactical = PlayerPawn->FindComponentByClass<UTacticalComponent>();
		if (PlayerTactical)
		{
			PlayerTactical->OnInteractionPromptChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleInteractionPromptChanged);
			PlayerTactical->OnInteractionPromptChanged.AddDynamic(this, &UBiometricsHUDWidget::HandleInteractionPromptChanged);

			PlayerTactical->OnAmmoChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleAmmoChanged);
			PlayerTactical->OnAmmoChanged.AddDynamic(this, &UBiometricsHUDWidget::HandleAmmoChanged);

			PlayerTactical->OnEMPCountChanged.RemoveDynamic(this, &UBiometricsHUDWidget::HandleEMPCountChanged);
			PlayerTactical->OnEMPCountChanged.AddDynamic(this, &UBiometricsHUDWidget::HandleEMPCountChanged);

			PlayerTactical->OnHackMinigameUpdated.RemoveDynamic(this, &UBiometricsHUDWidget::HandleHackMinigameUpdated);
			PlayerTactical->OnHackMinigameUpdated.AddDynamic(this, &UBiometricsHUDWidget::HandleHackMinigameUpdated);

			HandleAmmoChanged(PlayerTactical->CurrentAmmo, PlayerTactical->MaxAmmo);
			HandleEMPCountChanged(PlayerTactical->EMPChips);
		}
	}
}

void UBiometricsHUDWidget::HandleBPMChanged(float NewBPM, bool bExhausted)
{
	if (Txt_BPM)
	{
		const int32 RoundedBPM = FMath::RoundToInt(NewBPM);

		FString StateStr = TEXT(" [STABLE]");
		FLinearColor TargetColor = FLinearColor(0.0f, 0.85f, 1.0f, 1.0f);

		if (bExhausted)
		{
			StateStr = TEXT(" [EXHAUSTED]");
			TargetColor = FLinearColor(1.0f, 0.15f, 0.15f, 1.0f);
		}
		else if (PlayerBiometrics && PlayerBiometrics->bIsCalibrating)
		{
			StateStr = TEXT(" [CALIBRATING...]");
			TargetColor = FLinearColor(0.15f, 1.0f, 0.35f, 1.0f);
		}
		else if (PlayerBiometrics && PlayerBiometrics->bIsHoldingBreath)
		{
			StateStr = TEXT(" [HOLDING BREATH]");
			TargetColor = FLinearColor(1.0f, 0.85f, 0.1f, 1.0f);
		}

		Txt_BPM->SetText(FText::FromString(FString::Printf(TEXT("%d BPM%s"), RoundedBPM, *StateStr)));
		Txt_BPM->SetColorAndOpacity(FSlateColor(TargetColor));
	}

	if (Img_StressVignette)
	{
		const float VignetteAlpha = FMath::GetMappedRangeValueClamped(FVector2D(110.0f, 180.0f), FVector2D(0.0f, 0.65f), NewBPM);
		Img_StressVignette->SetRenderOpacity(VignetteAlpha);
	}
}

void UBiometricsHUDWidget::HandlePlayerPassedOut()
{
	if (Panel_Blackout)
	{
		Panel_Blackout->SetVisibility(ESlateVisibility::Visible);
	}

	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->bShowMouseCursor = true;
		FInputModeUIOnly InputMode;
		PC->SetInputMode(InputMode);
	}
}

void UBiometricsHUDWidget::HandleInteractionPromptChanged(bool bCanInteract, FText PromptText)
{
	if (!Txt_InteractionPrompt) return;

	if (bCanInteract)
	{
		Txt_InteractionPrompt->SetText(PromptText);
		Txt_InteractionPrompt->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Txt_InteractionPrompt->SetVisibility(ESlateVisibility::Hidden);
	}
}

void UBiometricsHUDWidget::HandleAmmoChanged(int32 CurrentAmmo, int32 MaxAmmo)
{
	if (Txt_Ammo)
	{
		Txt_Ammo->SetText(FText::FromString(FString::Printf(TEXT("AMMO: %d / %d"), CurrentAmmo, MaxAmmo)));
	}
}

void UBiometricsHUDWidget::HandleEMPCountChanged(int32 NewEMPCount)
{
	if (Txt_EMP)
	{
		Txt_EMP->SetText(FText::FromString(FString::Printf(TEXT("EMP CHIPS: %d"), NewEMPCount)));
	}
}

void UBiometricsHUDWidget::HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex)
{
	if (!Panel_HackMinigame) return;

	if (!bIsActive)
	{
		Panel_HackMinigame->SetVisibility(ESlateVisibility::Hidden);
		return;
	}

	Panel_HackMinigame->SetVisibility(ESlateVisibility::HitTestInvisible);

	if (Txt_HackTitle)
	{
		Txt_HackTitle->SetText(ProtocolTitle);
	}

	if (Txt_HackSequence)
	{
		FString SeqString;
		for (int32 i = 0; i < TargetSequence.Num(); ++i)
		{
			if (i < CurrentStepIndex)
			{
				SeqString += TEXT("[OK] ");
			}
			else if (i == CurrentStepIndex)
			{
				SeqString += FString::Printf(TEXT(">>[%d]<< "), TargetSequence[i]);
			}
			else
			{
				SeqString += FString::Printf(TEXT("[%d] "), TargetSequence[i]);
			}
		}
		Txt_HackSequence->SetText(FText::FromString(SeqString));
	}
}

void UBiometricsHUDWidget::HandleRestartClicked()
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

