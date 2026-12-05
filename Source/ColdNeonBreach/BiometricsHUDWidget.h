// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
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
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|References")
	UBiometricsComponent* PlayerBiometrics = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|References")
	UTacticalComponent* PlayerTactical = nullptr;

	void TryBindToPlayerComponents();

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
};
