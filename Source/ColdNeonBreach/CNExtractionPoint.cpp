// Fill out your copyright notice in the Description page of Project Settings.

#include "CNExtractionPoint.h"
#include "BiometricsComponent.h"
#include "CNCheckpointSubsystem.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "TacticalComponent.h"

#define LOCTEXT_NAMESPACE "ColdNeonExtraction"

namespace CNExtractionUtil
{
#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdExtractionSet(
		TEXT("CN.Extraction.Set"),
		TEXT("Sets the extraction progress in percent and allows another run: CN.Extraction.Set 90"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || Args.Num() == 0) return;

			int32 Found = 0;
			for (TActorIterator<ACNExtractionPoint> It(World); It; ++It)
			{
				It->DebugSetProgress(FCString::Atof(*Args[0]) / 100.0f);
				++Found;
			}
			UE_LOG(LogCNGame, Log, TEXT("CN.Extraction.Set: %d extraction point(s) changed"), Found);
		}));
#endif
}

ACNExtractionPoint::ACNExtractionPoint()
{
	// Ticks only while the player holds the link.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	RootComponent = MeshComp;
	MeshComp->SetCollisionProfileName(TEXT("BlockAllDynamic"));
}

void ACNExtractionPoint::BeginPlay()
{
	Super::BeginPlay();

	// Progress from before a fail. A finished extraction is capped too, so the ending can always be reached again.
	if (const UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		SetProgress(FMath::Min(Checkpoints->GetExtractionProgress(), ProgressKeptAfterFail));
		if (Progress > 0.0f)
		{
			UE_LOG(LogCNGame, Log, TEXT("Extraction: %s resumes at %.0f%%"), *GetName(), Progress * 100.0f);
		}
	}
}

void ACNExtractionPoint::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopExtraction();
	Super::EndPlay(EndPlayReason);
}

void ACNExtractionPoint::Interact_Implementation(AActor* Caller)
{
	if (bExtracting || bCompleted || !Caller) return;

	PlayerTactical = Caller->FindComponentByClass<UTacticalComponent>();
	PlayerBiometrics = Caller->FindComponentByClass<UBiometricsComponent>();
	if (!PlayerTactical || !PlayerBiometrics)
	{
		UE_LOG(LogCNGame, Warning, TEXT("Extraction: %s has no TacticalComponent or BiometricsComponent"), *GetNameSafe(Caller));
		return;
	}
	if (PlayerBiometrics->bHasPassedOut || !CanHoldLink()) return;

	bExtracting = true;
	SetActorTickEnabled(true);
	PlayerTactical->SetActiveExtraction(this);
	PlayerTactical->OnExtractionUpdated.Broadcast(true, Progress);

	UE_LOG(LogCNGame, Log, TEXT("Extraction: started at %.0f%%"), Progress * 100.0f);
	OnExtractionStarted();
}

void ACNExtractionPoint::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bExtracting) return;

	// The pawn can be destroyed, or fail (blackout, arrest, Goliath), at any time.
	if (!IsValid(PlayerTactical) || !IsValid(PlayerBiometrics) || PlayerBiometrics->bHasPassedOut)
	{
		StopExtraction();
		return;
	}

	if (!CanHoldLink())
	{
		StopExtraction();
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("LinkLost", "LINK LOST"), ECNMessageSeverity::Warning, 2.0f);
		return;
	}

	SetProgress(Progress + DeltaTime / FMath::Max(ExtractionSeconds, 1.0f));
	PlayerTactical->OnExtractionUpdated.Broadcast(true, Progress);

	if (Progress >= 1.0f)
	{
		Complete();
		return;
	}

	// Last: at MaxBPM this is a blackout, and the next tick stops the extraction.
	PlayerBiometrics->IncreaseBPM(BPMPerSecond * DeltaTime);
}

bool ACNExtractionPoint::CanHoldLink() const
{
	if (PlayerBiometrics->bIsCalibrating || PlayerBiometrics->bIsHoldingBreath || PlayerBiometrics->bIsHiding) return false;

	const AActor* Player = PlayerBiometrics->GetOwner();
	return Player && MeshComp->Bounds.GetBox().ComputeSquaredDistanceToPoint(Player->GetActorLocation()) <= FMath::Square(BreakDistance);
}

void ACNExtractionPoint::StopExtraction()
{
	if (!bExtracting) return;

	bExtracting = false;
	SetActorTickEnabled(false);

	if (IsValid(PlayerTactical))
	{
		PlayerTactical->SetActiveExtraction(nullptr);
		PlayerTactical->OnExtractionUpdated.Broadcast(false, Progress);
	}

	UE_LOG(LogCNGame, Log, TEXT("Extraction: stopped at %.0f%%"), Progress * 100.0f);
	OnExtractionStopped();
}

void ACNExtractionPoint::Complete()
{
	bCompleted = true;
	StopExtraction();

	UE_LOG(LogCNGame, Log, TEXT("Extraction: completed"));
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("ExtractionDone", "EXTRACTION COMPLETE"), ECNMessageSeverity::Success, 3.0f);
	OnExtractionCompleted.Broadcast();
}

void ACNExtractionPoint::SetProgress(float NewProgress)
{
	Progress = FMath::Clamp(NewProgress, 0.0f, 1.0f);
	if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		Checkpoints->SetExtractionProgress(Progress);
	}
}

void ACNExtractionPoint::DebugSetProgress(float NewProgress)
{
	StopExtraction();
	bCompleted = false;
	SetProgress(NewProgress);
}

FText ACNExtractionPoint::GetInteractionPrompt_Implementation() const
{
	if (bCompleted) return FText::GetEmpty();
	if (bExtracting) return LOCTEXT("PromptActive", "EXTRACTING...");
	if (Progress <= 0.0f) return LOCTEXT("PromptStart", "HOLD TO EXTRACT ARCHIVE");

	return FText::Format(LOCTEXT("PromptResume", "HOLD TO RESUME EXTRACTION ({0}%)"),
		FText::AsNumber(FMath::FloorToInt(Progress * 100.0f)));
}

#undef LOCTEXT_NAMESPACE
