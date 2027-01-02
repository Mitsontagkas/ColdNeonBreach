// Fill out your copyright notice in the Description page of Project Settings.


#include "TacticalComponent.h"
#include "BiometricsComponent.h"
#include "CNCompanionSubsystem.h"
#include "CNExtractionPoint.h"
#include "CNIdentifyComponent.h"
#include "CNInterrogationSubsystem.h"
#include "HackableInterface.h"
#include "EMPDecoy.h"
#include "Perception/AISense_Hearing.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "DrawDebugHelpers.h"
#include "HealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "StateAIController.h"
#include "BlastDoor.h"
#include "EngineUtils.h"
#include "ColdNeonBreach.h"
#include "CNMessageSubsystem.h"
#include "GameFramework/DamageType.h"

#define LOCTEXT_NAMESPACE "ColdNeonTactical"

const FName UTacticalComponent::NoiseTagGunshot(TEXT("Gunshot"));

UTacticalComponent::UTacticalComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UTacticalComponent::BeginPlay()
{
	Super::BeginPlay();

	if (AActor* Owner = GetOwner())
	{
		BiometricsComp = Owner->FindComponentByClass<UBiometricsComponent>();
	}

	OnEMPCountChanged.Broadcast(EMPChips);
}

void UTacticalComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStressShake(true);
	Super::EndPlay(EndPlayReason);
}

void UTacticalComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (BiometricsComp && BiometricsComp->bHasPassedOut)
	{
		if (BiometricsComp->bIsHacking)
		{
			StopHacking();
		}
		SetAiming(false);
		StopStressShake(false);
		return;
	}

	// SetAiming() only blocks *entering* ADS. If the player starts hiding/hacking while
	// already holding aim, drop out of ADS here so OnAimStateChanged (camera/anim) stays in sync.
	if (bIsAiming && BiometricsComp && (BiometricsComp->bIsHiding || BiometricsComp->bIsHacking || BiometricsComp->bIsInterrogated))
	{
		SetAiming(false);
	}

	if (BiometricsComp && BiometricsComp->bIsInterrogated)
	{
		// The camera is on the Enforcer's face: nothing to interact with, and no old prompt on the HUD.
		if (FocusedActor)
		{
			FocusedActor = nullptr;
			LastPromptText = FText::GetEmpty();
			OnInteractionPromptChanged.Broadcast(false, LastPromptText);
		}
	}
	else
	{
		PerformInteractionTrace();
	}

	if (BiometricsComp && BiometricsComp->bIsHacking)
	{
		const float StressRate = (ActiveTerminal != nullptr) ? ActiveProtocolData.StressBPMPerSecond : HackingStressBPMPerSecond;
		BiometricsComp->IncreaseBPM(StressRate * DeltaTime);
	}
	UpdateStressShake();
}

void UTacticalComponent::PerformInteractionTrace()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;

	APlayerCameraManager* CamManager = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!CamManager) return;

	const FVector TraceStart = CamManager->GetCameraLocation();
	const FVector TraceDir = CamManager->GetCameraRotation().Vector();
	const FVector TraceEnd = TraceStart + (TraceDir * MaxCameraTraceDistance);

	FHitResult Hit;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Owner);

	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params);

	AActor* NewFocusedActor = nullptr;
	FText NewPrompt = FText::GetEmpty();

	if (bHit && Hit.GetActor())
	{
		AActor* HitActor = Hit.GetActor();

		if (HitActor->Implements<UHackableInterface>())
		{
			const float DistanceToBody = FVector::Dist(Owner->GetActorLocation(), Hit.ImpactPoint);
			if (DistanceToBody <= MaxBodyInteractionDistance)
			{
				NewFocusedActor = HitActor;
				NewPrompt = IHackableInterface::Execute_GetInteractionPrompt(HitActor);
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugTrace)
	{
		const FColor LineColor = (NewFocusedActor != nullptr) ? FColor::Green : FColor::Red;
		DrawDebugLine(GetWorld(), TraceStart, bHit ? Hit.ImpactPoint : TraceEnd, LineColor, false, -1.0f, 0, 1.0f);
	}
#endif

	if (NewFocusedActor != FocusedActor || !NewPrompt.EqualTo(LastPromptText))
	{
		FocusedActor = NewFocusedActor;
		LastPromptText = NewPrompt;
		OnInteractionPromptChanged.Broadcast(FocusedActor != nullptr, LastPromptText);
	}
}

void UTacticalComponent::SetActiveHidingSpot(AActor* NewHidingSpot)
{
	ActiveHidingSpot = NewHidingSpot;
}

void UTacticalComponent::TryInteract()
{
	if (BiometricsComp && (BiometricsComp->bHasPassedOut || BiometricsComp->bIsInterrogated)) return;

	// Normally releasing the key already stopped it. A second press also does, if StopInteract is not wired.
	if (ActiveExtraction.IsValid())
	{
		StopInteract();
		return;
	}

	if (ActiveHidingSpot && ActiveHidingSpot->Implements<UHackableInterface>())
	{
		IHackableInterface::Execute_Interact(ActiveHidingSpot, GetOwner());
		return;
	}

	if (IsCurrentlyHacking())
	{
		StopHacking();
		UE_LOG(LogCNHacking, Log, TEXT("Hack aborted by player"));
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("HackAborted", "HACK ABORTED"), ECNMessageSeverity::Warning, 2.0f);
		return;
	}

	if (FocusedActor && FocusedActor->Implements<UHackableInterface>())
	{
		IHackableInterface::Execute_Interact(FocusedActor, GetOwner());
	}
}

