#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "AIRuntime/RuntimeSpatialReplay.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AITransport/EndpointRegistry.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "../Spatial/SpatialFakeNav.h"
#include "../Spatial/SpatialFakePhysics.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string_view>
#include <vector>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
using namespace Spatial;
using namespace Spatial::Tests;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

bool Ready(ERuntimeStatus Status, const char* Operation) noexcept
{
	if (Status != ERuntimeStatus::Ready)
	{
		std::fprintf(stderr, "%s: runtime status %u\n", Operation, static_cast<unsigned>(Status));
	}
	return Status == ERuntimeStatus::Ready;
}

bool Ready(FSpatialServiceResult Result, const char* Operation) noexcept
{
	if (Result.Status != ERuntimeStatus::Ready)
	{
		std::fprintf(stderr, "%s: runtime %u, spatial %u, provider %u\n", Operation,
			static_cast<unsigned>(Result.Status), static_cast<unsigned>(Result.Spatial), static_cast<unsigned>(Result.Provider));
	}
	return Result.Status == ERuntimeStatus::Ready;
}

constexpr FSpatialRevision Revision{{1, 9}, 1, 1, 1};
constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
constexpr FSpatialRevision Advanced{{1, 9}, 3, 3, 3};
constexpr FSpatialRevision Unused{{1, 99}, 1, 1, 1};
constexpr std::array<FSpatialBoundary, 1> Edges{{{7, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown}}};
constexpr std::uint64_t ProviderId = 100;
constexpr std::uint64_t ProjectionCapability = ToMask(ESpatialProviderCapability::Projection);
constexpr std::uint64_t RaysCapability = ToMask(ESpatialProviderCapability::SolidRays);
constexpr std::uint32_t CommandSchema = static_cast<std::uint32_t>(ESpatialWireSchema::Command);
constexpr std::uint32_t RequestSchema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest);
constexpr std::uint32_t ResultSchema = static_cast<std::uint32_t>(ESpatialWireSchema::ProviderResult);
constexpr std::size_t MaxWireBytes = 4096;
constexpr std::uint32_t TraceSlots = 128;

struct FTickGate
{
	std::mutex Mutex;
	std::condition_variable Changed;
	std::uint64_t Reached = 0;
	std::uint64_t Released = 0;
	bool bCancelled = false;
	bool bFailed = false;

	void At(std::uint64_t Tick) noexcept
	{
		std::unique_lock Lock(Mutex);
		Reached = Tick;
		Changed.notify_all();
		const auto CanReturn = [&] { return bCancelled || Released >= Tick; };
		if (!Changed.wait_for(Lock, std::chrono::seconds(5), CanReturn))
		{
			bFailed = true;
			Changed.notify_all();
			Changed.wait(Lock, CanReturn);
		}
	}
	bool Wait(std::uint64_t Tick) noexcept
	{
		std::unique_lock Lock(Mutex);
		return Changed.wait_for(Lock, std::chrono::seconds(5), [&] { return Reached >= Tick || bFailed || bCancelled; })
			&& Reached == Tick && !bFailed && !bCancelled;
	}
	void Release(std::uint64_t Tick) noexcept
	{
		std::lock_guard Lock(Mutex);
		Released = Tick;
		Changed.notify_all();
	}
	void Cancel() noexcept
	{
		std::lock_guard Lock(Mutex);
		bCancelled = true;
		Changed.notify_all();
	}
	bool Failed() noexcept
	{
		std::lock_guard Lock(Mutex);
		return bFailed;
	}
};

class FProgressStage final : public IRuntimeStage
{
public:
	explicit FProgressStage(FTickGate* InGate) noexcept : Gate(InGate) {}
	std::uint64_t Hash = 3;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Hash = 3; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		Hash = Hash * 17 + 5;
		const auto Status = Context.Publish(std::as_bytes(std::span{&Hash, 1}));
		if (Gate) { Gate->At(Context.Tick()); }
		return Status;
	}
	FTickGate* Gate;
};

std::uint64_t ExpectedHash(std::uint64_t Ticks) noexcept
{
	std::uint64_t Value = 3;
	for (std::uint64_t Tick = 0; Tick < Ticks; ++Tick) { Value = Value * 17 + 5; }
	return Value;
}

