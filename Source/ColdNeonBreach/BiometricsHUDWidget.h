// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CNMessageSubsystem.h"
#include "BiometricsHUDWidget.generated.h"

class UTextBlock;
class UImage;
class UWidget;
class UButton;
class UBiometricsComponent;
class UTacticalComponent;

UCLASS()
class COLDNEONBREACH_API UBiometricsHUDWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|References")
	UBiometricsComponent* PlayerBiometrics = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|References")
	UTacticalComponent* PlayerTactical = nullptr;

	void TryBindToPlayerComponents();

	/** Gameplay message routing (Tier 1 #5). */
	UPROPERTY(Transient)
	TObjectPtr<UCNMessageSubsystem> MessageSubsystem = nullptr;

	FTimerHandle NotificationHideTimer;

	void TryBindToMessageSubsystem();
	void HideNotification();

	/** Text colour per severity (editable in the WBP Class Defaults). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "HUD|Notifications")
	FLinearColor InfoColor = FLinearColor(0.0f, 0.85f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "HUD|Notifications")
	FLinearColor SuccessColor = FLinearColor(0.15f, 1.0f, 0.35f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "HUD|Notifications")
	FLinearColor WarningColor = FLinearColor(1.0f, 0.65f, 0.1f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "HUD|Notifications")
	FLinearColor AlertColor = FLinearColor(1.0f, 0.15f, 0.15f, 1.0f);

	/** Optional UMG hook: play a fade/slide animation here. Called after Txt_Notification is updated. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Notifications", meta = (DisplayName = "On HUD Message"))
	void BP_OnHUDMessage(const FText& Message, ECNMessageSeverity Severity, float Duration);

public:
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_BPM;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_Ammo;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_EMP;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_InteractionPrompt;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UImage* Img_StressVignette;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UWidget* Panel_HackMinigame;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_HackTitle;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_HackSequence;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UWidget* Panel_Blackout;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UButton* Btn_Restart;

	/** Single-line gameplay notification (door/hack/ammo/AI alert feedback). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	UTextBlock* Txt_Notification;

	UFUNCTION()
	void HandleBPMChanged(float NewBPM, bool bExhausted);

	UFUNCTION()
	void HandlePlayerPassedOut();

	UFUNCTION()
	void HandleInteractionPromptChanged(bool bCanInteract, FText PromptText);

	UFUNCTION()
	void HandleAmmoChanged(int32 CurrentAmmo, int32 MaxAmmo);

	UFUNCTION()
	void HandleEMPCountChanged(int32 NewEMPCount);

	UFUNCTION()
	void HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex);

	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleHUDMessage(FText Message, ECNMessageSeverity Severity, float Duration);
};