void UTacticalComponent::StopInteract()
{
	if (ACNExtractionPoint* Extraction = ActiveExtraction.Get())
	{
		Extraction->StopExtraction();
	}
}

void UTacticalComponent::SetActiveExtraction(ACNExtractionPoint* NewExtraction)
{
	ActiveExtraction = NewExtraction;
}

void UTacticalComponent::StartTerminalHack(ATerminal* TargetTerminal)
{
	if (!TargetTerminal || !BiometricsComp || BiometricsComp->bHasPassedOut || BiometricsComp->bIsCalibrating || BiometricsComp->bIsHiding)
	{
		return;
	}

	ActiveTerminal = TargetTerminal;
	ActiveProtocolData = TargetTerminal->GetProtocolData();

	if (ActiveProtocolData.CodeSequence.Num() == 0)
	{
		ActiveProtocolData.CodeSequence = { 1, 3, 2, 4 };
	}

	CurrentHackStepIndex = 0;
	BiometricsComp->bIsHacking = true;

	// With Whisper on the phone the hack has two steps: she solves the puzzle, then Kaelen types the code.
	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UCNCompanionSubsystem* Companion = GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr;
	bHackSequenceLocked = ActiveProtocolData.PuzzleType == ECNHackPuzzleType::SignalRoute && Companion && Companion->CanWhisperSolve();

	BroadcastHackStep();
}

void UTacticalComponent::StartHacking()
{
	if (!BiometricsComp || BiometricsComp->bHasPassedOut || BiometricsComp->bIsCalibrating) return;
	BiometricsComp->bIsHacking = true;
}

void UTacticalComponent::StopHacking()
{
	if (BiometricsComp)
	{
		BiometricsComp->bIsHacking = false;
	}

	ActiveTerminal = nullptr;
	CurrentHackStepIndex = 0;
	bHackSequenceLocked = false;
	OnHackMinigameUpdated.Broadcast(false, FText::GetEmpty(), TArray<int32>(), 0);
}

void UTacticalComponent::SubmitHackInput(int32 InputDigit)
{
	// The same keys answer an Enforcer's question (S3) and the prompts of a locked terminal (S8).
	if (BiometricsComp && BiometricsComp->bIsInterrogated)
	{
		if (UCNInterrogationSubsystem* Interrogation = UCNInterrogationSubsystem::Get(this))
		{
			Interrogation->SubmitAnswer(InputDigit);
		}
		return;
	}

	if (!IsCurrentlyHacking() || !ActiveTerminal) return;

	if (bHackSequenceLocked)
	{
		// He does not have the code yet, so a key press costs nothing.
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("HackLocked", "NO CODE YET. WHISPER IS ON THE LOCK."), ECNMessageSeverity::Info, 1.5f);
		return;
	}

	const TArray<int32>& Seq = ActiveProtocolData.CodeSequence;
	if (!Seq.IsValidIndex(CurrentHackStepIndex)) return;

	if (Seq[CurrentHackStepIndex] == InputDigit)
	{
		CurrentHackStepIndex++;

		if (CurrentHackStepIndex >= Seq.Num())
		{
			CompleteActiveHack();
			return;
		}

		BroadcastHackStep();
	}
	else
	{
		UE_LOG(LogCNHacking, Log, TEXT("Hack input error (pressed %d)"), InputDigit);
		ApplyHackError(
			FText::Format(LOCTEXT("BreachError", "BREACH ERROR! +{0} BPM, ALARM TRIGGERED. SEQUENCE RESET."), FMath::RoundToInt(ActiveProtocolData.ErrorPenaltyBPM)),
			FName("HackErrorAlarm"));
	}
}