FRuntimeConfig Config() noexcept
{
	FRuntimeConfig Value;
	Value.MaxAgents = 0; Value.MaxStages = 2; Value.MaxStageDependencies = 0;
	Value.MaxStageOutputBytes = SpatialFrameBytes; Value.MaxCatchUpSteps = 1;
	Value.MaxReservedBytes = 256ULL * 1024 * 1024;
	Value.Admission.MaxStreams = 3; Value.Admission.MaxPendingPerStream = 8;
	Value.Admission.IntakePerStream = 8; Value.Admission.StageAdmissionsPerStream = 8;
	Value.Admission.MaxRequestBytes = MaxWireBytes; Value.Admission.MaxReplyBytes = MaxWireBytes;
	Value.Admission.MaxSnapshotBytes = MaxWireBytes; Value.Admission.TraceRecordsPerStream = TraceSlots;
	Value.Admission.MaxReplayRecords = TraceSlots * 3;
	Value.Spatial.bEnabled = true; Value.Spatial.MaxTiles = 4;
	Value.Spatial.CoverPublicationSlots = 3; Value.Spatial.TerrainPublicationSlots = 3;
	Value.Spatial.MaxTerrainCells = 3; Value.Spatial.RaysPerDispatch = 13;
	Value.Spatial.MaxProviderLinks = 2; Value.Spatial.LogicalCreditsPerLink = 2;
	Value.Spatial.MaxPins = 2; Value.Spatial.CoverSpacing = 1.0;
	Value.Spatial.MaterialCount = 1; Value.Spatial.Materials[0] = {3, 200};
	Value.Spatial.MaxDispatchTraceRecords = 128;
	Value.Spatial.Providers.MaxBindings = 2; Value.Spatial.Providers.MaxTicketsPerBinding = 4;
	return Value;
}

struct FClient
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	FSnapshotStore Snapshots;
	std::uint64_t Sequence = 0;
	std::uint64_t SnapshotRevision = 0;

	bool Prepare(std::uint64_t Id, std::uint32_t ReplyBytes = MaxWireBytes, std::uint64_t Generation = 1) noexcept
	{
		FRequestLimits Limits;
		Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.TraceRecords = TraceSlots; Limits.MaxRequestBytes = MaxWireBytes;
		Limits.MaxReplyBytes = ReplyBytes; Limits.MaxSnapshotBytes = MaxWireBytes;
		FSnapshotConfig SnapshotConfig{4, MaxWireBytes, 64, 1024 * 1024};
		return Channel.Prepare(Limits, {9, 1, static_cast<std::uint32_t>(Id)}, {9, Id, Generation}, {9, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare(SnapshotConfig) == ETransportStatus::Success;
	}
	bool Send(const FSpatialCommandView& Command) noexcept
	{
		std::array<std::byte, MaxWireBytes> Payload, Snapshot;
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Lease;
		if (Sizes.SnapshotBytes != 0)
		{
			if (Snapshots.TryPublish(static_cast<std::uint32_t>(ESpatialWireSchema::Terrain), ++SnapshotRevision,
				std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
				|| Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success) { return false; }
		}
		FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, 0, SpatialStageId, CommandSchema,
			std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success)
		{
			return false;
		}
		++Sequence;
		return true;
	}
	bool Receive(FSpatialCommandReply& Out, std::vector<std::byte>* Chunk = nullptr) noexcept
	{
		FRequestReply Reply;
		if (Replies.TryReceive(Reply) != ETransportStatus::Success
			|| Reply.Completion.Outcome != ERequestOutcome::Completed
			|| DecodeSpatialReply(Reply.GetPayload(), Out) != ERuntimeStatus::Ready) { return false; }
		if (Chunk) { Chunk->assign(Out.Chunk.begin(), Out.Chunk.end()); }
		Out.Chunk = {};
		return true;
	}
	bool Drain() noexcept
	{
		FRequestReply Reply;
		for (;;)
		{
			const auto Status = Replies.TryReceive(Reply);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success || Reply.Completion.Outcome != ERequestOutcome::Completed) { return false; }
			Reply = {};
		}
	}
};

struct FPendingResult
{
	FSpatialCommandView Command;
	std::array<std::byte, MaxWireBytes> Bytes;
	std::size_t Count = 0;
	std::uint64_t Due = 0;
	bool bUsed = false;
};

struct FFakeProvider
{
	FDuplexPort Port;
	FClient Ingress;
	std::array<FPendingResult, 4> Pending;
	std::vector<std::vector<std::byte>> OutboundBytes;
	std::uint32_t Projections = 0;
	std::uint32_t RayBatches = 0;
	std::uint32_t Rays = 0;
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	bool bSilent = false;

