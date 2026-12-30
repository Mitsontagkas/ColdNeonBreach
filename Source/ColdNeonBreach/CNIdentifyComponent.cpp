// Cold Neon: Breach - interrogator-bot on the Data-Hub terminal (vertical slice build order, S8).

#include "CNIdentifyComponent.h"
#include "BiometricsComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CNInterrogationSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNWhisperOpsComponent.h"
#include "ColdNeonBreach.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "StateAIController.h"
#include "Terminal.h"

#define LOCTEXT_NAMESPACE "ColdNeonIdentify"

namespace CNIdentifyUtil
{
	constexpr float InputLockSeconds = 0.5f;

	/** Longer than the tick interval of UCNWhisperOpsComponent, so the hold lasts until its next tick. */
	constexpr float TraceHoldSeconds = 0.3f;

	/** Enforcers of the zones above and below do not hear the alarm. */
	constexpr double AlarmHeight = 1000.0;

	/** White flash when the scan passes. */
	constexpr float FlashAlpha = 0.9f;
	constexpr float FlashSeconds = 0.7f;

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorld CmdIdentifyStart(
		TEXT("CN.Identify.Start"),
		TEXT("Starts the scan of the nearest terminal with a CN Identify component and Questions, without the hack."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!PlayerPawn) return;

			UCNIdentifyComponent* Nearest = nullptr;
			double NearestDistSq = TNumericLimits<double>::Max();
			for (TActorIterator<ATerminal> It(World); It; ++It)
			{
				UCNIdentifyComponent* Identify = It->FindComponentByClass<UCNIdentifyComponent>();
				const double DistSq = FVector::DistSquared(It->GetActorLocation(), PlayerPawn->GetActorLocation());
				if (Identify && Identify->HasQuestions() && DistSq < NearestDistSq)
				{
					Nearest = Identify;
					NearestDistSq = DistSq;
				}
			}

			if (!Nearest || !Nearest->StartIdentify(PlayerPawn))
			{
				UE_LOG(LogCNHacking, Warning, TEXT("CN.Identify.Start: no terminal with Questions in the loaded levels, or the player is busy"));
			}
		}));
#endif
}

UCNIdentifyComponent::UCNIdentifyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UCNIdentifyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bActive) EndIdentify(TEXT("cut"));
	Super::EndPlay(EndPlayReason);
}

// -------------------------------------------------------------------------------------------------
// Scan
// -------------------------------------------------------------------------------------------------

bool UCNIdentifyComponent::StartIdentify(APawn* InPlayer)
{
	if (bActive || !InPlayer || !HasQuestions()) return false;

	APlayerController* PC = Cast<APlayerController>(InPlayer->GetController());
	UBiometricsComponent* Bio = InPlayer->FindComponentByClass<UBiometricsComponent>();
	UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this);
	if (!PC || !Bio || !Interrogation || Bio->bHasPassedOut || Bio->bIsInterrogated) return false;

	Rows.Reset();
	for (const FDataTableRowHandle& Handle : Questions)
	{
		if (Handle.IsNull()) continue;

		// Logs a warning itself when the row does not exist.
		if (const FCNInterrogationRow* Row = Handle.GetRow<FCNInterrogationRow>(TEXT("CNIdentify")))
		{
			Rows.Add(*Row);
		}
	}
	if (Rows.Num() == 0)
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Identify: %s has no valid row in Questions"), *GetNameSafe(GetOwner()));
		return false;
	}

	bActive = true;
	Player = InPlayer;
	PlayerBio = Bio;
	PromptIndex = 0;
	bAccepted = false;
	OverLimitTime = 0.0f;
	ConnectLeft = ConnectSeconds;

	// The same lock as an Enforcer's question, so cameras, weapons and Interact already respect it. He may look around.
	Bio->bIsInterrogated = true;
	PC->SetIgnoreMoveInput(true);
	Interrogation->SetActiveIdentify(this);
	SetComponentTickEnabled(true);

	UE_LOG(LogCNHacking, Log, TEXT("Identify: %s locks the player at %.0f BPM, %d prompt(s) of %.0f s, limit %.0f BPM"),
		*GetNameSafe(GetOwner()), Bio->CurrentBPM, Rows.Num(), PromptSeconds, MaxBPM);
	UCNMessageSubsystem::SendHUD(this,
		FText::Format(LOCTEXT("Locked", "TERMINAL LOCKED: IDENTIFY. KEEP YOUR PULSE UNDER {0}"), FMath::RoundToInt(MaxBPM)),
		ECNMessageSeverity::Alert, FMath::Max(ConnectSeconds, 2.0f));
	OnIdentifyStarted.Broadcast();
	return true;
}