void UTacticalComponent::CompleteActiveHack()
{
	if (!IsCurrentlyHacking() || !ActiveTerminal) return;

	// Terminal first: StopHacking broadcasts the end of the hack, and the listeners read bIsHacked
	// to tell a breach from an abort (Whisper's line, the phone's result).
	ATerminal* Terminal = ActiveTerminal;
	Terminal->CompleteTerminalHack();
	StopHacking();

	// S8: the Data-Hub terminal does not let go yet.
	if (UCNIdentifyComponent* Identify = Terminal->FindComponentByClass<UCNIdentifyComponent>())
	{
		Identify->StartIdentify(Cast<APawn>(GetOwner()));
	}
}

void UTacticalComponent::ApplyHackError(const FText& HUDMessage, FName NoiseTag)
{
	if (!IsCurrentlyHacking() || !ActiveTerminal) return;

	CurrentHackStepIndex = 0;

	if (BiometricsComp)
	{
		BiometricsComp->IncreaseBPM(ActiveProtocolData.ErrorPenaltyBPM);
	}

	if (AActor* Owner = GetOwner())
	{
		UAISense_Hearing::ReportNoiseEvent(
			GetWorld(),
			Owner->GetActorLocation(),
			1.0f,
			Owner,
			1800.0f,
			NoiseTag
		);
	}

	UE_LOG(LogCNHacking, Log, TEXT("Hack error '%s': +%.0f BPM, noise reported, sequence reset"),
		*NoiseTag.ToString(), ActiveProtocolData.ErrorPenaltyBPM);
	UCNMessageSubsystem::SendHUD(this, HUDMessage, ECNMessageSeverity::Alert, 3.0f);

	BroadcastHackStep();
}

void UTacticalComponent::BroadcastHackStep()
{
	if (bHackSequenceLocked)
	{
		// No digits for the HUD. The phone reads the real title from GetActiveHackProtocol.
		OnHackMinigameUpdated.Broadcast(true, LOCTEXT("HackWait", "WHISPER IS ON THE LOCK. KEEP YOUR PULSE DOWN."), TArray<int32>(), 0);
		return;
	}

	OnHackMinigameUpdated.Broadcast(true, ActiveProtocolData.ProtocolTitle, ActiveProtocolData.CodeSequence, CurrentHackStepIndex);
	PrintHackSequenceStatus();
}

void UTacticalComponent::UnlockHackSequence(bool bFromWhisper)
{
	if (!bHackSequenceLocked || !IsCurrentlyHacking()) return;

	bHackSequenceLocked = false;
	CurrentHackStepIndex = 0;

	UE_LOG(LogCNHacking, Log, TEXT("Hack: key sequence shown to Kaelen (%s)"), bFromWhisper ? TEXT("Whisper solved the puzzle") : TEXT("Whisper is gone"));
	if (bFromWhisper)
	{
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("HackCodeSent", "WHISPER SENT THE CODE. TYPE IT."), ECNMessageSeverity::Success, 3.0f);
	}
	else
	{
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("HackAlone", "WHISPER IS GONE. BREAK THE CODE YOURSELF."), ECNMessageSeverity::Warning, 3.0f);
	}
	BroadcastHackStep();
}

bool UTacticalComponent::GetActiveHackProtocol(FHackingProtocolRow& OutProtocol) const
{
	if (!IsCurrentlyHacking()) return false;
	OutProtocol = ActiveProtocolData;
	return true;
}