	bool Service(std::uint64_t Tick) noexcept
	{
		if (!Ingress.Drain()) { return false; }
		for (auto& Result : Pending)
		{
			if (Result.bUsed && Result.Due <= Tick)
			{
				Result.Command.Result = std::span{Result.Bytes}.first(Result.Count);
				if (!Ingress.Send(Result.Command)) { return false; }
				Result.bUsed = false;
			}
		}
		if (bSilent) { return true; }
		for (;;)
		{
			FWireMessage Message;
			const auto Status = Port.Receive.TryReceive(Message);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success || Message.Header.Schema != RequestSchema) { return false; }
			OutboundBytes.emplace_back(Message.Payload.begin(), Message.Payload.begin() + Message.PayloadBytes);
			FSpatialProviderRequestScratch Scratch;
			FSpatialProviderRequest Request;
			if (DecodeSpatialProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Scratch, Request) != ERuntimeStatus::Ready) { return false; }
			auto Result = std::find_if(Pending.begin(), Pending.end(), [](const auto& Value) { return !Value.bUsed; });
			if (Result == Pending.end()) { return false; }
			Result->Command = {};
			Result->Command.Kind = ESpatialCommand::ProviderResult;
			Result->Command.ProviderKey = Request.Key; Result->Command.Revision = Request.Revision;
			Result->Command.Capability = Request.Capability; Result->Command.ProviderSchema = ResultSchema;
			Result->Command.Outcome = EProviderStatus::Ready;
			Result->Due = Tick + 2;
			if (Request.Capability == ProjectionCapability)
			{
				FSpatialNavLocation Location;
				if (Nav.Publish(Request.Revision, Edges) != ESpatialStatus::Ready
					|| Nav.Project(Request.Revision, Request.Projection, Location) != ESpatialStatus::Ready
					|| EncodeSpatialProjectionResult(Location, Result->Bytes, Result->Count) != ERuntimeStatus::Ready) { return false; }
				++Projections;
			}
			else
			{
				std::array<FSpatialRayHit, SpatialMaxRaysPerDispatch> Hits;
				FSpatialTicket Ticket;
				Physics.Publish(Request.Revision); Physics.EnableCoverScene();
				if (Request.Capability != RaysCapability || Request.Rays.size() > 13
					|| Physics.SubmitRays({Request.Revision, Request.Rays}, Ticket) != ESpatialStatus::Pending) { return false; }
				Physics.Finish();
				if (Physics.PollRays(Ticket, Hits).Status != ESpatialStatus::Ready
					|| EncodeSpatialRayResults(std::span{Hits}.first(Request.Rays.size()), Result->Bytes, Result->Count) != ERuntimeStatus::Ready) { return false; }
				++RayBatches; Rays += static_cast<std::uint32_t>(Request.Rays.size());
			}
			Result->bUsed = true;
		}
	}
};

struct FFixture
{
	FTickGate Gate;
	RuntimeSupport::TShared<FRuntimeInstance> Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	RuntimeSupport::TShared<FProgressStage> Progress;
	FRuntimeOwner Owner;
	FRuntimeWorker Worker;
	FEndpointRegistry Registry;
	FClient Client;
	FFakeProvider Provider;
	FSpatialSourcePublisher Publisher;
	std::uint64_t Tick = 0;
	bool bNative = false;
	bool bStarted = false;
	bool bLive = false;

