// Fill out your copyright notice in the Description page of Project Settings.

#include "CNCompanionSubsystem.h"
#include "CNCompanionPage.h"
#include "CNMessageSubsystem.h"
#include "ColdNeonBreach.h"
#include "TacticalComponent.h"
#include "BiometricsComponent.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpPath.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "Sockets.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"

#define LOCTEXT_NAMESPACE "ColdNeonCompanion"

namespace CNCompanion
{
	/** Path of the phone page. The phone opens http://<pc-ip>:<port>/hack */
	static const TCHAR* PagePath = TEXT("/hack");

	static TAutoConsoleVariable<int32> CVarEnable(
		TEXT("CN.Companion.Enable"), 1,
		TEXT("1 = host the phone companion web server for the hacking minigame (read when the game starts)."),
		ECVF_Default);

	static TAutoConsoleVariable<int32> CVarPort(
		TEXT("CN.Companion.Port"), 8080,
		TEXT("TCP port of the phone companion web server (read when the game starts)."),
		ECVF_Default);

	/** The phone polls every ~150 ms; no request for this long means it is gone. */
	constexpr double PhoneTimeoutSeconds = 2.0;

	/** Ticker period. Real time, not game time. */
	constexpr float TickPeriod = 0.1f;

	static UCNCompanionSubsystem* FromWorld(UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UCNCompanionSubsystem>() : nullptr;
	}

	static FAutoConsoleCommandWithWorld CmdStatus(
		TEXT("CN.Companion.Status"),
		TEXT("Logs the phone companion URL, pairing code and puzzle state."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UCNCompanionSubsystem* Companion = FromWorld(World))
			{
				Companion->LogStatus();
			}
		}));

#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorld CmdSolveRoute(
		TEXT("CN.Companion.SolveRoute"),
		TEXT("Cheat: solves the active Signal Route puzzle (non-Shipping builds only)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UCNCompanionSubsystem* Companion = FromWorld(World))
			{
				Companion->CheatSolveRoute();
			}
		}));
#endif

	static TUniquePtr<FHttpServerResponse> MakeJson(const FString& Json, EHttpServerResponseCodes Code = EHttpServerResponseCodes::Ok)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(Json, TEXT("application/json"));
		Response->Code = Code;
		Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("no-store") });
		return Response;
	}

	static TUniquePtr<FHttpServerResponse> MakeError(const FString& Error, EHttpServerResponseCodes Code)
	{
		return MakeJson(FString::Printf(TEXT("{\"error\":\"%s\"}"), *Error), Code);
	}

	static const TCHAR* TileTypeCode(ECNRouteTileType Type)
	{
		switch (Type)
		{
		case ECNRouteTileType::Straight: return TEXT("S");
		case ECNRouteTileType::Corner:   return TEXT("C");
		case ECNRouteTileType::Tee:      return TEXT("T");
		default:                         return TEXT("X");
		}
	}

	static TAutoConsoleVariable<FString> CVarAddress(
		TEXT("CN.Companion.Address"), TEXT(""),
		TEXT("Optional LAN IP shown to the player for the phone URL. Empty = detect automatically (read when the game starts)."),
		ECVF_Default);

	/** Local IPv4 of the adapter that holds the default route, or empty. Sends no traffic. */
	static FString FindDefaultRouteAddress(ISocketSubsystem& Sockets)
	{
		FString Result;
		FSocket* Probe = Sockets.CreateSocket(NAME_DGram, TEXT("CNCompanionRouteProbe"), false);
		if (!Probe)
		{
			return Result;
		}

		bool bIpValid = false;
		TSharedRef<FInternetAddr> Remote = Sockets.CreateInternetAddr();
		Remote->SetIp(TEXT("8.8.8.8"), bIpValid);
		Remote->SetPort(53);

		if (bIpValid && Probe->Connect(*Remote))
		{
			TSharedRef<FInternetAddr> Local = Sockets.CreateInternetAddr();
			Probe->GetAddress(*Local);
			Result = Local->ToString(false);
			if (Result == TEXT("0.0.0.0"))
			{
				Result.Reset();
			}
		}

		Sockets.DestroySocket(Probe);
		return Result;
	}

	static bool IsPrivateIPv4(const FString& Ip)
	{
		return Ip.StartsWith(TEXT("192.168.")) || Ip.StartsWith(TEXT("10.")) ||
			(Ip.StartsWith(TEXT("172.")) && [&Ip]()
			{
				TArray<FString> Parts;
				Ip.ParseIntoArray(Parts, TEXT("."));
				const int32 Second = Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 0;
				return Second >= 16 && Second <= 31;
			}());
	}
}

