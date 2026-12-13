// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "HttpRouteHandle.h"
#include "HttpResultCallback.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "CNSignalRoutePuzzle.h"
#include "Terminal.h"
#include "CNCompanionSubsystem.generated.h"

class IHttpRouter;
class UTacticalComponent;
class UBiometricsComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCNCompanionStatusChanged, bool, bListening, FText, Url, FText, PairCode, bool, bPhoneConnected);

/** HTTP routes served to the phone. */
enum class ECNCompanionRoute : uint8
{
	Page,
	State,
	Input,
	Rotate
};

/**
 * Phone companion for the hacking minigame.
 *
 * The game hosts a tiny web server on the LAN (built-in HTTPServer module). A phone on the same
 * Wi-Fi opens http://<PC IP>:<port>, enters the pairing code shown on the HUD and plays the hack
 * on its touchscreen. The phone polls GET /state and sends POST /input (key 1-4) or POST /rotate
 * (Signal Route tile). The game stays the authority: it generates the puzzle, validates every move
 * and completes or penalises the hack through UTacticalComponent. The keyboard key sequence keeps
 * working in parallel, so the game never depends on the phone.
 *
 * GameInstance subsystem so the port is opened once and survives level changes.
 * Console: CN.Companion.Enable, CN.Companion.Port (read at startup), CN.Companion.Status,
 * CN.Companion.SolveRoute (non-Shipping cheat).
 */
UCLASS()
class COLDNEONBREACH_API UCNCompanionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Null-safe lookup from any world object. */
	static UCNCompanionSubsystem* Get(const UObject* WorldContextObject);

	/** Fired when the server starts or the phone connects / disconnects. The HUD binds to this. */
	UPROPERTY(BlueprintAssignable, Category = "ColdNeon|Companion")
	FOnCNCompanionStatusChanged OnCompanionStatusChanged;

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	bool IsListening() const { return bListening; }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	bool IsPhoneConnected() const { return bPhoneConnected; }

	/** e.g. "http://192.168.1.23:8080". Empty when not listening. */
	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	FText GetCompanionUrl() const { return FText::FromString(CompanionUrl); }

	UFUNCTION(BlueprintPure, Category = "ColdNeon|Companion")
	FText GetPairCode() const { return FText::FromString(PairCode); }

	/** Re-broadcasts the current status (used by the HUD right after binding). */
	void BroadcastStatus();

	/** Logs URL, pairing code and puzzle state (console: CN.Companion.Status). */
	void LogStatus() const;

	/** Debug cheat: solves the active Signal Route puzzle (console: CN.Companion.SolveRoute). */
	void CheatSolveRoute();

private:
	// --- HTTP ---
	bool HandleRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete, ECNCompanionRoute Route);
	TUniquePtr<FHttpServerResponse> ProcessRoute(ECNCompanionRoute Route, const TMap<FString, FString>& Query);
	TUniquePtr<FHttpServerResponse> MakeStateResponse();
	bool StartServer();
	void StopServer();
	FString FindLanAddress() const;

	TSharedPtr<IHttpRouter> Router;
	TArray<FHttpRouteHandle> RouteHandles;
	int32 Port = 8080;
	bool bListening = false;
	FString PairCode;
	FString CompanionUrl;

	// --- Phone link ---
	double LastPhoneRequestTime = -1000.0;
	bool bPhoneConnected = false;

	// --- Game binding ---
	FTSTicker::FDelegateHandle TickerHandle;
	bool TickCompanion(float DeltaTime);
	void RefreshPlayerBinding();
	UTacticalComponent* GetTactical() const;
	UBiometricsComponent* GetBiometrics() const;

	UFUNCTION()
	void HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex);

	TWeakObjectPtr<UTacticalComponent> BoundTactical;

	// Cached hack state (from UTacticalComponent::OnHackMinigameUpdated).
	bool bHackActive = false;
	FText HackTitle;
	TArray<int32> HackSequence;
	int32 HackStep = 0;
	TWeakObjectPtr<ATerminal> HackTerminal;

	// --- Signal Route ---
	void StartRoutePuzzle(const FHackingProtocolRow& Protocol);
	void ClearRoutePuzzle();
	void OnRouteChanged(bool bPlayerMove);

	FCNSignalRoutePuzzle Route;
	bool bRouteActive = false;
	bool bRouteTouchingIce = false;
	float GlitchBPMThreshold = 110.0f;
	float GlitchInterval = 2.5f;
	float GlitchAccumulator = 0.0f;
	FRandomStream GlitchStream;

	// Counters the phone watches to play feedback (flash, shake, result screen).
	int32 Revision = 0;
	int32 AlertSerial = 0;
	int32 GlitchSerial = 0;
	int32 ResultSerial = 0;
	FString LastResult = TEXT("none");
};
