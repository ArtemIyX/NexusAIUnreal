#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AITransport/OwnedMessageLane.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/SpatialOverwatchDefinitionCodec.h"
#include "../Spatial/SpatialFakeNav.h"
#include "../Spatial/SpatialFakePhysics.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <limits>
#include <string_view>
#include <thread>
#include <vector>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
using namespace Spatial;
using namespace Spatial::Tests;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

constexpr FSpatialRevision Revision{{1, 9}, 1, 1, 1};
constexpr std::uint64_t ProviderId = 100, ExposureId = 9001;
constexpr std::size_t InlineBytes = 4096, InputBytes = SpatialQueryMaxResultBytes;
constexpr std::uint32_t TraceSlots = 128;
constexpr auto Projection = ToMask(ESpatialProviderCapability::Projection);
constexpr auto Navigation = ToMask(ESpatialProviderCapability::Reachability);
constexpr auto Rays = ToMask(ESpatialProviderCapability::SolidRays);
constexpr auto CommandSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command);
constexpr auto ProviderSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest);
constexpr auto ResultSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);

struct FGate
{
	std::mutex Mutex;
	std::condition_variable Changed;
	std::uint64_t Reached = 0, Released = 0;
	bool bCancelled = false, bFailed = false;
	void At(std::uint64_t Tick) noexcept
	{
		std::unique_lock Lock(Mutex);
		Reached = Tick; Changed.notify_all();
		const auto CanReturn = [&] { return bCancelled || Released >= Tick; };
		if (!Changed.wait_for(Lock, std::chrono::seconds(5), CanReturn))
		{
			bFailed = true; Changed.notify_all();
			Changed.wait(Lock, CanReturn);
		}
	}
	bool Wait(std::uint64_t Tick) noexcept
	{
		std::unique_lock Lock(Mutex);
		return Changed.wait_for(Lock, std::chrono::seconds(5), [&] { return Reached >= Tick || bFailed || bCancelled; })
			&& Reached == Tick && !bFailed && !bCancelled;
	}
	void Release(std::uint64_t Tick) noexcept { std::lock_guard Lock(Mutex); Released = Tick; Changed.notify_all(); }
	void Cancel() noexcept { std::lock_guard Lock(Mutex); bCancelled = true; Changed.notify_all(); }
	bool Failed() noexcept { std::lock_guard Lock(Mutex); return bFailed; }
	bool IsParked(std::uint64_t Tick) noexcept
	{
		std::lock_guard Lock(Mutex);
		return Reached == Tick && Released < Tick && !bCancelled;
	}
};

struct FWorkerJoinResult
{
	bool bStoppedObserved = false;
	ERuntimeWorkerStatus JoinStatus = ERuntimeWorkerStatus::NotStarted;
};

FWorkerJoinResult ObserveStopAndJoin(FRuntimeWorker& Worker, FGate& Gate,
	std::chrono::steady_clock::time_point Deadline) noexcept
{
	FWorkerJoinResult Result;
	while (std::chrono::steady_clock::now() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Worker.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped)
		{
			Result.bStoppedObserved = true;
			break;
		}
		if (Status != ERuntimeWorkerStatus::Ready && Status != ERuntimeWorkerStatus::Busy) { break; }
		std::this_thread::yield();
	}
	if (!Result.bStoppedObserved)
	{
		// A missing replay Stop can park the next tick; release every gate before the cleanup join.
		static_cast<void>(Worker.RequestStop());
		Gate.Cancel();
	}
	Result.JoinStatus = Worker.Join();
	return Result;
}

std::uint64_t ExpectedHash(std::uint64_t Ticks) noexcept
{
	std::uint64_t Value = 3;
	for (std::uint64_t Tick = 0; Tick < Ticks; ++Tick) { Value = Value * 17 + 5; }
	return Value;
}
class FUnrelatedStage final : public IRuntimeStage
{
public:
	explicit FUnrelatedStage(FGate* InGate) noexcept : Gate(InGate) {}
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
	FGate* Gate;
};

FRuntimeConfig Config() noexcept
{
	FRuntimeConfig Value;
	Value.MaxAgents = 0; Value.MaxStages = 2; Value.MaxStageDependencies = 0;
	Value.MaxStageOutputBytes = SpatialFrameBytes; Value.MaxCatchUpSteps = 1;
	Value.MaxReservedBytes = 512ULL * 1024 * 1024;
	Value.Admission.MaxStreams = 2; Value.Admission.MaxPendingPerStream = 8;
	Value.Admission.IntakePerStream = 8; Value.Admission.StageAdmissionsPerStream = 8;
	Value.Admission.MaxRequestBytes = InlineBytes; Value.Admission.MaxReplyBytes = InlineBytes;
	Value.Admission.MaxSnapshotBytes = InputBytes;
	Value.Admission.TraceRecordsPerStream = TraceSlots; Value.Admission.MaxReplayRecords = TraceSlots * 2;
	Value.Spatial.bEnabled = true; Value.Spatial.MaxTiles = 1;
	Value.Spatial.CoverPublicationSlots = 2; Value.Spatial.TerrainPublicationSlots = 2; Value.Spatial.MaxTerrainCells = 3;
	Value.Spatial.MaxProviderLinks = 1; Value.Spatial.LogicalCreditsPerLink = 2; Value.Spatial.MaxPins = 2;
	Value.Spatial.Providers.MaxBindings = 1; Value.Spatial.Providers.MaxTicketsPerBinding = 4;
	Value.Spatial.Providers.MaxResultBytes = InputBytes;
	Value.Spatial.Queries.bEnabled = true; Value.Spatial.Queries.MaxQueries = 4;
	Value.Spatial.Queries.MaxQueriesPerSource = 4; Value.Spatial.Queries.DiagnosticsSlots = 4;
	return Value;
}

