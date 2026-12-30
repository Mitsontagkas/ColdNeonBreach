// Cold Neon: Breach - face scanner of the Zone A checkpoint gates (A2).

#include "CNClearanceScanner.h"
#include "BiometricsComponent.h"
#include "CNInterrogationSubsystem.h"
#include "CNMessageSubsystem.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Sound/SoundBase.h"
#include "StateAIController.h"
#include "TacticalComponent.h"

#define LOCTEXT_NAMESPACE "ColdNeonClearanceScanner"

namespace CNClearanceScannerUtil
{
	constexpr float InputLockSeconds = 0.5f;

	/** The scanner reacts this long after the player's voice, and never waits longer than the maximum for the voice itself. */
	constexpr float PauseAfterVoice = 0.3f;
	constexpr float MaxVoiceSeconds = 8.0f;

	/** Longer than a frame, so the suspicion meter does not drop while the Enforcer is on the way. */
	constexpr float DecayHoldSeconds = 0.3f;

	/** Enforcers of the zones below do not hear the alarm. */
	constexpr double AlarmHeight = 500.0;

	/** Added to EnforcerOpenDistance before the bar closes again, so it does not flicker. */
	constexpr float CloseMargin = 80.0f;

	/** The light between two flashes. */
	constexpr float StrobeLow = 0.1f;
}

ACNClearanceScanner::ACNClearanceScanner()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	// Sizes for the greybox gates: 200 wide, 200 deep, 250 high.
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->SetupAttachment(Root);
	Trigger->SetRelativeLocation(FVector(100.0f, 0.0f, 100.0f));
	Trigger->SetBoxExtent(FVector(40.0f, 90.0f, 90.0f));
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);
	Trigger->SetCanEverAffectNavigation(false);
	Trigger->ShapeColor = FColor(160, 60, 255);

	Blocker = CreateDefaultSubobject<UBoxComponent>(TEXT("Blocker"));
	Blocker->SetupAttachment(Root);
	Blocker->SetRelativeLocation(FVector(170.0f, 0.0f, 125.0f));
	Blocker->SetBoxExtent(FVector(5.0f, 100.0f, 125.0f));
	// Only pawns: sight, the camera and the line of sight checks of the Enforcers pass through.
	Blocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Blocker->SetCollisionObjectType(ECC_WorldDynamic);
	Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
	Blocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Blocker->SetGenerateOverlapEvents(false);
	// The NavMesh goes through the gate, because the bar opens for Enforcers.
	Blocker->SetCanEverAffectNavigation(false);
	Blocker->ShapeColor = FColor(255, 40, 40);

	BarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BarMesh"));
	BarMesh->SetupAttachment(Root);
	BarMesh->SetMobility(EComponentMobility::Movable);
	BarMesh->SetRelativeLocation(FVector(170.0f, 0.0f, 100.0f));
	BarMesh->SetRelativeScale3D(FVector(0.1f, 2.0f, 0.1f));
	BarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BarMesh->SetCanEverAffectNavigation(false);

	ScannerLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("ScannerLight"));
	ScannerLight->SetupAttachment(Root);
	ScannerLight->SetMobility(EComponentMobility::Movable);
	ScannerLight->SetRelativeLocation(FVector(100.0f, 0.0f, 230.0f));
	ScannerLight->IntensityUnits = ELightUnits::Candelas;
	ScannerLight->Intensity = 20.0f;
	ScannerLight->AttenuationRadius = 600.0f;
	ScannerLight->CastShadows = false;
}