	~FFixture()
	{
		if (bNative && bStarted)
		{
			static_cast<void>(Worker.RequestStop());
			Gate.Cancel();
			static_cast<void>(Worker.Join());
		}
		else if (!bNative && Runtime) { static_cast<void>(Runtime->Stop()); }
	}
	bool Prepare(bool bInLive = true, bool bInNative = false, bool bRecord = false,
		std::uint32_t ClientReplyBytes = MaxWireBytes) noexcept
	{
		bLive = bInLive; bNative = bInNative;
		Progress = RuntimeSupport::TryMakeShared<FProgressStage>(bNative ? &Gate : nullptr);
		FStageRegistration Stage{{99, 999, 1, 1, -100, EStageWorkClass::Background}, Progress};
		REQUIRE(Runtime && Progress);
		FRuntimeCapacity Capacity;
		REQUIRE(Ready(FRuntimeInstance::Measure(Config(), Capacity, std::span{&Stage, 1}), "Measure runtime"));
		REQUIRE(Ready(Runtime->Prepare(Config(), std::span{&Stage, 1}), "Prepare runtime"));
		REQUIRE(Ready(Runtime->Start(Owner), "Start runtime"));
		if (bLive)
		{
			REQUIRE(Client.Prepare(10, ClientReplyBytes));
			REQUIRE(Provider.Ingress.Prepare(20, MaxWireBytes, 2));
			REQUIRE(Ready(Runtime->AttachRequestServer(Owner, std::move(Client.Reader), std::move(Client.Writer)), "Attach client ingress"));
			REQUIRE(Ready(Runtime->AttachRequestServer(Owner, std::move(Provider.Ingress.Reader), std::move(Provider.Ingress.Writer)), "Attach provider ingress"));
		}
		REQUIRE(Ready(Runtime->Pause(Owner), "Pause runtime"));
		if (bLive)
		{
			FEndpointRegistryConfig Transport;
			Transport.MaxEndpoints = 2; Transport.MaxActivePairs = 1; Transport.PairStorageSlots = 1;
			Transport.Channel = {2, MaxWireBytes, 1024 * 1024};
			FEndpointHandle RuntimeEndpoint, ProviderEndpoint; FPairHandle Pair; FDuplexPort RuntimePort;
			if (Registry.Prepare(Transport) != ETransportStatus::Success
				|| Registry.RegisterEndpoint(99, RuntimeEndpoint) != ETransportStatus::Success
				|| Registry.RegisterEndpoint(20, ProviderEndpoint) != ETransportStatus::Success
				|| Registry.Connect(RuntimeEndpoint, ProviderEndpoint, Pair, RuntimePort, Provider.Port) != ETransportStatus::Success) { return false; }
			// Outbound pair generations and authenticated result-ingress connections are independent.
			if (Registry.DisconnectPair(Pair) != ETransportStatus::Success) { return false; }
			RuntimePort = {}; Provider.Port = {};
			if (Registry.ReclaimRetired() != 1
				|| Registry.Connect(RuntimeEndpoint, ProviderEndpoint, Pair, RuntimePort, Provider.Port) != ETransportStatus::Success
				|| Pair.Generation == 1) { return false; }
			FSpatialProviderHandle Handle;
			const FProviderDescriptor Descriptor{ProviderId, EProviderMode::ExternalAsync, ProjectionCapability | RaysCapability,
				EProviderUnits::Metres, {20, 2, 1}, RequestSchema, ResultSchema, 2};
			REQUIRE(Ready(Runtime->AttachSpatialProvider(Owner, Descriptor, std::move(RuntimePort.Send), Handle), "Attach spatial provider"));
			REQUIRE(Ready(Runtime->AcquireSpatialSourcePublisher(Owner, Publisher), "Acquire source publisher"));
		}
		return !bRecord || Ready(Runtime->BeginSpatialRecording(Owner), "Begin spatial recording");
	}
	bool Start() noexcept
	{
		bStarted = true;
		if (!bNative) { return Runtime->Resume(Owner) == ERuntimeStatus::Ready; }
		if (Worker.Start(Runtime, Owner) != ERuntimeWorkerStatus::Ready) { return false; }
		Tick = 1;
		return Gate.Wait(Tick);
	}
	bool Advance(bool bServiceProvider = true) noexcept
	{
		if (bLive && bServiceProvider && !Provider.Service(Tick)) { return false; }
		if (bNative)
		{
			Gate.Release(Tick);
			++Tick;
			return Gate.Wait(Tick);
		}
		FRuntimeAdvanceResult Out;
		++Tick;
		return Runtime->StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.StageFailures == 0 && Out.AdmissionFailures == 0;
	}
	bool Stop() noexcept
	{
		if (!bNative) { return Runtime->Stop() == ERuntimeStatus::Ready; }
		if (Worker.RequestStop() != ERuntimeWorkerStatus::Ready) { return false; }
		Gate.Release(Tick);
		if (Worker.Join() != ERuntimeWorkerStatus::Ready || Gate.Failed()) { return false; }
		bStarted = false;
		return true;
	}
	bool Call(FSpatialCommandView Command, FSpatialCommandReply& Reply, std::vector<std::byte>* Chunk = nullptr) noexcept
	{
		return Client.Send(Command) && Advance() && Client.Receive(Reply, Chunk);
	}
	bool Publish(const FSpatialRevision& Current) noexcept
	{
		FSpatialNavLease Nav; FSpatialSourceKey Key;
		return FSpatialNavSnapshot::Create(Current, Edges, Nav) == ESpatialStatus::Ready
			&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready && Key.Revision == Current;
	}
};