void UCNIdentifyComponent::AskPrompt(int32 Index)
{
	PromptIndex = Index;
	bAccepted = false;
	PromptLeft = PromptSeconds;
	InputLockLeft = CNIdentifyUtil::InputLockSeconds;

	const FCNInterrogationRow& Row = Rows[Index];
	Row.GetShuffledAnswers(ShownAnswers, ShownVoices, ShownCorrect);

	UE_LOG(LogCNHacking, Log, TEXT("Identify: prompt %d/%d '%s', right key %d"), Index + 1, Rows.Num(), *Row.Question.ToString(), ShownCorrect);
	OnIdentifyPrompt.Broadcast(Index + 1);
	BroadcastPrompt();
}

int32 UCNIdentifyComponent::GetScanPercent() const
{
	const float Done = PromptIndex + 1.0f - PromptLeft / PromptSeconds;
	return FMath::Clamp(FMath::FloorToInt(100.0f * Done / Rows.Num()), 0, 99);
}

UCNWhisperOpsComponent* UCNIdentifyComponent::GetWhisperOps() const
{
	const APawn* PlayerPawn = Player.Get();
	return PlayerPawn ? PlayerPawn->FindComponentByClass<UCNWhisperOpsComponent>() : nullptr;
}

void UCNIdentifyComponent::BroadcastPrompt() const
{
	const UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this);
	if (!Interrogation || !Rows.IsValidIndex(PromptIndex)) return;

	const FText Line = bAccepted ? LOCTEXT("Accepted", "ACCEPTED. STAY CALM") : Rows[PromptIndex].Question;

	Interrogation->OnInterrogationUpdated.Broadcast(true, FText::Format(LOCTEXT("Prompt", "SCAN {0}%\n{1}"), GetScanPercent(), Line),
		ShownAnswers, FMath::Clamp(PromptLeft / PromptSeconds, 0.0f, 1.0f), MaxBPM, false);
}

void UCNIdentifyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bActive) return;

	UBiometricsComponent* Bio = PlayerBio.Get();
	if (!Player.IsValid() || !Bio || Bio->bHasPassedOut)
	{
		UE_LOG(LogCNHacking, Log, TEXT("Identify: cut short"));
		EndIdentify(TEXT("cut"));
		return;
	}
	if (Bio->bIsInDangerZone)
	{
		// An enemy is already on him: do not hold him in place for the arrest.
		Fail(LOCTEXT("Attacked", "SCAN INTERRUPTED. RUN"), TEXT("an enemy found the player"));
		return;
	}

	if (ConnectLeft > 0.0f)
	{
		ConnectLeft -= DeltaTime;
		if (ConnectLeft > 0.0f) return;
	}
	if (PromptLeft <= 0.0f && PromptIndex == 0 && !bAccepted)
	{
		if (UCNWhisperOpsComponent* Ops = GetWhisperOps()) Ops->BeginScan(MaxBPM);
		AskPrompt(0);
	}

	Bio->IncreaseBPM(StressBPMPerSecond * DeltaTime);
	if (UCNWhisperOpsComponent* Ops = GetWhisperOps())
	{
		Ops->HoldTraceDecay(CNIdentifyUtil::TraceHoldSeconds);
		Ops->UpdateScan(GetScanPercent(), TracePerSecond * DeltaTime);
	}

	if (Bio->CurrentBPM >= MaxBPM)
	{
		if (OverLimitTime <= 0.0f)
		{
			UCNMessageSubsystem::SendHUD(this, LOCTEXT("Breathe", "PULSE TOO HIGH. BREATHE"), ECNMessageSeverity::Warning, 1.5f);
		}
		OverLimitTime += DeltaTime;
		if (OverLimitTime >= OverLimitSeconds)
		{
			Fail(FText::Format(LOCTEXT("HighPulse", "ANOMALY: PULSE {0} BPM. RUN"), FMath::RoundToInt(Bio->CurrentBPM)), TEXT("pulse too high"));
			return;
		}
	}
	else
	{
		OverLimitTime = 0.0f;
	}

	InputLockLeft = FMath::Max(0.0f, InputLockLeft - DeltaTime);
	PromptLeft -= DeltaTime;
	if (PromptLeft > 0.0f)
	{
		BroadcastPrompt();
	}
	else if (!bAccepted)
	{
		Fail(LOCTEXT("NoAnswer", "ANOMALY: NO ANSWER. RUN"), TEXT("no answer"));
	}
	else if (Rows.IsValidIndex(PromptIndex + 1))
	{
		AskPrompt(PromptIndex + 1);
	}
	else
	{
		Pass();
	}
}