FSpatialQueryCommandView Query(std::uint64_t Sequence) noexcept
{
	FSpatialQueryCommandView Command;
	Command.Kind = ESpatialQueryCommand::Submit;
	auto& Request = Command.Query;
	Request.Source = ESpatialQueryInputSource::NavigationFallback;
	Request.Revision = Revision; Request.Sequence = Sequence;
	Request.Origin = {{-2, 0, 0}, 2}; Request.Target = {-2, 0, 3};
	Request.Definition.Id = 701; Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.bAllowsNavFallback = true; Request.Definition.MinCoverage = 0;
	Request.Definition.Radius = 1.0; Request.Definition.ResultLimit = 1;
	Request.Definition.Weights = {0, 0, 0, 0, 1};
	Request.Path = FSpatialPathProfile::MinExposure(4.0F);
	Request.Exposure = {ExposureId, Revision}; Request.Providers = {ProviderId, ProviderId, ProviderId};
	Request.bCollectDiagnostics = true;
	return Command;
}

struct FClient
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	FSnapshotStore Snapshots;
	std::uint64_t Sequence = 0, SnapshotRevision = 0;
	bool Prepare(std::uint64_t Id) noexcept
	{
		FRequestLimits Limits;
		Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.TraceRecords = TraceSlots; Limits.MaxRequestBytes = InlineBytes; Limits.MaxReplyBytes = InlineBytes;
		Limits.MaxSnapshotBytes = InputBytes;
		return Channel.Prepare(Limits, {9, 1, static_cast<std::uint32_t>(Id)}, {9, Id, 1}, {9, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare({4, InputBytes, 64, 1024 * 1024}) == ETransportStatus::Success;
	}
	bool Send(const FSpatialQueryCommandView& Command) noexcept
	{
		std::array<std::byte, InlineBytes> Payload;
		std::array<std::byte, InputBytes> Snapshot;
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Lease;
		if (Sizes.SnapshotBytes != 0)
		{
			const auto SnapshotSchema = Command.Kind == ESpatialQueryCommand::ProviderResult
				? ESpatialQueryWireSchema::ProviderResult : ESpatialQueryWireSchema::Input;
			if (Snapshots.TryPublish(static_cast<std::uint32_t>(SnapshotSchema), ++SnapshotRevision,
				std::span{Snapshot}.first(Sizes.SnapshotBytes)) != ETransportStatus::Success
				|| Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success) { return false; }
		}
		FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, 0, SpatialStageId, CommandSchema,
			std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Send(const FSpatialCommandView& Command) noexcept
	{
		std::array<std::byte, InlineBytes> Payload;
		std::array<std::byte, InputBytes> Snapshot;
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
		if (Producer.TryRequest({Sequence + 1, 0, SpatialStageId, static_cast<std::uint32_t>(ESpatialWireSchema::Command),
			std::span{Payload}.first(Sizes.PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Receive(FSpatialCommandReply& Out) noexcept
	{
		FRequestReply Reply;
		return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeSpatialReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Receive(FSpatialQueryCommandReply& Out, std::vector<std::byte>* Chunk = nullptr) noexcept
	{
		FRequestReply Reply;
		if (Replies.TryReceive(Reply) != ETransportStatus::Success || Reply.Completion.Outcome != ERequestOutcome::Completed
			|| DecodeSpatialQueryReply(Reply.GetPayload(), Out) != ERuntimeStatus::Ready) { return false; }
		if (Chunk) { Chunk->assign(Out.Chunk.begin(), Out.Chunk.end()); }
		Out.Chunk = {}; return true;
	}
	bool Drain() noexcept
	{
		for (;;)
		{
			FRequestReply Reply;
			const auto Status = Replies.TryReceive(Reply);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success || Reply.Completion.Outcome != ERequestOutcome::Completed) { return false; }
			FSpatialQueryCommandReply Decoded;
			if (DecodeSpatialQueryReply(Reply.GetPayload(), Decoded) != ERuntimeStatus::Ready) { return false; }
			if (Decoded.Result.Status != ERuntimeStatus::Ready)
			{
				std::fprintf(stderr, "provider reply runtime=%u spatial=%u provider=%u\n", static_cast<unsigned>(Decoded.Result.Status),
					static_cast<unsigned>(Decoded.Result.Spatial), static_cast<unsigned>(Decoded.Result.Provider));
				return false;
			}
		}
	}
};

struct FPending
{
	FSpatialQueryCommandView Command;
	std::array<std::byte, InputBytes> Bytes;
	std::size_t Count = 0;
	std::uint64_t Due = 0;
	bool bUsed = false;
};
struct FProvider
{
	FOwnedMessageConsumer Consumer;
	FClient Ingress;
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	std::array<FPending, 4> Pending;
	std::vector<std::vector<std::byte>> Dispatches;
	std::uint32_t ProjectionCalls = 0, NavigationCalls = 0, RayCalls = 0;
	std::size_t LargestDispatch = 0, LargestResult = 0;
	bool bSilent = false;
	bool Service(std::uint64_t Tick) noexcept
	{
		if (!Ingress.Drain()) { return false; }
		for (auto& PendingValue : Pending)
		{
			if (PendingValue.bUsed && PendingValue.Due <= Tick)
			{
				PendingValue.Command.Result = std::span{PendingValue.Bytes}.first(PendingValue.Count);
				if (!Ingress.Send(PendingValue.Command)) { return false; }
				PendingValue.bUsed = false;
			}
		}
		if (bSilent) { return true; }
		for (;;)
		{
			FOwnedMessage Message;
			const auto Status = Consumer.TryReceive(Message);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success || Message.Header.Schema != ProviderSchema) { return false; }
			LargestDispatch = (std::max)(LargestDispatch, std::size_t(Message.PayloadBytes));
			Dispatches.emplace_back(Message.Payload.begin(), Message.Payload.begin() + Message.PayloadBytes);
			FSpatialLargeProviderScratch Scratch;
			FSpatialLargeProviderRequest Request;
			if (DecodeSpatialLargeProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), Scratch, Request) != ERuntimeStatus::Ready) { return false; }
			auto PendingValue = std::find_if(Pending.begin(), Pending.end(), [](const auto& Value) { return !Value.bUsed; });
			if (PendingValue == Pending.end()) { return false; }
			PendingValue->Command = {};
			PendingValue->Command.Kind = ESpatialQueryCommand::ProviderResult;
			PendingValue->Command.ProviderKey = Request.Key; PendingValue->Command.Capability = Request.Capability;
			PendingValue->Command.ProviderSchema = ResultSchema; PendingValue->Command.Revision = Request.Revision;
			PendingValue->Due = Tick + 2;
			if (Request.Kind == ESpatialProviderWork::QueryOriginProjection || Request.Kind == ESpatialProviderWork::QueryCandidateProjection)
			{
				FSpatialNavLocation Location;
				if (Nav.Project(Request.Revision, {Request.Origin.Position, Request.ProjectionDistance}, Location) != ESpatialStatus::Ready
					|| EncodeSpatialProjectionResult(Location, PendingValue->Bytes, PendingValue->Count) != ERuntimeStatus::Ready) { return false; }
				++ProjectionCalls;
			}
			else if (Request.Kind == ESpatialProviderWork::QueryNavigation)
			{
				if (Request.Exposure != FSpatialExposureKey{ExposureId, Revision} || Request.ExposureBytes.size() != FSpatialExposureCodec::MaxEncodedBytes) { return false; }
				FSpatialExposureLease Exposure;
				if (FSpatialExposureCodec::Load(Request.ExposureBytes, Exposure) != ESpatialStatus::Ready) { return false; }
				FSpatialPathContext Path{Request.Path, Exposure};
				std::array<FSpatialPathResult, SpatialQueryMaxDestinations> Results;
				const FSpatialReachabilityRequest Reachability{Request.Origin, Request.Destinations, Request.MaxCost, Request.MaxSearchNodes, Path};
				if (Nav.TestReachability(Request.Revision, Reachability, Results) != ESpatialStatus::Ready
					|| EncodeSpatialNavigationResults(std::span{Results}.first(Request.Destinations.size()), PendingValue->Bytes, PendingValue->Count) != ERuntimeStatus::Ready) { return false; }
				++NavigationCalls;
			}
			else if (Request.Kind == ESpatialProviderWork::QueryRays)
			{
				std::array<FSpatialRayHit, SpatialQueryMaxDispatchRays> Hits;
				FSpatialTicket Ticket;
				if (Physics.SubmitRays({Request.Revision, Request.Rays}, Ticket) != ESpatialStatus::Pending) { return false; }
				Physics.Finish();
				if (Physics.PollRays(Ticket, Hits).Status != ESpatialStatus::Ready
					|| EncodeSpatialQueryRayResults(std::span{Hits}.first(Request.Rays.size()), PendingValue->Bytes, PendingValue->Count) != ERuntimeStatus::Ready) { return false; }
				++RayCalls;
			}
			else { return false; }
			LargestResult = (std::max)(LargestResult, PendingValue->Count);
			PendingValue->bUsed = true;
		}
	}
};

struct FFixture
{
	FGate Gate;
	RuntimeSupport::TShared<FRuntimeInstance> Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	RuntimeSupport::TShared<FUnrelatedStage> Unrelated;
	FRuntimeOwner Owner;
	FRuntimeWorker Worker;
	FOwnedMessageLane Lane;
	FClient Client;
	FProvider Provider;
	FSpatialSourcePublisher SourcePublisher;
	FSpatialExposurePublisher ExposurePublisher;
	FSpatialExposureLease Exposure;
	std::uint64_t Tick = 0;
	bool bLive = false, bNative = false, bStarted = false;

	~FFixture()
	{
		if (bNative && bStarted)
		{
			static_cast<void>(Worker.RequestStop()); Gate.Cancel(); static_cast<void>(Worker.Join());
		}
		else if (!bNative && Runtime) { static_cast<void>(Runtime->Stop()); }
	}
	bool Prepare(bool Live = true, bool Native = true, bool Record = false) noexcept
	{
		bLive = Live; bNative = Native;
		Unrelated = RuntimeSupport::TryMakeShared<FUnrelatedStage>(bNative ? &Gate : nullptr);
		const FStageRegistration Stage{{99, 999, 1, 1, -100, EStageWorkClass::Background}, Unrelated};
		REQUIRE(Runtime && Unrelated && Runtime->Prepare(Config(), std::span{&Stage, 1}) == ERuntimeStatus::Ready
			&& Runtime->Start(Owner) == ERuntimeStatus::Ready);
		if (bLive)
		{
			REQUIRE(Client.Prepare(10) && Provider.Ingress.Prepare(20)
				&& Runtime->AttachRequestServer(Owner, std::move(Client.Reader), std::move(Client.Writer)) == ERuntimeStatus::Ready
				&& Runtime->AttachRequestServer(Owner, std::move(Provider.Ingress.Reader), std::move(Provider.Ingress.Writer)) == ERuntimeStatus::Ready);
		}
		REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready);
		if (bLive)
		{
			FOwnedMessageProducer Producer;
			REQUIRE(Lane.Prepare({2, MaxOwnedMessageBytes, 16ULL * 1024 * 1024}, {9, 99, 1}, {9, 20, 1}) == ETransportStatus::Success
				&& Lane.OpenRoles(Producer, Provider.Consumer) == ETransportStatus::Success);
			const FProviderDescriptor Descriptor{ProviderId, EProviderMode::ExternalAsync, Projection | Navigation | Rays,
				EProviderUnits::Metres, {20, 1, 1}, ProviderSchema, ResultSchema, 2};
			FSpatialProviderHandle Handle;
			REQUIRE(Runtime->AttachSpatialQueryProvider(Owner, Descriptor, std::move(Producer), Handle).Status == ERuntimeStatus::Ready
				&& Runtime->AcquireSpatialSourcePublisher(Owner, SourcePublisher) == ERuntimeStatus::Ready
				&& Runtime->AcquireSpatialExposurePublisher(Owner, ExposurePublisher) == ERuntimeStatus::Ready);
		}
		REQUIRE(!Record || Runtime->BeginSpatialRecording(Owner) == ERuntimeStatus::Ready);
		if (bLive)
		{
			REQUIRE(Provider.Nav.Publish(Revision) == ESpatialStatus::Ready);
			FSpatialNavLease Nav; FSpatialSourceKey Source;
			REQUIRE(Provider.Nav.AcquireTile(Revision, Nav) == ESpatialStatus::Ready
				&& SourcePublisher.TryPublish(Nav, Source) == ESpatialSourcePublicationStatus::Ready);
			FSpatialExposureGrid Grid{-32, -32, 1, 64, 64};
			std::array<FSpatialExposureCell, FSpatialExposureRaster::MaxCells> Cells;
			Cells.fill({0.5F, true});
			FSpatialExposureKey Key;
			REQUIRE(FSpatialExposureRaster::Build(Revision, Grid, Cells, Exposure) == ESpatialStatus::Ready
				&& ExposurePublisher.TryPublish(ExposureId, Exposure, Key) == ESpatialExposurePublicationStatus::Ready
				&& Key == FSpatialExposureKey{ExposureId, Revision});
			Provider.Physics.Publish(Revision);
		}
		return true;
	}
	bool Start() noexcept
	{
		bStarted = true;
		if (!bNative) { return Runtime->Resume(Owner) == ERuntimeStatus::Ready; }
		REQUIRE(Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready);
		Tick = 1; return Gate.Wait(Tick);
	}
	bool Advance(bool Service = true) noexcept
	{
		if (bLive && Service && !Provider.Service(Tick)) { return false; }
		if (bNative) { Gate.Release(Tick); ++Tick; return Gate.Wait(Tick); }
		FRuntimeAdvanceResult Out; ++Tick;
		return Runtime->StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.StageFailures == 0 && Out.AdmissionFailures == 0;
	}
	bool Call(FSpatialCommandView Command, FSpatialCommandReply& Reply) noexcept
	{
		return Client.Send(Command) && Advance() && Client.Receive(Reply);
	}
	bool Call(FSpatialQueryCommandView Command, FSpatialQueryCommandReply& Reply, std::vector<std::byte>* Chunk = nullptr) noexcept
	{
		return Client.Send(Command) && Advance() && Client.Receive(Reply, Chunk);
	}
	bool Stop() noexcept
	{
		if (!bNative) { return Runtime->Stop() == ERuntimeStatus::Ready; }
		REQUIRE(Worker.RequestStop() == ERuntimeWorkerStatus::Ready);
		Gate.Release(Tick);
		REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready && !Gate.Failed());
		bStarted = false; return true;
	}
};
struct FTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, InlineBytes> Request, Reply;
	std::array<std::byte, InputBytes> Input, Output;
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
	std::array<std::byte, MaxOwnedMessageBytes> Bytes;
	std::size_t Count = 0;
	FSpatialReplayDispatch View() const noexcept { return {Record, std::span{Bytes}.first(Count)}; }
};
struct FExposure
{
	FSpatialExposureKey Key;
	std::array<std::byte, FSpatialExposureCodec::MaxEncodedBytes> Bytes;
	std::size_t Count = 0;
	std::uint32_t StorageOrdinal = UINT32_MAX;
	FSpatialReplayExposure View() const noexcept { return {Key, std::span{Bytes}.first(Count), StorageOrdinal}; }
};

bool Replay(FFixture& Live) noexcept
{
	FSpatialReplaySetup Setup;
	REQUIRE(Live.Worker.ReadSpatialReplaySetup(Setup) == ERuntimeStatus::Ready
		&& Setup.ManifestCount == 1 && Setup.ExposureManifestCount == 2 && Setup.Providers == 1 && Setup.Links[0].bLarge);
	std::array<FSpatialSourceVisibility, 128> Visibility;
	std::size_t VisibilityCount = 0;
	REQUIRE(Live.Worker.CopySpatialSourceVisibility(Visibility, VisibilityCount) == ERuntimeStatus::Ready
		&& VisibilityCount != 0 && Visibility[VisibilityCount - 1].PublishedPrefix == 1
		&& Visibility[VisibilityCount - 1].PublishedExposurePrefix == 1);
	std::array<std::byte, InlineBytes> SourceBytes; FSpatialSourceKey SourceKey; std::size_t SourceCount = 0;
	REQUIRE(Live.Worker.CopySpatialSourceRevision(0, SourceBytes, SourceKey, SourceCount) == ERuntimeStatus::Ready && SourceKey.Revision == Revision);
	const FSpatialReplaySource Source{SourceKey, std::span{SourceBytes}.first(SourceCount)};
	std::array<FExposure, 2> Exposures;
	std::array<FSpatialReplayExposure, 2> ExposureViews;
	for (std::uint32_t Index = 0; Index < Exposures.size(); ++Index)
	{
		auto& Value = Exposures[Index];
		REQUIRE(Live.Worker.CopySpatialExposureRevision(Index, Value.Bytes, Value.Key, Value.Count, &Value.StorageOrdinal) == ERuntimeStatus::Ready
			&& Value.Key == FSpatialExposureKey{ExposureId + Index, Revision});
		ExposureViews[Index] = Value.View();
	}
	REQUIRE(Exposures[0].StorageOrdinal == UINT32_MAX && Exposures[1].StorageOrdinal == 0);
	std::vector<FDispatch> Dispatches;
	for (std::uint32_t Index = 0; Index < Setup.DispatchCount; ++Index)
	{
		FDispatch Value;
		REQUIRE(Live.Worker.CopySpatialDispatch(Index, Value.Bytes, Value.Record, Value.Count) == ERuntimeStatus::Ready);
		Dispatches.push_back(Value);
	}
	REQUIRE(Dispatches.size() == Live.Provider.Dispatches.size());
	std::vector<FSpatialReplayDispatch> DispatchViews;
	for (std::size_t Index = 0; Index < Dispatches.size(); ++Index)
	{
		REQUIRE(std::equal(Dispatches[Index].Bytes.begin(), Dispatches[Index].Bytes.begin() + Dispatches[Index].Count,
			Live.Provider.Dispatches[Index].begin(), Live.Provider.Dispatches[Index].end()));
		DispatchViews.push_back(Dispatches[Index].View());
	}
	std::vector<FTrace> Traces;
	for (std::uint64_t Peer : {10ULL, 20ULL})
	{
		for (std::uint32_t Index = 0; Index < TraceSlots; ++Index)
		{
			FTrace Value;
			const auto Status = Live.Worker.TryExtractAdmissionTrace(Peer, Value.Buffers(), Value.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready);
			Traces.push_back(Value);
		}
	}
	std::vector<FAdmissionReplayRecord> Records;
	std::size_t ResultSnapshots = 0;
	for (const auto& Value : Traces)
	{
		Records.push_back(Value.View());
		if (Value.Record.Key.Source == 20 && Value.Record.InputSnapshotBytes != 0) { ++ResultSnapshots; }
	}
	REQUIRE(ResultSnapshots != 0);
	std::vector<FAdmissionControlRecord> Controls;
	for (std::uint32_t Index = 0; Index < 16; ++Index)
	{
		FAdmissionControlRecord Value;
		const auto Status = Live.Worker.TryExtractAdmissionControl(Value);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready);
		Controls.push_back(Value);
	}
	REQUIRE(!Records.empty() && !Controls.empty());
	for (bool ExtraDispatch : {false, true})
	{
		FSpatialReplaySetup CandidateSetup = Setup;
		std::vector<FSpatialReplayDispatch> Expected = DispatchViews;
		if (ExtraDispatch)
		{
			REQUIRE(!Expected.empty() && Expected.back().Record.Tick <= Live.Tick);
			// A valid trailing duplicate is never emitted; only independent Spatial shutdown detects it.
			const auto Duplicate = Expected.back();
			Expected.push_back(Duplicate);
			++CandidateSetup.DispatchCount;
		}
		for (bool Native : {false, true})
		{
			FFixture Playback;
			REQUIRE(Playback.Prepare(false, Native)
				&& Playback.Runtime->PrepareSpatialReplay(Playback.Owner, CandidateSetup, std::span{&Source, 1},
					std::span{Visibility}.first(VisibilityCount), Expected, Records, Controls, ExposureViews) == ERuntimeStatus::Ready
				&& Playback.Start());
			while (Playback.Tick < Live.Tick) { REQUIRE(Playback.Advance()); }
			if (Native)
			{
				Playback.Gate.Release(Playback.Tick);
				const auto Joined = ObserveStopAndJoin(Playback.Worker, Playback.Gate,
					std::chrono::steady_clock::now() + std::chrono::seconds(5));
				if (Joined.JoinStatus == ERuntimeWorkerStatus::Ready) { Playback.bStarted = false; }
				REQUIRE(Joined.bStoppedObserved && Joined.JoinStatus == ERuntimeWorkerStatus::Ready && !Playback.Gate.Failed());
			}
			FRuntimeWorkerObservation WorkerObservation; FRuntimeObservation ManualObservation;
			REQUIRE(Native ? Playback.Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready
				: Playback.Runtime->TryObserve(ManualObservation) == ERuntimeStatus::Ready);
			const auto& Observation = Native ? WorkerObservation.Runtime : ManualObservation;
			REQUIRE(Observation.Admission.ReplayMismatches == 0 && Observation.Lifecycle == ERuntimeLifecycle::Stopped);
			FStageObservation Stage;
			REQUIRE(Native ? Playback.Worker.ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready
				: Playback.Runtime->ReadStageObservation(Playback.Owner, SpatialStageId, Stage) == ERuntimeStatus::Ready);
			REQUIRE(Stage.FailureCount == 0 && Observation.Stop.AdmissionStatus == ERuntimeStatus::Ready);
			if (ExtraDispatch)
			{
				REQUIRE(Observation.Stop.FailureCount == 1 && Observation.Stop.FirstFailure == ERuntimeStatus::InvalidReplay
					&& Observation.Stop.FirstStageId == SpatialStageId && Stage.LastStopStatus == ERuntimeStatus::InvalidReplay);
				REQUIRE(Native ? WorkerObservation.LastDecision.Advance.FirstFailure == ERuntimeStatus::StageShutdownFailure
					: Playback.Runtime->Stop() == ERuntimeStatus::StageShutdownFailure);
			}
			else
			{
				REQUIRE(Observation.Stop.FailureCount == 0 && Observation.Stop.FirstFailure == ERuntimeStatus::Ready
					&& Stage.LastStopStatus == ERuntimeStatus::Ready);
			}
			REQUIRE(Playback.Unrelated->Hash == Live.Unrelated->Hash);
		}
	}
	return true;
}

