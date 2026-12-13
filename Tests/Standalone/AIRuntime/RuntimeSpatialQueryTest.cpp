#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeInstanceState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/SpatialQueryJob.h"
#include "../Spatial/SpatialFakeNav.h"
#include "../Spatial/SpatialFakePhysics.h"

#include <cmath>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace Spatial;
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
constexpr FSpatialRevision Revision{{1, 1}, 1, 1, 1};
constexpr auto RequestSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest);
constexpr auto ResultSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);
constexpr auto CommandSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command);
struct FRuntimeAgentTestAccess
{
	static std::uint32_t TraceRecords(FRuntimeInstance& Instance) noexcept { return Instance.State->Config.Admission.TraceRecordsPerStream; }
	static void Arm(FRuntimeInstance& Instance, bool After) noexcept { (After ? Instance.State->TestSpatialCatalogGate : Instance.State->TestCutoffGate).store(1, std::memory_order_release); }
	static bool Reached(FRuntimeInstance& Instance, bool After) noexcept { return (After ? Instance.State->TestSpatialCatalogGate : Instance.State->TestCutoffGate).load(std::memory_order_acquire) == 2; }
	static void Release(FRuntimeInstance& Instance, bool After) noexcept { (After ? Instance.State->TestSpatialCatalogGate : Instance.State->TestCutoffGate).store(3, std::memory_order_release); }
	static FRuntimeSpatialState& SpatialState(FRuntimeInstance& Instance) noexcept { return *Instance.State->Spatial; }
};
FRuntimeConfig Config()
{
	FRuntimeConfig Value;
	Value.MaxAgents = 0; Value.MaxStages = 2; Value.MaxStageDependencies = 0;
	Value.Admission.MaxStreams = 2; Value.Admission.MaxPendingPerStream = 8; Value.Admission.IntakePerStream = 8;
	Value.Admission.StageAdmissionsPerStream = 8; Value.Admission.MaxSnapshotBytes = 8192; Value.Admission.MaxReplayRecords = 8;
	Value.Spatial.bEnabled = true; Value.Spatial.MaxTiles = 4; Value.Spatial.CoverPublicationSlots = 4;
	Value.Spatial.TerrainPublicationSlots = 4; Value.Spatial.MaxTerrainCells = 4; Value.Spatial.MaxProviderLinks = 2;
	Value.Spatial.LogicalCreditsPerLink = 2; Value.Spatial.Providers.MaxBindings = 2; Value.Spatial.Providers.MaxTicketsPerBinding = 4;
	Value.Spatial.Providers.MaxRetainedDataBytes = 64 * 1024; Value.Spatial.Sources.MaxRevisions = 8; Value.Spatial.Sources.MaxRetainedBytes = 1024 * 1024;
	auto& Query = Value.Spatial.Queries;
	Query.bEnabled = true; Query.MaxQueries = 4; Query.MaxQueriesPerSource = 2; Query.DiagnosticsSlots = 2;
	Query.Exposures.MaxPublications = 8; Query.Exposures.MaxRetainedBytes = 1024 * 1024;
	Query.MaxRetainedPortBytes = 1024 * 1024; Query.DispatchTraceBytes = 32768;
	return Value;
}
bool Step(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
{
	FRuntimeAdvanceResult Out;
	return Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready;
}
FSpatialRuntimeQueryRequest Query(std::uint64_t Sequence)
{
	FSpatialRuntimeQueryRequest Value;
	Value.Source = ESpatialQueryInputSource::NavigationFallback; Value.Revision = Revision;
	Value.Definition.Id = 7; Value.Definition.bAllowsNavFallback = true; Value.Definition.Radius = 1;
	Value.Definition.MinCoverage = 0; Value.Definition.ResultLimit = 1; Value.Definition.RayLimit = 1024;
	Value.Origin = {{0, 0, 0}, 1}; Value.Target = {0, 3, 0}; Value.Sequence = Sequence;
	Value.Providers = {100, 100, 100}; return Value;
}
struct FBackend
{
	FOwnedMessageLane Lane;
	FOwnedMessageProducer Producer;
	FOwnedMessageConsumer Consumer;
	FRequestChannel Ingress;
	FRequestProducer Results;
	FReplyConsumer Replies;
	FSnapshotStore Snapshots;
	std::uint64_t Sequence = 0, SnapshotRevision = 0;
	std::uint32_t Dispatched = 0;
	std::array<std::uint32_t, 6> Kinds{};
	FSpatialProviderHandle Handle;
	FProviderWireKey LastWire;
	FSpatialRevision LastRevision;
	FSpatialLargeProviderScratch Scratch;
	Spatial::Tests::FSpatialFakePhysics* Physics = nullptr;
	Spatial::Tests::FSpatialFakeNav* Navigation = nullptr;
	std::array<FSpatialPathResult, SpatialQueryMaxDestinations> Paths{};
	std::array<FSpatialRayHit, SpatialQueryMaxDispatchRays> Hits{};
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint32_t InFlight = 2)
	{
		FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8; Limits.TraceRecords = FRuntimeAgentTestAccess::TraceRecords(Runtime);
		Limits.MaxSnapshotBytes = 8192; Limits.InputSnapshotClones = 0;
		FRequestReader Reader; FReplyWriter Writer;
		if (Lane.Prepare({2, 32768, 1024 * 1024}, {55, 99, 1}, {55, 20, 1}) != ETransportStatus::Success
			|| Lane.OpenRoles(Producer, Consumer) != ETransportStatus::Success
			|| Ingress.Prepare(Limits, {55, 1, 0}, {55, 20, 1}, {55, 99, 1}) != ETransportStatus::Success
			|| Ingress.OpenRoles(Results, Replies, Reader, Writer) != ETransportStatus::Success
			|| Snapshots.Prepare({4, 8192, 16, 128 * 1024}) != ETransportStatus::Success
			|| Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready
			|| Runtime.Pause(Owner) != ERuntimeStatus::Ready) { return false; }
		const FProviderDescriptor Descriptor{100, EProviderMode::ExternalAsync,
			ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability) | ToMask(ESpatialProviderCapability::SolidRays),
			EProviderUnits::Metres, {20, 1, 1}, RequestSchema, ResultSchema, InFlight};
		return Runtime.AttachSpatialQueryProvider(Owner, Descriptor, std::move(Producer), Handle).Status == ERuntimeStatus::Ready;
	}
	bool Pump(bool bAckOnly = false)
	{
		FRequestReply Reply;
		while (Replies.TryReceive(Reply) == ETransportStatus::Success)
		{
			FSpatialQueryCommandReply Value;
			if (DecodeSpatialQueryReply(Reply.GetPayload(), Value) != ERuntimeStatus::Ready || Value.Result.Status != ERuntimeStatus::Ready) { return false; }
		}
		for (unsigned Index = 0; Index < 4; ++Index)
		{
			FOwnedMessage Message;
			const auto Received = Consumer.TryReceive(Message);
			if (Received == ETransportStatus::Empty) { return true; }
			if (Received != ETransportStatus::Success) { return false; }
			FSpatialLargeProviderRequest Work;
			if (DecodeSpatialLargeProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Scratch, Work) != ERuntimeStatus::Ready) { return false; }
			++Dispatched; ++Kinds[static_cast<std::size_t>(Work.Kind)]; LastWire = Work.Key; LastRevision = Work.Revision;
			FSpatialQueryCommandView Command; Command.Kind = bAckOnly ? ESpatialQueryCommand::ProviderAck : ESpatialQueryCommand::ProviderResult;
			Command.ProviderKey = Work.Key; Command.Capability = Work.Capability; Command.ProviderSchema = ResultSchema; Command.Revision = Work.Revision;
			std::array<std::byte, 8192> Body; std::size_t Written = 0;
			if (!bAckOnly)
			{
				if (Work.Kind == ESpatialProviderWork::QueryNavigation)
				{
					for (std::size_t Goal = 0; Goal < Work.Destinations.size(); ++Goal)
					{
						const auto& Point = Work.Destinations[Goal].Position;
						const double X = Point.X - Work.Origin.Position.X, Y = Point.Y - Work.Origin.Position.Y, Z = Point.Z - Work.Origin.Position.Z;
						const auto Distance = std::sqrt(X * X + Y * Y + Z * Z);
						Paths[Goal] = {Distance, true, Distance, 0, ESpatialExposureCoverage::StaticFallback};
					}
					if (EncodeSpatialNavigationResults(std::span{Paths}.first(Work.Destinations.size()), Body, Written) != ERuntimeStatus::Ready) { return false; }
				}
				else if (!Work.Rays.empty())
				{
					for (std::size_t Ray = 0; Ray < Work.Rays.size(); ++Ray) { Hits[Ray] = {}; Hits[Ray].Position = Work.Rays[Ray].End; }
					if (Physics)
					{
						FSpatialTicket Ticket;
						if (Physics->SubmitRays({Work.Revision, Work.Rays}, Ticket) != ESpatialStatus::Pending) { return false; }
						Physics->Finish();
						const auto Polled = Physics->PollRays(Ticket, std::span{Hits}.first(Work.Rays.size()));
						if (Polled.Status != ESpatialStatus::Ready || Polled.Count != Work.Rays.size()) { return false; }
					}
					if (EncodeSpatialQueryRayResults(std::span{Hits}.first(Work.Rays.size()), Body, Written) != ERuntimeStatus::Ready) { return false; }
				}
				else
				{
					FSpatialNavLocation Location{Work.Origin.Position, 1};
					if (Navigation && Navigation->Project(Work.Revision, {Work.Origin.Position, Work.ProjectionDistance}, Location) != ESpatialStatus::Ready) { return false; }
					if (EncodeSpatialProjectionResult(Location, Body, Written) != ERuntimeStatus::Ready) { return false; }
				}
				Command.Result = std::span{Body}.first(Written);
			}
			std::array<std::byte, 4096> Payload; std::array<std::byte, 8192> Snapshot; FSpatialCommandSizes Sizes;
			if (EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready) { return false; }
			FSnapshotLease Lease;
			if (Sizes.SnapshotBytes != 0 && (Snapshots.TryPublish(ResultSchema, ++SnapshotRevision, std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
				|| Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success)) { return false; }
			FRequestTicket Ticket;
			if (Results.TryRequest({++Sequence, 0, SpatialStageId, CommandSchema, std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success) { return false; }
		}
		return true;
	}
};
struct FClient
{
	FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FSnapshotStore Snapshots;
	FRequestReply RetainedReply;
	std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.MaxSnapshotBytes = 8192; Limits.InputSnapshotClones = 0; Limits.TraceRecords = FRuntimeAgentTestAccess::TraceRecords(Runtime);
		FRequestReader Reader; FReplyWriter Writer;
		return Channel.Prepare(Limits, {77, 1, 0}, {77, 10, 1}, {77, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare({4, 8192, 16, 128 * 1024}) == ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FSpatialQueryCommandView& Command)
	{
		std::array<std::byte, 4096> Payload; std::array<std::byte, 8192> Snapshot; FSpatialCommandSizes Sizes;
		if (EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Lease;
		if (Sizes.SnapshotBytes != 0 && (Snapshots.TryPublish(static_cast<std::uint32_t>(ESpatialQueryWireSchema::Input), Sequence + 1, std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success)) { return false; }
		FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, 0, SpatialStageId, CommandSchema, std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Receive(FSpatialQueryCommandReply& Out)
	{
		return Replies.TryReceive(RetainedReply) == ETransportStatus::Success && RetainedReply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeSpatialQueryReply(RetainedReply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
};
bool Publish(FRuntimeInstance& Runtime, FRuntimeOwner Owner, FSpatialSourcePublisher& Publisher)
{
	FSpatialNavLease Nav; FSpatialSourceKey Key;
	return Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& FSpatialNavSnapshot::Create(Revision, {}, Nav) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready;
}
bool Budgets()
{
	auto Settings = Config(); FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(Settings, Capacity) == ERuntimeStatus::Ready);
	auto Exact = Settings; Exact.MaxReservedBytes = Capacity.ReservedBytes;
	REQUIRE(FRuntimeInstance::Measure(Exact, Capacity) == ERuntimeStatus::Ready);
	--Exact.MaxReservedBytes; const auto Saved = Capacity;
	REQUIRE(FRuntimeInstance::Measure(Exact, Capacity) == ERuntimeStatus::CapacityExceeded && Capacity == Saved);
	FRuntimeConfig Defaults; Defaults.Spatial.bEnabled = true; Defaults.Spatial.Queries.bEnabled = true; Defaults.Admission.MaxSnapshotBytes = 8192;
	REQUIRE(FRuntimeInstance::Measure(Defaults, Capacity) == ERuntimeStatus::Ready);
	auto Disabled = Settings; Disabled.Spatial.Queries.bEnabled = false;
	auto Zero = Settings; Zero.Spatial.Queries.MaxQueries = 0;
	FRuntimeCapacity DisabledSize, ZeroSize;
	REQUIRE(FRuntimeInstance::Measure(Disabled, DisabledSize) == ERuntimeStatus::Ready && FRuntimeInstance::Measure(Zero, ZeroSize) == ERuntimeStatus::Ready && DisabledSize == ZeroSize);
	auto Invalid = Settings; Invalid.Admission.MaxSnapshotBytes = 8191;
	REQUIRE(FRuntimeInstance::Measure(Invalid, Capacity) == ERuntimeStatus::InvalidConfiguration);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	auto Explicit = Settings; Explicit.Spatial.Providers.MaxResultBytes = 8192;
	FRuntimeCapacity Derived, Authored, Larger;
	REQUIRE(FRuntimeInstance::Measure(Settings, Derived) == ERuntimeStatus::Ready && FRuntimeInstance::Measure(Explicit, Authored) == ERuntimeStatus::Ready && Derived == Authored);
	Explicit.Spatial.Providers.MaxResultBytes = 16384;
	REQUIRE(FRuntimeInstance::Measure(Explicit, Larger) == ERuntimeStatus::Ready && Larger.ReservedBytes > Derived.ReservedBytes);
	auto Small = Settings;
	Small.Spatial.Queries.MaxQueries = 1; Small.Spatial.Queries.MaxQueriesPerSource = 1;
	Small.Spatial.Queries.AdmissionsPerStep = 1; Small.Spatial.Queries.NavigationSearchesPerStep = 1;
	Small.Spatial.Queries.ProjectionsPerStep = Spatial::FSpatialQueryLimits::MaxCandidates;
	FRuntimeInstance Prepared;
	REQUIRE(Prepared.Prepare(Small) == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After;
	REQUIRE(Prepared.TryObserve(Before) == ERuntimeStatus::Ready);
	for (unsigned Field = 0; Field < 4; ++Field)
	{
		auto Bad = Small;
		if (Field == 0) { ++Bad.Spatial.Queries.AdmissionsPerStep; }
		if (Field == 1) { ++Bad.Spatial.Queries.NavigationSearchesPerStep; }
		if (Field == 2) { ++Bad.Spatial.Queries.ProjectionsPerStep; }
		if (Field == 3) { Bad.Spatial.Queries.RaysPerStep = SpatialQueryMaxDispatchRays + 1; }
		const auto Preserved = Capacity;
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(FRuntimeInstance::Measure(Bad, Capacity) == ERuntimeStatus::InvalidConfiguration && Capacity == Preserved
			&& Prepared.Prepare(Bad) == ERuntimeStatus::InvalidConfiguration
			&& Prepared.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	}
	FRuntimeOwner SmallOwner;
	REQUIRE(Prepared.Start(SmallOwner) == ERuntimeStatus::Ready && Step(Prepared, SmallOwner));
	return true;
}
bool Faults()
{
	const auto Settings = Config();
	std::size_t Allocations = 0;
	{
		FRuntimeInstance Runtime;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready);
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(Allocations > 20);
	std::printf("query preparation allocation sites=%zu\n", Allocations);
	for (std::size_t Index = 0; Index < Allocations; ++Index)
	{
		FRuntimeInstance Runtime; auto Prior = Settings; Prior.Spatial.Queries.bEnabled = false;
		REQUIRE(Runtime.Prepare(Prior) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Result;
		{ RuntimeSupport::FAllocationFailureScope Failure(Index); Result = Runtime.Prepare(Settings); }
		REQUIRE(Result == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	return true;
}
bool Lifetime()
{
	auto Settings = Config(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
	auto Request = Query(1); Request.bCollectDiagnostics = true;
	FSpatialQueryHandle Handle;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Handle).Status == ERuntimeStatus::Ready);
	FSpatialRuntimeQueryResult Result;
	for (unsigned Tick = 0; Tick < 256; ++Tick)
	{
		REQUIRE(Step(Runtime, Owner) && Backend.Pump());
		if (Runtime.PollSpatialQuery(Owner, Handle, Result).Status == ERuntimeStatus::Ready) { break; }
	}
	REQUIRE(Result.Value.Diagnostics);
	FSpatialQueryObservation Observation;
	REQUIRE(Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready && Runtime.ReadSpatialQuery(Owner, Handle, Observation) == ERuntimeStatus::StaleSpatialQuery);
	Publisher = {};
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready && Runtime.Prepare(Settings) == ERuntimeStatus::Busy);
	std::thread Release([Lease = std::move(Result.Value.Diagnostics)]() mutable { Lease.reset(); }); Release.join();
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready);
	return true;
}
bool TileRevisionAdmission()
{
	FRuntimeInstance Runtime;
	FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Config()) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FClient Client;
	FBackend Backend;
	FSpatialSourcePublisher Publisher;
	REQUIRE(Client.Prepare(Runtime, Owner) && Backend.Prepare(Runtime, Owner)
		&& Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready);
	auto Current = Revision; Current.Tile = 2; Current.Navigation = 2; Current.Collision = 2;
	FSpatialNavLease Nav;
	FSpatialSourceKey Key;
	REQUIRE(FSpatialNavSnapshot::Create(Current, {}, Nav) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready);
	FSpatialTileHandle Tile;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Current, {}}, Tile).Status == ERuntimeStatus::Ready && Step(Runtime, Owner));
	FSpatialTileObservation Observation;
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready);
	auto Request = Query(1);
	Request.Source = ESpatialQueryInputSource::Tile;
	Request.Tile = Current.Key; Request.TileIncarnation = Observation.Incarnation;
	FSpatialQueryHandle Out, Sentinel;
	auto& State = FRuntimeAgentTestAccess::SpatialState(Runtime);
	const auto Next = State.Queries->NextIncarnation;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Out).Spatial == ESpatialStatus::StaleRevision && Out == Sentinel
		&& State.Queries->NextIncarnation == Next);
	Request.Revision = Current;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Out).Spatial == ESpatialStatus::Unavailable && Out == Sentinel
		&& State.Queries->NextIncarnation == Next);
	FSpatialQueryCommandView Command;
	Command.Kind = ESpatialQueryCommand::Submit; Command.Query = Request; Command.Query.Revision = Revision;
	REQUIRE(Client.Send(Command));
	Command.Query = Request; Command.Query.Sequence = 2;
	REQUIRE(Client.Send(Command) && Step(Runtime, Owner));
	FSpatialQueryCommandReply Reply;
	REQUIRE(Client.Receive(Reply) && Reply.Result.Spatial == ESpatialStatus::StaleRevision);
	REQUIRE(Client.Receive(Reply) && Reply.Result.Spatial == ESpatialStatus::Unavailable
		&& State.Queries->NextIncarnation == Next && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	return true;
}
bool Acceptance()
{
	REQUIRE(TileRevisionAdmission());
	auto Settings = Config(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready);
	FSpatialQueryHandle First, Second, Sentinel;
	const auto Next = FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->NextIncarnation;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(1), First).Spatial == ESpatialStatus::Unavailable && First == Sentinel
		&& FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->NextIncarnation == Next);
	REQUIRE(Step(Runtime, Owner));
	auto Missing = Query(1); Missing.Exposure = {999, Revision};
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Missing, First).Spatial == ESpatialStatus::Unavailable && First == Sentinel);
	auto Request = Query(1);
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, First).Status == ERuntimeStatus::Ready
		&& Runtime.SubmitSpatialQuery(Owner, Query(2), Second).Status == ERuntimeStatus::Ready);
	FSpatialQueryHandle Unchanged = First;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(3), Unchanged).Status == ERuntimeStatus::CapacityExceeded && Unchanged == First);
	Request.Definition.Id = 99; Request.Target = {1, 0, 0}; Request.Providers = {};
	auto Later = Revision; Later.Navigation = 2; FSpatialNavLease Nav; FSpatialSourceKey Key;
	REQUIRE(FSpatialNavSnapshot::Create(Later, {}, Nav) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready && Step(Runtime, Owner) && Backend.Pump());
	REQUIRE(Backend.LastRevision == Revision);
	FSpatialQueryObservation Before, After;
	REQUIRE(Runtime.ReadSpatialQuery(Owner, First, Before) == ERuntimeStatus::Ready && Before.DefinitionId == 7 && Before.Revision == Revision);
	REQUIRE(Runtime.ActivateSpatialProvider(Owner, Backend.Handle, true, true).Status == ERuntimeStatus::Ready);
	REQUIRE(Runtime.ReadSpatialQuery(Owner, First, After) == ERuntimeStatus::Ready && After.Status == ESpatialStatus::StaleRevision
		&& Runtime.ReleaseSpatialQuery(Owner, First).Status == ERuntimeStatus::Ready
		&& Runtime.ReleaseSpatialQuery(Owner, Second).Status == ERuntimeStatus::Ready);
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(4), Unchanged).Status == ERuntimeStatus::Ready && !(Unchanged == First));
	REQUIRE(Step(Runtime, Owner) && Backend.Pump() && Step(Runtime, Owner) && Backend.Pump());
	REQUIRE(Runtime.ReadSpatialQuery(Owner, Unchanged, After) == ERuntimeStatus::Ready && After.Incarnation != Before.Incarnation);
	REQUIRE(Runtime.ReleaseSpatialQuery(Owner, Unchanged).Status == ERuntimeStatus::Ready);
	auto Expiring = Query(5); Expiring.LifetimeTicks = 1;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Expiring, First).Status == ERuntimeStatus::Ready && Step(Runtime, Owner) && Step(Runtime, Owner));
	REQUIRE(Runtime.ReadSpatialQuery(Owner, First, After) == ERuntimeStatus::Ready && After.Status == ESpatialStatus::Expired);
	REQUIRE(Backend.Pump(true) && Step(Runtime, Owner) && Runtime.ReleaseSpatialQuery(Owner, First).Status == ERuntimeStatus::Ready);
	FSpatialTileHandle Tile;
	REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready && Step(Runtime, Owner) && Step(Runtime, Owner));
	FSpatialTileObservation TileObservation;
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, TileObservation) == ERuntimeStatus::Ready);
	auto TileQuery = Query(6); TileQuery.Source = ESpatialQueryInputSource::Tile; TileQuery.Tile = Revision.Key; TileQuery.TileIncarnation = TileObservation.Incarnation;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, TileQuery, First).Status == ERuntimeStatus::Ready && Step(Runtime, Owner)
		&& Runtime.RequestSpatialCoverRevision(Owner, Tile, Later, {}).Status == ERuntimeStatus::Ready && Step(Runtime, Owner));
	REQUIRE(Runtime.ReadSpatialQuery(Owner, First, After) == ERuntimeStatus::Ready && After.Status == ESpatialStatus::StaleRevision
		&& Runtime.ReleaseSpatialQuery(Owner, First).Status == ERuntimeStatus::Ready);
	auto Current = Query(7); Current.Revision = Later;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Current, Second).Status == ERuntimeStatus::Ready && Backend.Pump() && Step(Runtime, Owner) && Backend.Pump());
	REQUIRE(Runtime.ReadSpatialQuery(Owner, Second, After) == ERuntimeStatus::Ready && After.Revision == Later);
	return true;
}
bool Modes()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 8;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready);
	FSpatialQueryHandle Handle, Sentinel; FSpatialRuntimeQueryResult Result;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(1), Handle).Status == ERuntimeStatus::InvalidTransition && Handle == Sentinel
		&& Runtime.CancelSpatialQuery(Owner, Handle).Status == ERuntimeStatus::InvalidTransition
		&& Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::InvalidTransition
		&& Runtime.PollSpatialQuery(Owner, Handle, Result).Status == ERuntimeStatus::InvalidTransition);
	FSpatialExposurePublisher Publisher;
	REQUIRE(Runtime.AcquireSpatialExposurePublisher(Owner, Publisher) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Busy);
	Publisher = {}; REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready);
	return true;
}
bool Replay()
{
	std::array<FSpatialExposureCell, 4096> Cells; for (auto& Cell : Cells) { Cell = {0.5F, true}; }
	FSpatialExposureLease Raster;
	REQUIRE(FSpatialExposureRaster::Build(Revision, {0, 0, 1, 64, 64}, Cells, Raster) == ESpatialStatus::Ready);
	std::array<std::byte, 20558> Bytes; std::size_t Written = 0;
	REQUIRE(FSpatialExposureCodec::Write(*Raster, Bytes, Written) == ESpatialStatus::Ready);
	auto Settings = Config(); Settings.Spatial.Queries.Exposures.MaxRetainedBytes = Raster->GetRetainedStorageBytes();
	FSpatialReplaySetup Setup; Setup.Config = Settings; Setup.ExposureManifestCount = 2;
	std::array<FSpatialReplayExposure, 2> Manifest{{{{11, Revision}, std::span{Bytes}.first(Written)}, {{12, Revision}, std::span{Bytes}.first(Written), 0}}};
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	std::size_t Allocations = 0;
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.PrepareSpatialReplay(Owner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}, Manifest) == ERuntimeStatus::Ready);
		Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		const auto& Catalog = FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->Exposures;
		REQUIRE(Catalog->PublishedCount() == 2 && Catalog->RetainedBytes() == Raster->GetRetainedStorageBytes());
	}
	REQUIRE(Allocations > 20);
	std::printf("query replay allocation sites=%zu\n", Allocations);
	for (std::size_t Fault = 0; Fault < Allocations; ++Fault)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Result;
		{ RuntimeSupport::FAllocationFailureScope Failure(Fault); Result = Runtime.PrepareSpatialReplay(Owner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}, Manifest); }
		REQUIRE(Result == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
	}
	for (const auto Alias : {1u, UINT32_MAX})
	{
		auto Invalid = Manifest; Invalid[1].StorageOrdinal = Alias;
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		REQUIRE(Runtime.PrepareSpatialReplay(Owner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}, Invalid) == ERuntimeStatus::InvalidReplay
			&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
	}
	return true;
}
bool Fairness()
{
	auto Settings = Config(); Settings.Spatial.LogicalCreditsPerLink = 1;
	Settings.Spatial.ProjectionDispatchesPerStep = 1; Settings.Spatial.RaySegmentsPerStep = 1;
	Settings.Spatial.Queries.ProjectionsPerStep = 1; Settings.Spatial.Queries.NavigationSearchesPerStep = 1; Settings.Spatial.Queries.RaysPerStep = 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner, 1) && Publish(Runtime, Owner, Publisher));
	FSpatialTileHandle Flood, Passive;
	for (std::uint64_t Tile = 2; Tile <= 3; ++Tile)
	{
		auto Source = Revision; Source.Key.Tile = Tile;
		const FSpatialBoundary Boundary{7, 1, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown};
		FSpatialNavLease Nav; FSpatialSourceKey Key;
		REQUIRE(FSpatialNavSnapshot::Create(Source, std::span{&Boundary, 1}, Nav) == ESpatialStatus::Ready
			&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready);
		REQUIRE(Runtime.RegisterSpatialTile(Owner, {Source, {100, 100}}, Tile == 2 ? Flood : Passive).Status == ERuntimeStatus::Ready);
	}
	REQUIRE(Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner) && Backend.Pump());
	auto Request = Query(1); Request.LifetimeTicks = 7000;
	FSpatialQueryHandle QueryHandle;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, QueryHandle).Status == ERuntimeStatus::Ready);
	auto FloodRevision = Revision; FloodRevision.Key.Tile = 2;
	auto PassiveRevision = Revision; PassiveRevision.Key.Tile = 3;
	bool Complete = false;
	for (unsigned Tick = 0; Tick < 4096; ++Tick)
	{
		REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Flood, FloodRevision, {100, 100}).Status == ERuntimeStatus::Ready
			&& Step(Runtime, Owner) && Backend.Pump());
		const auto& State = FRuntimeAgentTestAccess::SpatialState(Runtime);
		const auto Stats = State.Queries->Work.GetTickStats();
		FSpatialServiceDiagnostics Diagnostics;
		REQUIRE(Runtime.ReadSpatialServiceDiagnostics(Owner, Diagnostics) == ERuntimeStatus::Ready
			&& Diagnostics.Tick == State.Frame.Tick && Diagnostics.Frame == State.Frame
			&& Diagnostics.Queries.Admissions == Stats.Admissions && Diagnostics.Queries.NavigationSearches == Stats.NavigationSearches
			&& Diagnostics.Queries.NavigationDestinations == Stats.NavigationDestinations && Diagnostics.Queries.NavigationMembers == Stats.NavigationMembers
			&& Diagnostics.Queries.NavigationDeferred == Stats.NavigationDeferred && Diagnostics.Queries.RaysDispatched == Stats.RaysDispatched
			&& Diagnostics.Queries.PhysicsBatches == Stats.PhysicsBatches && Diagnostics.Queries.PhysicsMembers == Stats.PhysicsMembers
			&& Diagnostics.Queries.PhysicsDrained == Stats.PhysicsDrained);
		REQUIRE(State.Frame.Projections <= 1 && State.Frame.Rays <= 1 && Stats.NavigationSearches <= 1 && Stats.RaysDispatched <= 1);
		FSpatialRuntimeQueryResult Result; FSpatialCoverLease Cover;
		Complete = Runtime.PollSpatialQuery(Owner, QueryHandle, Result).Status == ERuntimeStatus::Ready
			&& Runtime.AcquireSpatialCover(Owner, Passive, PassiveRevision, Cover).Status == ERuntimeStatus::Ready;
		if (Complete) { break; }
	}
	REQUIRE(Complete);
	for (const auto Count : Backend.Kinds) { REQUIRE(Count != 0); }
	return true;
}
bool Visibility()
{
	for (const bool After : {false, true})
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner; const auto Settings = Config();
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FBackend Backend; FClient Client;
		REQUIRE(Backend.Prepare(Runtime, Owner) && Client.Prepare(Runtime, Owner) && Runtime.Resume(Owner) == ERuntimeStatus::Ready);
		FSpatialSourcePublisher SourcePublisher; FSpatialExposurePublisher ExposurePublisher;
		REQUIRE(Runtime.AcquireSpatialSourcePublisher(Owner, SourcePublisher) == ERuntimeStatus::Ready
			&& Runtime.AcquireSpatialExposurePublisher(Owner, ExposurePublisher) == ERuntimeStatus::Ready);
		FSpatialNavLease Nav; FSpatialExposureLease Exposure;
		const std::array<FSpatialExposureCell, 1> Cells{{{0.5F, true}}};
		REQUIRE(FSpatialNavSnapshot::Create(Revision, {}, Nav) == ESpatialStatus::Ready
			&& FSpatialExposureRaster::Build(Revision, {0, 0, 1, 1, 1}, Cells, Exposure) == ESpatialStatus::Ready);
		FRuntimeAgentTestAccess::Arm(Runtime, After);
		bool Advanced = false;
		std::thread OwnerThread([&] { Advanced = Step(Runtime, Owner); });
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (!FRuntimeAgentTestAccess::Reached(Runtime, After) && std::chrono::steady_clock::now() < Deadline) { std::this_thread::yield(); }
		const bool Reached = FRuntimeAgentTestAccess::Reached(Runtime, After);
		FSpatialSourceKey SourceKey; FSpatialExposureKey ExposureKey;
		bool Published = false, Sent = false;
		if (Reached)
		{
			Published = SourcePublisher.TryPublish(Nav, SourceKey) == ESpatialSourcePublicationStatus::Ready
				&& ExposurePublisher.TryPublish(11, Exposure, ExposureKey) == ESpatialExposurePublicationStatus::Ready;
			FSpatialQueryCommandView Command; Command.Kind = ESpatialQueryCommand::Submit; Command.Query = Query(1); Command.Query.Exposure = {11, Revision};
			Sent = Published && Client.Send(Command);
		}
		FRuntimeAgentTestAccess::Release(Runtime, After); OwnerThread.join();
		REQUIRE(Reached && Published && Sent && Advanced);
		const auto& State = FRuntimeAgentTestAccess::SpatialState(Runtime);
		REQUIRE(State.VisiblePrefix == 1 && State.Queries->VisibleExposurePrefix == 1);
		unsigned Used = 0; for (const auto& Slot : State.Queries->Slots) { Used += Slot.bUsed ? 1 : 0; }
		REQUIRE(Used == (After ? 0u : 1u));
		if (After) { REQUIRE(Step(Runtime, Owner)); }
		FSpatialQueryCommandReply Reply;
		REQUIRE(Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready && Reply.Query.Incarnation != 0 && Reply.Query.Exposure == ExposureKey);
	}
	return true;
}
class FProgressStage final : public IRuntimeStage
{
public:
	std::uint64_t Calls = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Calls = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override { ++Calls; return ERuntimeStatus::Ready; }
};
bool ClosedLane()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 8;
	auto Progress = RuntimeSupport::TryMakeShared<FProgressStage>();
	const FStageRegistration Registration{{100, 1, 1, 1}, Progress};
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings, std::span{&Registration, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FClient Client; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Client.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher)
		&& Runtime.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
	FSpatialQueryCommandView Command; Command.Kind = ESpatialQueryCommand::Submit; Command.Query = Query(1);
	REQUIRE(Client.Send(Command));
	Backend.Lane.Close();
	FRuntimeAdvanceResult Advance;
	REQUIRE(Runtime.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::SpatialFailure && Progress->Calls == 2);
	const auto& State = FRuntimeAgentTestAccess::SpatialState(Runtime);
	REQUIRE(State.DispatchCount == 0 && State.Queries->Work.HasReadyWork(100, ESpatialQueryWorkKind::OriginProjection));
	const auto& Slot = State.Queries->Slots[0]; FSpatialQueryWorkObservation Observation;
	REQUIRE(State.Queries->Work.Observe(Slot.Ticket, Observation) == ESpatialStatus::Ready && Observation.Stats.Projections == 0);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::StageShutdownFailure);
	FSpatialReplaySetup Setup; Setup.ManifestCount = 99;
	REQUIRE(Runtime.ReadSpatialReplaySetup(Owner, Setup) == ERuntimeStatus::InvalidReplay && Setup.ManifestCount == 99);
	FRuntimeObservation Stopped;
	REQUIRE(Runtime.TryObserve(Stopped) == ERuntimeStatus::Ready && Stopped.Stop.FirstStageId == SpatialStageId && Stopped.Stop.FirstFailure == ERuntimeStatus::InvalidReplay);
	return true;
}
bool Overwatch()
{
	for (const auto Selection : {ESpatialQueryInputSource::Tile, ESpatialQueryInputSource::NavigationFallback})
	{
		auto Settings = Config(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FBackend Backend; FSpatialSourcePublisher Publisher;
		REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher));
		FSpatialTileHandle Tile;
		const FSpatialTerrainGrid Grid{-3.5, 1, 1, 2, 3, 1};
		const std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {4, true}, {0, true}}};
		REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready
			&& Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, Heights).Status == ERuntimeStatus::Ready
			&& Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
		FSpatialTileObservation TileObservation;
		REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, TileObservation) == ERuntimeStatus::Ready);
		auto Request = Query(1); Request.Source = Selection; Request.Tile = Revision.Key; Request.TileIncarnation = TileObservation.Incarnation;
		Request.Definition = {}; Request.Definition.Weights.Coverage = std::numeric_limits<double>::quiet_NaN();
		Request.Target.X = std::numeric_limits<double>::quiet_NaN(); Request.TargetObstacle = 99;
		Request.Origin = {{-1, 1.5, 0}, 1}; Request.bProjectOrigin = false; Request.bCollectDiagnostics = true;
		FSpatialOverwatchDefinition Typed; Typed.Id = 0; Typed.RayLimit = 0; Typed.EyeHeight = 1; Typed.Radius = 3; Typed.MaxPathCost = 0; Typed.MinVisibleFraction = 1; Typed.ResultLimit = 1;
		const std::array<FSpatialObservationSample, 2> Samples{{{{-1, 1.5, 1}, 1}, {{-1, 1.5, 1}, 2}}};
		Request.Overwatch = FSpatialRuntimeOverwatch{Typed, Samples};
		FSpatialQueryHandle Handle;
		REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Handle).Status == ERuntimeStatus::Ready);
		FSpatialRuntimeQueryResult Result;
		for (unsigned Tick = 0; Tick < 128; ++Tick)
		{
			REQUIRE(Step(Runtime, Owner) && Backend.Pump());
			if (Runtime.PollSpatialQuery(Owner, Handle, Result).Status == ERuntimeStatus::Ready) { break; }
		}
		FSpatialOverwatchDefinitionValue Definition;
		REQUIRE(FSpatialOverwatchDefinitionCodec::Cook(Typed, Definition) == ESpatialStatus::Ready);
		REQUIRE(Result.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch && Result.Value.DefinitionId == 0
			&& Result.DefinitionRevision == Definition.Revision && Result.Value.Count == 1 && Result.Value.Rows[0].VisibleFraction == 1
			&& Result.Value.Stats.RaysSubmitted == 0 && Result.Value.Diagnostics && Backend.Kinds[5] == 0);
		std::array<std::byte, SpatialQueryMaxArtifactBytes> Bytes; std::size_t Written = 0;
		FSpatialQueryArtifactScratch Scratch; FSpatialQueryArtifactView Artifact;
		REQUIRE(EncodeSpatialQueryArtifact(Result, Bytes, Written) == ERuntimeStatus::Ready
			&& DecodeSpatialQueryArtifact(std::span{Bytes}.first(Written), Scratch, Artifact) == ERuntimeStatus::Ready
			&& Artifact.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch && Artifact.DefinitionId == 0 && !Artifact.Candidates.empty()
			&& std::any_of(Artifact.Candidates.begin(), Artifact.Candidates.end(), [](const auto& Candidate) { return Candidate.CoincidentSampleMask == 3 && Candidate.Disposition == ESpatialQueryDisposition::Selected; }) && Artifact.Rows.size() == 1);
		REQUIRE(Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready);
	}
	return true;
}
bool OverwatchCoverCase(bool bStaleTerrain)
{
	auto Settings = Config(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Runtime.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	FSpatialRevision Current = Revision;
	if (bStaleTerrain) { ++Current.Navigation; ++Current.Collision; ++Current.Tile; }
	const FSpatialBoundary Boundary{7, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle};
	FSpatialNavLease Navigation; FSpatialSourceKey Key;
	REQUIRE(FSpatialNavSnapshot::Create(Current, std::span{&Boundary, 1}, Navigation) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Navigation, Key) == ESpatialSourcePublicationStatus::Ready);
	Spatial::Tests::FSpatialFakeNav Nav; Spatial::Tests::FSpatialFakePhysics Physics;
	REQUIRE(Nav.Publish(Current, std::span{&Boundary, 1}) == ESpatialStatus::Ready);
	Physics.Publish(Current); Physics.EnableCoverScene(); Backend.Physics = &Physics; Backend.Navigation = &Nav;
	FSpatialTileHandle Tile;
	FSpatialTerrainLease OldTerrain;
	if (bStaleTerrain)
	{
		FSpatialNavLease OldNavigation;
		REQUIRE(FSpatialNavSnapshot::Create(Revision, {}, OldNavigation) == ESpatialStatus::Ready
			&& Publisher.TryPublish(OldNavigation, Key) == ESpatialSourcePublicationStatus::Ready);
		const FSpatialTerrainGrid Grid{-3.5, 1, 1, 2, 3, 1};
		const std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {4, true}, {0, true}}};
		REQUIRE(Runtime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready
			&& Runtime.QueueSpatialTerrain(Owner, Tile, Revision, Grid, Heights).Status == ERuntimeStatus::Ready
			&& Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner)
			&& Runtime.AcquireSpatialTerrain(Owner, Tile, Revision, OldTerrain).Status == ERuntimeStatus::Ready
			&& Runtime.RequestSpatialCoverRevision(Owner, Tile, Current, {100, 100}).Status == ERuntimeStatus::Ready);
	}
	else
	{
		REQUIRE(Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner)
			&& Runtime.RegisterSpatialTile(Owner, {Current, {}}, Tile).Status == ERuntimeStatus::Ready);
	}
	FSpatialTileObservation TileObservation;
	REQUIRE(Runtime.ReadSpatialTile(Owner, Tile, TileObservation) == ERuntimeStatus::Ready);
	FSpatialOverwatchDefinition Typed; Typed.Id = 0; Typed.RayLimit = 0; Typed.EyeHeight = 1;
	Typed.Radius = 3; Typed.MaxPathCost = 0; Typed.MinVisibleFraction = 1; Typed.ResultLimit = 1;
	std::array<FSpatialObservationSample, 2> Samples{{{{0, 0, 1}, 1}, {{0, 0, 1}, 2}}};
	auto Request = Query(1); Request.Source = ESpatialQueryInputSource::Tile; Request.Revision = Current;
	Request.Tile = Current.Key; Request.TileIncarnation = TileObservation.Incarnation;
	Request.Overwatch = FSpatialRuntimeOverwatch{Typed, Samples}; Request.bProjectOrigin = false; Request.bCollectDiagnostics = true;
	FSpatialQueryHandle Handle, Sentinel;
	const auto Next = FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->NextIncarnation;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Handle).Spatial == ESpatialStatus::Unavailable && Handle == Sentinel
		&& FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->NextIncarnation == Next);
	REQUIRE(Runtime.RequestSpatialCoverRevision(Owner, Tile, Current, {100, 100}).Status == ERuntimeStatus::Ready);
	FSpatialCoverLease Cover;
	for (unsigned Tick = 0; Tick < 256 && !Cover; ++Tick)
	{
		REQUIRE(Step(Runtime, Owner) && Backend.Pump());
		static_cast<void>(Runtime.AcquireSpatialCover(Owner, Tile, Current, Cover));
	}
	REQUIRE(Cover && Cover->GetPoints().size() == 1 && Runtime.ReadSpatialTile(Owner, Tile, TileObservation) == ERuntimeStatus::Ready
		&& TileObservation.CoverRevision == Current && (!bStaleTerrain || TileObservation.TerrainRevision == Revision));
	Request.Source = ESpatialQueryInputSource::NavigationFallback;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Handle).Spatial == ESpatialStatus::Unavailable && Handle == Sentinel
		&& FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->NextIncarnation == Next);
	Request.Source = ESpatialQueryInputSource::Tile;
	Request.Origin = Cover->GetPoints().front().Location;
	auto Eye = Request.Origin.Position; Eye.Z += Typed.EyeHeight;
	Samples = {{{Eye, 1}, {Eye, 2}}};
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Request, Handle).Status == ERuntimeStatus::Ready);
	FSpatialQueryObservation Observation;
	REQUIRE(Runtime.ReadSpatialQuery(Owner, Handle, Observation) == ERuntimeStatus::Ready && !Observation.TerrainRevision.IsValid());
	FSpatialRuntimeQueryResult Result;
	bool bReady = false;
	for (unsigned Tick = 0; Tick < 128 && !bReady; ++Tick)
	{
		REQUIRE(Step(Runtime, Owner) && Backend.Pump());
		bReady = Runtime.PollSpatialQuery(Owner, Handle, Result).Status == ERuntimeStatus::Ready;
	}
	REQUIRE(bReady && Result.Value.Count == 1 && !Result.Value.TerrainRevision.IsValid()
		&& Result.Value.Rows[0].VisibleFraction == 1 && Result.Value.Stats.RaysSubmitted == 0);
	FSpatialQueryRequest LegacyRequest;
	LegacyRequest.Revision = Current; LegacyRequest.Cover = Cover; LegacyRequest.Navigation = Navigation;
	LegacyRequest.Origin = Request.Origin; LegacyRequest.bCollectDiagnostics = true;
	LegacyRequest.Overwatch = FSpatialOverwatchRequest{Typed, Samples, {}};
	FSpatialQueryJob Legacy;
	REQUIRE(Legacy.Prepare() == ESpatialStatus::Ready && Legacy.Begin(Nav, Physics, LegacyRequest) == ESpatialStatus::Pending);
	FSpatialRuntimeQueryResult Expected; Expected.DefinitionKind = ESpatialQueryDefinitionKind::Overwatch;
	Expected.DefinitionRevision = Result.DefinitionRevision;
	ESpatialStatus LegacyStatus = ESpatialStatus::Pending;
	for (unsigned Tick = 0; Tick < 128 && LegacyStatus == ESpatialStatus::Pending; ++Tick)
	{
		LegacyStatus = Legacy.Advance(Current, 64, Expected.Value); Physics.Finish();
	}
	REQUIRE(LegacyStatus == ESpatialStatus::Ready);
	std::array<std::byte, SpatialQueryMaxArtifactBytes> Bytes, ExpectedBytes;
	std::size_t Written = 0, ExpectedWritten = 0;
	REQUIRE(EncodeSpatialQueryArtifact(Result, Bytes, Written) == ERuntimeStatus::Ready
		&& EncodeSpatialQueryArtifact(Expected, ExpectedBytes, ExpectedWritten) == ERuntimeStatus::Ready
		&& Written == ExpectedWritten);
	REQUIRE(std::equal(Bytes.begin(), Bytes.begin() + Written, ExpectedBytes.begin()));
	FSpatialQueryArtifactScratch Scratch; FSpatialQueryArtifactView Artifact;
	REQUIRE(DecodeSpatialQueryArtifact(std::span{Bytes}.first(Written), Scratch, Artifact) == ERuntimeStatus::Ready
		&& Artifact.Rows.size() == 1 && !Artifact.TerrainRevision.IsValid());
	REQUIRE(Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready);
	Result = {}; Expected = {};
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	bool Good = true; std::size_t Heap = 1;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		for (std::uint64_t Sequence = 2; Sequence <= 33 && Good; ++Sequence)
		{
			Request.Sequence = Sequence;
			Good = Runtime.SubmitSpatialQuery(Owner, Request, Handle).Status == ERuntimeStatus::Ready;
			bool Ready = false;
			for (unsigned Tick = 0; Tick < 128 && Good && !Ready; ++Tick)
			{
				Good = Step(Runtime, Owner) && Backend.Pump();
				Ready = Runtime.PollSpatialQuery(Owner, Handle, Result).Status == ERuntimeStatus::Ready;
			}
			Good = Good && Ready && !Result.Value.TerrainRevision.IsValid()
				&& EncodeSpatialQueryArtifact(Result, Bytes, Written) == ERuntimeStatus::Ready
				&& Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready;
			Result = {};
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Runtime.RetireSpatialTile(Owner, Tile).Status == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	REQUIRE(Cover->GetRevision() == Current && Cover->GetPoints().size() == 1
		&& (!bStaleTerrain || (OldTerrain && OldTerrain->GetSource() == Revision)));
	return true;
}
struct FOverwatchReplayTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request{}, Reply{};
	std::array<std::byte, 8192> Input{}, Snapshot{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};