void ACNClearanceScanner::BeginPlay()
{
	Super::BeginPlay();

	BarClosedLocation = BarMesh->GetRelativeLocation();
	LightIntensity = ScannerLight->Intensity;

	Trigger->OnComponentBeginOverlap.AddUniqueDynamic(this, &ACNClearanceScanner::HandleBeginOverlap);
	Trigger->OnComponentEndOverlap.AddUniqueDynamic(this, &ACNClearanceScanner::HandleEndOverlap);
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationFinished.AddUniqueDynamic(this, &ACNClearanceScanner::HandleInterrogationFinished);
	}

	const FCNInterrogationRow* Found = Question.IsNull() ? nullptr : Question.GetRow<FCNInterrogationRow>(TEXT("CNClearanceScanner"));
	if (Found)
	{
		Row = *Found;
	}
	else
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: no valid row in Question, the gate stays open"), *GetName());
		OpenGate();
	}
}

void ACNClearanceScanner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsHoldingPlayer()) ReleasePlayer();
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationFinished.RemoveDynamic(this, &ACNClearanceScanner::HandleInterrogationFinished);
	}
	Super::EndPlay(EndPlayReason);
}

void ACNClearanceScanner::HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled() || PlayerInside.Get() == Pawn) return;

	// Tick starts the scan.
	PlayerInside = Pawn;
	if (State == EState::Idle && IsAnotherGateBusy())
	{
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("GateBusy", "GATE LOCKED: AN ENFORCER IS ON THE WAY"), ECNMessageSeverity::Warning, 2.5f);
	}
}

void ACNClearanceScanner::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	// The player may have more than one component that overlaps.
	if (OtherActor && OtherActor == PlayerInside.Get() && !Trigger->IsOverlappingActor(OtherActor))
	{
		PlayerInside.Reset();
	}
}

bool ACNClearanceScanner::IsAnotherGateBusy() const
{
	for (TActorIterator<ACNClearanceScanner> It(GetWorld()); It; ++It)
	{
		if (*It != this && (It->IsHoldingPlayer() || It->State == EState::Alarm)) return true;
	}
	return false;
}

// -------------------------------------------------------------------------------------------------
// Scan
// -------------------------------------------------------------------------------------------------

void ACNClearanceScanner::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UpdateBar(DeltaTime);
	UpdateLight();

	if (IsHoldingPlayer())
	{
		const UBiometricsComponent* Bio = PlayerBio.Get();
		if (!Player.IsValid() || !Bio || Bio->bHasPassedOut || Bio->bIsInDangerZone)
		{
			// Dead, or an enemy is already on them: do not hold them in place for the arrest.
			UE_LOG(LogCNGame, Log, TEXT("%s: scan cut short"), *GetName());
			ReleasePlayer();
			State = EState::Idle;
			return;
		}
	}

	switch (State)
	{
	case EState::Idle:
		if (PlayerInside.IsValid()) TryStartScan();
		break;

	case EState::Scanning:
		TimeLeft -= DeltaTime;
		if (TimeLeft <= 0.0f) AskQuestion();
		break;

	case EState::Asking:
		InputLockLeft = FMath::Max(0.0f, InputLockLeft - DeltaTime);
		TimeLeft -= DeltaTime;
		if (TimeLeft > 0.0f)
		{
			BroadcastQuestion();
		}
		else
		{
			RaiseAlarm(LOCTEXT("NoAnswer", "NO ANSWER"), TEXT("no answer"));
		}
		break;

	case EState::Answering:
		TimeLeft -= DeltaTime;
		if (TimeLeft <= 0.0f) ResolveAnswer();
		break;

	case EState::Alarm:
	{
		// The Enforcer arrived: he decides, not the clock.
		const UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this);
		if (Interrogation && Interrogation->IsActive()) break;

		if (UCNSuspicionComponent* Suspicion = PlayerSuspicion.Get())
		{
			Suspicion->HoldDecay(CNClearanceScannerUtil::DecayHoldSeconds);
		}
		TimeLeft -= DeltaTime;
		if (TimeLeft <= 0.0f)
		{
			UE_LOG(LogCNGame, Log, TEXT("%s: nobody questioned the player, ready to ask again"), *GetName());
			State = EState::Idle;
		}
		break;
	}

	default:
		break;
	}
}

