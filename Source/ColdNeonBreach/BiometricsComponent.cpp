#pragma once

#include "BiometricsComponent.h"
#include "GameFramework/Actor.h"
#include "Perception/AISense_Hearing.h"
#include "CNCheckpointSubsystem.h"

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
				FName("HeavyBreathing")
			);
		}
	}
	else
	{
		BreathingNoiseTimer = 0.0f;
	}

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

bool UBiometricsComponent::CanPlayerMove() const
{
	return !bHasPassedOut && !bIsCalibrating && !bIsHacking && !bIsHiding;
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