// -------------------------------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	GlitchStream.Initialize(FPlatformTime::Cycles());
	PairCode = FString::Printf(TEXT("%04d"), FMath::RandRange(0, 9999));

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UCNCompanionSubsystem::TickCompanion), CNCompanion::TickPeriod);

	if (CNCompanion::CVarEnable.GetValueOnGameThread() != 0)
	{
		StartServer();
	}
	else
	{
		UE_LOG(LogCNHacking, Log, TEXT("Companion: disabled (CN.Companion.Enable 0)"));
	}
}

void UCNCompanionSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	TickerHandle.Reset();

	if (UTacticalComponent* Tactical = GetTactical())
	{
		Tactical->OnHackMinigameUpdated.RemoveDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);
	}
	BoundTactical.Reset();

	StopServer();
	Super::Deinitialize();
}

UCNCompanionSubsystem* UCNCompanionSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	if (const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull))
	{
		if (const UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UCNCompanionSubsystem>();
		}
	}
	return nullptr;
}

// -------------------------------------------------------------------------------------------------
// HTTP server
// -------------------------------------------------------------------------------------------------

bool UCNCompanionSubsystem::StartServer()
{
	Port = FMath::Clamp(CNCompanion::CVarPort.GetValueOnGameThread(), 1024, 65535);

	FHttpServerModule& HttpServer = FHttpServerModule::Get();
	Router = HttpServer.GetHttpRouter(Port);
	if (!Router.IsValid())
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Companion: could not create an HTTP router on port %d"), Port);
		return false;
	}

	struct FRouteDef
	{
		const TCHAR* Path;
		EHttpServerRequestVerbs Verb;
		ECNCompanionRoute RouteId;
	};
	const FRouteDef Routes[] =
	{
		// The page cannot live on "/": UE 5.8's HttpRouter asserts IsValidPath() for the root path.
		{ CNCompanion::PagePath, EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::Page },
		{ TEXT("/state"),  EHttpServerRequestVerbs::VERB_GET,  ECNCompanionRoute::State },
		{ TEXT("/input"),  EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Input },
		{ TEXT("/rotate"), EHttpServerRequestVerbs::VERB_POST, ECNCompanionRoute::Rotate },
	};

	for (const FRouteDef& Def : Routes)
	{
		const FHttpPath RoutePath(Def.Path);
		if (!RoutePath.IsValidPath())
		{
			// BindRoute check()s this and would take the Editor down with it.
			UE_LOG(LogCNHacking, Error, TEXT("Companion: route %s is not a valid HTTP path, skipped"), Def.Path);
			continue;
		}

		FHttpRouteHandle Handle = Router->BindRoute(RoutePath, Def.Verb,
			FHttpRequestHandler::CreateUObject(this, &UCNCompanionSubsystem::HandleRequest, Def.RouteId));

		if (Handle.IsValid())
		{
			RouteHandles.Add(Handle);
		}
		else
		{
			// Typical in multi-client PIE: the first game instance already owns the routes.
			UE_LOG(LogCNHacking, Warning, TEXT("Companion: route %s already bound on port %d (another game instance?)"), Def.Path, Port);
		}
	}

	if (RouteHandles.Num() == 0)
	{
		Router.Reset();
		return false;
	}

	// Listeners that are already running are left alone. Never call StopAllListeners() here:
	// other systems may share the HTTP server module.
	HttpServer.StartAllListeners();

	bListening = true;
	CompanionUrl = FString::Printf(TEXT("http://%s:%d%s"), *FindLanAddress(), Port, CNCompanion::PagePath);

	UE_LOG(LogCNHacking, Log, TEXT("Companion: open %s on the phone, pairing code %s"), *CompanionUrl, *PairCode);
	BroadcastStatus();
	return true;
}

void UCNCompanionSubsystem::StopServer()
{
	if (Router.IsValid())
	{
		for (const FHttpRouteHandle& Handle : RouteHandles)
		{
			Router->UnbindRoute(Handle);
		}
	}
	RouteHandles.Reset();
	Router.Reset();
	bListening = false;
	bPhoneConnected = false;
}