bool CaptureArtifact(FFixture& Fixture, std::uint64_t Incarnation, std::vector<std::byte>& Artifact) noexcept
{
	FSpatialQueryCommandView Command; Command.Incarnation = Incarnation;
	FSpatialQueryCommandReply Reply;
	Command.Kind = ESpatialQueryCommand::PinResult;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready && Reply.Pin.Generation != 0);
	const auto Pin = Reply.Pin.Generation;
	Command.Kind = ESpatialQueryCommand::Release;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	Command.Kind = ESpatialQueryCommand::ReadChunk; Command.Pin = Pin; Command.Length = SpatialQueryMaxChunkBytes;
	REQUIRE(Fixture.Call(Command, Reply, &Artifact) && Reply.Result.Status == ERuntimeStatus::Ready && Reply.TotalBytes != 0);
	const auto Total = Reply.TotalBytes;
	while (Artifact.size() < Total)
	{
		Command.Offset = static_cast<std::uint32_t>(Artifact.size());
		std::vector<std::byte> Chunk;
		REQUIRE(Fixture.Call(Command, Reply, &Chunk) && Reply.Result.Status == ERuntimeStatus::Ready && !Chunk.empty());
		Artifact.insert(Artifact.end(), Chunk.begin(), Chunk.end());
	}
	Command.Kind = ESpatialQueryCommand::ReleasePin;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	return Artifact.size() == Total;
}