bool OverwatchCoverReplay()
{
	auto Settings = Config(); Settings.Admission.TraceRecordsPerStream = 64; Settings.Admission.MaxReplayRecords = 128;
	FRuntimeInstance Live; FRuntimeOwner Owner;
	REQUIRE(Live.Prepare(Settings) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FClient Client; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Live, Owner) && Client.Prepare(Live, Owner)
		&& Live.AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	const FSpatialBoundary Boundary{7, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle};
	FSpatialNavLease Navigation; FSpatialSourceKey Key;
	REQUIRE(FSpatialNavSnapshot::Create(Revision, std::span{&Boundary, 1}, Navigation) == ESpatialStatus::Ready
		&& Publisher.TryPublish(Navigation, Key) == ESpatialSourcePublicationStatus::Ready);
	Spatial::Tests::FSpatialFakeNav Nav; Spatial::Tests::FSpatialFakePhysics Physics;
	REQUIRE(Nav.Publish(Revision, std::span{&Boundary, 1}) == ESpatialStatus::Ready);
	Physics.Publish(Revision); Physics.EnableCoverScene(); Backend.Physics = &Physics; Backend.Navigation = &Nav;
	REQUIRE(Live.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready && Live.Resume(Owner) == ERuntimeStatus::Ready);
	FSpatialCommandView Register; Register.Kind = ESpatialCommand::Register;
	Register.Tile = Revision.Key; Register.Revision = Revision; Register.Providers = {100, 100};
	std::array<std::byte, 4096> Payload; FSpatialCommandSizes Sizes;
	REQUIRE(EncodeSpatialCommand(Register, Payload, {}, Sizes) == ERuntimeStatus::Ready);
	FRequestTicket Ticket;
	REQUIRE(Client.Producer.TryRequest({++Client.Sequence, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialWireSchema::Command),
		std::span{Payload}.first(Sizes.PayloadBytes)}, nullptr, Ticket) == ETransportStatus::Success && Step(Live, Owner));
	FRequestReply RawReply; FSpatialCommandReply Registered;
	REQUIRE(Client.Replies.TryReceive(RawReply) == ETransportStatus::Success
		&& DecodeSpatialReply(RawReply.GetPayload(), Registered) == ERuntimeStatus::Ready && Registered.Result.Status == ERuntimeStatus::Ready);
	auto& State = FRuntimeAgentTestAccess::SpatialState(Live);
	for (unsigned Tick = 0; Tick < 256 && !State.Tiles[0].Cover; ++Tick) { REQUIRE(Step(Live, Owner) && Backend.Pump()); }
	REQUIRE(State.Tiles[0].Cover && State.Tiles[0].Cover->GetPoints().size() == 1 && !State.Tiles[0].Terrain);
	auto QueryRequest = Query(1); QueryRequest.Source = ESpatialQueryInputSource::Tile;
	QueryRequest.Tile = Revision.Key; QueryRequest.TileIncarnation = Registered.Tile.Incarnation;
	QueryRequest.Origin = State.Tiles[0].Cover->GetPoints().front().Location; QueryRequest.bProjectOrigin = false; QueryRequest.bCollectDiagnostics = true;
	FSpatialOverwatchDefinition Typed; Typed.Id = 0; Typed.RayLimit = 0; Typed.EyeHeight = 1;
	Typed.Radius = 3; Typed.MaxPathCost = 0; Typed.MinVisibleFraction = 1; Typed.ResultLimit = 1;
	auto Eye = QueryRequest.Origin.Position; Eye.Z += Typed.EyeHeight;
	const std::array<FSpatialObservationSample, 2> Samples{{{Eye, 1}, {Eye, 2}}};
	QueryRequest.Overwatch = FSpatialRuntimeOverwatch{Typed, Samples};
	FSpatialQueryCommandView Command; Command.Kind = ESpatialQueryCommand::Submit; Command.Query = QueryRequest;
	FSpatialQueryCommandReply Reply;
	REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	const auto Incarnation = Reply.Query.Incarnation;
	bool bReady = false;
	for (unsigned Tick = 0; Tick < 128 && !bReady; ++Tick)
	{
		REQUIRE(Backend.Pump() && Step(Live, Owner));
		Command = {}; Command.Kind = ESpatialQueryCommand::Read; Command.Incarnation = Incarnation;
		REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
		bReady = Reply.Query.Status == ESpatialStatus::Ready;
	}
	REQUIRE(bReady && !Reply.Query.TerrainRevision.IsValid());
	Command.Kind = ESpatialQueryCommand::PinResult;
	REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	Command.Pin = Reply.Pin.Generation; Command.Kind = ESpatialQueryCommand::Release;
	REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	Command.Kind = ESpatialQueryCommand::ReadChunk; Command.Length = SpatialQueryMaxChunkBytes;
	REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready
		&& Reply.TotalBytes == Reply.Chunk.size());
	FSpatialQueryArtifactScratch Scratch; FSpatialQueryArtifactView Artifact;
	REQUIRE(DecodeSpatialQueryArtifact(Reply.Chunk, Scratch, Artifact) == ERuntimeStatus::Ready
		&& !Artifact.TerrainRevision.IsValid() && Artifact.Rows.size() == 1 && Artifact.Rows[0].VisibleFraction == 1);
	Command.Kind = ESpatialQueryCommand::ReleasePin;
	REQUIRE(Client.Send(Command) && Step(Live, Owner) && Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	FRuntimeObservation Final;
	std::array<std::byte, SpatialFrameBytes> ExpectedFrame; FStagePublication ExpectedPublication;
	REQUIRE(Live.TryObserve(Final) == ERuntimeStatus::Ready
		&& Live.CopyStagePublication(Owner, SpatialStageId, ExpectedFrame, ExpectedPublication) == ERuntimeStatus::Ready
		&& Live.Stop() == ERuntimeStatus::Ready);
	FSpatialReplaySetup Setup;
	REQUIRE(Live.ReadSpatialReplaySetup(Owner, Setup) == ERuntimeStatus::Ready && Setup.ManifestCount == 1 && Setup.DispatchCount != 0);
	std::array<std::byte, 4096> SourceBytes; FSpatialReplaySource Source; std::size_t Written = 0;
	REQUIRE(Live.CopySpatialSourceRevision(Owner, 0, SourceBytes, Source.Key, Written) == ERuntimeStatus::Ready);
	Source.Bytes = std::span{SourceBytes}.first(Written);
	std::array<FSpatialSourceVisibility, 128> Visibility; std::size_t Visible = 0;
	REQUIRE(Live.CopySpatialSourceVisibility(Owner, Visibility, Visible) == ERuntimeStatus::Ready);
	RuntimeSupport::FBuffer<std::array<std::byte, 32768>> DispatchBytes;
	REQUIRE(DispatchBytes.TryResize(Setup.DispatchCount));
	std::array<FSpatialReplayDispatch, 64> Dispatches;
	REQUIRE(Setup.DispatchCount <= Dispatches.size());
	for (std::uint32_t Index = 0; Index < Setup.DispatchCount; ++Index)
	{
		REQUIRE(Live.CopySpatialDispatch(Owner, Index, DispatchBytes[Index], Dispatches[Index].Record, Written) == ERuntimeStatus::Ready);
		Dispatches[Index].Bytes = std::span{DispatchBytes[Index]}.first(Written);
	}
	RuntimeSupport::FBuffer<FOverwatchReplayTrace> Trace; REQUIRE(Trace.TryResize(128));
	std::array<FAdmissionReplayRecord, 128> Inputs; std::size_t InputCount = 0;
	for (auto SourceId : {10u, 20u})
	{
		while (InputCount < Trace.size())
		{
			const auto Status = Live.TryExtractAdmissionTrace(Owner, SourceId, Trace[InputCount].Buffers(), Trace[InputCount].Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready);
			Inputs[InputCount] = Trace[InputCount].View(); ++InputCount;
		}
	}
	std::array<FAdmissionControlRecord, 64> Controls; std::size_t ControlCount = 0;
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
			&& Replay->PrepareSpatialReplay(ReplayOwner, Setup, std::span{&Source, 1}, std::span{Visibility}.first(Visible),
				std::span{Dispatches}.first(Setup.DispatchCount), std::span{Inputs}.first(InputCount), std::span{Controls}.first(ControlCount)) == ERuntimeStatus::Ready
			&& Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready);
		std::array<std::byte, SpatialFrameBytes> Frame; FStagePublication Publication; FRuntimeObservation Observation;
		if (bNative)
		{
			FRuntimeWorker Worker;
			REQUIRE(Worker.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation WorkerObservation;
			REQUIRE(Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready && WorkerObservation.Status == ERuntimeWorkerStatus::Ready
				&& Worker.CopyStagePublication(SpatialStageId, Frame, Publication) == ERuntimeStatus::Ready);
			Observation = WorkerObservation.Runtime;
		}
		else
		{
			FRuntimeExecutionSession Session;
			REQUIRE(FRuntimeExecutionSession::Claim(Replay, ReplayOwner, Session, true) == ERuntimeStatus::Ready);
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
bool OverwatchCover()
{
	return OverwatchCoverCase(false) && OverwatchCoverCase(true) && OverwatchCoverReplay();
}
bool Preflight()
{
	for (unsigned Mode = 0; Mode < 8; ++Mode)
	{
		auto Settings = Config();
		if (Mode == 3) { Settings.Spatial.LogicalCreditsPerLink = 3; }
		if (Mode == 4) { Settings.Spatial.Queries.MaxRetainedPortBytes = 1; }
		if (Mode == 5) { Settings.Spatial.Queries.bEnabled = false; }
		FOwnedMessageLane Lane; FOwnedMessageProducer Producer; FOwnedMessageConsumer Consumer;
		REQUIRE(Lane.Prepare({2, 32768, 1024 * 1024}, {77, 99, 1}, {77, 10, 1}) == ETransportStatus::Success
			&& Lane.OpenRoles(Producer, Consumer) == ETransportStatus::Success);
		FOwnedMessageLaneDescription Before, After;
		REQUIRE(Producer.Describe(Before) == ETransportStatus::Success);
		if (Mode == 7) { Settings.Spatial.Queries.MaxRetainedPortBytes = Before.RetainedStorageBytes; }
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FClient Client;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Client.Prepare(Runtime, Owner) && Runtime.Pause(Owner) == ERuntimeStatus::Ready);
		if (Mode == 1)
		{
			const std::array<std::byte, 1> Value{};
			FOwnedMessage Message;
			REQUIRE(Producer.TrySend(1, Value) == ETransportStatus::Success && Consumer.TryReceive(Message) == ETransportStatus::Success && Producer.HasPublished());
		}
		if (Mode == 2) { Lane.Close(); }
		FProviderDescriptor Descriptor{200, EProviderMode::ExternalAsync,
			ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability) | ToMask(ESpatialProviderCapability::SolidRays),
			EProviderUnits::Metres, {10, 1, 1}, RequestSchema, ResultSchema, 1};
		if (Mode == 0) { Descriptor.ResultSchema = 1; }
		if (Mode == 6) { Descriptor.Peer.Connection = 2; }
		FSpatialProviderHandle Handle, Sentinel;
		const auto Seed = FRuntimeAgentTestAccess::SpatialState(Runtime).Ledger.ReadNextIncarnation();
		FSpatialServiceResult Result;
		{
			RuntimeSupport::FAllocationFailureScope NoAllocations(0);
			Result = Runtime.AttachSpatialQueryProvider(Owner, Descriptor, std::move(Producer), Handle);
		}
		if (Mode == 7)
		{
			REQUIRE(Result.Status == ERuntimeStatus::Ready && !(Handle == Sentinel)
				&& FRuntimeAgentTestAccess::SpatialState(Runtime).Queries->RetainedPortBytes == Before.RetainedStorageBytes);
		}
		else
		{
			const auto Expected = Mode == 4 ? ERuntimeStatus::CapacityExceeded : Mode == 5 ? ERuntimeStatus::SpatialQueriesDisabled : ERuntimeStatus::InvalidConfiguration;
			REQUIRE(Result.Status == Expected && Handle == Sentinel && Producer.Describe(After) == ETransportStatus::Success
				&& After.LaneId == Before.LaneId && After.RetainedStorageBytes == Before.RetainedStorageBytes
				&& FRuntimeAgentTestAccess::SpatialState(Runtime).Ledger.ReadNextIncarnation() == Seed);
		}
	}
	return true;
}
bool NearMaxRecording()
{
	auto Enabled = Config(); Enabled.Admission.TraceRecordsPerStream = 8;
	auto Disabled = Enabled; Disabled.Spatial.Queries.bEnabled = false;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	FSpatialReplaySetup Near; Near.Config = Disabled; Near.InitialQueryIncarnation = UINT64_MAX - 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.PrepareSpatialReplay(Owner, Near, {}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	{
		REQUIRE(Runtime.Prepare(Enabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FBackend Backend; FSpatialSourcePublisher Publisher;
		REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
		FSpatialQueryHandle Handle; FSpatialQueryObservation Observation;
		REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(1), Handle).Status == ERuntimeStatus::Ready
			&& Runtime.ReadSpatialQuery(Owner, Handle, Observation) == ERuntimeStatus::Ready && Observation.Incarnation == UINT64_MAX - 1
			&& Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	for (const bool QueriesEnabled : {false, true})
	{
		REQUIRE(Runtime.Prepare(QueriesEnabled ? Enabled : Disabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		const auto& Service = FRuntimeAgentTestAccess::SpatialState(Runtime);
		const auto BeforeMode = Service.Mode;
		const auto BeforeQuerySeed = Service.Setup.InitialQueryIncarnation;
		const auto BeforeTileSeed = Service.Setup.InitialTileIncarnation;
		const auto BeforePinSeed = Service.Setup.InitialPinOrdinal;
		const auto BeforeProviderSeed = Service.Setup.InitialProviderIncarnation;
		FRuntimeObservation Before, After;
		REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		ERuntimeStatus Result;
		{
			RuntimeSupport::FAllocationFailureScope NoAllocations(0);
			Result = Runtime.BeginSpatialRecording(Owner);
		}
		REQUIRE(Result == ERuntimeStatus::GenerationExhausted && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Allocations
			&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& Service.Mode == BeforeMode && Service.Setup.InitialQueryIncarnation == BeforeQuerySeed
			&& Service.Setup.InitialTileIncarnation == BeforeTileSeed && Service.Setup.InitialPinOrdinal == BeforePinSeed
			&& Service.Setup.InitialProviderIncarnation == BeforeProviderSeed);
		FSpatialReplaySetup Unchanged; Unchanged.InitialQueryIncarnation = 17;
		REQUIRE(Runtime.ReadSpatialReplaySetup(Owner, Unchanged) == ERuntimeStatus::InvalidTransition && Unchanged.InitialQueryIncarnation == 17
			&& Runtime.Stop() == ERuntimeStatus::Ready);
	}
	FRuntimeInstance TileRuntime;
	Near.InitialQueryIncarnation = 1; Near.InitialTileIncarnation = UINT64_MAX - 1;
	REQUIRE(TileRuntime.Prepare(Disabled) == ERuntimeStatus::Ready && TileRuntime.Start(Owner) == ERuntimeStatus::Ready
		&& TileRuntime.PrepareSpatialReplay(Owner, Near, {}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready
		&& TileRuntime.Prepare(Disabled) == ERuntimeStatus::Ready && TileRuntime.Start(Owner) == ERuntimeStatus::Ready);
	FSpatialTileHandle Tile; FSpatialTileObservation Observation;
	REQUIRE(TileRuntime.RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready
		&& TileRuntime.ReadSpatialTile(Owner, Tile, Observation) == ERuntimeStatus::Ready && Observation.Incarnation == UINT64_MAX - 1
		&& TileRuntime.Stop() == ERuntimeStatus::Ready && TileRuntime.Prepare(Disabled) == ERuntimeStatus::Ready
		&& TileRuntime.Start(Owner) == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After;
	REQUIRE(TileRuntime.TryObserve(Before) == ERuntimeStatus::Ready);
	const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	ERuntimeStatus Result;
	{
		RuntimeSupport::FAllocationFailureScope NoAllocations(0);
		Result = TileRuntime.BeginSpatialRecording(Owner);
	}
	REQUIRE(Result == ERuntimeStatus::GenerationExhausted && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Allocations
		&& TileRuntime.TryObserve(After) == ERuntimeStatus::Ready && Before == After
		&& FRuntimeAgentTestAccess::SpatialState(TileRuntime).Mode == FRuntimeSpatialState::EMode::Manual
		&& FRuntimeAgentTestAccess::SpatialState(TileRuntime).Setup.InitialTileIncarnation == 1);
	return true;
}
bool SeedLifecycle()
{
	auto Enabled = Config(); Enabled.Admission.TraceRecordsPerStream = 8;
	auto Disabled = Enabled; Disabled.Spatial.Queries.bEnabled = false;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	std::uint64_t LastIncarnation = 0;
	{
		REQUIRE(Runtime.Prepare(Enabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FBackend Backend; FSpatialSourcePublisher Publisher;
		REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
		for (std::uint64_t Sequence = 1; Sequence <= 3; ++Sequence)
		{
			FSpatialQueryHandle Handle; FSpatialQueryObservation Observation;
			REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(Sequence), Handle).Status == ERuntimeStatus::Ready
				&& Runtime.ReadSpatialQuery(Owner, Handle, Observation) == ERuntimeStatus::Ready && Observation.Incarnation > LastIncarnation);
			LastIncarnation = Observation.Incarnation;
			REQUIRE(Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready);
		}
		REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	}
	REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.BeginSpatialRecording(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	FSpatialReplaySetup Setup;
	REQUIRE(Runtime.ReadSpatialReplaySetup(Owner, Setup) == ERuntimeStatus::Ready
		&& Setup.InitialQueryIncarnation == LastIncarnation + 1);
	FAdmissionControlRecord Stop;
	REQUIRE(Runtime.TryExtractAdmissionControl(Owner, Stop) == ERuntimeStatus::Ready && Stop.Kind == EAdmissionControlKind::Stop && Stop.Tick == 0);
	REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	for (const auto Seed : {std::uint64_t{0}, LastIncarnation, UINT64_MAX})
	{
		auto Invalid = Setup; Invalid.InitialQueryIncarnation = Seed;
		FRuntimeObservation Before, After;
		REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		ERuntimeStatus Result;
		{
			RuntimeSupport::FAllocationFailureScope NoAllocations(0);
			Result = Runtime.PrepareSpatialReplay(Owner, Invalid, {}, {}, {}, {}, std::span{&Stop, 1});
		}
		REQUIRE(Result == ERuntimeStatus::InvalidReplay && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Allocations
			&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& FRuntimeAgentTestAccess::SpatialState(Runtime).Queries == nullptr);
	}
	REQUIRE(Runtime.PrepareSpatialReplay(Owner, Setup, {}, {}, {}, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready
		&& Runtime.Reset() == ERuntimeStatus::Ready && Runtime.Prepare(Enabled) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
	FSpatialQueryHandle First; FSpatialQueryObservation Observation;
	REQUIRE(Runtime.SubmitSpatialQuery(Owner, Query(10), First).Status == ERuntimeStatus::Ready
		&& Runtime.ReadSpatialQuery(Owner, First, Observation) == ERuntimeStatus::Ready
		&& Observation.Incarnation == Setup.InitialQueryIncarnation && Observation.Incarnation > LastIncarnation);
	return true;
}
bool Hot()
{
	auto Settings = Config(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FBackend Backend; FSpatialSourcePublisher Publisher;
	REQUIRE(Backend.Prepare(Runtime, Owner) && Publish(Runtime, Owner, Publisher) && Runtime.Resume(Owner) == ERuntimeStatus::Ready && Step(Runtime, Owner));
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	bool Good = true; std::size_t Heap = 1;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		for (std::uint64_t Sequence = 1; Sequence <= 1100 && Good; ++Sequence)
		{
			FSpatialQueryHandle Handle;
			Good = Runtime.SubmitSpatialQuery(Owner, Query(Sequence), Handle).Status == ERuntimeStatus::Ready && Step(Runtime, Owner)
				&& Runtime.CancelSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready
				&& Runtime.ReleaseSpatialQuery(Owner, Handle).Status == ERuntimeStatus::Ready
				&& Backend.Pump(true) && Step(Runtime, Owner) && Backend.Pump(true);
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Backend.Dispatched > 1024 && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	const bool Good = Case == "budgets" ? Budgets() : Case == "faults" ? Faults() : Case == "lifetime" ? Lifetime() : Case == "acceptance" ? Acceptance() : Case == "modes" ? Modes() : Case == "replay" ? Replay() : Case == "fairness" ? Fairness() : Case == "visibility" ? Visibility() : Case == "closed" ? ClosedLane() : Case == "overwatch" ? Overwatch() : Case == "overwatchcover" ? OverwatchCover() : Case == "preflight" ? Preflight() : Case == "seed" ? (SeedLifecycle() && NearMaxRecording()) : Case == "hot" ? Hot() : false;
	return Good ? 0 : 1;
}