bool ACNClearanceScanner::TryStartScan()
{
	APawn* Pawn = PlayerInside.Get();
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
	UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this);
	if (!PC || !Bio || !Interrogation || Bio->bHasPassedOut || Bio->bIsInterrogated || Bio->bIsInDangerZone || IsAnotherGateBusy()) return false;

	Player = Pawn;
	PlayerBio = Bio;
	PlayerSuspicion = UCNSuspicionComponent::FindOn(Pawn);
	State = EState::Scanning;
	TimeLeft = ScanSeconds;

	if (UTacticalComponent* Tactical = Pawn->FindComponentByClass<UTacticalComponent>())
	{
		Tactical->StopInteract();
	}

	// The same lock as an Enforcer's question, so cameras, weapons and Interact already respect it. They may look around.
	Bio->bIsInterrogated = true;
	PC->SetIgnoreMoveInput(true);
	if (PlayerSuspicion.IsValid()) PlayerSuspicion->SetFrozen(true);
	Interrogation->SetActiveScanner(this);

	UE_LOG(LogCNGame, Log, TEXT("%s: scan starts at %.0f BPM, limit %.0f"), *GetName(), Bio->CurrentBPM, MaxBPM);
	UCNMessageSubsystem::SendHUD(this,
		FText::Format(LOCTEXT("Scanning", "FACE SCAN. STAND STILL, PULSE UNDER {0}"), FMath::RoundToInt(MaxBPM)),
		ECNMessageSeverity::Warning, FMath::Max(ScanSeconds, 1.0f));
	OnScanStarted();
	return true;
}

void ACNClearanceScanner::AskQuestion()
{
	State = EState::Asking;
	TimeLeft = AnswerSeconds;
	InputLockLeft = CNClearanceScannerUtil::InputLockSeconds;
	Row.GetShuffledAnswers(ShownAnswers, ShownVoices, ShownCorrect);

	UE_LOG(LogCNGame, Log, TEXT("%s: '%s', right key %d"), *GetName(), *Row.Question.ToString(), ShownCorrect);
	OnQuestionAsked();
	BroadcastQuestion();
}

void ACNClearanceScanner::BroadcastQuestion() const
{
	if (const UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationUpdated.Broadcast(true, Row.Question, ShownAnswers,
			FMath::Clamp(TimeLeft / FMath::Max(AnswerSeconds, 0.1f), 0.0f, 1.0f), MaxBPM, false);
	}
}

void ACNClearanceScanner::SubmitAnswer(int32 AnswerNumber)
{
	if (State != EState::Asking || InputLockLeft > 0.0f || !PlayerBio.IsValid()) return;
	if (!ShownAnswers.IsValidIndex(AnswerNumber - 1) || ShownAnswers[AnswerNumber - 1].IsEmpty()) return;

	GivenAnswer = AnswerNumber;
	GivenBPM = PlayerBio->CurrentBPM;
	UE_LOG(LogCNGame, Log, TEXT("%s: answer %d (right one %d) at %.0f BPM, limit %.0f"), *GetName(), GivenAnswer, ShownCorrect, GivenBPM, MaxBPM);

	USoundBase* Voice = ShownVoices[AnswerNumber - 1];
	if (!Voice)
	{
		ResolveAnswer();
		return;
	}

	State = EState::Answering;
	// A looping sound reports a huge duration.
	TimeLeft = FMath::Clamp(Voice->GetDuration(), 0.0f, CNClearanceScannerUtil::MaxVoiceSeconds) + CNClearanceScannerUtil::PauseAfterVoice;
	UGameplayStatics::PlaySound2D(this, Voice);

	// The question panel goes away, the spoken line stays as a subtitle.
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->OnInterrogationUpdated.Broadcast(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
	}
	UCNMessageSubsystem::SendHUD(this, ShownAnswers[AnswerNumber - 1], ECNMessageSeverity::Info, TimeLeft);
}