bool Legacy(std::vector<std::byte>& Out) noexcept
{
	FSpatialFakeNav Nav; FSpatialFakePhysics Physics; FSpatialCoverGenerator Generator;
	const std::array<FSpatialCoverMaterial, 1> Materials{{{3, 200}}};
	FSpatialCoverSettings Settings; Settings.Spacing = 1.0; Settings.Materials = Materials;
	Physics.Publish(Revision); Physics.EnableCoverScene();
	REQUIRE(Nav.Publish(Revision, Edges) == ESpatialStatus::Ready
		&& Generator.Prepare(Settings) == ESpatialStatus::Ready
		&& Generator.Begin(Nav, Physics, Revision) == ESpatialStatus::Pending);
	FSpatialCoverLease Cover;
	for (std::size_t Index = 0; Index < 32; ++Index)
	{
		const auto Status = Generator.Advance(Revision, Cover);
		if (Status == ESpatialStatus::Ready)
		{
			REQUIRE(Cover && Cover->GetPoints().size() == 1);
			Out.assign(Cover->GetBytes().begin(), Cover->GetBytes().end());
			return true;
		}
		REQUIRE(Status == ESpatialStatus::Pending);
		Physics.Finish();
	}
	return false;
}

FSpatialCommandView TileCommand(ESpatialCommand Kind, std::uint64_t Incarnation = 0,
	FSpatialRevision Current = Revision) noexcept
{
	FSpatialCommandView Command;
	Command.Kind = Kind; Command.Tile = Current.Key; Command.Incarnation = Incarnation;
	Command.Revision = Current; Command.Providers = {ProviderId, ProviderId};
	return Command;
}

bool ReadPublication(FFixture& Fixture, std::uint64_t Incarnation, ESpatialPublication Publication,
	std::vector<std::byte>& Out, bool bRelease = true, std::uint64_t* OutPin = nullptr) noexcept
{
	FSpatialCommandReply Reply;
	auto Command = TileCommand(ESpatialCommand::Pin, Incarnation);
	Command.Publication = Publication;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready
		&& Reply.Pin.Generation != 0);
	const auto Pin = Reply.Pin.Generation;
	if (OutPin) { *OutPin = Pin; }
	Command.Kind = ESpatialCommand::ReadChunk; Command.Pin = Pin; Command.Offset = 0; Command.Length = 3840;
	REQUIRE(Fixture.Call(Command, Reply, &Out) && Reply.Result.Status == ERuntimeStatus::Ready
		&& Reply.TotalBytes != 0 && !Out.empty());
	const auto Size = Reply.TotalBytes;
	for (std::uint32_t Offset = static_cast<std::uint32_t>(Out.size()); Offset < Size;)
	{
		Command.Kind = ESpatialCommand::ReadChunk; Command.Pin = Pin;
		Command.Offset = Offset; Command.Length = static_cast<std::uint16_t>((std::min)(Size - Offset, std::uint32_t{3840}));
		std::vector<std::byte> Chunk;
		REQUIRE(Fixture.Call(Command, Reply, &Chunk) && Reply.Result.Status == ERuntimeStatus::Ready
			&& Reply.Offset == Offset && !Chunk.empty());
		Out.insert(Out.end(), Chunk.begin(), Chunk.end());
		Offset += static_cast<std::uint32_t>(Chunk.size());
	}
	if (bRelease)
	{
		Command.Kind = ESpatialCommand::Release;
		REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	}
	return Out.size() == Size;
}

struct FTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, MaxWireBytes> Request, Input, Reply, Output;
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Output}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Output}.first(Record.ReplySnapshotBytes)};
	}
};
struct FDispatch
{
	FSpatialDispatchRecord Record;
	std::array<std::byte, MaxWireBytes> Bytes;
	std::size_t Count = 0;
	FSpatialReplayDispatch View() const noexcept { return {Record, std::span{Bytes}.first(Count)}; }
};
struct FSource
{
	FSpatialSourceKey Key;
	std::array<std::byte, MaxWireBytes> Bytes;
	std::size_t Count = 0;
	FSpatialReplaySource View() const noexcept { return {Key, std::span{Bytes}.first(Count)}; }
};