bool UTacticalComponent::IsCurrentlyHacking() const
{
	return BiometricsComp && BiometricsComp->bIsHacking && (ActiveTerminal != nullptr);
}

void UTacticalComponent::PrintHackSequenceStatus() const
{
	// The HUD's Panel_HackMinigame shows the sequence (OnHackMinigameUpdated). This only logs it,
	// at Verbose:  console "Log LogCNHacking Verbose"  to see it in the Output Log.
	if (!UE_LOG_ACTIVE(LogCNHacking, Verbose)) return;

	FString SeqStr;
	for (int32 i = 0; i < ActiveProtocolData.CodeSequence.Num(); ++i)
	{
		if (i < CurrentHackStepIndex)
		{
			SeqStr += TEXT("[OK] ");
		}
		else if (i == CurrentHackStepIndex)
		{
			SeqStr += FString::Printf(TEXT(">>[%d]<< "), ActiveProtocolData.CodeSequence[i]);
		}
		else
		{
			SeqStr += FString::Printf(TEXT("[%d] "), ActiveProtocolData.CodeSequence[i]);
		}
	}

	UE_LOG(LogCNHacking, Verbose, TEXT("%s | sequence: %s"), *ActiveProtocolData.ProtocolTitle.ToString(), *SeqStr);
}

void UTacticalComponent::AddEMPChip(int32 Amount)
{
	EMPChips = FMath::Max(0, EMPChips + Amount);
	OnEMPCountChanged.Broadcast(EMPChips);
}

void UTacticalComponent::ThrowEMP()
{
	if (BiometricsComp && (BiometricsComp->bHasPassedOut || BiometricsComp->bIsCalibrating || BiometricsComp->bIsHacking || BiometricsComp->bIsHiding || BiometricsComp->bIsInterrogated))
	{
		return;
	}

	if (EMPChips <= 0 || !DecoyClass) return;

	AActor* Owner = GetOwner();
	APlayerCameraManager* CamManager = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Owner || !CamManager) return;

	// The camera sits over the shoulder, so a throw parallel to it lands beside the target.
	// Aim at the point under the screen centre instead, like FireWeapon.
	constexpr float MaxAimDistance = 3000.0f;
	constexpr float MinAimDistance = 100.0f;    // closer than this (wall in the face): keep the camera direction
	constexpr float MaxLiftDistance = 1200.0f;  // farther targets get no extra lift, the throw falls short

	const FVector CamLocation = CamManager->GetCameraLocation();
	const FVector CamDir = CamManager->GetCameraRotation().Vector();
	const FVector HandLocation = Owner->GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);

	// Start level with the hand: anything between the camera and the player is not a target.
	const FVector TraceStart = CamLocation + CamDir * FMath::Max(0.0, FVector::DotProduct(HandLocation - CamLocation, CamDir));
	const FVector TraceEnd = TraceStart + CamDir * MaxAimDistance;

	FCollisionQueryParams AimParams;
	AimParams.AddIgnoredActor(Owner);
	FHitResult AimHit;
	const bool bAimHit = GetWorld()->LineTraceSingleByChannel(AimHit, TraceStart, TraceEnd, ECC_Weapon, AimParams);

	const float LaunchSpeed = FMath::Max(DecoyClass->GetDefaultObject<AEMPDecoy>()->LaunchSpeed, 1.0f);
	FVector AimPoint = bAimHit ? AimHit.ImpactPoint : TraceEnd;

	const APawn* AssistTarget = FindEMPAimAssistTarget(TraceStart, CamDir, FVector::Dist(TraceStart, AimPoint), HandLocation);
	if (AssistTarget)
	{
		// Body centre, plus where it will be when the decoy gets there.
		const FVector Centre = AssistTarget->GetActorLocation();
		AimPoint = Centre + AssistTarget->GetVelocity() * (FVector::Dist(Centre, HandLocation) / LaunchSpeed);
	}

	FVector ToTarget = AimPoint - HandLocation;
	const float AimDistance = ToTarget.Size();
	if (!AssistTarget && AimDistance < MinAimDistance)
	{
		ToTarget = CamDir;
	}
	else
	{
		// Raise the aim by what gravity takes away on the way there.
		const float FlightTime = FMath::Min(AimDistance, MaxLiftDistance) / LaunchSpeed;
		ToTarget.Z += 0.5f * FMath::Abs(GetWorld()->GetGravityZ()) * FMath::Square(FlightTime);
	}

	const FRotator AimRotation = ToTarget.Rotation();
	const FVector SpawnLocation = HandLocation + AimRotation.Vector() * 65.0f;

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Owner;
	SpawnParams.Instigator = Cast<APawn>(Owner);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	if (GetWorld()->SpawnActor<AEMPDecoy>(DecoyClass, SpawnLocation, AimRotation, SpawnParams))
	{
		EMPChips--;
		OnEMPCountChanged.Broadcast(EMPChips);
	}
}

