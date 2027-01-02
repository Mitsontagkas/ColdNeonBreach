#pragma once

#include "BiometricsComponent.h"
#include "GameFramework/Actor.h"
#include "Perception/AISense_Hearing.h"
#include "CNCheckpointSubsystem.h"
#include "CNSuspicionComponent.h"
#include "ColdNeonBreach.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

const FName UBiometricsComponent::NoiseTagPulse(TEXT("Heartbeat"));
const FName UBiometricsComponent::NoiseTagBreathing(TEXT("HeavyBreathing"));
const FName UBiometricsComponent::NoiseTagSprint(TEXT("Sprint"));

namespace CNPulseUtil
{
	static TAutoConsoleVariable<int32> CVarPulseDebug(
		TEXT("CN.Pulse.Debug"), 0,
		TEXT("1 = draw how far the player's pulse is heard, and log every pulse noise"));

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdPulseSetBPM(
		TEXT("CN.Pulse.SetBPM"),
		TEXT("Sets the player's BPM (it keeps rising or falling from there): CN.Pulse.SetBPM 130"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APawn* Pawn = World ? UGameplayStatics::GetPlayerPawn(World, 0) : nullptr;
			UBiometricsComponent* Bio = Pawn ? Pawn->FindComponentByClass<UBiometricsComponent>() : nullptr;
			if (!Bio || Args.Num() == 0)
			{
				UE_LOG(LogCNAI, Warning, TEXT("CN.Pulse.SetBPM: needs a BPM value and a player pawn with a BiometricsComponent"));
				return;
			}
			// Through IncreaseBPM, so the HUD updates and MaxBPM still means a blackout.
			Bio->IncreaseBPM(FCString::Atof(*Args[0]) - Bio->CurrentBPM);
		}));
#endif
}

UBiometricsComponent::UBiometricsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UBiometricsComponent::BeginPlay()
{
	Super::BeginPlay();
	CurrentBPM = BaseBPM;
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
}

void UBiometricsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bGodMode)
	{
		CurrentBPM = BaseBPM;
		bIsExhausted = false;
		OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
		return;
	}
	if (bHasPassedOut) return;

	AActor* Owner = GetOwner();
	if (!Owner) return;

	const float CurrentSpeed = Owner->GetVelocity().Size2D();
	const float PreviousBPM = CurrentBPM;

	if (!bIsHoldingBreath)
	{
		HoldBreathTime = 0.0f;
	}
	if (bIsHoldingBreath)
	{
		HoldBreathTime += DeltaTime;
		if (HoldBreathTime <= 3.0f)
		{
			CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 6.0f);
		}
		else
		{
			CurrentBPM += 35.0f * DeltaTime;
		}
	}
	else if (bIsCalibrating)
	{
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 15.0f);
	}
	else if (bIsHiding)
	{
		HidingTime += DeltaTime;
		if (HidingTime <= 3.0f)
		{
			CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 10.0f);
		}
		else
		{
			CurrentBPM += 8.0f * DeltaTime;
		}
	}
	else if (CurrentSpeed >= SprintSpeedThreshold)
	{
		HidingTime = 0.0f;
		CurrentBPM += 12.0f * DeltaTime;
	}
	else if (bIsInDangerZone)
	{
		HidingTime = 0.0f;
		const float TargetStressBPM = FMath::Max(CurrentBPM, 110.0f);
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, TargetStressBPM, DeltaTime, 5.0f);
	}
	else
	{
		HidingTime = 0.0f;
		CurrentBPM = FMath::FInterpConstantTo(CurrentBPM, BaseBPM, DeltaTime, 4.0f);
	}

	CurrentBPM = FMath::Clamp(CurrentBPM, BaseBPM, MaxBPM);

	if (CurrentBPM >= 120.0f && !bIsHoldingBreath)
	{
		BreathingNoiseTimer += DeltaTime;
		if (BreathingNoiseTimer >= 1.0f) 
		{
			BreathingNoiseTimer = 0.0f;
			UAISense_Hearing::ReportNoiseEvent(
				GetWorld(),
				Owner->GetActorLocation(),
				0.8f,
				Owner,
				1200.0f,
				NoiseTagBreathing
			);
		}
	}
	else
	{
		BreathingNoiseTimer = 0.0f;
	}

	UpdatePulseNoise(DeltaTime);
	UpdateSprintNoise(DeltaTime, CurrentSpeed);

	//  (Exhaustion Hysteresis)
	if (CurrentBPM >= ExhaustionBPMThreshold && !bIsExhausted)
	{
		bIsExhausted = true;
	}
	else if (bIsExhausted && CurrentBPM <= (ExhaustionBPMThreshold - 20.0f))
	{
		bIsExhausted = false;
	}

	//  (PassOut)
	if (CurrentBPM >= MaxBPM && !bHasPassedOut)
	{
		PassOut();
		return;
	}

	//  UI
	if (!FMath::IsNearlyEqual(PreviousBPM, CurrentBPM, 0.05f))
	{
		OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
	}
}

float UBiometricsComponent::GetPulseRadius() const
{
	if (bHasPassedOut || CurrentBPM <= PulseThresholdBPM) return 0.0f;

	// Watched: a high BPM is suspicious to look at (S1), not a sound.
	const UCNSuspicionComponent* Suspicion = UCNSuspicionComponent::FindOn(GetOwner());
	if (Suspicion && Suspicion->IsWatched()) return 0.0f;

	return FMath::GetMappedRangeValueClamped(
		FVector2f(PulseThresholdBPM, PulseFullBPM), FVector2f(PulseMinRadius, PulseMaxRadius), CurrentBPM);
}