FString UCNCompanionSubsystem::FindLanAddress() const
{
	// 1) Manual override for venues with odd networks: [ConsoleVariables] CN.Companion.Address=192.168.1.23
	const FString Override = CNCompanion::CVarAddress.GetValueOnGameThread().TrimStartAndEnd();
	if (!Override.IsEmpty())
	{
		return Override;
	}

	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!Sockets) return TEXT("127.0.0.1");

	// 2) Ask the OS which adapter carries the default route: "connect" a UDP socket to a public
	// address (no packet is sent) and read back its local address. This skips VMware / VirtualBox /
	// Hyper-V host-only adapters (e.g. 192.168.x.1), which have no gateway.
	{
		const FString RouteIp = CNCompanion::FindDefaultRouteAddress(*Sockets);
		UE_LOG(LogCNHacking, Verbose, TEXT("Companion: default route adapter %s"), RouteIp.IsEmpty() ? TEXT("(none)") : *RouteIp);
		if (CNCompanion::IsPrivateIPv4(RouteIp))
		{
			return RouteIp;
		}
	}

	// 3) Fallback (offline network): best private IPv4 adapter address. Virtual host-only adapters
	// usually end in .1, so those only win when nothing else exists.
	TArray<TSharedPtr<FInternetAddr>> Addresses;
	FString Best;
	int32 BestScore = -1;
	if (Sockets->GetLocalAdapterAddresses(Addresses))
	{
		for (const TSharedPtr<FInternetAddr>& Address : Addresses)
		{
			if (!Address.IsValid()) continue;
			const FString Ip = Address->ToString(false);
			if (Ip.Contains(TEXT(":"))) continue; // IPv6

			UE_LOG(LogCNHacking, Verbose, TEXT("Companion: adapter address %s"), *Ip);
			if (!CNCompanion::IsPrivateIPv4(Ip)) continue;

			int32 Score = 1;
			if (Ip.StartsWith(TEXT("192.168.")) || Ip.StartsWith(TEXT("172.20.10."))) Score += 1; // home routers, iPhone hotspot
			if (Ip.EndsWith(TEXT(".1"))) Score -= 2; // typical virtual host-only adapter
			if (Score > BestScore)
			{
				Best = Ip;
				BestScore = Score;
			}
		}
	}

	if (Best.IsEmpty())
	{
		bool bCanBindAll = false;
		const TSharedRef<FInternetAddr> HostAddress = Sockets->GetLocalHostAddr(*GLog, bCanBindAll);
		Best = HostAddress->ToString(false);
	}
	return Best;
}

bool UCNCompanionSubsystem::HandleRequest(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete, ECNCompanionRoute InRoute)
{
	// The HTTP server ticks on the game thread, but gameplay must never be touched from another
	// thread, so route through the game thread if that ever changes.
	TMap<FString, FString> Query = Request.QueryParams;
	TWeakObjectPtr<UCNCompanionSubsystem> WeakThis(this);

	auto Work = [WeakThis, QueryParams = MoveTemp(Query), OnComplete, InRoute]()
	{
		UCNCompanionSubsystem* Self = WeakThis.Get();
		TUniquePtr<FHttpServerResponse> Response = Self
			? Self->ProcessRoute(InRoute, QueryParams)
			: CNCompanion::MakeError(TEXT("shutdown"), EHttpServerResponseCodes::ServerError);
		OnComplete(MoveTemp(Response));
	};

	if (IsInGameThread())
	{
		Work();
	}
	else
	{
		AsyncTask(ENamedThreads::GameThread, MoveTemp(Work));
	}
	return true;
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::ProcessRoute(ECNCompanionRoute InRoute, const TMap<FString, FString>& Query)
{
	if (InRoute == ECNCompanionRoute::Page)
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(CNCompanionPage::GetHtml(), TEXT("text/html; charset=utf-8"));
		Response->Headers.Add(TEXT("Cache-Control"), TArray<FString>{ TEXT("no-store") });
		return Response;
	}

	// Everything else needs the pairing code shown on the PC HUD.
	const FString* Code = Query.Find(TEXT("code"));
	if (!Code || *Code != PairCode)
	{
		return CNCompanion::MakeError(TEXT("pair"), EHttpServerResponseCodes::Forbidden);
	}

	LastPhoneRequestTime = FPlatformTime::Seconds();
	if (!bPhoneConnected)
	{
		// Connect right away instead of waiting for the next tick.
		TickCompanion(0.0f);
	}

	UTacticalComponent* Tactical = GetTactical();

	if (InRoute == ECNCompanionRoute::Input)
	{
		const FString* DigitText = Query.Find(TEXT("digit"));
		const int32 Digit = DigitText ? FCString::Atoi(**DigitText) : 0;
		if (Digit < 1 || Digit > 4)
		{
			return CNCompanion::MakeError(TEXT("digit"), EHttpServerResponseCodes::BadRequest);
		}

		if (Tactical && Tactical->IsCurrentlyHacking())
		{
			const bool bWrong = !HackSequence.IsValidIndex(HackStep) || HackSequence[HackStep] != Digit;
			if (bWrong)
			{
				++AlertSerial;
			}
			UE_LOG(LogCNHacking, Verbose, TEXT("Companion: input %d"), Digit);
			Tactical->SubmitHackInput(Digit);
		}
	}
	else if (InRoute == ECNCompanionRoute::Rotate)
	{
		const FString* XText = Query.Find(TEXT("x"));
		const FString* YText = Query.Find(TEXT("y"));
		if (!XText || !YText)
		{
			return CNCompanion::MakeError(TEXT("xy"), EHttpServerResponseCodes::BadRequest);
		}

		if (bRouteActive && Route.Rotate(FCString::Atoi(**XText), FCString::Atoi(**YText)))
		{
			OnRouteChanged(true);
		}
	}

	return MakeStateResponse();
}