void ACNClearanceScanner::ResolveAnswer()
{
	if (GivenAnswer != ShownCorrect)
	{
		RaiseAlarm(LOCTEXT("WrongAnswer", "INVALID CODE"), TEXT("wrong answer"));
	}
	else if (GivenBPM >= MaxBPM)
	{
		RaiseAlarm(FText::Format(LOCTEXT("HighPulse", "PULSE {0} BPM"), FMath::RoundToInt(GivenBPM)), TEXT("pulse too high"));
	}
	else
	{
		ReleasePlayer();
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("Passed", "CLEARANCE ACCEPTED. PROCEED, CITIZEN"), ECNMessageSeverity::Success, 3.0f);
		OpenGate();
	}
}

void ACNClearanceScanner::ReleasePlayer()
{
	if (UBiometricsComponent* Bio = PlayerBio.Get()) Bio->bIsInterrogated = false;
	if (UCNSuspicionComponent* Suspicion = PlayerSuspicion.Get()) Suspicion->SetFrozen(false);
	if (const APawn* Pawn = Player.Get())
	{
		if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController())) PC->SetIgnoreMoveInput(false);
	}
	if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
	{
		Interrogation->SetActiveScanner(nullptr);
		Interrogation->OnInterrogationUpdated.Broadcast(false, FText::GetEmpty(), TArray<FText>(), 0.0f, 0.0f, false);
	}
}

// -------------------------------------------------------------------------------------------------
// Alarm
// -------------------------------------------------------------------------------------------------

AStateAIController* ACNClearanceScanner::FindResponder(const FVector& Location) const
{
	AStateAIController* Nearest = nullptr;
	double NearestDist = ResponderRadius;
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->IsPawnIncapacitated()) continue;

		// The standing guards only stare, so calling them would leave the player waiting.
		const UCNInterrogatorComponent* Interrogator = EnemyPawn->FindComponentByClass<UCNInterrogatorComponent>();
		if (!Interrogator || Interrogator->Questions.Num() == 0) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - Location;
		if (FMath::Abs(ToEnemy.Z) > CNClearanceScannerUtil::AlarmHeight || ToEnemy.Size2D() > NearestDist) continue;

		NearestDist = ToEnemy.Size2D();
		Nearest = *It;
	}
	return Nearest;
}

void ACNClearanceScanner::RaiseAlarm(const FText& HUDReason, const TCHAR* LogReason)
{
	ReleasePlayer();
	State = EState::Alarm;
	TimeLeft = AlarmSeconds;

	APawn* Pawn = Player.Get();
	UCNSuspicionComponent* Suspicion = PlayerSuspicion.Get();
	if (Suspicion)
	{
		Suspicion->SetSuspicion(FMath::Max(Suspicion->GetSuspicion(), AlarmSuspicion));
	}

	AStateAIController* Responder = Pawn ? FindResponder(Pawn->GetActorLocation()) : nullptr;
	if (Responder)
	{
		// Perception reports only changes: an Enforcer that already sees the player must not walk off to "investigate".
		const bool bSeesPlayer = Responder->AIPerceptionComp
			&& Responder->AIPerceptionComp->HasActiveStimulus(*Pawn, UAISense::GetSenseID<UAISense_Sight>());
		if (bSeesPlayer && Suspicion && Suspicion->IsWatched() && Responder->TargetPlayer == nullptr)
		{
			Responder->BeginWatchingSuspect(Suspicion);
		}
		else
		{
			// He sees the player on the way, and the full suspicion meter makes him stop and ask.
			Responder->ReceiveAllyAlert(Pawn, Pawn->GetActorLocation());
		}
	}
	else
	{
		UE_LOG(LogCNGame, Warning, TEXT("%s: no Enforcer with Questions within %.0f cm"), *GetName(), ResponderRadius);
	}

	UE_LOG(LogCNGame, Log, TEXT("%s: alarm (%s), %s comes to ask"), *GetName(), LogReason, *GetNameSafe(Responder ? Responder->GetPawn() : nullptr));
	UCNMessageSubsystem::SendHUD(this,
		FText::Format(LOCTEXT("Alarm", "{0}. STAY WHERE YOU ARE, AN ENFORCER IS COMING"), HUDReason), ECNMessageSeverity::Alert, 5.0f);
	OnAlarmRaised();
}