const APawn* UTacticalComponent::FindEMPAimAssistTarget(const FVector& AimStart, const FVector& AimDir, float AimLength, const FVector& HandLocation) const
{
	if (EMPAimAssistRadius <= 0.0f) return nullptr;

	const APawn* Best = nullptr;
	float BestOffset = EMPAimAssistRadius;

	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		const APawn* Candidate = *It;
		if (!Candidate || Candidate == GetOwner()) continue;

		const UHealthComponent* Health = Candidate->FindComponentByClass<UHealthComponent>();
		if (!Health || Health->bIsDead || !Health->bCanBeStunnedByEMP) continue;

		// In front of the player and not behind the point he looks at (aiming at the floor by its feet still counts).
		const FVector Centre = Candidate->GetActorLocation();
		const float Along = FVector::DotProduct(Centre - AimStart, AimDir);
		if (Along <= 0.0f || Along > AimLength + EMPAimAssistRadius) continue;

		const float Offset = FMath::PointDistToLine(Centre, AimDir, AimStart);
		if (Offset >= BestOffset) continue;

		// No help through walls.
		FCollisionQueryParams Params;
		Params.AddIgnoredActor(GetOwner());
		Params.AddIgnoredActor(Candidate);
		FHitResult Blocker;
		if (GetWorld()->LineTraceSingleByChannel(Blocker, HandLocation, Centre, ECC_Weapon, Params)) continue;

		Best = Candidate;
		BestOffset = Offset;
	}
	return Best;
}

void UTacticalComponent::SetAiming(bool bNewAiming)
{
	if (BiometricsComp && (BiometricsComp->bHasPassedOut || BiometricsComp->bIsHiding || BiometricsComp->bIsHacking || BiometricsComp->bIsInterrogated))
	{
		bNewAiming = false;
	}

	if (bIsAiming != bNewAiming)
	{
		bIsAiming = bNewAiming;
		OnAimStateChanged.Broadcast(bIsAiming);
	}
}

void UTacticalComponent::ReloadWeapon()
{
	if (IsCurrentlyHacking() || (BiometricsComp && (BiometricsComp->bHasPassedOut || BiometricsComp->bIsInterrogated))) return;

	CurrentAmmo = MaxAmmo;
	OnAmmoChanged.Broadcast(CurrentAmmo, MaxAmmo);

	UE_LOG(LogCNCombat, Log, TEXT("Weapon reloaded %d/%d"), CurrentAmmo, MaxAmmo);
	UCNMessageSubsystem::SendHUD(this, LOCTEXT("Reloaded", "WEAPON RELOADED"), ECNMessageSeverity::Info, 1.5f);
}

