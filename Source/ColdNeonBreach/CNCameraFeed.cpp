// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCameraFeed.h"
#include "CNSecurityCamera.h"
#include "ColdNeonBreach.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

namespace CNCameraFeedUtil
{
	static constexpr int32 FeedWidth = 320;
	static constexpr int32 FeedHeight = 180;

	/** The lens sits this far in front of the camera head so the head mesh never fills the frame. */
	static constexpr float LensOffset = 25.0f;

	static TAutoConsoleVariable<float> CVarFeedExposure(
		TEXT("CN.Companion.CamExposure"),
		0.0f,
		TEXT("Exposure bias (stops) of the phone camera feed. Raise it if the feed is too dark."),
		ECVF_Default);
}

ACNCameraFeed::ACNCameraFeed()
{
	PrimaryActorTick.bCanEverTick = false;
	SetCanBeDamaged(false);

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
	RootComponent = Capture;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	// Keeps eye adaptation between captures, so the exposure does not jump on every frame.
	Capture->bAlwaysPersistRenderingState = true;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->FOVAngle = 70.0f;
	Capture->ShowFlags.SetMotionBlur(false);
}

void ACNCameraFeed::EnsureTarget()
{
	if (Target) return;

	Target = NewObject<UTextureRenderTarget2D>(this, TEXT("CameraFeedTarget"));
	Target->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA8;
	Target->ClearColor = FLinearColor::Black;
	Target->bAutoGenerateMips = false;
	Target->InitAutoFormat(CNCameraFeedUtil::FeedWidth, CNCameraFeedUtil::FeedHeight);
	Target->UpdateResourceImmediate(true);
	Capture->TextureTarget = Target;
}

bool ACNCameraFeed::CaptureJpeg(const ACNSecurityCamera* Camera, int32 Quality, TArray<uint8>& OutJpeg)
{
	if (!Camera || !Capture) return false;
	EnsureTarget();

	// Look through the camera head: the pivot carries the sweep yaw and the pitch set in the Details panel.
	const USceneComponent* Lens = Camera->Pivot ? Camera->Pivot.Get() : Camera->GetRootComponent();
	if (!Lens) return false;
	SetActorLocationAndRotation(Lens->GetComponentLocation() + Lens->GetForwardVector() * CNCameraFeedUtil::LensOffset,
		Lens->GetComponentRotation());

	// A little wider than the detection cone, so Kaelen sees the edge of what it can see.
	Capture->FOVAngle = FMath::Clamp(Camera->ViewHalfAngle * 2.0f + 10.0f, 50.0f, 100.0f);
	Capture->HiddenActors.Reset();
	Capture->HiddenActors.Add(const_cast<ACNSecurityCamera*>(Camera));
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true;
	Capture->PostProcessSettings.AutoExposureBias = CNCameraFeedUtil::CVarFeedExposure.GetValueOnGameThread();
	Capture->PostProcessBlendWeight = 1.0f;

	Capture->CaptureScene();

	FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	if (!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num() != CNCameraFeedUtil::FeedWidth * CNCameraFeedUtil::FeedHeight)
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Companion: camera feed readback failed (%d pixels)"), Pixels.Num());
		return false;
	}
	for (FColor& Pixel : Pixels)
	{
		Pixel.A = 255;
	}

	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName(TEXT("ImageWrapper")));
	const TSharedPtr<IImageWrapper> Jpeg = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);
	if (!Jpeg.IsValid() || !Jpeg->SetRaw(Pixels.GetData(), Pixels.Num() * static_cast<int64>(sizeof(FColor)),
		CNCameraFeedUtil::FeedWidth, CNCameraFeedUtil::FeedHeight, ERGBFormat::BGRA, 8))
	{
		return false;
	}

	const TArray64<uint8> Compressed = Jpeg->GetCompressed(Quality);
	if (Compressed.Num() <= 0) return false;

	OutJpeg = TArray<uint8>(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
	return true;
}
