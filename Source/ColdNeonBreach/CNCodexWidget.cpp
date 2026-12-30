// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCodexWidget.h"
#include "BiometricsComponent.h"
#include "CNCheckpointSubsystem.h"
#include "CNInterrogationSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/AudioComponent.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "ColdNeonCodex"

namespace CNCodexUtil
{
	static bool IsCloseKey(const FKey& Key)
	{
		return Key == EKeys::I || Key == EKeys::Escape || Key == EKeys::Tab;
	}

	/** Above the HUD and its panels. */
	constexpr int32 CodexZOrder = 50;

	/** Reason why the Codex cannot open now, or null. */
	static const TCHAR* GetBlockReason(const APlayerController* PC)
	{
		const UWorld* World = PC->GetWorld();
		if (!World || World->IsPaused()) return TEXT("the game is paused");

		const APawn* Pawn = PC->GetPawn();
		const UBiometricsComponent* Biometrics = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
		if (!Biometrics) return TEXT("no player pawn");
		if (Biometrics->bHasPassedOut) return TEXT("the player is out of play");
		if (Biometrics->bIsHacking) return TEXT("a hack is running");

		const UGameInstance* GameInstance = World->GetGameInstance();
		const UCNCheckpointSubsystem* Checkpoints = GameInstance ? GameInstance->GetSubsystem<UCNCheckpointSubsystem>() : nullptr;
		if (Checkpoints && Checkpoints->IsFailActive()) return TEXT("a fail screen is open");

		// The Enforcer's question is fine, a terminal that scans him (IDENTIFY) is not.
		const UCNInterrogationSubsystem* Interrogation = World->GetSubsystem<UCNInterrogationSubsystem>();
		if (Biometrics->bIsInterrogated && !(Interrogation && Interrogation->IsActive())) return TEXT("a terminal scans the player");

		return nullptr;
	}
}

// -------------------------------------------------------------------------------------------------
// List line
// -------------------------------------------------------------------------------------------------

void UCNCodexEntryWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Btn_Entry) Btn_Entry->OnClicked.AddUniqueDynamic(this, &UCNCodexEntryWidget::HandleClicked);
}

void UCNCodexEntryWidget::SetupEntry(int32 InLogId, const FText& Title, bool bNew)
{
	LogId = InLogId;
	if (Txt_EntryTitle) Txt_EntryTitle->SetText(Title);
	SetNew(bNew);
	SetSelected(false);
}

void UCNCodexEntryWidget::SetNew(bool bNew)
{
	// Hidden, not Collapsed: the titles stay in one column.
	if (Txt_EntryNew) Txt_EntryNew->SetVisibility(bNew ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

void UCNCodexEntryWidget::SetSelected(bool bSelected)
{
	if (Txt_EntryTitle) Txt_EntryTitle->SetColorAndOpacity(FSlateColor(bSelected ? SelectedColor : NormalColor));
}

void UCNCodexEntryWidget::HandleClicked()
{
	OnPicked.ExecuteIfBound(LogId);
}

// -------------------------------------------------------------------------------------------------
// Open / close
// -------------------------------------------------------------------------------------------------

UCNCodexWidget* UCNCodexWidget::OpenCodex(APlayerController* PlayerController, TSubclassOf<UCNCodexWidget> WidgetClass)
{
	if (!PlayerController || !PlayerController->IsLocalController()) return nullptr;
	if (!WidgetClass)
	{
		UE_LOG(LogCNLogs, Warning, TEXT("Codex: no Widget Class on the Open Codex node (use WBP_Codex)"));
		return nullptr;
	}
	if (const TCHAR* Reason = CNCodexUtil::GetBlockReason(PlayerController))
	{
		UE_LOG(LogCNLogs, Log, TEXT("Codex: not opened, %s"), Reason);
		return nullptr;
	}

	UCNCodexWidget* Codex = CreateWidget<UCNCodexWidget>(PlayerController, WidgetClass);
	if (!Codex) return nullptr;

	Codex->AddToViewport(CNCodexUtil::CodexZOrder);
	UGameplayStatics::SetGamePaused(PlayerController, true);

	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(Codex->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->bShowMouseCursor = true;
	return Codex;
}

void UCNCodexWidget::CloseCodex()
{
	if (bClosing) return;
	bClosing = true;

	StopVoice();
	if (APlayerController* PC = GetOwningPlayer())
	{
		UGameplayStatics::SetGamePaused(PC, false);
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
		PC->FlushPressedKeys(); // keys released while the Codex had the keyboard
	}
	RemoveFromParent();
}

void UCNCodexWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true); // keyboard, whatever the Widget Blueprint says
	if (Btn_PlayVoice) Btn_PlayVoice->OnClicked.AddUniqueDynamic(this, &UCNCodexWidget::HandlePlayVoice);
	if (Btn_CloseCodex) Btn_CloseCodex->OnClicked.AddUniqueDynamic(this, &UCNCodexWidget::HandleCloseClicked);
}

void UCNCodexWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BuildList();
}