void UTacticalComponent::FireWeapon()
{
	if (BiometricsComp && (BiometricsComp->bHasPassedOut || BiometricsComp->bIsCalibrating || BiometricsComp->bIsHacking || BiometricsComp->bIsHiding || BiometricsComp->bIsInterrogated))
	{
		return;
	}

	if (CurrentAmmo <= 0)
	{
		UCNMessageSubsystem::SendHUD(this, LOCTEXT("OutOfAmmo", "OUT OF AMMO! PRESS [R] TO RELOAD"), ECNMessageSeverity::Warning, 2.0f);
		return;
	}

	AActor* Owner = GetOwner();
	APlayerCameraManager* CamManager = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Owner || !CamManager) return;

	CurrentAmmo--;
	TriggerCameraShake(0.8f);
	OnAmmoChanged.Broadcast(CurrentAmmo, MaxAmmo);

	if (BiometricsComp)
	{
		BiometricsComp->IncreaseBPM(6.0f);
	}

	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Owner->GetActorLocation(), 1.0f, Owner, GunshotNoiseRadius, NoiseTagGunshot);

	const FVector TraceStart = CamManager->GetCameraLocation();
	const FVector TraceEnd = TraceStart + (CamManager->GetCameraRotation().Vector() * WeaponRange);

	FHitResult Hit;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Owner);
	Params.bTraceComplex = true;
	Params.bReturnPhysicalMaterial = true;

	bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Weapon, Params);
	UHealthComponent* TargetHealth = (bHit && Hit.GetActor()) ? Hit.GetActor()->FindComponentByClass<UHealthComponent>() : nullptr;

	if (!TargetHealth)
	{
		// Forgiving fallback (e.g. drone shot from below). Same Weapon channel, so capsules are
		// still ignored and a skeletal hit keeps its BoneName.
		FCollisionQueryParams SweepParams;
		SweepParams.AddIgnoredActor(Owner);
		SweepParams.bReturnPhysicalMaterial = true;

		FHitResult SweepHit;
		if (GetWorld()->SweepSingleByChannel(SweepHit, TraceStart, TraceEnd, FQuat::Identity, ECC_Weapon, FCollisionShape::MakeSphere(15.0f), SweepParams))
		{
			if (SweepHit.GetActor())
			{
				TargetHealth = SweepHit.GetActor()->FindComponentByClass<UHealthComponent>();
				if (TargetHealth)
				{
					Hit = SweepHit;
					bHit = true;
				}
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugTrace)
	{
		DrawDebugLine(GetWorld(), Owner->GetActorLocation() + FVector(0, 0, 50), bHit ? Hit.ImpactPoint : TraceEnd, TargetHealth ? FColor::Green : FColor::Orange, false, 1.2f, 0, 1.5f);
	}
#endif

	const FVector ShotDir = (TraceEnd - TraceStart).GetSafeNormal();

	if (TargetHealth)
	{
		TargetHealth->ApplyTacticalDamage(WeaponDamage, Hit.BoneName, Owner);
	}
	else if (bHit && Hit.GetActor())
	{
		// Non-character targets (e.g. ACNConstrainedProp chain) get standard point damage so they can react.
		UGameplayStatics::ApplyPointDamage(Hit.GetActor(), WeaponDamage, ShotDir, Hit, GetOwnerPlayerController(), Owner, UDamageType::StaticClass());
	}

	// Physics push on anything simulating (crates, lamp, sign, door leaf).
	if (bHit && WeaponImpulse > 0.0f)
	{
		UPrimitiveComponent* HitComp = Hit.GetComponent();
		if (HitComp && HitComp->IsSimulatingPhysics(Hit.BoneName))
		{
			HitComp->AddImpulseAtLocation(ShotDir * WeaponImpulse, Hit.ImpactPoint, Hit.BoneName);
			UE_LOG(LogCNCombat, Verbose, TEXT("Shot pushed %s (%s)"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(HitComp));
		}
	}
}

void UTacticalComponent::TriggerCameraShake(float Intensity)
{
	PlayOneShotShake(CombatCameraShakeClass, Intensity);
}

void UTacticalComponent::TriggerHitShake(float Intensity)
{
	PlayOneShotShake(HitCameraShakeClass, Intensity);
}

APlayerController* UTacticalComponent::GetOwnerPlayerController() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	return OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
}

void UTacticalComponent::PlayOneShotShake(TSubclassOf<UCameraShakeBase> ShakeClass, float Scale) const
{
	if (!ShakeClass || Scale <= 0.0f)
	{
		return;
	}

	if (APlayerController* PC = GetOwnerPlayerController())
	{
		PC->ClientStartCameraShake(ShakeClass, Scale);
	}
}

void UTacticalComponent::UpdateStressShake()
{
	if (!StressCameraShakeClass || !BiometricsComp)
	{
		StopStressShake(false);
		return;
	}

	const float Range = FMath::Max(StressShakeFullBPM - StressShakeStartBPM, 1.0f);
	const float StressAlpha = FMath::Clamp((BiometricsComp->CurrentBPM - StressShakeStartBPM) / Range, 0.0f, 1.0f);

	if (StressAlpha <= 0.0f)
	{
		StopStressShake(false);
		return;
	}

	const float TargetScale = StressAlpha * StressShakeMaxScale;

	// Restart if the instance ended (e.g. the asset was given a finite Duration).
	if (!ActiveStressShake.IsValid() || ActiveStressShake->IsFinished())
	{
		APlayerController* PC = GetOwnerPlayerController();
		if (!PC || !PC->PlayerCameraManager)
		{
			return;
		}
		ActiveStressShake = PC->PlayerCameraManager->StartCameraShake(StressCameraShakeClass, TargetScale);
	}

	if (ActiveStressShake.IsValid())
	{
		ActiveStressShake->ShakeScale = TargetScale;
	}
}

void UTacticalComponent::StopStressShake(bool bImmediately)
{
	if (!ActiveStressShake.IsValid())
	{
		ActiveStressShake.Reset();
		return;
	}

	if (APlayerController* PC = GetOwnerPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StopCameraShake(ActiveStressShake.Get(), bImmediately);
		}
	}
	ActiveStressShake.Reset();
}

