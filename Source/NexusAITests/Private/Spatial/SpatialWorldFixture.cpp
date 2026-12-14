#include "SpatialWorldFixture.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include <utility>

namespace Nexus::Spatial::Tests
{
struct FSpatialFixtureRuntime
{
	AIRuntime::FUnrealRuntimeBootstrap Bootstrap;
	AIRuntime::FUnrealRuntimeClientHandles Clients;
	RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> Host;
	FSpatialUnrealClientHandle Native;
	std::uint64_t LastTick = 0;
	bool bClosing = false;

	~FSpatialFixtureRuntime() { Close(); }
	void Close() noexcept
	{
		if (bClosing) { return; }
		bClosing = true;
		if (Clients.Spatial) { (void)Clients.Spatial->Close(); }
		if (Native.IsValid()) { BeginCloseSpatialUnrealClient(Native); }
		if (Host)
		{
			(void)Host->RequestStop();
			(void)Host->Join();
		}
		(void)Bootstrap.Close();
		if (Native.IsValid()) { FinishCloseSpatialUnrealClientAfterRuntimeStopped(Native); }
		Native = {};
		Host.reset();
		Clients = {};
	}
};

FSpatialWorldFixture::FSpatialWorldFixture() noexcept = default;
FSpatialWorldFixture::~FSpatialWorldFixture() { Stop(); }

bool FSpatialWorldFixture::Start(EWorldType::Type Type)
{
	if (!GEngine || World) { return false; }
	const UWorld::InitializationValues Values = UWorld::InitializationValues()
		.CreateNavigation(false).CreateAISystem(false).AllowAudioPlayback(false)
		.ShouldSimulatePhysics(false).CreateFXSystem(false).SetTransactional(false);
	World = UWorld::CreateWorld(Type, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	if (!World) { return false; }
	bOwnsWorld = true;
	GEngine->CreateNewWorldContext(Type).SetCurrentWorld(World);
	if (Type != EWorldType::Editor)
	{
		World->InitializeActorsForPlay(FURL{});
		World->BeginPlay();
		World->SetBegunPlay(true);
	}
	return true;
}

bool FSpatialWorldFixture::StartRuntime(AIRuntime::EUnrealRuntimeHostMode Mode)
{
	return World && StartRuntime(*World, Mode);
}
bool FSpatialWorldFixture::StartRuntime(UWorld& InWorld, AIRuntime::EUnrealRuntimeHostMode Mode)
{
	if (Runtime || (World && World != &InWorld)) { return false; }
	World = &InWorld;
	auto Candidate = RuntimeSupport::TryMakeShared<FSpatialFixtureRuntime>();
	if (!Candidate) { return false; }
	auto Config = AIRuntime::MakeGameplayRuntimeBootstrapConfig();
	Config.Runtime.Utility.bEnabled = false;
	AIRuntime::FUnrealRuntimeBridgePorts Bridge;
	if (Candidate->Bootstrap.Prepare(Config, Candidate->Clients, Bridge) != AIRuntime::ERuntimeStatus::Ready) { return false; }
	const FSpatialUnrealClientConfig NativeConfig{1, Config.BridgeReservedBytes};
	if (PrepareSpatialUnrealClient(InWorld, NativeConfig, std::move(Bridge.Ports), std::move(Bridge.Sources),
		std::move(Bridge.Exposures), Candidate->Native) != ESpatialStatus::Ready || World != &InWorld)
	{
		return false;
	}
	if (Candidate->Bootstrap.StartHost(Mode, Candidate->Host) != AIRuntime::ERuntimeWorkerStatus::Ready || World != &InWorld)
	{
		return false;
	}
	Runtime = std::move(Candidate);
	return true;
}
void FSpatialWorldFixture::Step(int32 Count)
{
	constexpr float StepSeconds = 1.0F / 60.0F;
	for (int32 Index = 0; World && Index < Count; ++Index) { World->Tick(World->WorldType == EWorldType::Editor ? LEVELTICK_ViewportsOnly : LEVELTICK_All, StepSeconds); }
}
bool FSpatialWorldFixture::PumpIO(FSpatialUnrealClientProgress* OutNativeProgress)
{
	const auto Pinned = Runtime;
	if (!Pinned || Pinned->bClosing || !Pinned->Clients.Spatial || !Pinned->Host) { return false; }
	AIRuntime::FSpatialClientProgress ClientProgress;
	const auto Client = Pinned->Clients.Spatial->Pump({}, ClientProgress);
	if (Client.Status == AIRuntime::ESpatialClientStatus::ProtocolFailure || Client.Status == AIRuntime::ESpatialClientStatus::Closed
		|| Client.Status == AIRuntime::ESpatialClientStatus::NotPrepared) { return false; }
	AIRuntime::FRuntimeWorkerObservation Observation;
	if (Pinned->Host->TryObserve(Observation) == AIRuntime::ERuntimeWorkerStatus::Ready) { Pinned->LastTick = Observation.Runtime.Clock.Tick; }
	FSpatialUnrealClientProgress NativeProgress;
	const auto Status = PumpSpatialUnrealNativeIO(Pinned->Native, Pinned->LastTick, NativeProgress);
	if (OutNativeProgress) { *OutNativeProgress = NativeProgress; }
	return !Pinned->bClosing && (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Pending
		|| Status == ESpatialStatus::Busy || Status == ESpatialStatus::Capacity || Status == ESpatialStatus::Unavailable);
}
AIRuntime::ERuntimeStatus FSpatialWorldFixture::AdvanceAI(std::uint64_t Count, AIRuntime::FRuntimeAdvanceResult& Out)
{
	const auto Pinned = Runtime;
	if (!Pinned || Pinned->bClosing || !Pinned->Host) { return AIRuntime::ERuntimeStatus::NotPrepared; }
	const auto Status = Pinned->Host->AdvanceTicks(Count, Out);
	if (Status == AIRuntime::ERuntimeStatus::Ready) { Pinned->LastTick = Out.EndTick; }
	return Status;
}
RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> FSpatialWorldFixture::GetClientSession() const noexcept
{
	return Runtime ? Runtime->Clients.Spatial : RuntimeSupport::TShared<AIRuntime::FSpatialClientSession>{};
}
RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> FSpatialWorldFixture::GetRuntimeHost() const noexcept
{
	return Runtime ? Runtime->Host : RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost>{};
}
FSpatialUnrealClientHandle FSpatialWorldFixture::GetNativeClientHandle() const noexcept { return Runtime ? Runtime->Native : FSpatialUnrealClientHandle{}; }
bool FSpatialWorldFixture::PublishSource(const FSpatialRevision& Revision)
{
	const auto Pinned = Runtime;
	if (!Pinned || Pinned->bClosing) { return false; }
	AIRuntime::FSpatialSourceKey Published;
	return PublishSpatialUnrealSource(Pinned->Native, Revision, Published, ESpatialUnrealSourceAuthority::ProviderSnapshot)
		== ESpatialStatus::Ready && !Pinned->bClosing;
}
AIRuntime::FSpatialRequestProviders FSpatialWorldFixture::GetCoverProviders() const noexcept
{
	return Runtime ? Runtime->Clients.CoverProviders : AIRuntime::FSpatialRequestProviders{};
}
AIRuntime::FSpatialQueryProviders FSpatialWorldFixture::GetQueryProviders() const noexcept
{
	return Runtime ? Runtime->Clients.QueryProviders : AIRuntime::FSpatialQueryProviders{};
}
void FSpatialWorldFixture::Stop()
{
	auto Pinned = std::move(Runtime);
	UWorld* Prior = std::exchange(World, nullptr);
	const bool bDestroy = std::exchange(bOwnsWorld, false);
	if (Pinned) { Pinned->Close(); }
	if (Prior && bDestroy)
	{
		Prior->EndPlay(EEndPlayReason::Quit);
		Prior->DestroyWorld(false);
		GEngine->DestroyWorldContext(Prior);
	}
}
}