bool Pipeline() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(true, true, true));
	REQUIRE(Fixture.Client.Send(TileCommand(ESpatialCommand::Register)) && Fixture.Start());
	FSpatialCommandReply Reply;
	REQUIRE(Fixture.Client.Receive(Reply) && Reply.Tile.Incarnation != 0);
	const auto Incarnation = Reply.Tile.Incarnation;
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::ReadTile, Incarnation), Reply)
		&& Reply.Tile.CoverStatus == ESpatialStatus::Unavailable);
	REQUIRE(Fixture.Publish(Revision));
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::ReadTile, Incarnation), Reply)
		&& Reply.Tile.CoverStatus == ESpatialStatus::Unavailable);
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::RequestRevision, Incarnation), Reply));
	FSpatialTerrainGrid Grid; Grid.Width = 3; Grid.Height = 1; Grid.CellSize = 1.0; Grid.HorizonRange = 8.0;
	const std::array<FSpatialTerrainSample, 3> Samples{{{1.0, true}, {2.0, true}, {1.0, true}}};
	auto Terrain = TileCommand(ESpatialCommand::QueueTerrain, Incarnation);
	Terrain.Grid = Grid; Terrain.Samples = Samples;
	REQUIRE(Fixture.Call(Terrain, Reply));
	bool bReady = false;
	for (std::uint32_t Call = 0; Call < 80; ++Call)
	{
		REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::ReadTile, Incarnation), Reply));
		if (Reply.Tile.CoverStatus == ESpatialStatus::Ready) { bReady = true; break; }
	}
	REQUIRE(bReady && Reply.Tile.CoverRevision == Revision && Reply.Tile.TerrainRevision == Revision
		&& Fixture.Provider.Projections == 3 && Fixture.Provider.RayBatches >= 4 && Fixture.Provider.Rays == 47);
	std::vector<std::byte> Cover, ExpectedCover, TerrainBytes;
	REQUIRE(ReadPublication(Fixture, Incarnation, ESpatialPublication::Cover, Cover) && Legacy(ExpectedCover)
		&& Cover == ExpectedCover);
	FSpatialTerrainLease ExpectedTerrain;
	REQUIRE(FSpatialTerrainTile::Build(Revision, Grid, Samples, ExpectedTerrain) == ESpatialStatus::Ready
		&& ReadPublication(Fixture, Incarnation, ESpatialPublication::Terrain, TerrainBytes)
		&& std::equal(TerrainBytes.begin(), TerrainBytes.end(), ExpectedTerrain->GetBytes().begin(), ExpectedTerrain->GetBytes().end()));
	std::uint64_t CoverPin = 0, TerrainPin = 0;
	std::vector<std::byte> PinnedBytes;
	REQUIRE(ReadPublication(Fixture, Incarnation, ESpatialPublication::Cover, PinnedBytes, false, &CoverPin)
		&& ReadPublication(Fixture, Incarnation, ESpatialPublication::Terrain, PinnedBytes, false, &TerrainPin));
	auto PinCommand = TileCommand(ESpatialCommand::Pin, Incarnation);
	REQUIRE(Fixture.Call(PinCommand, Reply) && Reply.Result.Status == ERuntimeStatus::CapacityExceeded);
	PinCommand.Kind = ESpatialCommand::Release; PinCommand.Pin = CoverPin;
	REQUIRE(Fixture.Call(PinCommand, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	PinCommand.Kind = ESpatialCommand::Pin; PinCommand.Pin = 0;
	REQUIRE(Fixture.Call(PinCommand, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	const auto ReplacementPin = Reply.Pin.Generation;
	REQUIRE(ReplacementPin != CoverPin && ReplacementPin != TerrainPin);
	PinCommand.Kind = ESpatialCommand::Release; PinCommand.Pin = TerrainPin;
	REQUIRE(Fixture.Call(PinCommand, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	// Closing the managed source releases its remaining pin and retires its tile without an acknowledgment.
	Fixture.Client.Producer.RequestClose();
	REQUIRE(Fixture.Advance());
	// Published after the last cutoff: the cold manifest must retain this never-visible source.
	REQUIRE(Fixture.Publish(Unused) && Fixture.Stop() && Fixture.Progress->Hash == ExpectedHash(Fixture.Tick));
	FSpatialReplaySetup Setup;
	REQUIRE(Fixture.Worker.ReadSpatialReplaySetup(Setup) == ERuntimeStatus::Ready);
	std::array<FSpatialSourceVisibility, 128> Visibility;
	std::size_t VisibilityCount = 0;
	REQUIRE(Fixture.Worker.CopySpatialSourceVisibility(Visibility, VisibilityCount) == ERuntimeStatus::Ready && VisibilityCount != 0);
	REQUIRE(Visibility[VisibilityCount - 1].PublishedPrefix == 1);
	std::array<FSource, 2> Sources;
	std::array<FSpatialReplaySource, 2> SourceViews;
	for (std::uint32_t Index = 0; Index < Sources.size(); ++Index)
	{
		REQUIRE(Fixture.Worker.CopySpatialSourceRevision(Index, Sources[Index].Bytes, Sources[Index].Key, Sources[Index].Count) == ERuntimeStatus::Ready);
		SourceViews[Index] = Sources[Index].View();
	}
	REQUIRE(Sources[1].Key.Revision == Unused);
	std::vector<FDispatch> Dispatches;
	for (std::uint32_t Index = 0; Index < 128; ++Index)
	{
		FDispatch Value;
		const auto Status = Fixture.Worker.CopySpatialDispatch(Index, Value.Bytes, Value.Record, Value.Count);
		if (Status == ERuntimeStatus::UnknownSpatialDispatch) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready);
		Dispatches.push_back(Value);
	}
	REQUIRE(Dispatches.size() == Fixture.Provider.OutboundBytes.size());
	std::vector<FSpatialReplayDispatch> DispatchViews;
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		REQUIRE(std::equal(Dispatches[Index].Bytes.begin(), Dispatches[Index].Bytes.begin() + Dispatches[Index].Count,
			Fixture.Provider.OutboundBytes[Index].begin(), Fixture.Provider.OutboundBytes[Index].end()));
		DispatchViews.push_back(Dispatches[Index].View());
	}
	std::vector<FTrace> Traces;
	for (std::uint64_t Source : {10ULL, 20ULL})
	{
		for (std::uint32_t Index = 0; Index < TraceSlots; ++Index)
		{
			FTrace Value;
			const auto Status = Fixture.Worker.TryExtractAdmissionTrace(Source, Value.Buffers(), Value.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready);
			Traces.push_back(Value);
		}
	}
	std::vector<FAdmissionReplayRecord> Records;
	for (const auto& Trace : Traces) { Records.push_back(Trace.View()); }
	std::vector<FAdmissionControlRecord> Controls;
	for (std::uint32_t Index = 0; Index < 16; ++Index)
	{
		FAdmissionControlRecord Control;
		const auto Status = Fixture.Worker.TryExtractAdmissionControl(Control);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready);
		Controls.push_back(Control);
	}
	REQUIRE(!Records.empty() && !Controls.empty());
	for (bool bNative : {false, true})
	{
		FFixture Replay;
		REQUIRE(Replay.Prepare(false, bNative)
			&& Replay.Runtime->PrepareSpatialReplay(Replay.Owner, Setup, SourceViews,
				std::span{Visibility}.first(VisibilityCount), DispatchViews, Records, Controls) == ERuntimeStatus::Ready
			&& Replay.Start());
		while (Replay.Tick < Fixture.Tick) { REQUIRE(Replay.Advance()); }
		if (bNative)
		{
			Replay.Gate.Release(Replay.Tick);
			REQUIRE(Replay.Worker.Join() == ERuntimeWorkerStatus::Ready && !Replay.Gate.Failed());
			Replay.bStarted = false;
		}
		FRuntimeWorkerObservation NativeObservation; FRuntimeObservation ManualObservation;
		REQUIRE(bNative ? Replay.Worker.TryObserve(NativeObservation) == ERuntimeWorkerStatus::Ready
			&& NativeObservation.Runtime.Admission.ReplayMismatches == 0
			&& NativeObservation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
			: Replay.Runtime->TryObserve(ManualObservation) == ERuntimeStatus::Ready
				&& ManualObservation.Admission.ReplayMismatches == 0 && ManualObservation.Lifecycle == ERuntimeLifecycle::Stopped);
		REQUIRE(Replay.Progress->Hash == Fixture.Progress->Hash);
	}
	return true;
}

bool Credits() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare() && Fixture.Publish(Revision) && Fixture.Publish(Updated) && Fixture.Publish(Advanced) && Fixture.Start());
	Fixture.Provider.bSilent = true;
	FSpatialCommandReply Reply;
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::Register), Reply));
	const auto First = Reply.Tile.Incarnation;
	REQUIRE(Fixture.Advance());
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::RequestRevision, First, Updated), Reply) && Fixture.Advance());
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::RequestRevision, First, Advanced), Reply));
	FSpatialServiceFrame Frame;
	FRuntimeObservation Observation;
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready);
	Frame = Observation.Spatial;
	REQUIRE(Frame.Credits == 2 && Frame.Tombstones == 2);
	FSpatialCommandView Replace;
	Replace.Kind = ESpatialCommand::ActivateProvider; Replace.Provider = ProviderId; Replace.bReplace = true;
	REQUIRE(Fixture.Provider.Ingress.Send(Replace) && Fixture.Advance()
		&& Fixture.Provider.Ingress.Receive(Reply) && Ready(Reply.Result, "Replace provider"));
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready
		&& Observation.Spatial.Credits == 2 && Observation.Spatial.Tombstones == 2);
	FWireMessage Held;
	REQUIRE(Fixture.Provider.Port.Receive.TryReceive(Held) == ETransportStatus::Success);
	FSpatialProviderRequestScratch Scratch; FSpatialProviderRequest Old;
	REQUIRE(DecodeSpatialProviderRequest(std::span{Held.Payload}.first(Held.PayloadBytes), Scratch, Old) == ERuntimeStatus::Ready);
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::Retire, First), Reply));
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::Register), Reply) && Reply.Tile.Incarnation != First);
	const auto Current = Reply.Tile.Incarnation;
	FSpatialTerrainGrid Grid; Grid.Width = 1; Grid.Height = 1;
	const std::array<FSpatialTerrainSample, 1> Samples{{{3.0, true}}};
	auto Command = TileCommand(ESpatialCommand::QueueTerrain, Current);
	Command.Grid = Grid; Command.Samples = Samples;
	REQUIRE(Fixture.Call(Command, Reply));
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::ReadTile, Current), Reply)
		&& Reply.Tile.TerrainRevision == Revision && Reply.Tile.CoverRevision != Revision);
	Command = {};
	Command.Kind = ESpatialCommand::ProviderAck; Command.ProviderKey = Old.Key;
	Command.Capability = Old.Capability; Command.ProviderSchema = ResultSchema; Command.Revision = Old.Revision;
	REQUIRE(Fixture.Provider.Ingress.Send(Command) && Fixture.Advance());
	REQUIRE(Fixture.Call(TileCommand(ESpatialCommand::ReadTile, Current), Reply)
		&& Reply.Tile.Incarnation == Current && Reply.Tile.CoverRevision != Revision);
	REQUIRE(Fixture.Provider.Ingress.Send(Command) && Fixture.Advance());
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Spatial.Credits == 2
		&& Observation.Spatial.Tombstones == 1 && Observation.Spatial.StaleResults == 1);
	REQUIRE(Fixture.Stop() && Fixture.Progress->Hash == ExpectedHash(Fixture.Tick));
	FWireMessage Second, Third;
	REQUIRE(Fixture.Provider.Port.Receive.TryReceive(Second) == ETransportStatus::Success
		&& Fixture.Provider.Port.Receive.TryReceive(Third) == ETransportStatus::Success);
	FSpatialProviderRequest New;
	REQUIRE(DecodeSpatialProviderRequest(std::span{Third.Payload}.first(Third.PayloadBytes), Scratch, New) == ERuntimeStatus::Ready
		&& New.Key.Incarnation != Old.Key.Incarnation && New.Key.Sequence == 1 && New.Revision == Revision);
	return true;
}