TUniquePtr<FHttpServerResponse> UCNCompanionSubsystem::MakeStateResponse()
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("rev"), Revision);
	Root->SetBoolField(TEXT("active"), bHackActive);
	Root->SetStringField(TEXT("mode"), bRouteActive ? TEXT("route") : TEXT("sequence"));
	Root->SetStringField(TEXT("title"), HackTitle.ToString());
	Root->SetNumberField(TEXT("step"), HackStep);

	TArray<TSharedPtr<FJsonValue>> SequenceJson;
	for (const int32 Digit : HackSequence)
	{
		SequenceJson.Add(MakeShared<FJsonValueNumber>(Digit));
	}
	Root->SetArrayField(TEXT("sequence"), SequenceJson);

	const UBiometricsComponent* Biometrics = GetBiometrics();
	Root->SetNumberField(TEXT("bpm"), Biometrics ? FMath::RoundToInt(Biometrics->CurrentBPM) : 0);
	Root->SetNumberField(TEXT("maxBpm"), Biometrics ? FMath::RoundToInt(Biometrics->MaxBPM) : 180);
	Root->SetNumberField(TEXT("glitchBpm"), FMath::RoundToInt(GlitchBPMThreshold));
	Root->SetNumberField(TEXT("alert"), AlertSerial);
	Root->SetNumberField(TEXT("glitch"), GlitchSerial);
	Root->SetStringField(TEXT("result"), LastResult);
	Root->SetNumberField(TEXT("resultSerial"), ResultSerial);

	if (bRouteActive && Route.IsValid())
	{
		const TSharedRef<FJsonObject> PuzzleJson = MakeShared<FJsonObject>();
		PuzzleJson->SetNumberField(TEXT("size"), Route.GetSize());
		PuzzleJson->SetNumberField(TEXT("source"), Route.GetSourceRow());
		PuzzleJson->SetNumberField(TEXT("target"), Route.GetTargetRow());
		PuzzleJson->SetBoolField(TEXT("solved"), Route.IsSolved());
		PuzzleJson->SetBoolField(TEXT("ice"), Route.IsTouchingIce());

		// Compact rows: "C1" = corner at rotation 1, "X0" = ICE. Powered as a 0/1 string.
		TArray<TSharedPtr<FJsonValue>> TilesJson;
		FString PoweredString;
		const TArray<FCNRouteTile>& Tiles = Route.GetTiles();
		const TArray<bool>& Powered = Route.GetPowered();
		for (int32 Index = 0; Index < Tiles.Num(); ++Index)
		{
			TilesJson.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s%d"), CNCompanion::TileTypeCode(Tiles[Index].Type), Tiles[Index].Rotation)));
			PoweredString.AppendChar(Powered.IsValidIndex(Index) && Powered[Index] ? TEXT('1') : TEXT('0'));
		}
		PuzzleJson->SetArrayField(TEXT("tiles"), TilesJson);
		PuzzleJson->SetStringField(TEXT("powered"), PoweredString);
		Root->SetObjectField(TEXT("puzzle"), PuzzleJson);
	}

	FString Json;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	FJsonSerializer::Serialize(Root, Writer);

	return CNCompanion::MakeJson(Json);
}