void UTacticalComponent::CheatToggleDebugVisuals()
{
#if !UE_BUILD_SHIPPING
	bDrawDebugTrace = !bDrawDebugTrace;

	for (TActorIterator<AStateAIController> It(GetWorld()); It; ++It)
	{
		if (AStateAIController* AICon = *It)
		{
			AICon->bDrawDebugAI = bDrawDebugTrace;
		}
	}

	// Debug screen messages (damage numbers, EMP stun, squad broadcasts) follow the same toggle.
	if (UCNMessageSubsystem* Messages = UCNMessageSubsystem::Get(this))
	{
		Messages->SetDebugMessagesEnabled(bDrawDebugTrace);
	}

	const FString Msg = FString::Printf(TEXT("[DEBUG] Visual debugging (traces, AI cones, debug messages): %s"), bDrawDebugTrace ? TEXT("ENABLED") : TEXT("DISABLED"));
	UE_LOG(LogColdNeonBreach, Log, TEXT("%s"), *Msg);
	UCNMessageSubsystem::SendDebug(this, Msg, FColor::Cyan, 3.0f, /*bAlwaysShow*/ true);
#endif
}

void UTacticalComponent::CheatToggleGodMode()
{
#if !UE_BUILD_SHIPPING
	if (BiometricsComp)
	{
		BiometricsComp->bGodMode = !BiometricsComp->bGodMode;
		const FString Msg = FString::Printf(TEXT("[CHEAT] Biometric God Mode (70 BPM lock): %s"), BiometricsComp->bGodMode ? TEXT("ON") : TEXT("OFF"));
		UE_LOG(LogColdNeonBreach, Log, TEXT("%s"), *Msg);
		UCNMessageSubsystem::SendDebug(this, Msg, FColor::Green, 3.0f, /*bAlwaysShow*/ true);
	}
#endif
}

void UTacticalComponent::CheatGrantResources()
{
#if !UE_BUILD_SHIPPING
	AddEMPChip(5);
	ReloadWeapon();

	UE_LOG(LogColdNeonBreach, Log, TEXT("[CHEAT] Granted +5 EMP chips and full ammo"));
	UCNMessageSubsystem::SendDebug(this, TEXT("[CHEAT] Granted +5 EMP chips & full ammo"), FColor::Yellow, 3.0f, /*bAlwaysShow*/ true);
#endif
}

void UTacticalComponent::CheatUnlockAllDoors()
{
#if !UE_BUILD_SHIPPING
	int32 UnlockedCount = 0;
	for (TActorIterator<ABlastDoor> It(GetWorld()); It; ++It)
	{
		if (ABlastDoor* Door = *It)
		{
			if (!Door->bIsUnlocked)
			{
				Door->ForceUnlock();
				UnlockedCount++;
			}
		}
	}

	const FString Msg = FString::Printf(TEXT("[CHEAT] Force-unlocked %d blast door(s)"), UnlockedCount);
	UE_LOG(LogColdNeonBreach, Log, TEXT("%s"), *Msg);
	UCNMessageSubsystem::SendDebug(this, Msg, FColor::Magenta, 3.5f, /*bAlwaysShow*/ true);
#endif
}

#undef LOCTEXT_NAMESPACE