bool Preflight() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(true, false, false, 1) && Fixture.Publish(Revision) && Fixture.Start()
		&& Fixture.Client.Send(TileCommand(ESpatialCommand::Register)) && Fixture.Advance());
	FRequestReply Rejected;
	REQUIRE(Fixture.Client.Replies.TryReceive(Rejected) == ETransportStatus::Success
		&& Rejected.Completion.Outcome == ERequestOutcome::HandlerFailed);
	FRuntimeObservation Observation;
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Spatial.Tiles == 0);
	FClient Healthy;
	Fixture.Provider.bSilent = true;
	REQUIRE(Healthy.Prepare(11)
		&& Fixture.Runtime->AttachRequestServer(Fixture.Owner, std::move(Healthy.Reader), std::move(Healthy.Writer)) == ERuntimeStatus::Ready
		&& Healthy.Send(TileCommand(ESpatialCommand::Register)) && Fixture.Advance());
	FSpatialCommandReply Reply;
	REQUIRE(Healthy.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready && Fixture.Advance());
	Healthy.Producer.RequestClose();
	REQUIRE(Fixture.Advance());
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Spatial.Tiles == 0
		&& Observation.Spatial.Tombstones == 1 && Observation.Spatial.Credits == 1);
	Fixture.Provider.Ingress.Producer.RequestClose();
	REQUIRE(Fixture.Advance(false));
	REQUIRE(Fixture.Runtime->TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Spatial.Credits == 0
		&& Observation.Spatial.Tombstones == 0);
	FSpatialSourceKey Sentinel{Unused};
	FSpatialNavLease Candidate;
	REQUIRE(FSpatialNavSnapshot::Create(Unused, Edges, Candidate) == ESpatialStatus::Ready);
	REQUIRE(Fixture.Stop() && Fixture.Publisher.TryPublish(Candidate, Sentinel) == ESpatialSourcePublicationStatus::Closed
		&& Sentinel.Revision == Unused);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	const bool bPassed = Case == "pipeline" ? Pipeline() : Case == "credits" ? Credits() : Case == "preflight" ? Preflight() : false;
	return bPassed ? 0 : 1;
}
