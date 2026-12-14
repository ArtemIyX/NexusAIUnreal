#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "RuntimeInstanceState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialProviderRevision.h"
#include <cmath>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace Spatial;
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
struct FRuntimeAgentTestAccess
{
	static void Arm(FRuntimeInstance& Runtime, bool bAfter) noexcept
	{
		(bAfter ? Runtime.State->TestSpatialCatalogGate : Runtime.State->TestCutoffGate).store(1, std::memory_order_release);
	}
	static bool Reached(const FRuntimeInstance& Runtime, bool bAfter) noexcept
	{
		return (bAfter ? Runtime.State->TestSpatialCatalogGate : Runtime.State->TestCutoffGate).load(std::memory_order_acquire) == 2;
	}
	static void Release(FRuntimeInstance& Runtime, bool bAfter) noexcept
	{
		(bAfter ? Runtime.State->TestSpatialCatalogGate : Runtime.State->TestCutoffGate).store(3, std::memory_order_release);
	}
	static std::uint32_t Prefix(const FRuntimeInstance& Runtime) noexcept { return Runtime.State->Spatial->VisiblePrefix; }
	static FSpatialRevision Requested(const FRuntimeInstance& Runtime) noexcept { return Runtime.State->Spatial->Tiles[0].Observation.Requested; }
	static const FSpatialCoverTile* ActiveCover(const FRuntimeInstance& Runtime) noexcept { return Runtime.State->Spatial->Tiles[0].Cover.get(); }
	static bool HasCoverWork(const FRuntimeInstance& Runtime) noexcept
	{
		const auto& Tile = Runtime.State->Spatial->Tiles[0];
		return Tile.WorkSource || Tile.bInFlight;
	}
	static bool MalformedReady(FRuntimeInstance& Runtime, const FSpatialProviderRequest& Request) noexcept
	{
		auto& State = *Runtime.State->Spatial;
		std::array<std::byte, 40> Bytes;
		static_cast<void>(FSpatialProviderRevisionCodec::Encode(Request.Revision, Bytes));
		const std::array<std::byte, 1> Bad{std::byte{0}};
		for (auto& Credit : State.Credits)
		{
			if (!Credit.bUsed || !Credit.bTicket || Credit.Key != Request.Key) { continue; }
			const auto Status = State.Ledger.AdmitResult(Runtime.State->Clock.Observe().Tick, Credit.Peer, Credit.Key,
				Credit.Capability, State.Links[Credit.Link].Descriptor.ResultSchema, Bytes, EProviderStatus::Ready, Bad);
			if (Status != EProviderStatus::Ready) { return false; }
			Credit.bHeld = false;
			return true;
		}
		return false;
	}
};
constexpr FSpatialRevision Revision{{1, 1}, 1, 1, 1};
constexpr FSpatialRevision Later{{1, 1}, 2, 2, 2};
FRuntimeConfig Config()
{
	FRuntimeConfig Value;
	Value.MaxAgents = 0; Value.MaxStages = 4;
	Value.Admission.MaxStreams = 2; Value.Admission.MaxPendingPerStream = 4;
	Value.Admission.IntakePerStream = 4; Value.Admission.StageAdmissionsPerStream = 4;
	Value.Admission.MaxSnapshotBytes = 4096;
	Value.Spatial.bEnabled = true; Value.Spatial.MaxTiles = 4;
	Value.Spatial.CoverPublicationSlots = 4; Value.Spatial.TerrainPublicationSlots = 4;
	Value.Spatial.MaxTerrainCells = 16; Value.Spatial.MaxProviderLinks = 2; Value.Spatial.LogicalCreditsPerLink = 2;
	Value.Spatial.MaxPins = 2; Value.Spatial.MaxDispatchTraceRecords = 64;
	Value.Spatial.Sources.MaxRevisions = 8; Value.Spatial.Sources.MaxRetainedBytes = 1024 * 1024;
	Value.Spatial.Providers.MaxBindings = 2; Value.Spatial.Providers.MaxTicketsPerBinding = 4;
	Value.Spatial.Providers.MaxRetainedDataBytes = 64 * 1024;
	return Value;
}
bool Step(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint32_t Count = 1)
{
	FRuntimeAdvanceResult Advance;
	return Runtime.StepTicks(Owner, Count, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready;
}
bool Publish(FSpatialSourcePublisher& Publisher, FSpatialRevision Source = Revision, bool bEmpty = true)
{
	const FSpatialBoundary Boundary{7, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown};
	FSpatialNavLease Nav;
	FSpatialSourceKey Key;
	return FSpatialNavSnapshot::Create(Source, bEmpty ? std::span<const FSpatialBoundary>{} : std::span{&Boundary, 1}, Nav) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready && Key.Revision == Source;
}
struct FProviderResources
{
	FEndpointRegistry Registry;
	FRequestChannel Ingress;
	FRequestProducer Results;
	FReplyConsumer Replies;
	FDuplexPort Backend;
	FProducerPort Outbound;
	std::uint64_t Sequence = 0;
	std::uint64_t Source = 20;
	std::uint32_t Dispatches = 0;
	std::uint32_t RayDispatches = 0;
	FSpatialProviderRequestScratch Scratch;
	std::array<FSpatialRayHit, SpatialMaxRaysPerDispatch> Hits{};
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t InSource = 20, std::uint32_t TraceRecords = 0)
	{
		Source = InSource;
		FEndpointRegistryConfig Transport; Transport.MaxEndpoints = 2; Transport.MaxActivePairs = 1; Transport.PairStorageSlots = 1;
		Transport.Channel = {2, 4096, 128 * 1024};
		FEndpointHandle Peer, Server; FPairHandle Pair; FDuplexPort RuntimePort;
		FRequestLimits Limits; Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4; Limits.TraceRecords = TraceRecords;
		Limits.MaxSnapshotBytes = 4096; Limits.InputSnapshotClones = 0;
		FRequestReader Reader; FReplyWriter Writer;
		if (Registry.Prepare(Transport) != ETransportStatus::Success || Registry.RegisterEndpoint(Source, Peer) != ETransportStatus::Success
			|| Registry.RegisterEndpoint(99, Server) != ETransportStatus::Success
			|| Registry.Connect(Peer, Server, Pair, Backend, RuntimePort) != ETransportStatus::Success
			|| Ingress.Prepare(Limits, {55, 1, 0}, {55, Source, Peer.Generation}, {55, 99, 1}) != ETransportStatus::Success
			|| Ingress.OpenRoles(Results, Replies, Reader, Writer) != ETransportStatus::Success
			|| Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready
			|| Runtime.Pause(Owner) != ERuntimeStatus::Ready) { return false; }
		Outbound = std::move(RuntimePort.Send);
		return true;
	}
	FProviderDescriptor Descriptor() const noexcept
	{
		return {Source + 80, EProviderMode::ExternalAsync, ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::SolidRays),
			EProviderUnits::Metres, {Source, 1, 1}, static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest),
			static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult), 2};
	}
	bool Respond(const FSpatialProviderRequest& Request)
	{
		std::array<std::byte, 4096> Body, Payload; std::size_t Written = 0;
		if (Request.Rays.empty())
		{
			if (EncodeSpatialProjectionResult({Request.Projection.Position, 2}, Body, Written) != ERuntimeStatus::Ready) { return false; }
		}
		else
		{
			for (std::size_t Index = 0; Index < Request.Rays.size(); ++Index)
			{
				Hits[Index] = {};
				Hits[Index].Position = Request.Rays[Index].End;
			}
			if (EncodeSpatialRayResults(std::span{Hits}.first(Request.Rays.size()), Body, Written) != ERuntimeStatus::Ready) { return false; }
		}
		FSpatialCommandView Command; Command.Kind = ESpatialCommand::ProviderResult;
		Command.ProviderKey = Request.Key; Command.Revision = Request.Revision; Command.Capability = Request.Capability;
		Command.ProviderSchema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult);
		Command.Outcome = EProviderStatus::Ready; Command.Result = std::span{Body}.first(Written);
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialCommand(Command, Payload, {}, Sizes) != ERuntimeStatus::Ready) { return false; }
		FRequestTicket Ticket;
		return Results.TryRequest({++Sequence, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialWireSchema::Command),
			std::span{Payload}.first(Sizes.PayloadBytes)}, nullptr, Ticket) == ETransportStatus::Success;
	}
	bool RespondFailure(const FSpatialProviderRequest& Request, EProviderStatus Outcome)
	{
		FSpatialCommandView Command; Command.Kind = ESpatialCommand::ProviderResult;
		Command.ProviderKey = Request.Key; Command.Revision = Request.Revision; Command.Capability = Request.Capability;
		Command.ProviderSchema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult);
		Command.Outcome = Outcome;
		return Send(Command);
	}
	bool Send(const FSpatialCommandView& Command)
	{
		std::array<std::byte, 4096> Payload;
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialCommand(Command, Payload, {}, Sizes) != ERuntimeStatus::Ready) { return false; }
		FRequestTicket Ticket;
		if (Results.TryRequest({Sequence + 1, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialWireSchema::Command),
			std::span{Payload}.first(Sizes.PayloadBytes)}, nullptr, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence;
		return true;
	}
	bool Pump()
	{
		FRequestReply Reply;
		while (Replies.TryReceive(Reply) == ETransportStatus::Success)
		{
			FSpatialCommandReply Value;
			if (Reply.Completion.Outcome != ERequestOutcome::Completed || DecodeSpatialReply(Reply.GetPayload(), Value) != ERuntimeStatus::Ready
				|| Value.Result.Status != ERuntimeStatus::Ready) { return false; }
		}
		for (unsigned Index = 0; Index < 4; ++Index)
		{
			FWireMessage Message;
			const auto Status = Backend.Receive.TryReceive(Message);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success) { return false; }
			FSpatialProviderRequest Request;
			if (DecodeSpatialProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Scratch, Request) != ERuntimeStatus::Ready || !Respond(Request)) { return false; }
			++Dispatches;
			RayDispatches += Request.Rays.empty() ? 0 : 1;
		}
		return true;
	}
};
bool QueueSlotsAndSeeds()
{
	auto Settings = Config(); Settings.Spatial.LogicalCreditsPerLink = 3;
	FRuntimeInstance Bad; FRuntimeOwner BadOwner;
	REQUIRE(Bad.Prepare(Settings) == ERuntimeStatus::Ready && Bad.Start(BadOwner) == ERuntimeStatus::Ready);
	FProviderResources Resources;
	REQUIRE(Resources.Prepare(Bad, BadOwner));
	FProducerPortDescription Before, After;
	REQUIRE(Resources.Outbound.Describe(Before) == ETransportStatus::Success && Before.QueueSlots == 2);
	FSpatialProviderHandle Handle, Sentinel;
	REQUIRE(Bad.AttachSpatialProvider(BadOwner, Resources.Descriptor(), std::move(Resources.Outbound), Handle).Status == ERuntimeStatus::InvalidConfiguration
		&& Handle == Sentinel && Resources.Outbound.Describe(After) == ETransportStatus::Success && Before.Pair == After.Pair);

	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	std::uint64_t PriorWireIncarnation = 0, PriorTileIncarnation = 0;
	for (unsigned Generation = 0; Generation < 2; ++Generation)
	{
		REQUIRE(Runtime.Prepare(Config()) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FProviderResources Link;
		REQUIRE(Link.Prepare(Runtime, Owner) && Runtime.AttachSpatialProvider(Owner, Link.Descriptor(), std::move(Link.Outbound), Handle).Status == ERuntimeStatus::Ready);
		FSpatialSourcePublisher Publisher;
		REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher, Revision, false));
		FSpatialTileHandle Tile;
		REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {100, 100}}, Tile).Status == ERuntimeStatus::Ready
			&& Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
		FWireMessage Message; FSpatialProviderRequest Request;
		REQUIRE(Link.Backend.Receive.TryReceive(Message) == ETransportStatus::Success
			&& DecodeSpatialProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Link.Scratch, Request) == ERuntimeStatus::Ready
			&& Request.Key.Incarnation > PriorWireIncarnation);
		FSpatialTileObservation Observation;
		REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.Incarnation > PriorTileIncarnation);
		PriorWireIncarnation = Request.Key.Incarnation; PriorTileIncarnation = Observation.Incarnation;
		Publisher = {};
		REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	}
	FProviderLedger Ledger; FProviderLedgerConfig LedgerConfig;
	REQUIRE(Ledger.Prepare(LedgerConfig, 19) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == 19);
	const FProviderDescriptor Descriptor{1, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres, {1, 1, 1}, 1, 2, 1};
	FProviderBinding Binding;
	REQUIRE(Ledger.Bind(Descriptor, {}, Binding) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == 20);
	REQUIRE(Ledger.Prepare(LedgerConfig, 18) == EProviderStatus::Invalid && Ledger.ReadNextIncarnation() == 20);
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Ledger.Prepare(LedgerConfig, 25) == EProviderStatus::AllocationFailure && Ledger.ReadNextIncarnation() == 20);
	}
	REQUIRE(Ledger.Prepare(LedgerConfig, 25) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == 25);
	return true;
}
bool SourceCutoff()
{
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Config()) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FRequestReader Reader; FReplyWriter Writer;
	FRequestLimits Limits; Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4;
	Limits.TraceRecords = 0; Limits.MaxSnapshotBytes = 4096; Limits.InputSnapshotClones = 0;
	REQUIRE(Channel.Prepare(Limits, {88, 1, 0}, {88, 10, 1}, {88, 99, 1}) == ETransportStatus::Success
		&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
		&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	std::uint64_t Incarnation = 0;
	for (bool After : {false, true})
	{
		FRuntimeAgentTestAccess::Arm(Runtime, After);
		bool Advanced = false;
		std::thread OwnerThread([&] { Advanced = Step(Runtime, Owner); });
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (!FRuntimeAgentTestAccess::Reached(Runtime, After) && std::chrono::steady_clock::now() < Deadline) { std::this_thread::yield(); }
		const bool Reached = FRuntimeAgentTestAccess::Reached(Runtime, After);
		bool Queued = false;
		if (Reached)
		{
			FSpatialCommandView Command; Command.Kind = After ? ESpatialCommand::RequestRevision : ESpatialCommand::Register;
			Command.Tile = Revision.Key; Command.Revision = After ? Later : Revision; Command.Incarnation = Incarnation;
			std::array<std::byte, 4096> Payload; FSpatialCommandSizes Sizes; FRequestTicket Ticket;
			Queued = Publish(Publisher, Command.Revision)
				&& EncodeSpatialCommand(Command, Payload, {}, Sizes) == ERuntimeStatus::Ready
				&& Producer.TryRequest({After ? 2ULL : 1ULL, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialWireSchema::Command),
					std::span{Payload}.first(Sizes.PayloadBytes)}, nullptr, Ticket) == ETransportStatus::Success;
		}
		FRuntimeAgentTestAccess::Release(Runtime, After);
		OwnerThread.join();
		REQUIRE(Reached && Queued && Advanced && FRuntimeAgentTestAccess::Prefix(Runtime) == (After ? 2 : 1));
		if (!After)
		{
			FRequestReply Terminal; FSpatialCommandReply Value;
			REQUIRE(Replies.TryReceive(Terminal) == ETransportStatus::Success && DecodeSpatialReply(Terminal.GetPayload(), Value) == ERuntimeStatus::Ready);
			Incarnation = Value.Tile.Incarnation;
			REQUIRE(Incarnation != 0 && FRuntimeAgentTestAccess::Requested(Runtime) == Revision);
		}
		else
		{
			REQUIRE(FRuntimeAgentTestAccess::Requested(Runtime) == Revision && Step(Runtime, Owner)
				&& FRuntimeAgentTestAccess::Requested(Runtime) == Later);
		}
	}
	return true;
}
bool Directory()
{
	FRuntimeInstance Runtime, Other; FRuntimeOwner Owner, OtherOwner;
	REQUIRE(Runtime.Prepare(Config()) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Other.Prepare(Config()) == ERuntimeStatus::Ready && Other.Start(OtherOwner) == ERuntimeStatus::Ready);
	FSpatialTileHandle Tile;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready && Step(Runtime, Owner));
	FSpatialTileObservation Observation;
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready
		&& Observation.CoverStatus == ESpatialStatus::Unavailable && !Observation.bCoverQueued);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher));
	REQUIRE(Step(Runtime, Owner) && Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready
		&& Observation.CoverStatus == ESpatialStatus::Unavailable);
	REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Tile, Revision, {}).Status == ERuntimeStatus::Ready
		&& Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.CoverStatus == ESpatialStatus::Pending);
	REQUIRE(Step(Runtime, Owner, 2) && Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready
		&& Observation.CoverStatus == ESpatialStatus::Empty && Observation.CoverRevision == Revision);
	FSpatialCoverLease Cover;
	REQUIRE(Runtime.AcquireSpatialCover(Owner, Tile, Revision, Cover).Status == ERuntimeStatus::Ready && Cover && Cover->GetBytes().size() == 60);
	FSpatialTileObservation Sentinel; Sentinel.Incarnation = 987;
	REQUIRE(Other.ReadSpatialTile(OtherOwner, Tile, Sentinel) == ERuntimeStatus::StaleSpatialTile && Sentinel.Incarnation == 987);
	const auto Incarnation = Observation.Incarnation;
	REQUIRE(Runtime.RetireSpatialTile(Owner, Tile).Status == ERuntimeStatus::Ready);
	FSpatialTileHandle New;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, New).Status == ERuntimeStatus::Ready
		&& Runtime.ReadSpatialTile(Owner, New, Observation) == ERuntimeStatus::Ready && Observation.Incarnation > Incarnation);
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Sentinel) == ERuntimeStatus::StaleSpatialTile && Cover->GetRevision() == Revision);
	return true;
}
bool TerrainAndPools()
{
	FRuntimeInstance Runtime; FRuntimeOwner Owner; auto Settings = Config();
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher, Revision, false));
	FSpatialTileHandle Tile;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready);
	const FSpatialTerrainGrid Grid{0, 0, 1, 2, 3, 1};
	const std::array<FSpatialTerrainSample, 3> Samples{{{0, true}, {2, true}, {0, true}}};
	REQUIRE(Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, Samples).Status == ERuntimeStatus::Ready && Step(Runtime, Owner));
	FSpatialTileObservation Observation;
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.CoverStatus == ESpatialStatus::Unavailable
		&& Observation.TerrainStatus == ESpatialStatus::Ready);
	FSpatialTerrainLease Terrain, Expected;
	REQUIRE(Runtime.AcquireSpatialTerrain(Owner, Tile, Revision, Terrain).Status == ERuntimeStatus::Ready
		&& FSpatialTerrainTile::Build(Revision, Grid, Samples, Expected) == ESpatialStatus::Ready
		&& std::ranges::equal(Terrain->GetBytes(), Expected->GetBytes()));
	REQUIRE(Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, Samples).Status == ERuntimeStatus::Ready && Step(Runtime, Owner)
		&& Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.TerrainStatus == ESpatialStatus::Ready);
	auto Changed = Samples; Changed[1].Height = 4;
	REQUIRE(Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, Changed).Status == ERuntimeStatus::Ready && Step(Runtime, Owner)
		&& Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.TerrainStatus == ESpatialStatus::InvalidInput);
	FSpatialTerrainLease Preserved;
	REQUIRE(Runtime.AcquireSpatialTerrain(Owner, Tile, Revision, Preserved).Status == ERuntimeStatus::Ready
		&& Preserved.get() == Terrain.get() && Preserved->GetContentId() == Expected->GetContentId()
		&& std::ranges::equal(Terrain->GetBytes(), Expected->GetBytes()));
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto TerrainAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool TerrainGood = true;
	AITransport::Tests::AllocationProbe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		for (unsigned Iteration = 0; Iteration < 1100 && TerrainGood; ++Iteration)
		{
			const bool bChanged = Iteration % 2 != 0;
			TerrainGood = Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, bChanged ? Changed : Samples).Status == ERuntimeStatus::Ready
				&& Step(Runtime, Owner) && Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready
				&& Observation.TerrainStatus == (bChanged ? ESpatialStatus::InvalidInput : ESpatialStatus::Ready)
				&& Runtime.AcquireSpatialTerrain(Owner, Tile, Revision, Preserved).Status == ERuntimeStatus::Ready
				&& Preserved.get() == Terrain.get() && Preserved->GetContentId() == Expected->GetContentId();
		}
	}
	const auto TerrainAllocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(TerrainGood && TerrainAllocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == TerrainAttempts);
	REQUIRE(Publish(Publisher, Later) && Runtime.RequestSpatialCoverRevision(Owner, Tile, Later, {}).Status == ERuntimeStatus::Ready && Step(Runtime, Owner, 2));
	FSpatialCoverLease Cover;
	REQUIRE(Runtime.AcquireSpatialCover(Owner, Tile, Later, Cover).Status == ERuntimeStatus::Ready);
	Publisher = {};
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Busy);
	Cover.reset();
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Busy);
	Preserved.reset();
	std::thread Release([Owned = std::move(Terrain)]() mutable { Owned.reset(); });
	Release.join();
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FSpatialTileHandle New;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, New).Status == ERuntimeStatus::Ready
		&& Runtime.ReadSpatialTile(Owner, New, Observation) == ERuntimeStatus::Ready && Observation.Incarnation > 1);
	return true;
}
class FCounter final : public IRuntimeStage
{
public:
	std::uint64_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override { ++Count; return ERuntimeStatus::Ready; }
};
bool Builtins()
{
	auto Settings = Config(); Settings.Utility.bEnabled = true; Settings.StageBudget = 0; Settings.MaxStages = 3;
	auto Counter = RuntimeSupport::TryMakeShared<FCounter>();
	const FStageRegistration Registration{{99, 99, 1, 1, 0, EStageWorkClass::Normal}, Counter};
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings, std::span{&Registration, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Step(Runtime, Owner, 2) && Counter->Count == 0);
	FStageObservation Utility, Spatial;
	REQUIRE(Runtime.ReadStageObservation(Owner, UtilityStageId, Utility) == ERuntimeStatus::Ready && Utility.ExecutionCount == 2
		&& Runtime.ReadStageObservation(Owner, SpatialStageId, Spatial) == ERuntimeStatus::Ready && Spatial.ExecutionCount == 2);
	REQUIRE(Runtime.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready && Step(Runtime, Owner) && Counter->Count == 1);
	REQUIRE(Runtime.SetStageBudget(Owner, UINT32_MAX - 1) == ERuntimeStatus::CapacityExceeded);
	FRuntimeCapacity Capacity;
	Settings.MaxStages = 2;
	REQUIRE(FRuntimeInstance::Measure(Settings, Capacity, std::span{&Registration, 1}) == ERuntimeStatus::CapacityExceeded);
	Settings.MaxStages = 3; Settings.StageBudget = UINT32_MAX - 1;
	REQUIRE(FRuntimeInstance::Measure(Settings, Capacity, std::span{&Registration, 1}) == ERuntimeStatus::CapacityExceeded);
	return true;
}
bool Faults()
{
	const auto Settings = Config();
	std::size_t Allocations = 0;
	{
		FRuntimeInstance Probe;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Probe.Prepare(Settings) == ERuntimeStatus::Ready);
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(Allocations > 16);
	for (std::size_t Fault = 0; Fault < Allocations; ++Fault)
	{
		FRuntimeInstance Runtime;
		auto Baseline = Settings; Baseline.Spatial.bEnabled = false;
		REQUIRE(Runtime.Prepare(Baseline) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After;
		REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Status;
		{
			RuntimeSupport::FAllocationFailureScope Failure(Fault);
			Status = Runtime.Prepare(Settings);
		}
		REQUIRE(Status == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
	}
	auto Invalid = Settings; Invalid.Spatial.MaxTiles = UINT32_MAX;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FRuntimeCapacity Capacity; Capacity.SpatialBytes = 987;
	REQUIRE(FRuntimeInstance::Measure(Invalid, Capacity) == ERuntimeStatus::InvalidConfiguration && Capacity.SpatialBytes == 987
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool LifetimeAndModes()
{
	FSpatialSourcePublisher Retained;
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Config()) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Runtime.AcquireSpatialSourcePublisher(Owner, Retained) == ERuntimeStatus::Ready && Publish(Retained));
	}
	FSpatialNavLease Nav; FSpatialSourceKey Sentinel; Sentinel.Revision = Later;
	REQUIRE(FSpatialNavSnapshot::Create(Later, {}, Nav) == ESpatialStatus::Ready
		&& Retained.TryPublish(Nav, Sentinel) == ESpatialSourcePublicationStatus::Closed && Sentinel.Revision == Later);
	std::thread Release([Owned = std::move(Retained)]() mutable { Owned = {}; }); Release.join();
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 4; Settings.Admission.MaxReplayRecords = 4;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready);
	FSpatialCoverLease Cover; FSpatialTerrainLease Terrain;
	REQUIRE(Runtime.AcquireSpatialCover(Owner, {}, Revision, Cover).Status == ERuntimeStatus::InvalidTransition
		&& Runtime.AcquireSpatialTerrain(Owner, {}, Revision, Terrain).Status == ERuntimeStatus::InvalidTransition);
	FRuntimeInstance Replay; FRuntimeOwner ReplayOwner;
	REQUIRE(Replay.Prepare(Settings) == ERuntimeStatus::Ready && Replay.Start(ReplayOwner) == ERuntimeStatus::Ready);
	FSpatialReplaySetup Setup; Setup.Config = Settings;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	REQUIRE(Replay.PrepareSpatialReplay(ReplayOwner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	REQUIRE(Replay.AcquireSpatialCover(ReplayOwner, {}, Revision, Cover).Status == ERuntimeStatus::InvalidTransition
		&& Replay.AcquireSpatialTerrain(ReplayOwner, {}, Revision, Terrain).Status == ERuntimeStatus::InvalidTransition);
	return true;
}
bool FairBudgets()
{
	auto Settings = Config(); Settings.Spatial.ProjectionDispatchesPerStep = 1; Settings.Spatial.RaySegmentsPerStep = 1;
	Settings.Spatial.RaysPerDispatch = 1; Settings.Spatial.CoverSpacing = 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FProviderResources Provider; FSpatialProviderHandle Handle;
	REQUIRE(Provider.Prepare(Runtime, Owner)
		&& Runtime.AttachSpatialProvider(Owner, Provider.Descriptor(), std::move(Provider.Outbound), Handle).Status == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	std::array<FSpatialTileHandle, 4> Tiles;
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index)
	{
		auto Source = Revision; Source.Key.Tile = Index + 1;
		REQUIRE(Publish(Publisher, Source, false) && Runtime.RegisterSpatialTile(Owner, {Source, {100, 100}}, Tiles[Index]).Status == ERuntimeStatus::Ready);
	}
	REQUIRE(Runtime.Resume(Owner) == ERuntimeStatus::Ready);
	bool Ready = false;
	for (unsigned Tick = 0; Tick < 512; ++Tick)
	{
		REQUIRE(Step(Runtime, Owner) && Provider.Pump());
		FRuntimeObservation Frame;
		REQUIRE(Runtime.TryObserve(Frame) == ERuntimeStatus::Ready && Frame.Spatial.Projections <= 1
			&& Frame.Spatial.Rays <= 1 && Frame.Spatial.CoverAdmissions <= 2);
		Ready = true;
		for (auto Tile : Tiles)
		{
			FSpatialTileObservation Observation;
			REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready);
			Ready = Ready && (Observation.CoverStatus == ESpatialStatus::Ready || Observation.CoverStatus == ESpatialStatus::Empty);
		}
		if (Ready) { break; }
	}
	REQUIRE(Ready);
	return true;
}
bool SharedCreditFairness(bool bSecondLink = false)
{
	auto Settings = Config(); Settings.Spatial.LogicalCreditsPerLink = 1; Settings.Spatial.CoverSpacing = 1;
	Settings.Spatial.RaySegmentsPerStep = 1; Settings.Spatial.RaysPerDispatch = 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FProviderResources Provider; FSpatialProviderHandle Handle;
	REQUIRE(Provider.Prepare(Runtime, Owner));
	auto Descriptor = Provider.Descriptor(); Descriptor.MaxInFlight = 1;
	REQUIRE(Runtime.AttachSpatialProvider(Owner, Descriptor, std::move(Provider.Outbound), Handle).Status == ERuntimeStatus::Ready);
	FProviderResources Other;
	if (bSecondLink)
	{
		REQUIRE(Other.Prepare(Runtime, Owner, 30));
		auto OtherDescriptor = Other.Descriptor(); OtherDescriptor.MaxInFlight = 1;
		REQUIRE(Runtime.AttachSpatialProvider(Owner, OtherDescriptor, std::move(Other.Outbound), Handle).Status == ERuntimeStatus::Ready);
	}
	FSpatialSourcePublisher Publisher;
	auto FloodRevision = Revision; FloodRevision.Key.Tile = 2;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& Publish(Publisher, Revision, false) && Publish(Publisher, FloodRevision, false));
	FSpatialTileHandle Victim, Flood;
	REQUIRE(Runtime.Resume(Owner) == ERuntimeStatus::Ready);
	if (bSecondLink)
	{
		auto OtherRevision = Revision; OtherRevision.Key.Tile = 3;
		const FSpatialBoundary Boundary{7, 2, {0, 0, 0}, {0, 100, 0}, ESpatialBoundaryKind::Unknown};
		FSpatialNavLease Nav; FSpatialSourceKey Key; FSpatialTileHandle OtherTile;
		REQUIRE(FSpatialNavSnapshot::Create(OtherRevision, std::span{&Boundary, 1}, Nav) == ESpatialStatus::Ready
			&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready
			&& Runtime.RegisterSpatialTile(Owner, {OtherRevision, {110, 110}}, OtherTile).Status == ERuntimeStatus::Ready);
		for (unsigned Tick = 0; Tick < 400 && Other.RayDispatches == 0; ++Tick) { REQUIRE(Step(Runtime, Owner) && Other.Pump()); }
		REQUIRE(Other.RayDispatches == 1);
	}
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {100, 100}}, Victim).Status == ERuntimeStatus::Ready);
	for (unsigned Tick = 0; Tick < 4; ++Tick) { REQUIRE(Step(Runtime, Owner) && Provider.Pump() && (!bSecondLink || Other.Pump())); }
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {FloodRevision, {100, 100}}, Flood).Status == ERuntimeStatus::Ready);
	for (unsigned Tick = 0; Tick < (bSecondLink ? 1024u : 256u); ++Tick)
	{
		REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Flood, FloodRevision, {100, 100}).Status == ERuntimeStatus::Ready
			&& Step(Runtime, Owner) && Provider.Pump() && (!bSecondLink || Other.Pump()));
	}
	REQUIRE(!bSecondLink || Other.RayDispatches > 64);
	FSpatialCoverLease Completed;
	REQUIRE(Runtime.AcquireSpatialCover(Owner, Victim, Revision, Completed).Status == ERuntimeStatus::Ready && Completed);
	return true;
}
bool ReplayFaults()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 4; Settings.Admission.MaxReplayRecords = 4;
	FSpatialNavLease Nav;
	REQUIRE(FSpatialNavSnapshot::Create(Revision, {}, Nav) == ESpatialStatus::Ready);
	std::array<std::byte, 256> Bytes; std::size_t Written = 0;
	REQUIRE(FSpatialNavSourceCodec::Write(*Nav, Bytes, Written) == ESpatialStatus::Ready);
	const FSpatialReplaySource Source{{Revision}, std::span{Bytes}.first(Written)};
	FSpatialReplaySetup Setup; Setup.Config = Settings; Setup.ManifestCount = 1;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	std::size_t Allocations = 0;
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.PrepareSpatialReplay(Owner, Setup, std::span{&Source, 1}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(Allocations > 16);
	for (std::size_t Fault = 0; Fault < Allocations; ++Fault)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After;
		REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Result;
		{
			RuntimeSupport::FAllocationFailureScope Failure(Fault);
			Result = Runtime.PrepareSpatialReplay(Owner, Setup, std::span{&Source, 1}, {}, {}, {}, std::span{&Stop, 1});
		}
		REQUIRE(Result == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	return true;
}
bool ReviewRegressions()
{
	auto Settings = Config();
	FRuntimeInstance Prior; FRuntimeOwner Owner;
	REQUIRE(Prior.Prepare(Settings) == ERuntimeStatus::Ready && Prior.Start(Owner) == ERuntimeStatus::Ready && Prior.Stop() == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After;
	REQUIRE(Prior.TryObserve(Before) == ERuntimeStatus::Ready);
	for (const auto Bytes : std::array<std::size_t, 2>{0, SpatialFrameBytes - 1})
	{
		auto Invalid = Settings; Invalid.MaxStageOutputBytes = Bytes;
		FRuntimeCapacity Capacity; Capacity.ReservedBytes = 17;
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(FRuntimeInstance::Measure(Invalid, Capacity) == ERuntimeStatus::InvalidConfiguration && Capacity.ReservedBytes == 17
			&& Prior.Prepare(Invalid) == ERuntimeStatus::InvalidConfiguration
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
			&& Prior.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	Settings.MaxStageOutputBytes = SpatialFrameBytes;
	FRuntimeInstance Exact;
	REQUIRE(Exact.Prepare(Settings) == ERuntimeStatus::Ready && Exact.Start(Owner) == ERuntimeStatus::Ready && Step(Exact, Owner));
	std::array<std::byte, SpatialFrameBytes> Frame; FStagePublication Publication;
	REQUIRE(Exact.CopyStagePublication(Owner, SpatialStageId, Frame, Publication) == ERuntimeStatus::Ready && Publication.ByteCount == Frame.size());

	Settings = Config(); Settings.Admission.MaxReplayRecords = 4;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 1, 0, 0, 0, 0, 1};
	FProviderResources Descriptions;
	FSpatialReplaySetup Setup; Setup.Config = Settings; Setup.Providers = 1;
	Setup.Links[0] = {Descriptions.Descriptor(), 2};
	FRuntimeInstance Replay;
	REQUIRE(Replay.Prepare(Settings) == ERuntimeStatus::Ready && Replay.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Replay.TryObserve(Before) == ERuntimeStatus::Ready);
	Setup.Links[0].Descriptor.Capabilities |= std::uint64_t{1} << 63;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Replay.PrepareSpatialReplay(Owner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::InvalidReplay
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
		&& Replay.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	Setup.Links[0].Descriptor = Descriptions.Descriptor();
	FSpatialProviderRequest Request;
	Request.Key = {100, 1, 1}; Request.Capability = ToMask(ESpatialProviderCapability::Projection);
	Request.Schema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest);
	Request.ExpiryTick = 1; Request.Revision = Revision; Request.Projection = {{0, 0, 0}, 1};
	std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
	REQUIRE(EncodeSpatialProviderRequest(Request, Bytes, Written) == ERuntimeStatus::Ready);
	const FSpatialReplayDispatch Dispatch{{1, Request.Key, Request.Capability, static_cast<std::uint32_t>(Written), 1}, std::span{Bytes}.first(Written)};
	Setup.DispatchCount = 1;
	REQUIRE(Replay.PrepareSpatialReplay(Owner, Setup, {}, {}, std::span{&Dispatch, 1}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Advance;
	REQUIRE(Replay.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Replay.Stop() == ERuntimeStatus::StageShutdownFailure);
	FStageObservation Stage;
	REQUIRE(Replay.ReadStageObservation(Owner, SpatialStageId, Stage) == ERuntimeStatus::Ready && Stage.LastStopStatus == ERuntimeStatus::InvalidReplay);
	REQUIRE(Replay.TryObserve(After) == ERuntimeStatus::Ready && After.Stop.FirstStageId == SpatialStageId
		&& After.Stop.FirstFailure == ERuntimeStatus::InvalidReplay && After.Stop.FailureCount == 1);
	return true;
}
bool CoverTerminalCase(bool bRayFailure, EProviderStatus Outcome, bool bMalformed = false)
{
	auto Settings = Config();
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FProviderResources Provider; FSpatialProviderHandle ProviderHandle;
	REQUIRE(Provider.Prepare(Runtime, Owner)
		&& Runtime.AttachSpatialProvider(Owner, Provider.Descriptor(), std::move(Provider.Outbound), ProviderHandle).Status == ERuntimeStatus::Ready);
	auto Recovery = Later; Recovery.Tile = 3; Recovery.Navigation = 3; Recovery.Collision = 3;
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& Publish(Publisher, Revision) && Publish(Publisher, Later, false) && Publish(Publisher, Recovery, false));
	FSpatialTileHandle Tile;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {100, 100}}, Tile).Status == ERuntimeStatus::Ready
		&& Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner, 2));
	FSpatialCoverLease Old;
	REQUIRE(Runtime.AcquireSpatialCover(Owner, Tile, Revision, Old).Status == ERuntimeStatus::Ready);
	std::array<std::byte, 11452> OldBytes{};
	std::copy(Old->GetBytes().begin(), Old->GetBytes().end(), OldBytes.begin());
	const auto Expected = bMalformed || Outcome == EProviderStatus::Failed ? ESpatialStatus::Failed
		: Outcome == EProviderStatus::Unavailable ? ESpatialStatus::Unavailable : ESpatialStatus::StaleRevision;
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	auto Exercise = [&]() -> bool
	{
		REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Tile, Later, {100, 100}).Status == ERuntimeStatus::Ready);
		bool bSent = false;
		for (unsigned Tick = 0; Tick < 64 && !bSent; ++Tick)
		{
			REQUIRE(Step(Runtime, Owner));
			FRequestReply Reply;
			while (Provider.Replies.TryReceive(Reply) == ETransportStatus::Success)
			{
				FSpatialCommandReply Decoded;
				REQUIRE(DecodeSpatialReply(Reply.GetPayload(), Decoded) == ERuntimeStatus::Ready && Decoded.Result.Status == ERuntimeStatus::Ready);
			}
			FWireMessage Message;
			const auto Received = Provider.Backend.Receive.TryReceive(Message);
			if (Received == ETransportStatus::Empty) { continue; }
			REQUIRE(Received == ETransportStatus::Success);
			FSpatialProviderRequest Request;
			REQUIRE(DecodeSpatialProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Provider.Scratch, Request) == ERuntimeStatus::Ready);
			if ((!Request.Rays.empty()) == bRayFailure)
			{
				REQUIRE(bMalformed ? FRuntimeAgentTestAccess::MalformedReady(Runtime, Request) : Provider.RespondFailure(Request, Outcome));
				bSent = true;
			}
			else { REQUIRE(Provider.Respond(Request)); }
		}
		REQUIRE(bSent && Step(Runtime, Owner));
		FSpatialTileObservation Observation;
		REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.CoverStatus == Expected
			&& !Observation.bCoverBusy && !Observation.bCoverQueued && Observation.CoverRevision == Revision
			&& FRuntimeAgentTestAccess::ActiveCover(Runtime) == Old.get() && !FRuntimeAgentTestAccess::HasCoverWork(Runtime));
		for (unsigned Tick = 0; Tick < 4; ++Tick)
		{
			REQUIRE(Step(Runtime, Owner));
			FWireMessage Message;
			FSpatialServiceDiagnostics Diagnostics;
			REQUIRE(Provider.Backend.Receive.TryReceive(Message) == ETransportStatus::Empty
				&& Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready
				&& Observation.CoverStatus == Expected && !Observation.bCoverBusy
				&& Runtime.ReadSpatialServiceDiagnostics(Owner, Diagnostics) == ERuntimeStatus::Ready
				&& Diagnostics.CoverAdvanceCalls == 0 && Diagnostics.CoverBeginCalls == 0);
		}
		REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Tile, Recovery, {100, 100}).Status == ERuntimeStatus::Ready);
		bool bRecovered = false;
		for (unsigned Tick = 0; Tick < 256 && !bRecovered; ++Tick)
		{
			REQUIRE(Step(Runtime, Owner) && Provider.Pump());
			REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready);
			bRecovered = Observation.CoverRevision == Recovery && !Observation.bCoverBusy
				&& (Observation.CoverStatus == ESpatialStatus::Ready || Observation.CoverStatus == ESpatialStatus::Empty);
		}
		REQUIRE(bRecovered && FRuntimeAgentTestAccess::ActiveCover(Runtime) != Old.get()
			&& std::ranges::equal(Old->GetBytes(), std::span{OldBytes}.first(Old->GetBytes().size())));
		return true;
	};
	bool Good;
	AITransport::Tests::AllocationProbe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		Good = Exercise();
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(Good && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool CoverTerminals()
{
	for (bool bRays : {false, true})
	{
		for (const auto Outcome : {EProviderStatus::Unavailable, EProviderStatus::Failed, EProviderStatus::StaleRevision})
		{
			REQUIRE(CoverTerminalCase(bRays, Outcome));
		}
		REQUIRE(CoverTerminalCase(bRays, EProviderStatus::Ready, true));
	}
	return true;
}
struct FTerminalReplayTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request{}, Input{}, Reply{}, Snapshot{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};
bool CoverTerminalReplay()
{
	auto Settings = Config();
	Settings.Admission.TraceRecordsPerStream = 64; Settings.Admission.MaxReplayRecords = 64;
	FRuntimeInstance Live; FRuntimeOwner Owner;
	REQUIRE(Live.Prepare(Settings) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready);
	FProviderResources Provider; FSpatialProviderHandle ProviderHandle;
	REQUIRE(Provider.Prepare(Live, Owner, 20, 64)
		&& Live.AttachSpatialProvider(Owner, Provider.Descriptor(), std::move(Provider.Outbound), ProviderHandle).Status == ERuntimeStatus::Ready);
	auto Recovery = Later; Recovery.Tile = 3; Recovery.Navigation = 3; Recovery.Collision = 3;
	FSpatialSourcePublisher Publisher;
	REQUIRE(Live.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& Publish(Publisher, Revision) && Publish(Publisher, Later, false) && Publish(Publisher, Recovery, false)
		&& Live.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready && Live.Resume(Owner) == ERuntimeStatus::Ready);
	std::uint64_t Incarnation = 0;
	auto Drain = [&](FSpatialTileObservation* Out = nullptr) -> bool
	{
		FRequestReply Reply;
		while (Provider.Replies.TryReceive(Reply) == ETransportStatus::Success)
		{
			FSpatialCommandReply Value;
			REQUIRE(DecodeSpatialReply(Reply.GetPayload(), Value) == ERuntimeStatus::Ready && Value.Result.Status == ERuntimeStatus::Ready);
			if (Value.Kind == ESpatialCommand::Register) { Incarnation = Value.Tile.Incarnation; }
			if (Value.Kind == ESpatialCommand::ReadTile && Out) { *Out = Value.Tile; }
		}
		return true;
	};
	auto Read = [&](FSpatialTileObservation& Out) -> bool
	{
		FSpatialCommandView Command; Command.Kind = ESpatialCommand::ReadTile;
		Command.Tile = Revision.Key; Command.Incarnation = Incarnation;
		return Provider.Send(Command) && Step(Live, Owner) && Drain(&Out) && Out.Incarnation == Incarnation;
	};
	FSpatialCommandView Command; Command.Kind = ESpatialCommand::Register;
	Command.Tile = Revision.Key; Command.Revision = Revision; Command.Providers = {100, 100};
	REQUIRE(Provider.Send(Command) && Step(Live, Owner) && Drain() && Incarnation != 0 && Step(Live, Owner));
	Command.Kind = ESpatialCommand::RequestRevision; Command.Revision = Later; Command.Incarnation = Incarnation;
	REQUIRE(Provider.Send(Command));
	bool bFailureSent = false;
	for (unsigned Tick = 0; Tick < 64 && !bFailureSent; ++Tick)
	{
		REQUIRE(Step(Live, Owner) && Drain());
		FWireMessage Message;
		const auto Received = Provider.Backend.Receive.TryReceive(Message);
		if (Received == ETransportStatus::Empty) { continue; }
		REQUIRE(Received == ETransportStatus::Success);
		FSpatialProviderRequest Request;
		REQUIRE(DecodeSpatialProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Provider.Scratch, Request) == ERuntimeStatus::Ready);
		if (Request.Rays.empty()) { REQUIRE(Provider.Respond(Request)); }
		else { REQUIRE(Provider.RespondFailure(Request, EProviderStatus::Unavailable)); bFailureSent = true; }
	}
	REQUIRE(bFailureSent && Step(Live, Owner) && Drain());
	FSpatialTileObservation Terminal;
	REQUIRE(Read(Terminal) && Terminal.CoverStatus == ESpatialStatus::Unavailable && !Terminal.bCoverBusy
		&& !Terminal.bCoverQueued && Terminal.CoverRevision == Revision && Terminal.Requested == Later);
	Command.Revision = Recovery;
	REQUIRE(Provider.Send(Command));
	bool bRecovered = false;
	for (unsigned Tick = 0; Tick < 256 && !bRecovered; ++Tick)
	{
		REQUIRE(Step(Live, Owner) && Provider.Pump());
		const auto* Active = FRuntimeAgentTestAccess::ActiveCover(Live);
		bRecovered = Active && Active->GetRevision() == Recovery && !FRuntimeAgentTestAccess::HasCoverWork(Live);
	}
	FSpatialTileObservation Recovered;
	REQUIRE(bRecovered && Read(Recovered) && !Recovered.bCoverBusy && Recovered.CoverRevision == Recovery);
	FRuntimeObservation Final;
	REQUIRE(Live.TryObserve(Final) == ERuntimeStatus::Ready);
	std::array<std::byte, SpatialFrameBytes> ExpectedFrame;
	FStagePublication ExpectedPublication;
	REQUIRE(Live.CopyStagePublication(Owner, SpatialStageId, ExpectedFrame, ExpectedPublication) == ERuntimeStatus::Ready
		&& Live.Stop() == ERuntimeStatus::Ready);
	FSpatialReplaySetup Setup;
	REQUIRE(Live.ReadSpatialReplaySetup(Owner, Setup) == ERuntimeStatus::Ready && Setup.ManifestCount == 3 && Setup.DispatchCount != 0);
	std::array<std::array<std::byte, 4096>, 3> SourceBytes;
	std::array<FSpatialReplaySource, 3> Sources;
	for (std::uint32_t Index = 0; Index < Sources.size(); ++Index)
	{
		std::size_t Written = 0;
		REQUIRE(Live.CopySpatialSourceRevision(Owner, Index, SourceBytes[Index], Sources[Index].Key, Written) == ERuntimeStatus::Ready);
		Sources[Index].Bytes = std::span{SourceBytes[Index]}.first(Written);
	}
	std::array<FSpatialSourceVisibility, 128> Visibility;
	std::size_t Visible = 0;
	REQUIRE(Live.CopySpatialSourceVisibility(Owner, Visibility, Visible) == ERuntimeStatus::Ready);
	RuntimeSupport::FBuffer<std::array<std::byte, 4096>> DispatchBytes;
	REQUIRE(DispatchBytes.TryResize(Setup.DispatchCount));
	std::array<FSpatialReplayDispatch, 64> Dispatches;
	REQUIRE(Setup.DispatchCount <= Dispatches.size());
	for (std::uint32_t Index = 0; Index < Setup.DispatchCount; ++Index)
	{
		std::size_t Written = 0;
		REQUIRE(Live.CopySpatialDispatch(Owner, Index, DispatchBytes[Index], Dispatches[Index].Record, Written) == ERuntimeStatus::Ready);
		Dispatches[Index].Bytes = std::span{DispatchBytes[Index]}.first(Written);
	}
	RuntimeSupport::FBuffer<FTerminalReplayTrace> Trace;
	REQUIRE(Trace.TryResize(64));
	std::array<FAdmissionReplayRecord, 64> Inputs;
	std::size_t InputCount = 0;
	for (; InputCount < Trace.size(); ++InputCount)
	{
		const auto Status = Live.TryExtractAdmissionTrace(Owner, 20, Trace[InputCount].Buffers(), Trace[InputCount].Record);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready);
		Inputs[InputCount] = Trace[InputCount].View();
	}
	std::array<FAdmissionControlRecord, 64> Controls;
	std::size_t ControlCount = 0;
	for (; ControlCount < Controls.size(); ++ControlCount)
	{
		const auto Status = Live.TryExtractAdmissionControl(Owner, Controls[ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready);
	}
	REQUIRE(InputCount != 0 && ControlCount != 0);
	for (bool bNative : {false, true})
	{
		auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner ReplayOwner;
		REQUIRE(Replay && Replay->Prepare(Settings) == ERuntimeStatus::Ready && Replay->Start(ReplayOwner) == ERuntimeStatus::Ready
			&& Replay->PrepareSpatialReplay(ReplayOwner, Setup, Sources, std::span{Visibility}.first(Visible),
				std::span{Dispatches}.first(Setup.DispatchCount), std::span{Inputs}.first(InputCount), std::span{Controls}.first(ControlCount)) == ERuntimeStatus::Ready);
		std::array<std::byte, SpatialFrameBytes> Frame;
		FStagePublication Publication;
		FRuntimeObservation Observation;
		if (bNative)
		{
			REQUIRE(Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready);
			FRuntimeWorker Worker;
			REQUIRE(Worker.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation WorkerObservation;
			REQUIRE(Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready && WorkerObservation.Status == ERuntimeWorkerStatus::Ready);
			Observation = WorkerObservation.Runtime;
			REQUIRE(Worker.CopyStagePublication(SpatialStageId, Frame, Publication) == ERuntimeStatus::Ready);
			for (std::uint32_t Index = 0; Index < Setup.DispatchCount; ++Index)
			{
				std::array<std::byte, 4096> Bytes;
				FSpatialDispatchRecord Record;
				std::size_t Written = 0;
				REQUIRE(Worker.CopySpatialDispatch(Index, Bytes, Record, Written) == ERuntimeStatus::Ready
					&& Record == Dispatches[Index].Record && std::ranges::equal(std::span{Bytes}.first(Written), Dispatches[Index].Bytes));
			}
		}
		else
		{
			FRuntimeExecutionSession Session;
			REQUIRE(Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready
				&& FRuntimeExecutionSession::Claim(Replay, ReplayOwner, Session, true) == ERuntimeStatus::Ready);
			for (std::uint64_t Tick = 0; Tick < Final.Clock.Tick; ++Tick)
			{
				FRuntimeAdvanceResult Advanced;
				REQUIRE(Session.StepTicks(1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready);
			}
			REQUIRE(Session.TryObserve(Observation) == ERuntimeStatus::Ready
				&& Session.CopyStagePublication(SpatialStageId, Frame, Publication) == ERuntimeStatus::Ready);
		}
		REQUIRE(Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Clock.Tick == Final.Clock.Tick
			&& Observation.Admission.ReplayMismatches == 0 && Publication == ExpectedPublication && Frame == ExpectedFrame);
	}
	return true;
}
bool Diagnostics()
{
	auto Settings = Config();
	Settings.Spatial.CoverPublicationSlots = 1;
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	REQUIRE(Runtime && Runtime->Prepare(Settings) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime->AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher));
	for (std::uint64_t Index = 1; Index <= 3; ++Index)
	{
		auto Source = Revision; Source.Key.Tile = Index;
		if (Index != 1) { REQUIRE(Publish(Publisher, Source)); }
		FSpatialTileHandle Tile;
		REQUIRE(Runtime->RegisterSpatialTile(Owner, {Source, {}}, Tile).Status == ERuntimeStatus::Ready);
	}
	FSpatialServiceDiagnostics Copied;
	Copied.Tick = 999;
	REQUIRE(Runtime->ReadSpatialServiceDiagnostics({}, Copied) == ERuntimeStatus::StaleOwner && Copied.Tick == 999);
	REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeExecutionSession Session;
	REQUIRE(FRuntimeExecutionSession::Claim(Runtime, Owner, Session) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Advanced;
	FRuntimeObservation PausedBefore, PausedAfter;
	REQUIRE(Session.Resume() == ERuntimeStatus::Ready
		&& Session.TryObserve(PausedBefore) == ERuntimeStatus::Ready && !PausedBefore.Clock.bPaused);
	Advanced.EndTick = 999;
	REQUIRE(Session.StepTicks(Settings.MaxCatchUpSteps + 1, Advanced) == ERuntimeStatus::CapacityExceeded
		&& Advanced.EndTick == 999 && Session.TryObserve(PausedAfter) == ERuntimeStatus::Ready && PausedAfter == PausedBefore);
	REQUIRE(Session.StepTicks(1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready);
	REQUIRE(Session.ReadSpatialServiceDiagnostics(Copied) == ERuntimeStatus::Ready);
	REQUIRE(Copied.Tick == 1 && Copied.Frame.Tick == 1 && Copied.CoverBeginCalls == 3
		&& Copied.CoverAdvanceCalls == 0 && Copied.Frame.CoverAdmissions == 1 && Copied.Queries.Admissions == 0);
	const auto Snapshot = Copied;
	REQUIRE(Session.TryObserve(PausedAfter) == ERuntimeStatus::Ready && !PausedAfter.Clock.bPaused && PausedAfter.Clock.Tick == 1);
	REQUIRE(Session.StepTicks(1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready);
	REQUIRE(Session.ReadSpatialServiceDiagnostics(Copied) == ERuntimeStatus::Ready
		&& Copied.Tick == 2 && Copied.Frame.Tick == 2 && Copied.CoverBeginCalls == 2
		&& Copied.CoverAdvanceCalls == 1 && Copied.Frame.CoverPublications == 1
		&& Snapshot.Tick == 1 && Snapshot.CoverBeginCalls == 3);
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool Good = true;
	AITransport::Tests::AllocationProbe::Begin();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		for (unsigned Index = 0; Index < 1100 && Good; ++Index)
		{
			Good = Session.StepTicks(1, Advanced) == ERuntimeStatus::Ready
				&& Session.ReadSpatialServiceDiagnostics(Copied) == ERuntimeStatus::Ready
				&& Copied.Tick == Copied.Frame.Tick && Copied.CoverBeginCalls == 2 && Copied.CoverAdvanceCalls == 0;
		}
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(Good && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Session.Stop() == ERuntimeStatus::Ready && Session.ReadSpatialServiceDiagnostics(Copied) == ERuntimeStatus::Ready);
	REQUIRE(Session.Release() == ERuntimeStatus::Ready);
	Copied.Tick = 999; Advanced.EndTick = 999;
	REQUIRE(Session.ReadSpatialServiceDiagnostics(Copied) == ERuntimeStatus::NotPrepared && Copied.Tick == 999
		&& Session.StepTicks(1, Advanced) == ERuntimeStatus::NotPrepared && Advanced.EndTick == 999);
	FRuntimeInstance Disabled;
	FRuntimeOwner DisabledOwner;
	Settings.Spatial.bEnabled = false;
	REQUIRE(Disabled.Prepare(Settings) == ERuntimeStatus::Ready && Disabled.Start(DisabledOwner) == ERuntimeStatus::Ready
		&& Disabled.ReadSpatialServiceDiagnostics(DisabledOwner, Copied) == ERuntimeStatus::SpatialDisabled && Copied.Tick == 999);
	return true;
}
bool ProviderHot()
{
	auto Settings = Config(); Settings.Spatial.MaxDispatchTraceRecords = 1; Settings.Spatial.CoverSpacing = 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FProviderResources Provider; FSpatialProviderHandle Handle; FSpatialTileHandle Tile;
	REQUIRE(Provider.Prepare(Runtime, Owner)
		&& Runtime.AttachSpatialProvider(Owner, Provider.Descriptor(), std::move(Provider.Outbound), Handle).Status == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher, Revision, false)
		&& Runtime.RegisterSpatialTile(Owner, {Revision, {100, 100}}, Tile).Status == ERuntimeStatus::Ready
		&& Runtime.Resume(Owner) == ERuntimeStatus::Ready);
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	bool Good = true; std::size_t Heap = 1;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		for (unsigned Tick = 0; Tick < 5000 && Good; ++Tick)
		{
			Good = Step(Runtime, Owner) && Provider.Pump();
			FSpatialCoverLease Lease;
			if (Runtime.AcquireSpatialCover(Owner, Tile, Revision, Lease).Status == ERuntimeStatus::Ready)
			{
				Good = Good && Runtime.RequestSpatialCoverRevision(Owner, Tile, Revision, {100, 100}).Status == ERuntimeStatus::Ready;
			}
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && Provider.Dispatches > 1024);
	return true;
}
bool Hot()
{
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	auto Settings = Config(); Settings.Spatial.MaxDispatchTraceRecords = 1;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FSpatialSourcePublisher Publisher; FSpatialTileHandle Tile;
	REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Publish(Publisher)
		&& Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready && Step(Runtime, Owner, 2));
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	bool Good = true;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::size_t Heap = 1;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		for (unsigned Index = 0; Index < 1100 && Good; ++Index)
		{
			Good = Runtime.RequestSpatialCoverRevision(Owner, Tile, Revision, {}).Status == ERuntimeStatus::Ready && Step(Runtime, Owner, 2);
			FSpatialCoverLease Lease;
			Good = Good && Runtime.AcquireSpatialCover(Owner, Tile, Revision, Lease).Status == ERuntimeStatus::Ready;
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	const bool Good = Case == "directory" ? (Directory() && QueueSlotsAndSeeds() && SourceCutoff()) : Case == "terrain" ? TerrainAndPools()
		: Case == "terminalreplay" ? CoverTerminalReplay() : Case == "terminal" ? CoverTerminals() : Case == "diagnostics" ? Diagnostics() : Case == "builtins" ? (Builtins() && FairBudgets() && SharedCreditFairness() && SharedCreditFairness(true)) : Case == "faults" ? (Faults() && ReplayFaults() && ReviewRegressions()) : Case == "lifetime" ? LifetimeAndModes() : Case == "hot" ? (Hot() && ProviderHot()) : false;
	return Good ? 0 : 1;
}