void ACNClearanceScanner::HandleInterrogationFinished(bool bPassed)
{
	if (State != EState::Alarm || !bPassed) return;

	// The Enforcer cleared the player, so no gate asks again.
	UE_LOG(LogCNGame, Log, TEXT("%s: cleared by the Enforcer, the gates open"), *GetName());
	for (TActorIterator<ACNClearanceScanner> It(GetWorld()); It; ++It)
	{
		It->OpenGate();
	}
}

// -------------------------------------------------------------------------------------------------
// Bar and light
// -------------------------------------------------------------------------------------------------

void ACNClearanceScanner::OpenGate()
{
	if (State == EState::Open) return;

	if (IsHoldingPlayer()) ReleasePlayer();
	State = EState::Open;
	UE_LOG(LogCNGame, Log, TEXT("%s: open"), *GetName());
	OnGateOpened();
}

bool ACNClearanceScanner::IsEnforcerAtBar() const
{
	const FVector BarLocation = Blocker->GetComponentLocation();
	const double Reach = EnforcerOpenDistance + (bBarOpen ? CNClearanceScannerUtil::CloseMargin : 0.0f);
	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		const APawn* EnemyPawn = It->GetPawn();
		// While he asks through the bar, it stays closed.
		if (!EnemyPawn || It->EnemyArchetype != EEnemyArchetype::HumanEnforcer || It->bInterrogating) continue;

		const FVector ToEnemy = EnemyPawn->GetActorLocation() - BarLocation;
		if (ToEnemy.Size2D() <= Reach && FMath::Abs(ToEnemy.Z) <= CNClearanceScannerUtil::AlarmHeight) return true;
	}
	return false;
}

bool ACNClearanceScanner::IsPlayerInBar() const
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn) return false;

	const FVector Local = GetActorTransform().InverseTransformPosition(Pawn->GetActorLocation()) - Blocker->GetRelativeLocation();
	const FVector Extent = Blocker->GetUnscaledBoxExtent();
	const double Radius = Pawn->GetSimpleCollisionRadius();
	return FMath::Abs(Local.X) <= Extent.X + Radius && FMath::Abs(Local.Y) <= Extent.Y + Radius && FMath::Abs(Local.Z) <= Extent.Z + 100.0;
}

void ACNClearanceScanner::UpdateBar(float DeltaTime)
{
	const bool bWantOpen = State == EState::Open || IsEnforcerAtBar();
	// Never close on the player.
	if (bWantOpen != bBarOpen && (bWantOpen || !IsPlayerInBar()))
	{
		bBarOpen = bWantOpen;
		Blocker->SetCollisionEnabled(bBarOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	}

	const FVector Target = bBarOpen ? BarClosedLocation + OpenOffset : BarClosedLocation;
	const FVector Current = BarMesh->GetRelativeLocation();
	if (!Current.Equals(Target, 0.1))
	{
		BarMesh->SetRelativeLocation(FMath::VInterpConstantTo(Current, Target, DeltaTime, OpenSpeed));
	}
}

void ACNClearanceScanner::UpdateLight() const
{
	const FLinearColor& Color = State == EState::Open ? OpenColor : (State == EState::Alarm ? AlarmColor : ScanColor);
	const bool bStrobe = StrobeHz > 0.0f && (State == EState::Scanning || State == EState::Alarm);
	const bool bLow = bStrobe && FMath::Frac(GetWorld()->GetTimeSeconds() * StrobeHz) >= 0.5;

	// Both setters do nothing when the value is the same.
	ScannerLight->SetLightColor(Color);
	ScannerLight->SetIntensity(bLow ? LightIntensity * CNClearanceScannerUtil::StrobeLow : LightIntensity);
}

#undef LOCTEXT_NAMESPACE