bool Pipeline() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(true, true, true) && Fixture.Client.Send(Query(1)) && Fixture.Start());
	FSpatialQueryCommandReply Reply;
	REQUIRE(Fixture.Client.Receive(Reply) && Reply.Result.Status == ERuntimeStatus::Ready && Reply.Query.Incarnation != 0);
	const auto Incarnation = Reply.Query.Incarnation;
	FSpatialQueryCommandView Command; Command.Kind = ESpatialQueryCommand::Read; Command.Incarnation = Incarnation;
	bool bReady = false;
	for (std::uint32_t Index = 0; Index < 100; ++Index)
	{
		REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
		if (Reply.Query.Status == ESpatialStatus::Ready) { bReady = true; break; }
		if (Reply.Query.Status != ESpatialStatus::Pending)
		{
			std::fprintf(stderr, "query status=%u runtime=%u provider=%u projections=%u nav=%u rays=%u largest=%zu result=%zu tick=%llu\n",
				static_cast<unsigned>(Reply.Query.Status), static_cast<unsigned>(Reply.Result.Status), static_cast<unsigned>(Reply.Result.Provider),
				Fixture.Provider.ProjectionCalls, Fixture.Provider.NavigationCalls, Fixture.Provider.RayCalls, Fixture.Provider.LargestDispatch,
				Fixture.Provider.LargestResult, static_cast<unsigned long long>(Fixture.Tick));
		}
		REQUIRE(Reply.Query.Status == ESpatialStatus::Pending);
	}
	REQUIRE(bReady && Fixture.Provider.ProjectionCalls > 1 && Fixture.Provider.NavigationCalls != 0
		&& Fixture.Provider.RayCalls != 0 && Fixture.Provider.LargestDispatch > 20558);
	REQUIRE(Reply.Query.Exposure == FSpatialExposureKey{ExposureId, Revision} && Reply.Query.Revision == Revision);
	std::vector<std::byte> Artifact;
	REQUIRE(CaptureArtifact(Fixture, Incarnation, Artifact));
	FSpatialQueryArtifactScratch Scratch; FSpatialQueryArtifactView View;
	REQUIRE(DecodeSpatialQueryArtifact(Artifact, Scratch, View) == ERuntimeStatus::Ready && View.Revision == Revision
		&& View.Exposure == FSpatialExposureKey{ExposureId, Revision} && View.DefinitionId == 701
		&& View.DefinitionKind == ESpatialQueryDefinitionKind::Ordinary
		&& View.DefinitionRevision != 0 && View.Rows.size() == 1 && View.Stats.NavSearches != 0
		&& View.Rows[0].Key.Source == ESpatialQuerySource::NavRing && View.Rows[0].Key.Point.Sample == 0
		&& View.Rows[0].Score == 0.5 && !View.Candidates.empty() && !View.Rays.empty());
	FSpatialExposureKey NeverVisible;
	REQUIRE(Fixture.ExposurePublisher.TryPublish(ExposureId + 1, Fixture.Exposure, NeverVisible) == ESpatialExposurePublicationStatus::Ready
		&& Fixture.Stop() && Fixture.Unrelated->Hash == ExpectedHash(Fixture.Tick));
	FStageObservation Stage;
	REQUIRE(Fixture.Worker.ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready && Stage.FailureCount == 0);
	std::printf("query worker: dispatch=%zu result=%zu artifact=%zu ticks=%llu\n", Fixture.Provider.LargestDispatch,
		Fixture.Provider.LargestResult, Artifact.size(), static_cast<unsigned long long>(Fixture.Tick));
	return Replay(Fixture);
}

