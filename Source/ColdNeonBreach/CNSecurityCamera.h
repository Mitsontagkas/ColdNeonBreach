// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNSecurityCamera.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class USpotLightComponent;

/** What a security camera is doing. Sent to the phone map as a lower-case code. */
UENUM(BlueprintType)
enum class ECNCameraState : uint8
{
	/** Sweeping, sees nothing. */
	Sweep,
	/** Sees Kaelen, detection meter filling. */
	Suspicious,
	/** Meter full: nearby AI was sent to where it saw him. */
	Alert,
	/** Whisper is feeding it a recorded loop: blind until the loop ends. */
	Looped,
	/** Switched off (Blueprint, future EMP/hack). */
	Disabled
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCNCameraStateChanged, ECNCameraState, OldState, ECNCameraState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCNCameraAlarm, FVector, SeenLocation);

/**
 * Security camera (GDD 12, Whisper Ops step 3).
 *
 * Sweeps its head between two yaw limits. Each tick it checks whether it can see Kaelen: range, view cone
 * and a line-of-sight trace, and he is never seen while hiding. Seeing him fills a detection meter
 * (DetectionTime seconds); a full meter raises the alarm: a noise event at the position where it saw him,
 * which the existing AI hearing turns into an investigation. While it keeps seeing him it re-reports his
 * position every AlarmRepeatInterval and turns to follow him.
 *
 * Whisper's "loop" ability (phone) calls StartLoop: the camera keeps sweeping but sees nothing.
 * The spotlight shows the cone and the state colour. Listed in GET /map as "cameras".
 */
UCLASS()
class COLDNEONBREACH_API ACNSecurityCamera : public AActor
{
	GENERATED_BODY()

public:
	ACNSecurityCamera();

	virtual void Tick(float DeltaTime) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// --- Components ---

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USceneComponent> Root;

	/** Mount (static part). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UStaticMeshComponent> BaseMesh;

	/** Rotates with the sweep. Its forward (X) is the view direction; pitch it down in the Details panel. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UStaticMeshComponent> HeadMesh;

	/** Shows the view cone. Cone angles and radius follow ViewHalfAngle / ViewDistance. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpotLightComponent> ConeLight;

	// --- Vision [TUNE] ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Vision", meta = (ClampMin = "100"))
	float ViewDistance = 1800.0f;

	/** Half angle of the view cone, degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Vision", meta = (ClampMin = "5", ClampMax = "80"))
	float ViewHalfAngle = 28.0f;

	/** Seconds of continuous sight to fill the meter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Vision", meta = (ClampMin = "0.1"))
	float DetectionTime = 1.5f;

	/** Meter lost per second (0-1 scale) while it does not see him. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Vision", meta = (ClampMin = "0"))
	float DetectionDecayPerSecond = 0.35f;

	/** Trace channel for line of sight. Visibility by default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Vision")
	TEnumAsByte<ECollisionChannel> SightChannel = ECC_Visibility;

	// --- Sweep [TUNE] ---

	/** Yaw either side of the actor's forward, degrees. 0 = fixed camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Sweep", meta = (ClampMin = "0", ClampMax = "170"))
	float SweepHalfAngle = 45.0f;

	/** Degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Sweep", meta = (ClampMin = "1"))
	float SweepSpeed = 22.0f;

	/** Seconds it holds at each end of the sweep. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Sweep", meta = (ClampMin = "0"))
	float SweepPause = 1.2f;

	/** Degrees per second when it turns to follow Kaelen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Sweep", meta = (ClampMin = "1"))
	float TrackSpeed = 70.0f;

	// --- Alarm [TUNE] ---

	/** How far the alarm noise carries (cm). AI hearing range still applies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Alarm", meta = (ClampMin = "100"))
	float AlarmRadius = 2500.0f;

	/** Seconds between position updates while it keeps seeing him in Alert. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Alarm", meta = (ClampMin = "0.5"))
	float AlarmRepeatInterval = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Alarm")
	bool bStartEnabled = true;

	// --- Phone feed (Whisper Ops step 6) ---

	/** Name on the phone map and feed, e.g. CAM-C1. Empty = CAM-<map id>. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Feed")
	FString CameraName;

	/** Solo mode (Whisper Ops step 7): the AI Whisper may loop this camera. Off for CAM-C4 (Core climax). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Feed")
	bool bAllowAILoop = true;

	// --- Look ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Look")
	FLinearColor SweepColor = FLinearColor(0.75f, 0.85f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Look")
	FLinearColor SuspiciousColor = FLinearColor(1.0f, 0.55f, 0.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Look")
	FLinearColor AlertColor = FLinearColor(1.0f, 0.06f, 0.04f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Look")
	FLinearColor LoopedColor = FLinearColor(0.2f, 0.35f, 0.25f);

	/** Spotlight intensity in Sweep; Looped uses a fraction of it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Look", meta = (ClampMin = "0"))
	float LightIntensity = 6000.0f;

	// --- Events ---

	UPROPERTY(BlueprintAssignable, Category = "Camera")
	FOnCNCameraStateChanged OnCameraStateChanged;

	/** Fired each time the alarm reports a position (first alert and repeats). */
	UPROPERTY(BlueprintAssignable, Category = "Camera")
	FOnCNCameraAlarm OnAlarm;

	// --- API ---

	/** Blind the camera for Seconds (Whisper's loop). Ignored while disabled. Returns false if it could not loop. */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	bool StartLoop(float Seconds);

	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetCameraEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Camera")
	ECNCameraState GetCameraState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Camera")
	bool IsLooped() const { return State == ECNCameraState::Looped; }

	/** 0-1. */
	UFUNCTION(BlueprintPure, Category = "Camera")
	float GetDetection() const { return Detection; }

	/** World yaw the camera looks at right now (phone map cone). */
	UFUNCTION(BlueprintPure, Category = "Camera")
	float GetViewYaw() const;

	/** Seconds left on the loop, 0 when not looped. */
	UFUNCTION(BlueprintPure, Category = "Camera")
	float GetLoopTimeLeft() const { return State == ECNCameraState::Looped ? LoopTimeLeft : 0.0f; }

	/** Lower-case state code for the phone ("sweep", "suspicious", "alert", "looped", "off"). */
	static const TCHAR* StateCode(ECNCameraState InState);

protected:
	virtual void BeginPlay() override;

private:
	bool CanSeePlayer(const APawn* Player) const;
	void SetState(ECNCameraState NewState);
	void RaiseAlarm(const FVector& SeenLocation);
	void UpdateSweep(float DeltaTime, const APawn* TrackTarget);
	void ApplyLook() const;
	void PushPhoneEvent(const TCHAR* Type);

	ECNCameraState State = ECNCameraState::Sweep;
	float Detection = 0.0f;
	float LoopTimeLeft = 0.0f;
	float AlarmCooldown = 0.0f;

	/** Pivot rotation set in the Details panel (pitch, base yaw). The sweep adds to its yaw. */
	FRotator PivotBaseRotation = FRotator::ZeroRotator;
	/** Head yaw relative to PivotBaseRotation, degrees. */
	float CurrentYaw = 0.0f;
	/** +1 / -1: sweep direction. */
	float SweepDir = 1.0f;
	float PauseLeft = 0.0f;
};