// -------------------------------------------------------------------------------------------------
// Ticker: player binding, phone link, glitches
// -------------------------------------------------------------------------------------------------

bool UCNCompanionSubsystem::TickCompanion(float DeltaTime)
{
	RefreshPlayerBinding();

	// Phone link status.
	const bool bNowConnected = bListening && (FPlatformTime::Seconds() - LastPhoneRequestTime) < CNCompanion::PhoneTimeoutSeconds;
	if (bNowConnected != bPhoneConnected)
	{
		bPhoneConnected = bNowConnected;
		UE_LOG(LogCNHacking, Log, TEXT("Companion: phone %s"), bPhoneConnected ? TEXT("connected") : TEXT("disconnected"));
		UCNMessageSubsystem::SendHUD(GetGameInstance(),
			bPhoneConnected ? LOCTEXT("PhoneLinked", "COMPANION LINKED") : LOCTEXT("PhoneLost", "COMPANION LINK LOST"),
			bPhoneConnected ? ECNMessageSeverity::Success : ECNMessageSeverity::Warning, 2.5f);
		BroadcastStatus();
	}

	// High-BPM glitches (paused game = no glitches).
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const UBiometricsComponent* Biometrics = GetBiometrics();
	if (bRouteActive && World && !World->IsPaused() && Biometrics && Biometrics->CurrentBPM > GlitchBPMThreshold)
	{
		GlitchAccumulator += DeltaTime;
		if (GlitchAccumulator >= GlitchInterval)
		{
			GlitchAccumulator = 0.0f;
			if (Route.GlitchRandomTile(GlitchStream) != INDEX_NONE)
			{
				++GlitchSerial;
				UE_LOG(LogCNHacking, Verbose, TEXT("Companion: glitch at %.0f BPM"), Biometrics->CurrentBPM);
				OnRouteChanged(false);
			}
		}
	}
	else
	{
		GlitchAccumulator = 0.0f;
	}

	return true; // keep ticking
}

void UCNCompanionSubsystem::RefreshPlayerBinding()
{
	UTacticalComponent* Current = nullptr;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (const APlayerController* PC = GameInstance->GetFirstLocalPlayerController())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				Current = Pawn->FindComponentByClass<UTacticalComponent>();
			}
		}
	}

	if (Current == BoundTactical.Get()) return;

	if (UTacticalComponent* Old = BoundTactical.Get())
	{
		Old->OnHackMinigameUpdated.RemoveDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);
	}

	// New pawn or level: start clean.
	BoundTactical = Current;
	bHackActive = false;
	HackSequence.Reset();
	HackStep = 0;
	HackTerminal.Reset();
	ClearRoutePuzzle();
	++Revision;

	if (Current)
	{
		Current->OnHackMinigameUpdated.AddUniqueDynamic(this, &UCNCompanionSubsystem::HandleHackMinigameUpdated);
	}
}

UTacticalComponent* UCNCompanionSubsystem::GetTactical() const
{
	return BoundTactical.Get();
}

UBiometricsComponent* UCNCompanionSubsystem::GetBiometrics() const
{
	const UTacticalComponent* Tactical = GetTactical();
	const AActor* Owner = Tactical ? Tactical->GetOwner() : nullptr;
	return Owner ? Owner->FindComponentByClass<UBiometricsComponent>() : nullptr;
}

void UCNCompanionSubsystem::HandleHackMinigameUpdated(bool bIsActive, FText ProtocolTitle, const TArray<int32>& TargetSequence, int32 CurrentStepIndex)
{
	UTacticalComponent* Tactical = GetTactical();
	++Revision;

	if (!bIsActive)
	{
		if (bHackActive)
		{
			// Ended: breached if the terminal we were hacking is now hacked, otherwise aborted.
			const ATerminal* Terminal = HackTerminal.Get();
			LastResult = (Terminal && Terminal->bIsHacked) ? TEXT("breached") : TEXT("aborted");
			++ResultSerial;
		}

		bHackActive = false;
		HackSequence.Reset();
		HackStep = 0;
		HackTerminal.Reset();
		ClearRoutePuzzle();
		return;
	}

	ATerminal* Terminal = Tactical ? Tactical->GetActiveTerminal() : nullptr;
	const bool bNewHack = !bHackActive || HackTerminal.Get() != Terminal;

	bHackActive = true;
	HackTitle = ProtocolTitle;
	HackSequence = TargetSequence;
	HackStep = CurrentStepIndex;
	HackTerminal = Terminal;

	if (bNewHack)
	{
		LastResult = TEXT("none");
		ClearRoutePuzzle();

		FHackingProtocolRow Protocol;
		if (Tactical && Tactical->GetActiveHackProtocol(Protocol) && Protocol.PuzzleType == ECNHackPuzzleType::SignalRoute)
		{
			StartRoutePuzzle(Protocol);
		}
	}
}

