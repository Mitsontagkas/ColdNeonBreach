// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CNLogSubsystem.h"
#include "CNCodexWidget.generated.h"

class APlayerController;
class UAudioComponent;
class UButton;
class UPanelWidget;
class UScrollBox;
class UTextBlock;

DECLARE_DELEGATE_OneParam(FOnCNCodexEntryPicked, int32 /*LogId*/);

/**
 * One line of the Codex list (parent class of WBP_CodexEntry).
 * Needs a Button named Btn_Entry with a Text named Txt_EntryTitle. Txt_EntryNew is optional.
 */
UCLASS(Abstract)
class COLDNEONBREACH_API UCNCodexEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetupEntry(int32 InLogId, const FText& Title, bool bNew);
	void SetNew(bool bNew);
	void SetSelected(bool bSelected);
	int32 GetLogId() const { return LogId; }

	FOnCNCodexEntryPicked OnPicked;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex")
	FLinearColor NormalColor = FLinearColor(0.35f, 0.34f, 0.30f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex")
	FLinearColor SelectedColor = FLinearColor(0.81f, 0.77f, 0.67f);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UButton> Btn_Entry;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UTextBlock> Txt_EntryTitle;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_EntryNew;

private:
	UFUNCTION()
	void HandleClicked();

	int32 LogId = INDEX_NONE;
};

/**
 * Kaelen's Archive Codex (slice S9, parent class of WBP_Codex): the logs of UCNLogSubsystem, to read on the PC.
 *
 * The game is paused while it is open. The widgets are bound by name, so WBP_Codex needs no graph.
 * Keys while open: W / S or the arrows change the log, Space plays the recording, I / Esc / Tab close.
 * Open it with ToggleCodex (IA_CN_Codex in SandboxCharacter_Mover).
 */
UCLASS(Abstract)
class COLDNEONBREACH_API UCNCodexWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * Opens the Codex over the HUD and pauses the game. Does nothing during a hack, an IDENTIFY scan, a fail
	 * screen or another pause. It does open while an Enforcer asks: that is what the hint on the HUD is for.
	 */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Codex")
	static UCNCodexWidget* OpenCodex(APlayerController* PlayerController, TSubclassOf<UCNCodexWidget> WidgetClass);

	/** Resumes the game and removes the widget. */
	UFUNCTION(BlueprintCallable, Category = "ColdNeon|Codex")
	void CloseCodex();

	/** Class of the list lines (WBP_CodexEntry). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex")
	TSubclassOf<UCNCodexEntryWidget> EntryClass;

	/** Optional: style the page per log (a colour for lore, an animation). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Codex")
	void OnLogShown(const FCNLogEntry& Log, bool bProgression, bool bHasVoice);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** Holds the list lines: a Scroll Box or a Vertical Box. */
	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Box_Logs;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UTextBlock> Txt_LogTitle;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UTextBlock> Txt_LogAuthor;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidget))
	TObjectPtr<UTextBlock> Txt_LogBody;

	/** "7 LOGS // 2 NEW" */
	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_LogCount;

	/** Around Txt_LogBody; jumps back to the top for each log. */
	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> Scr_LogBody;

	/** Shown only for logs with a Voice. */
	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UButton> Btn_PlayVoice;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_PlayVoice;

	UPROPERTY(BlueprintReadOnly, Category = "Codex", meta = (BindWidgetOptional))
	TObjectPtr<UButton> Btn_CloseCodex;

private:
	void BuildList();
	void ShowLog(int32 LogId);
	void Step(int32 Direction);
	void UpdateCount();
	void StopVoice();
	bool IsVoicePlaying() const;
	void UpdateVoiceButton();

	void HandleEntryPicked(int32 LogId);

	UFUNCTION()
	void HandlePlayVoice();

	UFUNCTION()
	void HandleVoiceFinished();

	UFUNCTION()
	void HandleCloseClicked();

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCNCodexEntryWidget>> EntryWidgets;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> VoiceComponent;

	int32 ShownLogId = INDEX_NONE;
	bool bClosing = false;

	/** A close key went down in here. It closes on release, or a held I would open the Codex again. */
	bool bCloseKeyDown = false;
};