bool Overwatch() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(true, true, true));
	FSpatialCommandView TileCommand;
	TileCommand.Kind = ESpatialCommand::Register; TileCommand.Tile = Revision.Key; TileCommand.Revision = Revision;
	REQUIRE(Fixture.Client.Send(TileCommand) && Fixture.Start());
	FSpatialCommandReply TileReply;
	REQUIRE(Fixture.Client.Receive(TileReply) && TileReply.Result.Status == ERuntimeStatus::Ready && TileReply.Tile.Incarnation != 0);
	const auto TileIncarnation = TileReply.Tile.Incarnation;
	const FSpatialTerrainGrid Grid{-3.5, 1, 1, 2, 3, 1};
	const std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {4, true}, {0, true}}};
	TileCommand.Kind = ESpatialCommand::QueueTerrain; TileCommand.Incarnation = TileIncarnation;
	TileCommand.Grid = Grid; TileCommand.Samples = Heights;
	REQUIRE(Fixture.Call(TileCommand, TileReply) && TileReply.Result.Status == ERuntimeStatus::Ready);
	TileCommand.Kind = ESpatialCommand::ReadTile;
	REQUIRE(Fixture.Call(TileCommand, TileReply) && TileReply.Tile.TerrainRevision == Revision
		&& !TileReply.Tile.CoverRevision.IsValid());

	FSpatialOverwatchDefinition Typed;
	Typed.Id = 0; Typed.RayLimit = 0; Typed.EyeHeight = 1; Typed.Radius = 3;
	Typed.MaxPathCost = 0; Typed.MinVisibleFraction = 1; Typed.ResultLimit = 1;
	const std::array<FSpatialObservationSample, 2> Samples{{{{-1, 1.5, 1}, 1}, {{-1, 1.5, 1}, 2}}};
	auto Submit = Query(1);
	Submit.Query.Source = ESpatialQueryInputSource::Tile;
	Submit.Query.Tile = Revision.Key; Submit.Query.TileIncarnation = TileIncarnation;
	Submit.Query.Origin = {{-1, 1.5, 0}, 2}; Submit.Query.bProjectOrigin = false;
	Submit.Query.Overwatch = FSpatialRuntimeOverwatch{Typed, Samples};
	Submit.Query.Definition = {};
	Submit.Query.Definition.Weights.Coverage = (std::numeric_limits<double>::quiet_NaN)();
	Submit.Query.Target = {(std::numeric_limits<double>::quiet_NaN)(), (std::numeric_limits<double>::infinity)(), 0};
	Submit.Query.TargetObstacle = 99;
	// Typed serialization owns the ignored ordinary-field normalization before admission.
	std::array<std::byte, InlineBytes> Payload;
	std::array<std::byte, InputBytes> Input;
	FSpatialCommandSizes Sizes;
	FSpatialQueryCommandScratch CommandScratch; FSpatialQueryCommandView Canonical;
	REQUIRE(EncodeSpatialQueryCommand(Submit, Payload, Input, Sizes) == ERuntimeStatus::Ready
		&& DecodeSpatialQueryCommand(std::span{Payload}.first(Sizes.PayloadBytes), std::span{Input}.first(Sizes.SnapshotBytes),
			CommandScratch, Canonical) == ERuntimeStatus::Ready
		&& Canonical.Query.Definition.IsValid() && Canonical.Query.Target == FSpatialPoint{} && Canonical.Query.TargetObstacle == 0
		&& Canonical.Query.Overwatch && Canonical.Query.Overwatch->Definition.Id == 0 && Canonical.Query.Overwatch->Definition.RayLimit == 0);
	FSpatialQueryCommandReply Reply;
	REQUIRE(Fixture.Call(Canonical, Reply) && Reply.Result.Status == ERuntimeStatus::Ready && Reply.Query.Incarnation != 0);
	const auto Incarnation = Reply.Query.Incarnation;
	FSpatialQueryCommandView Read; Read.Kind = ESpatialQueryCommand::Read; Read.Incarnation = Incarnation;
	bool bReady = false;
	for (std::uint32_t Index = 0; Index < 100; ++Index)
	{
		REQUIRE(Fixture.Call(Read, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
		if (Reply.Query.Status == ESpatialStatus::Ready) { bReady = true; break; }
		REQUIRE(Reply.Query.Status == ESpatialStatus::Pending);
	}
	REQUIRE(bReady && Reply.Query.TerrainRevision == Revision && Fixture.Provider.RayCalls == 0
		&& Fixture.Provider.Physics.GetSubmissionCount() == 0);
	std::vector<std::byte> Artifact;
	REQUIRE(CaptureArtifact(Fixture, Incarnation, Artifact));
	FSpatialOverwatchDefinitionValue Definition;
	REQUIRE(FSpatialOverwatchDefinitionCodec::Cook(Typed, Definition) == ESpatialStatus::Ready && Definition.Bytes.size() == 62);
	FSpatialQueryArtifactScratch Scratch; FSpatialQueryArtifactView View;
	REQUIRE(DecodeSpatialQueryArtifact(Artifact, Scratch, View) == ERuntimeStatus::Ready
		&& View.DefinitionKind == ESpatialQueryDefinitionKind::Overwatch && View.DefinitionId == 0
		&& View.DefinitionRevision == Definition.Revision && View.Revision == Revision && View.TerrainRevision == Revision
		&& View.Rows.size() == 1 && View.Rows[0].VisibleFraction == 1 && View.Rows[0].Location.Position == FSpatialPoint{-1, 1.5, 0}
		&& View.Rows[0].Eye == FSpatialPoint{-1, 1.5, 1} && View.Stats.RaysSubmitted == 0 && View.Rays.empty());
	const auto Selected = std::find_if(View.Candidates.begin(), View.Candidates.end(),
		[&](const auto& Candidate) { return Candidate.Key == View.Rows[0].Key; });
	REQUIRE(Selected != View.Candidates.end() && Selected->CoincidentSampleMask == 3);
	FSpatialExposureKey NeverVisible;
	REQUIRE(Fixture.ExposurePublisher.TryPublish(ExposureId + 1, Fixture.Exposure, NeverVisible) == ESpatialExposurePublicationStatus::Ready
		&& Fixture.Stop() && Fixture.Unrelated->Hash == ExpectedHash(Fixture.Tick));
	FStageObservation Stage;
	REQUIRE(Fixture.Worker.ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready
		&& Stage.FailureCount == 0 && Stage.LastStopStatus == ERuntimeStatus::Ready);
	std::printf("typed overwatch: definition=62 hash=%016llx id=0 rays=%u artifact=%zu candidates=%zu mask=%u\n",
		static_cast<unsigned long long>(Definition.Revision), Fixture.Provider.RayCalls, Artifact.size(),
		View.Candidates.size(), static_cast<unsigned>(Selected->CoincidentSampleMask));
	return Replay(Fixture);
}

bool Cleanup() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare(false, true) && Fixture.Start() && Fixture.Gate.IsParked(1));
	// An immediate deadline deterministically exercises failure cleanup while a non-replay worker is parked.
	const auto Joined = ObserveStopAndJoin(Fixture.Worker, Fixture.Gate, std::chrono::steady_clock::now());
	if (Joined.JoinStatus == ERuntimeWorkerStatus::Ready) { Fixture.bStarted = false; }
	REQUIRE(!Joined.bStoppedObserved && Joined.JoinStatus == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Observation;
	REQUIRE(Fixture.Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.bJoined
		&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Clock.Tick == 1);
	FStageObservation Stage;
	REQUIRE(Fixture.Worker.ReadStageObservation(99, Stage) == ERuntimeStatus::Ready
		&& Stage.ExecutionCount == 1 && Fixture.Unrelated->Hash == ExpectedHash(1));
	return true;
}

