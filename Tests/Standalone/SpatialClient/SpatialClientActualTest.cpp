#include "SpatialClientTestSupport.h"
#include "AITransport/OwnedMessageLane.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include <cmath>

namespace Nexus::AIRuntime::Tests
{
struct FClientTickGate
{
	std::atomic_uint64_t Reached{0}, Released{0};
	std::atomic_bool Aborted{false};
	bool Wait(std::uint64_t Tick) noexcept
	{
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (Reached.load(std::memory_order_acquire) < Tick && std::chrono::steady_clock::now() < Deadline)
		{
			std::this_thread::yield();
		}
		return Reached.load(std::memory_order_acquire) == Tick;
	}
};
class FClientWitness final : public IRuntimeStage
{
public:
	explicit FClientWitness(RuntimeSupport::TShared<FClientTickGate> InGate) noexcept : Gate(std::move(InGate)) {}
	std::uint64_t RetainedBytes() const noexcept override
	{
		return sizeof(*this) + (Gate ? RuntimeSupport::SharedAllocationSize<FClientTickGate>() : 0);
	}

private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		const auto Tick = Context.Tick();
		const auto Status = Context.Publish(std::as_bytes(std::span{&Tick, 1}));
		if (Gate)
		{
			Gate->Reached.store(Tick, std::memory_order_release);
			while (!Gate->Aborted.load(std::memory_order_acquire) && Gate->Released.load(std::memory_order_acquire) < Tick)
			{
				std::this_thread::yield();
			}
		}
		return Status;
	}
	RuntimeSupport::TShared<FClientTickGate> Gate;
};
struct FClientBackend
{
	FOwnedMessageLane Lane;
	FOwnedMessageConsumer Consumer;
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FSnapshotStore Snapshots;
	FSpatialLargeProviderScratch Scratch;
	std::array<FSpatialPathResult, SpatialQueryMaxDestinations> Paths{};
	std::array<FSpatialRayHit, SpatialQueryMaxDispatchRays> Hits{};
	std::uint64_t Sequence = 0, SnapshotRevision = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		auto RequestLimits = Limits();
		RequestLimits.MaxSnapshotBytes = 8192;
		FRequestReader Reader;
		FReplyWriter Writer;
		FOwnedMessageProducer Outbound;
		if (Channel.Prepare(RequestLimits, {55, 1, 0}, {55, 20, 1}, {55, 99, 1}) != ETransportStatus::Success ||
			Channel.OpenRoles(Producer, Replies, Reader, Writer) != ETransportStatus::Success ||
			Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready ||
			Lane.Prepare({2, 32768, 1024 * 1024}, {55, 99, 1}, {55, 20, 1}) != ETransportStatus::Success ||
			Lane.OpenRoles(Outbound, Consumer) != ETransportStatus::Success ||
			Snapshots.Prepare({4, 8192, 16, 128 * 1024}) != ETransportStatus::Success)
		{
			return false;
		}
		const auto Capabilities = ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability) |
								  ToMask(ESpatialProviderCapability::SolidRays);
		const FProviderDescriptor Descriptor{100,
											 EProviderMode::ExternalAsync,
											 Capabilities,
											 EProviderUnits::Metres,
											 {20, 1, 1},
											 static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest),
											 static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult),
											 2};
		FSpatialProviderHandle Handle;
		return Runtime.AttachSpatialQueryProvider(Owner, Descriptor, std::move(Outbound), Handle).Status == ERuntimeStatus::Ready;
	}
	bool Pump()
	{
		FRequestReply Reply;
		while (Replies.TryReceive(Reply) == ETransportStatus::Success)
		{
			FSpatialQueryCommandReply Decoded;
			if (DecodeSpatialQueryReply(Reply.GetPayload(), Decoded) != ERuntimeStatus::Ready ||
				Decoded.Result.Status != ERuntimeStatus::Ready)
			{
				return false;
			}
		}
		for (unsigned Index = 0; Index < 4; ++Index)
		{
			FOwnedMessage Message;
			const auto Status = Consumer.TryReceive(Message);
			if (Status == ETransportStatus::Empty)
			{
				return true;
			}
			if (Status != ETransportStatus::Success)
			{
				return false;
			}
			FSpatialLargeProviderRequest Work;
			if (DecodeSpatialLargeProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Scratch, Work) !=
				ERuntimeStatus::Ready)
			{
				return false;
			}
			std::array<std::byte, 8192> Body;
			std::size_t Written = 0;
			if (Work.Kind == ESpatialProviderWork::QueryNavigation)
			{
				for (std::size_t Goal = 0; Goal < Work.Destinations.size(); ++Goal)
				{
					Paths[Goal] = {1, true, 1, 0, ESpatialExposureCoverage::StaticFallback};
				}
				if (EncodeSpatialNavigationResults(std::span{Paths}.first(Work.Destinations.size()), Body, Written) !=
					ERuntimeStatus::Ready)
				{
					return false;
				}
			}
			else if (Work.Kind == ESpatialProviderWork::QueryRays)
			{
				for (std::size_t Ray = 0; Ray < Work.Rays.size(); ++Ray)
				{
					Hits[Ray] = {};
					Hits[Ray].Position = Work.Rays[Ray].End;
				}
				if (EncodeSpatialQueryRayResults(std::span{Hits}.first(Work.Rays.size()), Body, Written) != ERuntimeStatus::Ready)
				{
					return false;
				}
			}
			else if (EncodeSpatialProjectionResult({Work.Origin.Position, 1}, Body, Written) != ERuntimeStatus::Ready)
			{
				return false;
			}
			FSpatialQueryCommandView Command;
			Command.Kind = ESpatialQueryCommand::ProviderResult;
			Command.ProviderKey = Work.Key;
			Command.Capability = Work.Capability;
			Command.ProviderSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);
			Command.Revision = Work.Revision;
			Command.Result = std::span{Body}.first(Written);
			std::array<std::byte, 4096> Payload;
			std::array<std::byte, 8192> Snapshot;
			FSpatialCommandSizes Sizes;
			if (EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready)
			{
				return false;
			}
			FSnapshotLease Lease;
			if (Sizes.SnapshotBytes && (Snapshots.TryPublish(Command.ProviderSchema, ++SnapshotRevision,
															 std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success ||
										Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success))
			{
				return false;
			}
			FRequestTicket Ticket;
			if (Producer.TryRequest({Sequence + 1, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command),
									 std::span{Payload}.first(Sizes.PayloadBytes)},
									Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success)
			{
				return false;
			}
			++Sequence;
		}
		return true;
	}
};
bool Actual(bool bNative, FSpatialClientArtifactLease* Out, bool bTyped)
{
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Gate = bNative ? RuntimeSupport::TryMakeShared<FClientTickGate>() : RuntimeSupport::TShared<FClientTickGate>{};
	auto Witness = RuntimeSupport::TryMakeShared<FClientWitness>(Gate);
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.MaxStages = 2;
	Config.MaxStageDependencies = 1;
	Config.Admission.MaxStreams = 2;
	Config.Admission.MaxPendingPerStream = 8;
	Config.Admission.IntakePerStream = 8;
	Config.Admission.StageAdmissionsPerStream = 8;
	Config.Admission.TraceRecordsPerStream = 0;
	Config.Admission.MaxSnapshotBytes = SpatialClientSnapshotBytes;
	auto& SpatialConfig = Config.Spatial;
	SpatialConfig.bEnabled = true;
	SpatialConfig.MaxTiles = 2;
	SpatialConfig.CoverPublicationSlots = 2;
	SpatialConfig.TerrainPublicationSlots = 2;
	SpatialConfig.MaxTerrainCells = 4096;
	SpatialConfig.MaxProviderLinks = 2;
	SpatialConfig.LogicalCreditsPerLink = 2;
	SpatialConfig.Sources.MaxRevisions = 2;
	SpatialConfig.Sources.MaxRetainedBytes = 1024 * 1024;
	SpatialConfig.Providers.MaxBindings = 2;
	SpatialConfig.Providers.MaxTicketsPerBinding = 4;
	SpatialConfig.Providers.MaxRetainedDataBytes = 64 * 1024;
	auto& QueryConfig = SpatialConfig.Queries;
	QueryConfig.bEnabled = true;
	QueryConfig.MaxQueries = 2;
	QueryConfig.MaxQueriesPerSource = 2;
	QueryConfig.AdmissionsPerStep = 2;
	QueryConfig.DiagnosticsSlots = 2;
	QueryConfig.Exposures.MaxPublications = 2;
	QueryConfig.Exposures.MaxRetainedBytes = 1024 * 1024;
	QueryConfig.DispatchTraceBytes = 32768;
	QueryConfig.MaxRetainedPortBytes = 1024 * 1024;
	const FStageRegistration Stage{{99, 99, 1, 1, 0, EStageWorkClass::Background}, Witness};
	const FStageEdge Edge{SpatialStageId, 99, EStageVisibility::SameTick};
	FRuntimeOwner Owner;
	REQUIRE(Runtime && Witness && Runtime->Prepare(Config, std::span{&Stage, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready &&
			Runtime->Start(Owner) == ERuntimeStatus::Ready && Runtime->Pause(Owner) == ERuntimeStatus::Ready);
	FServer Flow;
	REQUIRE(Flow.Open());
	REQUIRE(Runtime->AttachRequestServer(Owner, std::move(Flow.Reader), std::move(Flow.Writer)) == ERuntimeStatus::Ready);
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Flow.Ports)).Status == ClientStatus::Ready);
	FClientBackend Backend;
	REQUIRE(Backend.Prepare(*Runtime, Owner));
	FSpatialNavLease Nav;
	REQUIRE(FSpatialNavSnapshot::Create(Revision, {}, Nav) == ESpatialStatus::Ready);
	FSpatialSourcePublisher Publisher;
	FSpatialSourceKey Key;
	REQUIRE(Runtime->AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready &&
			Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready);
	auto Input = Query();
	Input.bCollectDiagnostics = true;
	FSpatialClientTileToken TileToken;
	std::array<FSpatialObservationSample, 8> Samples{};
	if (bTyped)
	{
		REQUIRE(Client.TryRegisterTile({Revision, {}}, TileToken).Status == ClientStatus::Queued);
		const std::array<FSpatialTerrainSample, 4> Terrain{{{0, true}, {0, true}, {0, true}, {0, true}}};
		REQUIRE(Client.TryQueueTerrain(TileToken, Revision, {-2, -2, 2, 2, 2, 2}, Terrain).Status == ClientStatus::Queued);
		for (std::size_t Index = 0; Index < Samples.size(); ++Index)
		{
			Samples[Index] = {{0, 3, 1 + 0.1 * Index}, 1};
		}
		FSpatialRuntimeOverwatch Overwatch;
		Overwatch.Definition.Id = 19;
		Overwatch.Definition.Radius = 1;
		Overwatch.Definition.ResultLimit = 1;
		Overwatch.Samples = Samples;
		Input.Overwatch = Overwatch;
	}
	FSpatialClientQueryToken QueryToken;
	bool QueryQueued = !bTyped;
	if (QueryQueued)
	{
		REQUIRE(Client.TrySubmitQuery(Input, QueryToken).Status == ClientStatus::Queued);
	}
	FRuntimeWorker Worker;
	bool Started = false, Good = true;
	std::uint64_t Tick = 0;
	if (bNative)
	{
		Started = Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready;
		Good = Started;
	}
	else
	{
		Good = Runtime->Resume(Owner) == ERuntimeStatus::Ready;
	}
	FSpatialClientArtifactLease Artifact;
	for (unsigned Count = 0; Good && Count < 100 && !Artifact; ++Count)
	{
		FSpatialClientProgress Progress;
		Good = Client.Pump({}, Progress).Status == ClientStatus::Ready;
		if (Good && !QueryQueued)
		{
			FSpatialClientTileMirror Tile;
			if (Client.ReadTileMirror(TileToken, Tile).Status == ClientStatus::Ready &&
				Tile.Observation.TerrainStatus == ESpatialStatus::Ready)
			{
				Good = Client.TrySubmitQuery(TileToken, Input, QueryToken).Status == ClientStatus::Queued;
				QueryQueued = Good;
			}
		}
		if (Good && QueryQueued)
		{
			const auto Read = Client.TryReadQuery(QueryToken);
			Good = Read.Status == ClientStatus::Ready || Read.Status == ClientStatus::Queued || Read.Status == ClientStatus::Pending;
		}
		Good = Good && Backend.Pump();
		if (bNative)
		{
			if (Tick)
			{
				Gate->Released.store(Tick, std::memory_order_release);
			}
			Good = Good && Gate->Wait(++Tick);
		}
		else
		{
			FRuntimeAdvanceResult Result;
			const auto StepStatus = Runtime->StepTicks(Owner, 1, Result);
			Good = Good && StepStatus == ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready;
			if (!Good)
			{
				std::fprintf(stderr, "StepStatus=%u first=%u stages=%u scheduler=%u\n", static_cast<unsigned>(StepStatus),
							 static_cast<unsigned>(Result.FirstFailure), Result.StageFailures, Result.SchedulerFailures);
			}
			++Tick;
		}
		if (Good)
		{
			Good = Client.Pump({}, Progress).Status == ClientStatus::Ready;
			static_cast<void>(Client.AcquireOwnedResult(QueryToken, Artifact));
		}
	}
	if (Good && Artifact)
	{
		FSpatialClientQueryToken Silent;
		Good = (bTyped ? Client.TrySubmitQuery(TileToken, Input, Silent) : Client.TrySubmitQuery(Input, Silent)).Status ==
			   ClientStatus::Queued;
		for (unsigned Count = 0; Good && Count < 8; ++Count)
		{
			FSpatialClientProgress Progress;
			Good = Client.Pump({}, Progress).Status == ClientStatus::Ready;
			if (bNative)
			{
				Gate->Released.store(Tick, std::memory_order_release);
				Good = Good && Gate->Wait(++Tick);
			}
			else
			{
				FRuntimeAdvanceResult Result;
				Good = Good && Runtime->StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready;
				++Tick;
			}
		}
	}
	if (!Good || !Artifact)
	{
		std::fprintf(stderr, "Client transportSequence=%llu pending=%u backendSequence=%llu\n",
					 static_cast<unsigned long long>(FSpatialClientTestAccess::Get(Client).Sequence),
					 FSpatialClientTestAccess::Get(Client).PendingCount(), static_cast<unsigned long long>(Backend.Sequence));
		FSpatialClientQueryMirror Failure;
		const auto MirrorStatus = Client.ReadQueryMirror(QueryToken, Failure);
		std::fprintf(stderr, "Actual native=%d tick=%llu good=%d artifact=%d mirror=%u submitted=%d domain=%u result=%u server=%u\n",
					 bNative, static_cast<unsigned long long>(Tick), Good, static_cast<bool>(Artifact),
					 static_cast<unsigned>(MirrorStatus.Status), Failure.bSubmitted, static_cast<unsigned>(Failure.Observation.Status),
					 static_cast<unsigned>(Failure.LastResult.Status), static_cast<unsigned>(Failure.LastResult.Server.Status));
	}
	if (bNative)
	{
		if (Started)
		{
			static_cast<void>(Worker.RequestStop());
			Gate->Aborted.store(true, std::memory_order_release);
			Good = Worker.Join() == ERuntimeWorkerStatus::Ready && Good;
		}
	}
	else
	{
		Good = Runtime->Stop() == ERuntimeStatus::Ready && Good;
	}
	REQUIRE(Good && Artifact && Tick >= 8);
	FSpatialQueryArtifactView View;
	static_cast<void>(Artifact->GetQueryView(View));
	if (!bTyped && (View.Rows.empty() || View.Candidates.empty() || View.Rays.empty()))
	{
		std::fprintf(stderr, "Actual artifact rows=%zu candidates=%zu rays=%zu\n", View.Rows.size(), View.Candidates.size(),
					 View.Rays.size());
	}
	REQUIRE(Artifact->GetQueryView(View) && View.Revision == Revision);
	if (bTyped)
	{
		// Flat terrain has no crest candidates; the typed Empty artifact still owns its definition and terrain identity.
		REQUIRE(View.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch && View.DefinitionId == 19 &&
				View.TerrainRevision == Revision && View.Rows.empty());
	}
	else
	{
		REQUIRE(!View.Rows.empty() && !View.Candidates.empty() && !View.Rays.empty());
	}
	REQUIRE(Client.Close().Status == ClientStatus::Ready && Artifact->GetQueryView(View));
	if (Out)
	{
		*Out = Artifact;
	}
	return true;
}
} // namespace Nexus::AIRuntime::Tests
