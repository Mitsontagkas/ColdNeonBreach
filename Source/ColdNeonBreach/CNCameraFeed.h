// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CNCameraFeed.generated.h"

class ACNSecurityCamera;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

/**
 * Whisper Ops step 6: what a security camera sees, as a small JPEG for the phone (GET /cam?id=).
 *
 * One hidden actor per level, spawned by UCNCompanionSubsystem the first time the phone opens a feed.
 * It has a single SceneCapture that is moved to the camera being watched and renders only on request
 * (no capture every frame), so a closed feed costs nothing. 320x180, LDR final colour; the phone adds
 * the grey, scanlines and timestamp.
 * Console: CN.Companion.CamExposure <bias> if the feed is too dark or too bright.
 */
UCLASS(NotBlueprintable, NotPlaceable)
class COLDNEONBREACH_API ACNCameraFeed : public AActor
{
	GENERATED_BODY()

public:
	ACNCameraFeed();

	/** Renders the camera's view now and encodes it. Blocks the game thread for the GPU readback (~1-2 ms). */
	bool CaptureJpeg(const ACNSecurityCamera* Camera, int32 Quality, TArray<uint8>& OutJpeg);

private:
	UPROPERTY(VisibleAnywhere, Category = "Feed")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> Target;

	void EnsureTarget();
};
