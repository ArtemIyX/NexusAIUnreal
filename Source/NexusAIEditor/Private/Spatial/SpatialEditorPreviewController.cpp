#include "Spatial/SpatialEditorPreviewController.h"
#include "SpatialEditorPreviewState.h"
#include "Spatial/SpatialEditorPreviewTestHooks.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "Runtime/UnrealRuntimeBootstrap.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Engine/World.h"
#include "Misc/CoreDelegates.h"
#include "Templates/UnrealTemplate.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial::Editor
{
namespace
{
bool PreviewControllerFault(std::uint32_t Bit) noexcept
{
#if WITH_DEV_AUTOMATION_TESTS
	return (Tests::PreviewFailures.load(std::memory_order_relaxed) & Bit) != 0;
#else
	return false;
#endif
}
ESpatialStatus PreviewControllerRuntimeStatus(AIRuntime::ERuntimeStatus Status) noexcept
{
	return Status == AIRuntime::ERuntimeStatus::AllocationFailure ? ESpatialStatus::AllocationFailure : ESpatialStatus::Failed;
}
}
FSpatialEditorPreviewController::~FSpatialEditorPreviewController()
{
	if (Lifetime) { Lifetime->bAlive = false; }
	Close();
}
ESpatialStatus FSpatialEditorPreviewController::Begin(UWorld& World, const FSpatialCookedQueryLease& Definition,
	const AIRuntime::FSpatialRuntimeQueryRequest& Input, FSpatialEditorPreviewConfig Config)
{
	if (!Definition || Input.Overwatch) { return ESpatialStatus::InvalidInput; }
	auto Request = Input;
	Request.Definition = Definition->GetDefinition();
	return Start(World, Request, Config);
}
ESpatialStatus FSpatialEditorPreviewController::BeginOverwatch(UWorld& World,
	const AIRuntime::FSpatialRuntimeQueryRequest& Input, FSpatialEditorPreviewConfig Config)
{
	return Input.Overwatch ? Start(World, Input, Config) : ESpatialStatus::InvalidInput;
}
ESpatialStatus FSpatialEditorPreviewController::Start(UWorld& World,
	const AIRuntime::FSpatialRuntimeQueryRequest& Input, FSpatialEditorPreviewConfig Config)
{
	if (!IsInGameThread() || World.bIsTearingDown)
	{ return ESpatialStatus::Unavailable; }
	if (Lifetime && !Lifetime->bAlive) { return ESpatialStatus::Cancelled; }
	if ((Lifetime && Lifetime->bIsStarting) || IsPending()) { return ESpatialStatus::Capacity; }
	auto BootstrapConfig = AIRuntime::MakePreviewRuntimeBootstrapConfig();
	if (Config.LifetimeTicks == 0 || Config.LifetimeTicks > BootstrapConfig.Runtime.Spatial.Queries.MaxLifetimeTicks
		|| (Config.Mode != AIRuntime::EUnrealRuntimeHostMode::AutomaticWorker && Config.Mode != AIRuntime::EUnrealRuntimeHostMode::Manual)
		|| !FSpatialUnrealCoordinates::Fits(Input.Origin.Position)
		|| Input.Excluded.size() > FSpatialQueryLimits::MaxExcluded
		|| (Input.Overwatch ? (!Input.Overwatch->Definition.IsValid() || Input.Overwatch->Samples.empty()
			|| Input.Overwatch->Samples.size() > FSpatialOverwatchDefinition::MaxSamples)
			: (!Input.Definition.IsValid() || !FSpatialUnrealCoordinates::Fits(Input.Target))))
	{ return ESpatialStatus::InvalidInput; }
	if (Input.Overwatch)
	{
		double Weight = 0.0;
		for (const auto& Sample : Input.Overwatch->Samples)
		{
			if (!FSpatialUnrealCoordinates::Fits(Sample.Aim) || !std::isfinite(Sample.Weight) || Sample.Weight <= 0.0)
			{ return ESpatialStatus::InvalidInput; }
			Weight += Sample.Weight;
		}
		if (!std::isfinite(Weight)) { return ESpatialStatus::InvalidInput; }
	}
	if (!Lifetime)
	{
		auto Created = RuntimeSupport::TryMakeShared<FSpatialEditorPreviewLifetime>();
		if (!Created) { return ESpatialStatus::AllocationFailure; }
		Created->Epoch = ColdEpoch;
		Lifetime = MoveTemp(Created);
	}
	const auto Guard = Lifetime;
	if (Guard->Epoch == UINT64_MAX) { return ESpatialStatus::Capacity; }
	const auto StartedEpoch = ++Guard->Epoch;
	const TGuardValue<bool> Starting(Guard->bIsStarting, true);
	if (PreviewControllerFault(1)) { return ESpatialStatus::AllocationFailure; }
	auto Candidate = RuntimeSupport::TryMakeShared<FSpatialEditorPreviewState>();
	auto CandidateDisplay = Display ? Display : RuntimeSupport::TryMakeShared<FSpatialEditorPreviewSession>();
	if (!Candidate || !CandidateDisplay) { return ESpatialStatus::AllocationFailure; }
	Candidate->Bootstrap = RuntimeSupport::TryMakeUnique<AIRuntime::FUnrealRuntimeBootstrap>();
	if (!Candidate->Bootstrap) { return ESpatialStatus::AllocationFailure; }
	Candidate->Display = CandidateDisplay;
	Candidate->World = &World;
	Candidate->Config = Config;
	Candidate->Query = Input;
	Candidate->Query.Sequence = 0;
	Candidate->Query.Tile = {};
	Candidate->Query.TileIncarnation = 0;
	Candidate->Query.LifetimeTicks = Config.LifetimeTicks;
	std::ranges::copy(Input.Excluded, Candidate->Excluded.begin());
	Candidate->Query.Excluded = std::span{Candidate->Excluded}.first(Input.Excluded.size());
	if (Input.Overwatch)
	{
		std::ranges::copy(Input.Overwatch->Samples, Candidate->Samples.begin());
		Candidate->Query.Overwatch->Samples = std::span{Candidate->Samples}.first(Input.Overwatch->Samples.size());
	}
	const auto CanContinue = [Guard, StartedEpoch, Pinned = Candidate]()
	{
		return Guard->bAlive && Guard->Epoch == StartedEpoch && !Pinned->bClosed && !Pinned->bCloseRequested
			&& Pinned->World.IsValid() && !Pinned->World->bIsTearingDown;
	};
	const auto& Captured = Candidate->Query;
	AIRuntime::FUnrealRuntimeClientHandles Clients;
	AIRuntime::FUnrealRuntimeBridgePorts Bridge;
	const auto Prepared = Candidate->Bootstrap->Prepare(BootstrapConfig, Clients, Bridge);
	if (Prepared != AIRuntime::ERuntimeStatus::Ready) { return PreviewControllerRuntimeStatus(Prepared); }
	if (PreviewControllerFault(2)) { return ESpatialStatus::AllocationFailure; }
	FSpatialUnrealClientConfig NativeConfig;
	NativeConfig.WorldIdentity = Captured.Revision.IsValid() ? Captured.Revision.Key.World : 1;
	auto NativeStatus = PrepareSpatialUnrealClient(World, NativeConfig, MoveTemp(Bridge.Ports),
		MoveTemp(Bridge.Sources), MoveTemp(Bridge.Exposures), Candidate->Native);
	if (NativeStatus != ESpatialStatus::Ready) { return NativeStatus; }
	Tests::PreviewNativeClients.fetch_add(1, std::memory_order_relaxed);
	if (!CanContinue()) { Candidate->Close(); return ESpatialStatus::Cancelled; }
	if (Captured.Revision.IsValid()) { Candidate->Address.Revision = Captured.Revision; }
	else
	{
		const auto& Point = Captured.Origin.Position;
		const FVector Position(Point.X * FSpatialUnrealCoordinates::CentimetersPerMetre,
			Point.Y * FSpatialUnrealCoordinates::CentimetersPerMetre, Point.Z * FSpatialUnrealCoordinates::CentimetersPerMetre);
		NativeStatus = FindSpatialUnrealSource(Candidate->Native, Position, Candidate->Address);
		if (NativeStatus != ESpatialStatus::Ready) { return NativeStatus; }
	}
	AIRuntime::FSpatialSourceKey Source;
	const auto Authority = Captured.Revision.IsValid() ? ESpatialUnrealSourceAuthority::ProviderSnapshot : ESpatialUnrealSourceAuthority::Recast;
	NativeStatus = PublishSpatialUnrealSource(Candidate->Native, Candidate->Address.Revision, Source, Authority);
	if (NativeStatus != ESpatialStatus::Ready) { return NativeStatus; }
	if (!CanContinue()) { Candidate->Close(); return ESpatialStatus::Cancelled; }
	NativeStatus = FindSpatialUnrealSource(Candidate->Native, Candidate->Address.Revision, Candidate->Address);
	if (NativeStatus != ESpatialStatus::Ready) { return NativeStatus; }
	if (!CanContinue()) { Candidate->Close(); return ESpatialStatus::Cancelled; }
	Candidate->bTrackSource = true;
	Candidate->Query.Revision = Candidate->Address.Revision;
	Candidate->Query.Providers = Clients.QueryProviders;
	Candidate->Client = Clients.Spatial;
	const auto Registered = Candidate->Client->TryRegisterTile({Candidate->Address.Revision, Clients.CoverProviders}, Candidate->Tile);
	if (Registered.Status != AIRuntime::ESpatialClientStatus::Queued) { return ESpatialStatus::Capacity; }
	const auto Started = Candidate->Bootstrap->StartHost(Config.Mode, Candidate->Host);
	if (Started != AIRuntime::ERuntimeWorkerStatus::Ready)
	{ return Started == AIRuntime::ERuntimeWorkerStatus::AllocationFailure ? ESpatialStatus::AllocationFailure : ESpatialStatus::Failed; }
	if (!CanContinue()) { Candidate->Close(); return ESpatialStatus::Cancelled; }
	if (PreviewControllerFault(4)) { return ESpatialStatus::AllocationFailure; }
	Candidate->PumpHandle = FCoreDelegates::OnEndFrame.AddLambda([Pinned = Candidate]()
	{
		const auto Active = Pinned;
		Active->Pump();
	});
	if (!Candidate->PumpHandle.IsValid()) { return ESpatialStatus::AllocationFailure; }
	Tests::PreviewPumps.fetch_add(1, std::memory_order_relaxed);
	Candidate->CleanupHandle = FWorldDelegates::OnWorldCleanup.AddLambda([Pinned = Candidate](UWorld* ClosingWorld, bool, bool)
	{
		const auto Active = Pinned;
		if (Active->World.Get() == ClosingWorld) { Active->Close(); }
	});
	if (!Candidate->CleanupHandle.IsValid())
	{
		Candidate->Close();
		return ESpatialStatus::AllocationFailure;
	}
	auto Previous = MoveTemp(State);
	if (Previous) { Previous->Close(); }
	Previous.reset();
	if (!CanContinue()) { Candidate->Close(); return ESpatialStatus::Cancelled; }
	State = MoveTemp(Candidate);
	Display = MoveTemp(CandidateDisplay);
	return ESpatialStatus::Pending;
}
AIRuntime::FSpatialClientResult FSpatialEditorPreviewController::TryQueueTerrain(FSpatialTerrainGrid Grid, std::span<const FSpatialTerrainSample> Samples)
{
	using EClient = AIRuntime::ESpatialClientStatus;
	if (!IsInGameThread()) { return {EClient::InvalidInput}; }
	const auto Pinned = State;
	if (!Pinned || Pinned->bClosed || Pinned->bCloseRequested) { return {EClient::Closed}; }
	if (!Pinned->Query.Overwatch) { return {EClient::InvalidInput}; }
	if (Pinned->Status != ESpatialStatus::Pending || Pinned->bQuerySubmitted) { return {EClient::Busy}; }
	const auto Result = Pinned->Client->TryQueueTerrain(Pinned->Tile, Pinned->Query.Revision, Grid, Samples);
	if (Result.Status == EClient::Queued)
	{
		Pinned->TerrainOperation = Result.Operation;
		Pinned->TerrainAckTick = 0;
		Pinned->bTerrainAcknowledged = false;
	}
	return Result;
}
ESpatialStatus FSpatialEditorPreviewController::Pump()
{
	if (!IsInGameThread()) { return ESpatialStatus::InvalidInput; }
	const auto Pinned = State;
	if (!Pinned) { return ESpatialStatus::Cancelled; }
	Pinned->Pump();
	return Pinned->Status;
}
ESpatialStatus FSpatialEditorPreviewController::Cancel()
{
	if (!IsInGameThread() || !IsPending()) { return ESpatialStatus::InvalidInput; }
	Close();
	return ESpatialStatus::Ready;
}
void FSpatialEditorPreviewController::Close()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogTemp, Error, TEXT("Spatial preview controller close requires the game thread."));
		return;
	}
	if (Lifetime)
	{
		if (Lifetime->Epoch != UINT64_MAX) { ++Lifetime->Epoch; }
	}
	else if (ColdEpoch != UINT64_MAX) { ++ColdEpoch; }
	auto Pinned = MoveTemp(State);
	if (Pinned) { Pinned->Close(); }
}
AIRuntime::ERuntimeStatus FSpatialEditorPreviewController::AdvanceTicks(std::uint64_t Count, AIRuntime::FRuntimeAdvanceResult& Out)
{
	if (!IsInGameThread()) { return AIRuntime::ERuntimeStatus::InvalidTransition; }
	const auto Pinned = State;
	return Pinned && Pinned->Host ? Pinned->Host->AdvanceTicks(Count, Out) : AIRuntime::ERuntimeStatus::InvalidTransition;
}
AIRuntime::ERuntimeWorkerStatus FSpatialEditorPreviewController::ReadObservation(AIRuntime::FRuntimeWorkerObservation& Out) const
{
	const auto Pinned = State;
	return Pinned && Pinned->Host ? Pinned->Host->TryObserve(Out) : AIRuntime::ERuntimeWorkerStatus::NotStarted;
}
bool FSpatialEditorPreviewController::IsPending() const { return State && State->Status == ESpatialStatus::Pending && !State->bClosed; }
ESpatialStatus FSpatialEditorPreviewController::GetStatus() const { return State ? State->Status : ESpatialStatus::Cancelled; }
const FSpatialEditorPreviewSession& FSpatialEditorPreviewController::GetPreview() const
{
	static const FSpatialEditorPreviewSession Empty;
	return Display ? *Display : Empty;
}
#if WITH_DEV_AUTOMATION_TESTS
void Tests::FSpatialEditorPreviewTestAccess::SetFailures(std::uint32_t Mask) noexcept { PreviewFailures.store(Mask); }
Tests::FSpatialEditorPreviewResources Tests::FSpatialEditorPreviewTestAccess::ReadResources() noexcept
{ return {PreviewStates.load(), PreviewPumps.load(), PreviewNativeClients.load()}; }
RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> Tests::FSpatialEditorPreviewTestAccess::GetHost(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.State ? Controller.State->Host : RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost>{}; }
RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> Tests::FSpatialEditorPreviewTestAccess::GetClient(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.State ? Controller.State->Client : RuntimeSupport::TShared<AIRuntime::FSpatialClientSession>{}; }
RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> Tests::FSpatialEditorPreviewTestAccess::GetHost(const ANexusSpatialQueryPreview& Actor) noexcept
{ return GetHost(Actor.Controller); }
FSpatialUnrealClientHandle Tests::FSpatialEditorPreviewTestAccess::GetNativeClient(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.State ? Controller.State->Native : FSpatialUnrealClientHandle{}; }
AIRuntime::FSpatialClientTileToken Tests::FSpatialEditorPreviewTestAccess::GetTile(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.State ? Controller.State->Tile : AIRuntime::FSpatialClientTileToken{}; }
AIRuntime::FSpatialClientQueryToken Tests::FSpatialEditorPreviewTestAccess::GetQuery(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.Display ? Controller.Display->Active : AIRuntime::FSpatialClientQueryToken{}; }
FSpatialRevision Tests::FSpatialEditorPreviewTestAccess::GetRevision(const FSpatialEditorPreviewController& Controller) noexcept
{ return Controller.State ? Controller.State->Address.Revision : FSpatialRevision{}; }
FSpatialEditorPreviewController& Tests::FSpatialEditorPreviewTestAccess::GetController(ANexusSpatialQueryPreview& Actor) noexcept
{ return Actor.Controller; }
std::uint64_t Tests::FSpatialEditorPreviewTestAccess::ReadEpoch(const FSpatialEditorPreviewController& Controller) noexcept { return Controller.Lifetime ? Controller.Lifetime->Epoch : Controller.ColdEpoch; }
#endif
}