void UCNIdentifyComponent::SubmitAnswer(int32 AnswerNumber)
{
	if (!bActive || ConnectLeft > 0.0f || PromptLeft <= 0.0f || bAccepted || InputLockLeft > 0.0f || !PlayerBio.IsValid()) return;
	if (!ShownAnswers.IsValidIndex(AnswerNumber - 1) || ShownAnswers[AnswerNumber - 1].IsEmpty()) return;

	UE_LOG(LogCNHacking, Log, TEXT("Identify: answer %d (right one %d) at %.0f BPM"), AnswerNumber, ShownCorrect, PlayerBio->CurrentBPM);

	if (USoundBase* Voice = ShownVoices[AnswerNumber - 1])
	{
		UGameplayStatics::PlaySound2D(this, Voice);
	}

	if (AnswerNumber == ShownCorrect)
	{
		bAccepted = true;
		BroadcastPrompt();
	}
	else
	{
		Fail(LOCTEXT("WrongAnswer", "ANOMALY: IDENTITY MISMATCH. RUN"), TEXT("wrong answer"));
	}
}

// -------------------------------------------------------------------------------------------------
// End
// -------------------------------------------------------------------------------------------------

void UCNIdentifyComponent::Pass()
{
	UE_LOG(LogCNHacking, Log, TEXT("Identify: passed at %.0f BPM"), PlayerBio->CurrentBPM);

	const APlayerController* PC = Cast<APlayerController>(Player->GetController());
	if (PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->StartCameraFade(CNIdentifyUtil::FlashAlpha, 0.0f, CNIdentifyUtil::FlashSeconds, FLinearColor::White);
	}

	EndIdentify(TEXT("passed"));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Passed", "NO ANOMALIES DETECTED"), ECNMessageSeverity::Success, 4.0f);
	OnIdentifyFinished.Broadcast(true);
}

void UCNIdentifyComponent::Fail(const FText& HUDReason, const TCHAR* LogReason)
{
	UE_LOG(LogCNHacking, Log, TEXT("Identify: failed (%s), Trace +%.0f at the next checkpoint"), LogReason, FailTrace);

	APawn* PlayerPawn = Player.Get();
	EndIdentify(TEXT("failed"));
	UCNMessageSubsystem::SendHUD(this, HUDReason, ECNMessageSeverity::Alert, 5.0f);

	if (PlayerPawn)
	{
		if (UCNWhisperOpsComponent* Ops = PlayerPawn->FindComponentByClass<UCNWhisperOpsComponent>())
		{
			Ops->SetPendingAlarmTrace(FailTrace);
		}
		CallEnforcers(PlayerPawn);
	}
	OnIdentifyFinished.Broadcast(false);
}

void UCNIdentifyComponent::CallEnforcers(APawn* InPlayer) const
{
	const FVector Location = InPlayer->GetActorLocation();
	int32 NumCalled = 0;
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - Location;
		if (FMath::Abs(ToEnemy.Z) > CNIdentifyUtil::AlarmHeight || ToEnemy.Size2D() > AlarmRadius) continue;

		// An Enforcer that is already chasing the player ignores it.
		It->ReceiveAllyAlert(InPlayer, Location);
		++NumCalled;
	}
	UE_LOG(LogCNHacking, Log, TEXT("Identify: silent alarm at %s, %d Enforcers called"), *Location.ToCompactString(), NumCalled);
}

void UCNIdentifyComponent::EndIdentify(const TCHAR* ScanResult)
{
	bActive = false;
	PromptLeft = 0.0f;
	SetComponentTickEnabled(false);

	if (UCNWhisperOpsComponent* Ops = GetWhisperOps()) Ops->EndScan(ScanResult);
	if (UBiometricsComponent* Bio = PlayerBio.Get()) Bio->bIsInterrogated = false;
	if (const APawn* PlayerPawn = Player.Get())
	{
		if (APlayerController* PC = Cast<APlayerController>(PlayerPawn->GetController())) PC->SetIgnoreMoveInput(false);
	}
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->SetActiveIdentify(nullptr);
		Interrogation->OnInterrogationUpdated.Broadcast(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
	}
}

#undef LOCTEXT_NAMESPACE