void UCNCodexWidget::NativeDestruct()
{
	StopVoice();
	Super::NativeDestruct();
}

FReply UCNCodexWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();

	if (CNCodexUtil::IsCloseKey(Key))
	{
		if (!InKeyEvent.IsRepeat()) bCloseKeyDown = true;
		return FReply::Handled();
	}
	if (Key == EKeys::Up || Key == EKeys::W)
	{
		Step(-1);
		return FReply::Handled();
	}
	if (Key == EKeys::Down || Key == EKeys::S)
	{
		Step(1);
		return FReply::Handled();
	}
	if (Key == EKeys::SpaceBar)
	{
		if (!InKeyEvent.IsRepeat()) HandlePlayVoice();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UCNCodexWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// The release of the press that opened the Codex also lands here, so it needs its own key down first.
	if (bCloseKeyDown && CNCodexUtil::IsCloseKey(InKeyEvent.GetKey()))
	{
		CloseCodex();
		return FReply::Handled();
	}
	return Super::NativeOnKeyUp(InGeometry, InKeyEvent);
}

// -------------------------------------------------------------------------------------------------
// List and page
// -------------------------------------------------------------------------------------------------

void UCNCodexWidget::BuildList()
{
	EntryWidgets.Reset();
	ShownLogId = INDEX_NONE;
	if (Box_Logs) Box_Logs->ClearChildren();
	if (Txt_LogTitle) Txt_LogTitle->SetText(LOCTEXT("CodexEmptyTitle", "ARCHIVE EMPTY"));
	if (Txt_LogAuthor) Txt_LogAuthor->SetText(FText::GetEmpty());
	if (Txt_LogBody) Txt_LogBody->SetText(LOCTEXT("CodexEmptyBody", "Nothing on record. Data shards and terminals end up here."));
	UpdateVoiceButton();
	UpdateCount();

	const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (!Logs || !Box_Logs) return;
	if (!EntryClass)
	{
		UE_LOG(LogCNLogs, Warning, TEXT("Codex: Entry Class is empty in %s (use WBP_CodexEntry)"), *GetClass()->GetName());
		return;
	}

	// Newest on top.
	const TArray<FCNLogEntry> CodexLogs = Logs->GetCodexLogs();
	int32 FirstNew = INDEX_NONE;
	for (int32 Index = CodexLogs.Num() - 1; Index >= 0; --Index)
	{
		const FCNLogEntry& Log = CodexLogs[Index];
		FCNLogRow Row;
		if (!UCNLogSubsystem::GetLogRow(Log, Row)) continue;

		UCNCodexEntryWidget* EntryWidget = CreateWidget<UCNCodexEntryWidget>(this, EntryClass);
		if (!EntryWidget) continue;

		EntryWidget->SetupEntry(Log.Id, Row.Title, !Log.bRead);
		EntryWidget->OnPicked.BindUObject(this, &UCNCodexWidget::HandleEntryPicked);
		Box_Logs->AddChild(EntryWidget);
		EntryWidgets.Add(EntryWidget);
		if (FirstNew == INDEX_NONE && !Log.bRead) FirstNew = Log.Id;
	}

	if (EntryWidgets.Num() > 0)
	{
		ShowLog(FirstNew != INDEX_NONE ? FirstNew : EntryWidgets[0]->GetLogId());
	}
}

void UCNCodexWidget::ShowLog(int32 LogId)
{
	UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (!Logs || LogId == ShownLogId) return;

	const TArray<FCNLogEntry> CodexLogs = Logs->GetCodexLogs();
	const FCNLogEntry* Log = CodexLogs.FindByPredicate([LogId](const FCNLogEntry& Entry) { return Entry.Id == LogId; });
	FCNLogRow Row;
	if (!Log || !UCNLogSubsystem::GetLogRow(*Log, Row)) return;

	StopVoice();
	ShownLogId = LogId;
	Logs->MarkRead(LogId);

	if (Txt_LogTitle) Txt_LogTitle->SetText(Row.Title);
	if (Txt_LogAuthor) Txt_LogAuthor->SetText(Row.Author);
	if (Txt_LogBody) Txt_LogBody->SetText(UCNLogSubsystem::GetReadableBody(*Log));
	if (Scr_LogBody) Scr_LogBody->ScrollToStart();

	for (UCNCodexEntryWidget* EntryWidget : EntryWidgets)
	{
		if (!EntryWidget) continue;
		const bool bShown = EntryWidget->GetLogId() == LogId;
		EntryWidget->SetSelected(bShown);
		if (!bShown) continue;

		EntryWidget->SetNew(false);
		if (UScrollBox* List = Cast<UScrollBox>(Box_Logs)) List->ScrollWidgetIntoView(EntryWidget);
	}

	UpdateVoiceButton();
	UpdateCount();
	OnLogShown(*Log, Row.Kind == ECNLogKind::Progression, Row.Voice != nullptr);
}