// -------------------------------------------------------------------------------------------------
// Signal Route
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::StartRoutePuzzle(const FHackingProtocolRow& Protocol)
{
	Route.Generate(Protocol.GridSize, Protocol.IceTiles, FMath::Rand());
	bRouteActive = Route.IsValid();
	bRouteTouchingIce = Route.IsTouchingIce();
	GlitchBPMThreshold = Protocol.GlitchBPMThreshold;
	GlitchInterval = FMath::Max(0.25f, Protocol.GlitchInterval);
	GlitchAccumulator = 0.0f;
	++Revision;

	UE_LOG(LogCNHacking, Log, TEXT("Companion: Signal Route %dx%d, %d ICE, glitch above %.0f BPM"),
		Route.GetSize(), Route.GetSize(), Protocol.IceTiles, GlitchBPMThreshold);

	if (bPhoneConnected)
	{
		UCNMessageSubsystem::SendHUD(GetGameInstance(), LOCTEXT("RouteOnPhone", "SIGNAL ROUTE OPEN ON COMPANION"), ECNMessageSeverity::Info, 3.0f);
	}
}

void UCNCompanionSubsystem::ClearRoutePuzzle()
{
	Route.Reset();
	bRouteActive = false;
	bRouteTouchingIce = false;
	GlitchAccumulator = 0.0f;
}

void UCNCompanionSubsystem::OnRouteChanged(bool bPlayerMove)
{
	++Revision;

	UTacticalComponent* Tactical = GetTactical();
	if (!Tactical || !Tactical->IsCurrentlyHacking()) return;

	// A trace fires once per new ICE contact, and only for the player's own move: a glitch that
	// happens to touch ICE is not punished, but the contact must be broken before it can trace again.
	const bool bTouching = Route.IsTouchingIce();
	if (bTouching && !bRouteTouchingIce && bPlayerMove)
	{
		++AlertSerial;
		Tactical->ApplyHackError(
			LOCTEXT("IceTrace", "ICE TRACE! ALARM TRIGGERED. REROUTE THE SIGNAL."),
			FName("HackIceTrace"));
	}
	bRouteTouchingIce = bTouching;

	if (Route.IsSolved())
	{
		UE_LOG(LogCNHacking, Log, TEXT("Companion: Signal Route solved"));
		Tactical->CompleteActiveHack(); // Broadcasts inactive -> HandleHackMinigameUpdated clears the puzzle.
	}
}

// -------------------------------------------------------------------------------------------------
// Status, debug
// -------------------------------------------------------------------------------------------------

void UCNCompanionSubsystem::BroadcastStatus()
{
	OnCompanionStatusChanged.Broadcast(bListening, GetCompanionUrl(), GetPairCode(), bPhoneConnected);
}

void UCNCompanionSubsystem::LogStatus() const
{
	UE_LOG(LogCNHacking, Display, TEXT("Companion: listening=%d url=%s code=%s phone=%d hack=%d route=%d solved=%d ice=%d"),
		bListening ? 1 : 0, *CompanionUrl, *PairCode, bPhoneConnected ? 1 : 0, bHackActive ? 1 : 0, bRouteActive ? 1 : 0,
		(bRouteActive && Route.IsSolved()) ? 1 : 0, (bRouteActive && Route.IsTouchingIce()) ? 1 : 0);
}

void UCNCompanionSubsystem::CheatSolveRoute()
{
	if (!bRouteActive)
	{
		UE_LOG(LogCNHacking, Warning, TEXT("Companion: no active Signal Route puzzle"));
		return;
	}
	UE_LOG(LogCNHacking, Log, TEXT("Companion: cheat solve"));
	Route.ForceSolve();
	OnRouteChanged(false);
}

#undef LOCTEXT_NAMESPACE