bool Silent() noexcept
{
	FFixture Fixture;
	REQUIRE(Fixture.Prepare() && Fixture.Client.Send(Query(1)) && Fixture.Client.Send(Query(2)) && Fixture.Start());
	Fixture.Provider.bSilent = true;
	FSpatialQueryCommandReply First, Second, Reply;
	REQUIRE(Fixture.Client.Receive(First) && Fixture.Client.Receive(Second)
		&& First.Query.Incarnation != Second.Query.Incarnation && First.Query.Incarnation != 0);
	REQUIRE(Fixture.Advance());
	FSpatialQueryCommandView Command; Command.Kind = ESpatialQueryCommand::Cancel; Command.Incarnation = First.Query.Incarnation;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Result.Status == ERuntimeStatus::Ready);
	Command.Kind = ESpatialQueryCommand::Read; Command.Incarnation = First.Query.Incarnation;
	REQUIRE(Fixture.Call(Command, Reply) && Reply.Query.Status == ESpatialStatus::Cancelled);
	REQUIRE(Fixture.Client.Send(Query(3)) && Fixture.Advance() && Fixture.Client.Receive(Reply));
	for (std::uint32_t Index = 0; Index < 3; ++Index) { REQUIRE(Fixture.Advance()); }
	REQUIRE(Fixture.Stop() && Fixture.Unrelated->Hash == ExpectedHash(Fixture.Tick));
	FStageObservation Stage;
	REQUIRE(Fixture.Worker.ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready && Stage.FailureCount == 0);
	FOwnedMessage Held, Other;
	REQUIRE(Fixture.Provider.Consumer.TryReceive(Held) == ETransportStatus::Success
		&& Fixture.Provider.Consumer.TryReceive(Other) == ETransportStatus::Success);
	FSpatialLargeProviderScratch Scratch; FSpatialLargeProviderRequest A, B;
	REQUIRE(DecodeSpatialLargeProviderRequest(std::span{Held.Payload}.first(Held.PayloadBytes), Scratch, A) == ERuntimeStatus::Ready);
	const auto FirstKey = A.Key;
	REQUIRE(DecodeSpatialLargeProviderRequest(std::span{Other.Payload}.first(Other.PayloadBytes), Scratch, B) == ERuntimeStatus::Ready
		&& FirstKey != B.Key);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	return (Case == "pipeline" ? Pipeline() : Case == "silent" ? Silent() : Case == "overwatch" ? Overwatch() : Case == "cleanup" ? Cleanup() : false) ? 0 : 1;
}