void UCNCodexWidget::Step(int32 Direction)
{
	const int32 Current = EntryWidgets.IndexOfByPredicate([this](const TObjectPtr<UCNCodexEntryWidget>& EntryWidget)
	{
		return EntryWidget && EntryWidget->GetLogId() == ShownLogId;
	});
	const int32 Next = Current + Direction;
	if (Current != INDEX_NONE && EntryWidgets.IsValidIndex(Next) && EntryWidgets[Next]) ShowLog(EntryWidgets[Next]->GetLogId());
}

void UCNCodexWidget::UpdateCount()
{
	const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (!Txt_LogCount || !Logs) return;

	const int32 Total = Logs->GetCodexLogs().Num();
	const int32 Unread = Logs->GetUnreadCount();
	Txt_LogCount->SetText(Unread > 0
		? FText::Format(LOCTEXT("CodexCountNew", "{0} LOGS // {1} NEW"), FText::AsNumber(Total), FText::AsNumber(Unread))
		: FText::Format(LOCTEXT("CodexCount", "{0} LOGS"), FText::AsNumber(Total)));
}

void UCNCodexWidget::HandleEntryPicked(int32 LogId)
{
	ShowLog(LogId);
}

void UCNCodexWidget::HandleCloseClicked()
{
	CloseCodex();
}

// -------------------------------------------------------------------------------------------------
// Recording
// -------------------------------------------------------------------------------------------------

bool UCNCodexWidget::IsVoicePlaying() const
{
	return VoiceComponent && VoiceComponent->IsPlaying();
}

void UCNCodexWidget::HandlePlayVoice()
{
	if (IsVoicePlaying())
	{
		StopVoice();
		UpdateVoiceButton();
		return;
	}

	const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (!Logs) return;

	const TArray<FCNLogEntry> CodexLogs = Logs->GetCodexLogs();
	const FCNLogEntry* Log = CodexLogs.FindByPredicate([this](const FCNLogEntry& Entry) { return Entry.Id == ShownLogId; });
	FCNLogRow Row;
	if (!Log || !UCNLogSubsystem::GetLogRow(*Log, Row) || !Row.Voice) return;

	StopVoice();
	VoiceComponent = UGameplayStatics::CreateSound2D(this, Row.Voice);
	if (!VoiceComponent) return;

	VoiceComponent->bIsUISound = true; // plays while the game is paused
	VoiceComponent->OnAudioFinished.AddUniqueDynamic(this, &UCNCodexWidget::HandleVoiceFinished);
	VoiceComponent->Play();
	UpdateVoiceButton();
}

void UCNCodexWidget::StopVoice()
{
	if (!VoiceComponent) return;

	VoiceComponent->OnAudioFinished.RemoveAll(this);
	VoiceComponent->Stop();
	VoiceComponent = nullptr;
}

void UCNCodexWidget::HandleVoiceFinished()
{
	VoiceComponent = nullptr;
	UpdateVoiceButton();
}

void UCNCodexWidget::UpdateVoiceButton()
{
	bool bHasVoice = false;
	const UCNLogSubsystem* Logs = UCNLogSubsystem::Get(this);
	if (Logs && ShownLogId != INDEX_NONE)
	{
		for (const FCNLogEntry& Log : Logs->GetCodexLogs())
		{
			FCNLogRow Row;
			if (Log.Id == ShownLogId && UCNLogSubsystem::GetLogRow(Log, Row)) bHasVoice = Row.Voice != nullptr;
		}
	}
	if (Btn_PlayVoice) Btn_PlayVoice->SetVisibility(bHasVoice ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Txt_PlayVoice) Txt_PlayVoice->SetText(IsVoicePlaying() ? LOCTEXT("CodexStop", "STOP") : LOCTEXT("CodexPlay", "PLAY RECORDING"));
}

#undef LOCTEXT_NAMESPACE