void UBiometricsComponent::UpdatePulseNoise(float DeltaTime)
{
	const float Radius = GetPulseRadius();
	if (Radius <= 0.0f)
	{
		PulseNoiseTimer = 0.0f;
		return;
	}

	AActor* Owner = GetOwner();
	const bool bDebug = CNPulseUtil::CVarPulseDebug.GetValueOnGameThread() != 0;

#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		DrawDebugCircle(GetWorld(), Owner->GetActorLocation(), Radius, 48, FColor::Red, false, -1.0f, 0, 4.0f,
			FVector::ForwardVector, FVector::RightVector, false);
	}
#endif

	PulseNoiseTimer += DeltaTime;
	if (PulseNoiseTimer < PulseInterval) return;
	PulseNoiseTimer = 0.0f;

	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Owner->GetActorLocation(), 1.0f, Owner, Radius, NoiseTagPulse);

	if (bDebug)
	{
		UE_LOG(LogCNAI, Log, TEXT("Pulse audible at %.0f BPM, radius %.0f cm"), CurrentBPM, Radius);
	}
}

void UBiometricsComponent::UpdateSprintNoise(float DeltaTime, float Speed)
{
	if (Speed < SprintSpeedThreshold || SprintNoiseRadius <= 0.0f || bIsHiding)
	{
		// The first step of the next run is heard at once.
		SprintNoiseTimer = SprintNoiseInterval;
		return;
	}

	SprintNoiseTimer += DeltaTime;
	if (SprintNoiseTimer < SprintNoiseInterval) return;
	SprintNoiseTimer = 0.0f;

	// Perception keeps one noise per source, the louder one: a step must never replace a shot of the same frame.
	// The loudness also scales the range, so it is divided out again.
	constexpr float Loudness = 0.5f;
	AActor* Owner = GetOwner();
	UAISense_Hearing::ReportNoiseEvent(GetWorld(), Owner->GetActorLocation(), Loudness, Owner, SprintNoiseRadius / Loudness, NoiseTagSprint);
}

bool UBiometricsComponent::CanPlayerMove() const
{
	return !bHasPassedOut && !bIsCalibrating && !bIsHacking && !bIsHiding && !bIsInterrogated;
}

bool UBiometricsComponent::CanPlayerSprint() const
{
	return CanPlayerMove() && !bIsExhausted && !bIsHoldingBreath;
}

void UBiometricsComponent::IncreaseBPM(float Amount)
{
	if (bHasPassedOut || bGodMode) return;
	if (bHasPassedOut) return;
	CurrentBPM = FMath::Clamp(CurrentBPM + Amount, BaseBPM, MaxBPM);
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);

	if (CurrentBPM >= MaxBPM)
	{
		PassOut();
	}
}

void UBiometricsComponent::DecreaseBPM(float Amount)
{
	if (bHasPassedOut) return;
	CurrentBPM = FMath::Clamp(CurrentBPM - Amount, BaseBPM, MaxBPM);
	OnBPMChanged.Broadcast(CurrentBPM, bIsExhausted);
}

void UBiometricsComponent::StartCalibration()
{
	if (bHasPassedOut || bIsHacking) return;
	bIsCalibrating = true;
}

void UBiometricsComponent::StopCalibration()
{
	bIsCalibrating = false;
}

void UBiometricsComponent::StartHoldingBreath()
{
	if (bHasPassedOut || bIsExhausted) return;
	bIsHoldingBreath = true;
}

void UBiometricsComponent::StopHoldingBreath()
{
	bIsHoldingBreath = false;
}

void UBiometricsComponent::SetInDangerZone(bool bInDanger)
{
	if (bInDanger)
	{
		AddDangerSource(this);
	}
	else
	{
		RemoveDangerSource(this);
	}
}

void UBiometricsComponent::AddDangerSource(UObject* Source)
{
	if (!Source) return;
	DangerSources.AddUnique(TWeakObjectPtr<UObject>(Source));
	RefreshDangerZone();
}

void UBiometricsComponent::RemoveDangerSource(UObject* Source)
{
	if (Source)
	{
		DangerSources.Remove(TWeakObjectPtr<UObject>(Source));
	}
	RefreshDangerZone();
}

void UBiometricsComponent::RefreshDangerZone()
{
	DangerSources.RemoveAll([](const TWeakObjectPtr<UObject>& Entry) { return !Entry.IsValid(); });
	bIsInDangerZone = DangerSources.Num() > 0;
}

void UBiometricsComponent::PassOut()
{
	if (bHasPassedOut) return;
	Incapacitate();

	OnPlayerPassedOut.Broadcast();

	// Fail state + fail screen + respawn at the last checkpoint (S0).
	if (UCNCheckpointSubsystem* Checkpoints = UCNCheckpointSubsystem::Get(this))
	{
		Checkpoints->TriggerFail(ECNFailState::Blackout, GetOwner());
	}
}

void UBiometricsComponent::Incapacitate()
{
	if (bHasPassedOut) return;
	bHasPassedOut = true;
	bIsCalibrating = false;
	bIsHoldingBreath = false;
}