#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "Foliage/Bake/FoliageCook.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimeWorker.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "../Vision/Fixtures/VisionScene.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
FRuntimeConfig VisionIntegrationConfig()
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 1; Config.StageBudget = 0; Config.MaxStageDependencies = 0;
	Config.MaxStageOutputBytes = 65536; Config.MaxReservedBytes = 128ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 3; Config.Admission.MaxPendingPerStream = 8;
	Config.Admission.IntakePerStream = 8; Config.Admission.StageAdmissionsPerStream = 8;
	Config.Admission.MaxSnapshotBytes = 32768; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Admission.TraceRecordsPerStream = 16; Config.Admission.MaxReplayRecords = 48;
	auto& V = Config.Vision; V.bEnabled = true;
	V.Profile.Limits = {1, 1, 1, 4, 8, 0, 2, 1, 1024 * 1024};
	V.Profile.NearCandidates = 1; V.Profile.FarCandidates = 1;
	V.Profile.PointWeights.fill(0); V.Profile.PointWeights[0] = 1;
	V.Profile.MinimumHoldUs = 0; V.Profile.Hysteresis = 0; V.Profile.Thresholds = {0, .001, .002, .003, .004};
	V.MaxDispatchRecords = 32; V.MaxDispatchBytes = 65536;
	return Config;
}
bool VisionIntegrationStep(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Count = 1)
{
	FRuntimeAdvanceResult Result;
	return Runtime.StepTicks(Owner, Count, Result) == ERuntimeStatus::Ready
		&& Result.FirstFailure == ERuntimeStatus::Ready && Result.Steps == Count;
}
struct FVisionIntegrationPort
{
	FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FRequestReply Reply;
	FSnapshotStore Snapshots; std::uint64_t Sequence = 0, SnapshotRevision = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id, std::uint32_t TraceRecords = 16)
	{
		FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.MaxSnapshotBytes = 32768; Limits.InputSnapshotClones = 0; Limits.TraceRecords = TraceRecords;
		FRequestReader Reader; FReplyWriter Writer;
		return Channel.Prepare(Limits, {80, Id, 0}, {80, Id, 1}, {80, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare({4, 32768, 32, 1024 * 1024}) == ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint32_t Schema, std::span<const std::byte> Bytes, std::uint64_t Target = 0, const FSnapshotLease* Input = nullptr, std::uint64_t Route = VisionStageId)
	{
		FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, Target, Route, Schema, Bytes}, Input, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Send(const FVisionCommandView& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, 4096> Bytes; std::array<std::byte, 32768> Snapshot;
		std::size_t Written = 0, SnapshotBytes = 0;
		if (EncodeVisionCommand(Command, Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Input;
		if (SnapshotBytes && (Snapshots.TryPublish(VisionCommandSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Input) != ETransportStatus::Success)) { return false; }
		return Send(VisionCommandSchema, std::span{Bytes}.first(Written), Target, Input.IsValid() ? &Input : nullptr);
	}
	bool Send(const FHearingCommandView& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
		return EncodeHearingCommand(Command, Bytes, Written) == ERuntimeStatus::Ready
			&& Send(HearingCommandSchema, std::span{Bytes}.first(Written), Target, nullptr, HearingStageId);
	}
	bool Send(const FStimulusCommandView& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, 4096> Bytes; std::array<std::byte, 32768> Snapshot;
		std::size_t Written = 0, SnapshotBytes = 0;
		if (EncodeStimulusCommand(Command, Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Input;
		if (SnapshotBytes && (Snapshots.TryPublish(StimulusCommandSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Input) != ETransportStatus::Success)) { return false; }
		return Send(StimulusCommandSchema, std::span{Bytes}.first(Written), Target, Input.IsValid() ? &Input : nullptr, StimulusStageId);
	}
	bool Receive(FVisionCommandReply& Out)
	{
		return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeVisionReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Drain()
	{
		for (unsigned Index = 0; Index < 8; ++Index)
		{
			const auto Status = Replies.TryReceive(Reply);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success || Reply.Completion.Outcome != ERequestOutcome::Completed) { return false; }
		}
		return false;
	}
};
struct FVisionIntegrationProvider
{
	FOwnedMessageLane Lane; FOwnedMessageProducer Outbound; FOwnedMessageConsumer Consumer;
	FVisionIntegrationPort Input; FProviderDescriptor Descriptor; FProviderDataLease Context; FVisionProviderHandle Handle;
	std::uint64_t Dispatches = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, bool bMedia = false, bool bAttach = true, std::uint32_t TraceRecords = 16)
	{
		const std::uint64_t Id = bMedia ? 30 : 20;
		Descriptor = {Id, EProviderMode::ExternalAsync, bMedia ? 2ULL : 1ULL, EProviderUnits::Metres,
			{Id, 1, Id}, bMedia ? VisionMediaRequestSchema : VisionSolidRequestSchema,
			bMedia ? VisionMediaResultSchema : VisionSolidResultSchema, 4};
		const std::array<std::byte, 2> Revision{std::byte{1}, std::byte{static_cast<unsigned char>(Id)}};
		return Input.Prepare(Runtime, Owner, Id, TraceRecords)
			&& Lane.Prepare({4, 32768, 1024 * 1024}, {80, 99, 1}, {80, Id, 1}) == ETransportStatus::Success
			&& Lane.OpenRoles(Outbound, Consumer) == ETransportStatus::Success
			&& FProviderData::Prepare(VisionProviderContextSchema, Revision, {}, Context) == EProviderStatus::Ready
			&& (!bAttach || Runtime.AttachVisionProvider(Owner, Descriptor, Context, std::move(Outbound), Handle) == ERuntimeStatus::Ready);
	}
	bool Pump(bool bReply = true)
	{
		FOwnedMessage Message;
		for (unsigned Batch = 0; Batch < 8; ++Batch)
		{
			const auto Status = Consumer.TryReceive(Message);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success) { return false; }
			++Dispatches;
			if (!bReply) { continue; }
			std::array<Vision::FVisionRayRequest, 128> Rays;
			std::array<Foliage::FTransmittanceQuery, 128> Queries;
			std::array<Vision::FVisionRayResult, 128> Solid;
			std::array<Foliage::FTransmittanceResult, 128> Media;
			FVisionProviderRequestView Request;
			if (DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), {Rays, Queries, Solid, Media}, Request) != ERuntimeStatus::Ready) { return false; }
			FVisionProviderResultView Result; Result.Key = Request.Record.Key; Result.Capability = Request.Record.Capability;
			Result.Schema = Descriptor.ResultSchema; Result.Outcome = EProviderStatus::Ready; Result.ContextRevision = Context->GetRevision();
			if (Descriptor.Capabilities == 1)
			{
				for (std::size_t Index = 0; Index < Request.Solid.size(); ++Index)
				{
					Solid[Index] = {Request.Solid[Index].Sequence, Vision::Tests::FVisionScene::Trace(Request.Solid[Index], {}), 1.0};
				}
				Result.Solid = std::span{Solid}.first(Request.Solid.size());
			}
			else
			{
				for (std::size_t Index = 0; Index < Request.Media.size(); ++Index)
				{
					Media[Index].Revision = Request.Media[Index].Revision; Media[Index].Sequence = Request.Media[Index].Sequence;
					Media[Index].Status = Foliage::ETransmittanceStatus::Exact;
					Media[Index].Transmittance = 1.0; Media[Index].OpticalDepth = 0.0;
				}
				Result.Media = std::span{Media}.first(Request.Media.size());
			}
			std::array<std::byte, 8192> Bytes; std::size_t Written = 0;
			if (EncodeVisionProviderResult(Result, Bytes, Written) != ERuntimeStatus::Ready) { return false; }
			if (Written <= 4096)
			{
				if (!Input.Send(Descriptor.ResultSchema, std::span{Bytes}.first(Written))) { return false; }
			}
			else
			{
				FSnapshotLease Lease;
				if (Input.Snapshots.TryPublish(Descriptor.ResultSchema, ++Input.SnapshotRevision, std::span{Bytes}.first(Written)) != ETransportStatus::Success
					|| Input.Snapshots.TryAcquireLatest(Lease) != ETransportStatus::Success || !Input.Send(Descriptor.ResultSchema, {}, 0, &Lease)) { return false; }
			}
		}
		return false;
	}
};
struct FVisionIntegrationPose
{
	Vision::FVisionCandidateRef Candidate{{2, 1}, 0, Vision::EVisionPrefilter::Unknown};
	Vision::FVisionObserver Observer; Vision::FVisionTarget Target;
	FVisionIntegrationPose()
	{
		Observer.Entity = {1, 1}; Observer.Audience = 77; Observer.Nearby = std::span{&Candidate, 1};
		Target.Entity = Candidate.Expected; Target.Points[0] = {5, 0, 0};
	}
	FVisionCommandView Command(std::uint64_t Tick = 1, bool bMedia = false)
	{
		FVisionCommandView Command; Command.Kind = EVisionCommand::SubmitFrame;
		Command.Frame.Sequence = Tick; Command.Frame.SampleTick = Tick; Command.Frame.SolidProvider = 20;
		Command.Frame.Observers = std::span{&Observer, 1}; Command.Frame.Targets = std::span{&Target, 1};
		if (bMedia) { Command.Frame.Mode = EVisionBackendMode::SolidAndMedia; Command.Frame.MediaProvider = 30; Command.Frame.SceneRevision = 7; }
		return Command;
	}
};
bool VisionIntegrationConfigChecks()
{
	auto Defaults = FRuntimeConfig{}; Defaults.Vision.bEnabled = true; Defaults.MaxStageOutputBytes = 65536;
	FRuntimeCapacity DefaultCapacity;
	REQUIRE(FRuntimeInstance::Measure(Defaults, DefaultCapacity) == ERuntimeStatus::Ready);
	FRuntimeInstance DefaultRuntime; REQUIRE(DefaultRuntime.Prepare(Defaults) == ERuntimeStatus::Ready);
	auto Config = VisionIntegrationConfig(); FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(Config, Capacity) == ERuntimeStatus::Ready && Capacity.VisionBytes && !Capacity.FoliageBytes);
	std::printf("Vision default Reserved=%llu Vision=%llu; small Reserved=%llu Vision=%llu\n", static_cast<unsigned long long>(DefaultCapacity.ReservedBytes), static_cast<unsigned long long>(DefaultCapacity.VisionBytes), static_cast<unsigned long long>(Capacity.ReservedBytes), static_cast<unsigned long long>(Capacity.VisionBytes));
	Config.MaxReservedBytes = Capacity.ReservedBytes;
	FRuntimeCapacity Sentinel; Sentinel.ReservedBytes = 987;
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel) == ERuntimeStatus::Ready && Sentinel == Capacity);
	--Config.MaxReservedBytes; Sentinel.ReservedBytes = 987;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel) == ERuntimeStatus::CapacityExceeded && Sentinel.ReservedBytes == 987);
	for (unsigned Case = 0; Case < 6; ++Case)
	{
		auto Invalid = VisionIntegrationConfig();
		switch (Case)
		{
			case 0: Invalid.MaxStageOutputBytes = 65535; break;
			case 1: Invalid.Admission.MaxSnapshotBytes = 32767; break;
			case 2: Invalid.MaxStages = 0; break;
			case 3: Invalid.Vision.MaxSourceDomains = 2; break;
			case 4: Invalid.Vision.MediaSupport = EVisionMediaSupport::LocalOrExternal; break;
			case 5: Invalid.StageBudget = UINT32_MAX; break;
		}
		Sentinel.ReservedBytes = 987;
		REQUIRE(FRuntimeInstance::Measure(Invalid, Sentinel) != ERuntimeStatus::Ready && Sentinel.ReservedBytes == 987);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool VisionIntegrationFaults()
{
	const auto Config = VisionIntegrationConfig(); std::uint64_t Sites = 0;
	{
		FRuntimeInstance Runtime; const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready); Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(Sites);
	for (std::uint64_t Index = 0; Index < Sites; ++Index)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare({}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::AllocationFailure);
		FRuntimeObservation Observation; REQUIRE(Runtime.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped);
	}
	return true;
}
bool VisionIntegrationRoleBudget()
{
	FOwnedMessageLane Probe; FOwnedMessageLaneDescription Description;
	REQUIRE(Probe.Prepare({4, 32768, 1024 * 1024}, {80, 99, 1}, {80, 20, 1}) == ETransportStatus::Success
		&& Probe.Describe(Description) == ETransportStatus::Success);
	for (bool bExact : {false, true})
	{
		auto Config = VisionIntegrationConfig(); FRuntimeCapacity Base;
		REQUIRE(FRuntimeInstance::Measure(Config, Base) == ERuntimeStatus::Ready);
		Config.MaxReservedBytes = Base.ReservedBytes + Description.RetainedStorageBytes - (bExact ? 0 : 1);
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationProvider Provider;
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Provider.Prepare(Runtime, Owner, false, false));
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		const auto Handle = Provider.Handle; const auto Context = Provider.Context;
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		const auto Status = Runtime.AttachVisionProvider(Owner, Provider.Descriptor, Provider.Context, std::move(Provider.Outbound), Provider.Handle);
		REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Provider.Context.get() == Context.get()
			&& Runtime.TryObserve(After) == ERuntimeStatus::Ready);
		if (bExact) { REQUIRE(Status == ERuntimeStatus::Ready && Provider.Handle != Handle); }
		else
		{
			FOwnedMessageLaneDescription Unmoved;
			REQUIRE(Status == ERuntimeStatus::CapacityExceeded && Provider.Handle == Handle
				&& Provider.Outbound.Describe(Unmoved) == ETransportStatus::Success && !Provider.Outbound.HasPublished()
				&& Before.Capacity == After.Capacity);
		}
		REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	}
	return true;
}
bool VisionIntegrationPipeline(bool bMedia)
{
	auto Config = VisionIntegrationConfig();
	if (bMedia) { Config.Vision.MediaSupport = EVisionMediaSupport::ExternalOnly; }
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FVisionIntegrationPort Source; FVisionIntegrationProvider Solid, Media;
	REQUIRE(Source.Prepare(Runtime, Owner, 10) && Solid.Prepare(Runtime, Owner));
	if (bMedia) { REQUIRE(Media.Prepare(Runtime, Owner, true)); }
	FVisionIntegrationPose Pose; FVisionCommandReply Reply;
	REQUIRE(Source.Send(Pose.Command(1, bMedia), 1) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply)
		&& Reply.Disposition == EVisionDisposition::Ready && Solid.Dispatches == 0);
	REQUIRE(Solid.Pump() && Solid.Dispatches == 1);
	if (bMedia) { REQUIRE(Media.Pump() && Media.Dispatches == 1); }
	REQUIRE(VisionIntegrationStep(Runtime, Owner) && Solid.Input.Drain());
	if (bMedia) { REQUIRE(Media.Input.Drain()); }
	REQUIRE(VisionIntegrationStep(Runtime, Owner));
	std::array<std::byte, 65536> Bytes; FStagePublication Publication;
	REQUIRE(Runtime.CopyStagePublication(Owner, VisionStageId, Bytes, Publication) == ERuntimeStatus::Ready);
	std::array<Vision::FVisionObservation, 1> Observations; std::array<Vision::FVisionTransition, 16> Transitions;
	FRuntimeVisionOutputView Output;
	REQUIRE(DecodeVisionOutput(std::span{Bytes}.first(Publication.ByteCount), {Observations, Transitions}, Output) == ERuntimeStatus::Ready);
	REQUIRE(Output.Tick == 3 && Output.SampleTick == 1 && Output.Owner == FAgentSourceKey{10, 1, 10}
		&& Output.Observations.size() == 1 && Output.Observations[0].bHasFreshVisibility && Output.Observations[0].LastVisibleUs == 14285
		&& Output.Observations[0].PositionEstimate && Output.Observations[0].PositionEstimate->SampleUs == 14285
		&& Output.Observations[0].PositionEstimate->PositionM.X == 5
		&& std::ranges::equal(Output.SolidContextRevision, Solid.Context->GetRevision()));
	REQUIRE(VisionIntegrationStep(Runtime, Owner, 3) && Solid.Pump() && Solid.Dispatches == 1);
	auto Stale = Pose.Command(7, bMedia); Stale.Frame.SampleTick = 1;
	REQUIRE(Source.Send(Stale, 7) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply) && Reply.Disposition == EVisionDisposition::StaleFrame);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
struct FVisionIntegrationTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request{}, Reply{};
	std::array<std::byte, 32768> Input{}, Snapshot{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};
struct FVisionIntegrationFrame
{
	std::array<std::byte, 65536> Bytes;
	FStagePublication Publication;
};
class FVisionIntegrationObserver final : public IRuntimeStage
{
public:
	std::array<FVisionIntegrationFrame, 8> Frames;
	std::size_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		FStageReadView Read;
		if (Count == Frames.size() || Context.Read(VisionStageId, Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick()
			|| Read.Bytes.size() > Frames[Count].Bytes.size()) { return ERuntimeStatus::InvalidTransition; }
		auto& Frame = Frames[Count++]; Frame.Publication = Read.Publication;
		std::copy(Read.Bytes.begin(), Read.Bytes.end(), Frame.Bytes.begin()); return ERuntimeStatus::Ready;
	}
};
struct FVisionIntegrationCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FVisionIntegrationTrace, 12> Trace;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::array<FAdmissionReplayRecord, 12> Inputs;
	std::array<FVisionReplayDispatch, 8> Dispatches;
	std::array<std::array<std::byte, 32768>, 8> DispatchBytes;
	std::array<FVisionIntegrationFrame, 8> Frames;
	std::size_t InputCount = 0, ControlCount = 0;
};
bool VisionIntegrationHot()
{
	auto Config = VisionIntegrationConfig(); Config.Admission.TraceRecordsPerStream = 0; Config.Admission.MaxReplayRecords = 0;
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationPort Source; FVisionIntegrationProvider Solid;
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Source.Prepare(Runtime, Owner, 10, 0) && Solid.Prepare(Runtime, Owner, false, true, 0));
	FVisionIntegrationPose Pose; FVisionCommandReply Reply;
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts(); bool Good = true; std::size_t Heap = 1;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0); AITransport::Tests::AllocationProbe::Begin();
		for (std::uint64_t Tick = 1; Tick <= 3300 && Good; Tick += 3)
		{
			Good = Source.Send(Pose.Command(Tick), Tick) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply)
				&& Reply.Disposition == EVisionDisposition::Ready && Solid.Pump() && VisionIntegrationStep(Runtime, Owner)
				&& Solid.Input.Drain() && VisionIntegrationStep(Runtime, Owner);
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && Solid.Dispatches > 100
		&& Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool VisionIntegrationLifecycle()
{
	auto Config = VisionIntegrationConfig(); Config.Admission.MaxStreams = 4;
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationPort Source, Other; FVisionIntegrationProvider Solid;
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Source.Prepare(Runtime, Owner, 10) && Other.Prepare(Runtime, Owner, 11) && Solid.Prepare(Runtime, Owner));
	FVisionIntegrationPose Pose; FVisionCommandReply Reply;
	REQUIRE(Source.Send(Pose.Command(1), 1) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply) && Reply.Disposition == EVisionDisposition::Ready
		&& Other.Send(Pose.Command(2), 2) && VisionIntegrationStep(Runtime, Owner) && Other.Receive(Reply) && Reply.Disposition == EVisionDisposition::Forbidden);
	Pose.Observer.Forward = {};
	REQUIRE(Source.Send(Pose.Command(3), 3) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply) && Reply.Disposition == EVisionDisposition::Invalid);
	FVisionCommandView Read;
	REQUIRE(Source.Send(Read, 4) && VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply)
		&& Reply.FrameSequence == 1 && Reply.Counters.InFlight == 1);
	Source.Producer.RequestClose();
	Pose.Observer.Forward = {1, 0, 0};
	REQUIRE(Other.Send(Pose.Command(5), 5) && VisionIntegrationStep(Runtime, Owner) && Other.Receive(Reply)
		&& Reply.Disposition == EVisionDisposition::Ready && Reply.DomainIncarnation == 2);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool VisionIntegrationScene(std::uint64_t Revision, FRuntimeFoliageSceneLease& Out)
{
	Foliage::FFoliageCookedData Input; Foliage::FFoliageCookedBytes Cooked;
	if (!Input.Profiles.TryResize(1) || !Input.Placements.TryResize(1) || !Input.Tiles.TryResize(1)) { return false; }
	Input.Profiles[0].Key = 1; Input.Profiles[0].SourceHash = 17; Input.Profiles[0].SamplingVersion = 1;
	Input.Profiles[0].RadiiMetres = {1, 1, 1}; Input.Profiles[0].SigmaLow = 1; Input.Profiles[0].SigmaHigh = 1;
	Input.Placements[0].Key = 2; Input.Placements[0].ProfileKey = 1; Input.Placements[0].CentreMetres = {2, 2, 2};
	Input.Tiles[0] = {0, 0, true, {}};
	if (Foliage::FFoliageCook::Encode(Input, {}, Cooked) != Foliage::EFoliageBuildStatus::Ready) { return false; }
	FRuntimeFoliageSceneView View; View.Key = {42, Revision}; View.CookedGeometry = Cooked; View.Environment.FogSigma = .1;
	return PrepareFoliageScene(View, {}, Out) == EFoliageSceneStatus::Ready;
}
bool VisionIntegrationReplay(bool bLocal = false)
{
	auto Capture = RuntimeSupport::TryMakeUnique<FVisionIntegrationCapture>(); REQUIRE(Capture);
	auto Config = VisionIntegrationConfig(); Config.Vision.MediaSupport = bLocal ? EVisionMediaSupport::LocalOrExternal : EVisionMediaSupport::ExternalOnly;
	Config.Foliage.bEnabled = bLocal;
	const std::size_t TickCount = bLocal ? 6 : 4;
	std::array<FPerceptionReplayScene, 4> Scenes;
	std::array<std::array<std::byte, 65536>, 4> SceneBytes;
	std::array<FFoliageSceneVisibility, 5> Visibility; std::size_t VisibilityCount = 0;
	Config.MaxStages = 2; Config.MaxStageDependencies = 1; Config.StageBudget = 1;
	const FStageEdge Edge{VisionStageId, 99, EStageVisibility::SameTick};
	{
		auto Observer = RuntimeSupport::TryMakeShared<FVisionIntegrationObserver>(); REQUIRE(Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationPort Source; FVisionIntegrationProvider Solid, Media;
		REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready
			&& Runtime.Start(Owner) == ERuntimeStatus::Ready && Source.Prepare(Runtime, Owner, 10)
			&& Solid.Prepare(Runtime, Owner) && (bLocal || Media.Prepare(Runtime, Owner, true)) && Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
		FVisionIntegrationPose Pose; FVisionCommandReply Reply;
		FRuntimeFoliagePublisher Publisher; FRuntimeFoliageKey Key;
		std::array<FRuntimeFoliageSceneLease, 3> Leases;
		if (bLocal)
		{
			REQUIRE(Runtime.AcquireFoliagePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
			for (std::size_t Index = 0; Index < Leases.size(); ++Index) { REQUIRE(VisionIntegrationScene(Index + 1, Leases[Index])); }
			Pose.Observer.Eye = {.5, 2, 2}; Pose.Target.Points[0] = {4, 2, 2};
		}
		for (std::size_t Tick = 1; Tick <= TickCount; ++Tick)
		{
			if (Tick == 1 || (bLocal && (Tick == 3 || Tick == 5)))
			{
				auto Command = Pose.Command(Tick, true);
				if (bLocal)
				{
					const std::size_t Scene = Tick == 3 ? 1 : 0;
					if (Tick != 5) { REQUIRE(Publisher.TryPublish(Leases[Scene], Key) == EFoliageSceneStatus::Ready); }
					Command.Frame.MediaBackend = EVisionMediaBackend::FoliageGrid; Command.Frame.MediaProvider = 0;
					Command.Frame.LocalScene = Leases[Scene].GetKey(); Command.Frame.SceneRevision = Command.Frame.LocalScene.Revision;
				}
				REQUIRE(Source.Send(Command, Tick));
			}
			else if (!bLocal && Tick == 3)
			{
				auto Empty = Pose.Command(Tick, true); Empty.Frame.Observers = {}; Empty.Frame.Targets = {};
				REQUIRE(Source.Send(Empty, Tick));
			}
			if (!bLocal && Tick == 4) { Source.Producer.RequestClose(); }
			REQUIRE(VisionIntegrationStep(Runtime, Owner));
			if (Tick == 1 || Tick == 3 || (bLocal && Tick == 5)) { REQUIRE(Source.Receive(Reply) && Reply.Disposition == EVisionDisposition::Ready); }
			REQUIRE(Solid.Pump() && Solid.Input.Drain());
			if (!bLocal) { REQUIRE(Media.Pump() && Media.Input.Drain()); }
		}
		if (bLocal) { REQUIRE(Publisher.TryPublish(Leases[2], Key) == EFoliageSceneStatus::Ready); }
		REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready
			&& Runtime.ReadPerceptionReplaySetup(Owner, Capture->Setup) == ERuntimeStatus::Ready && Observer->Count == TickCount);
		if (bLocal)
		{
			REQUIRE(Capture->Setup.SceneManifestCount == 3 && Runtime.CopyPerceptionSceneVisibility(Owner, Visibility, VisibilityCount) == ERuntimeStatus::Ready
				&& VisibilityCount == 2 && Visibility[0] == FFoliageSceneVisibility{1, 1} && Visibility[1] == FFoliageSceneVisibility{3, 2});
			for (std::uint32_t Index = 0; Index < 3; ++Index)
			{
				std::size_t Written = 0;
				REQUIRE(Runtime.CopyPerceptionScene(Owner, Index, SceneBytes[Index], Scenes[Index].Key, Written) == ERuntimeStatus::Ready);
				Scenes[Index].Bytes = std::span{SceneBytes[Index]}.first(Written);
			}
		}
		Capture->Frames = Observer->Frames;
		for (const auto Id : {10u, 20u, 30u})
		{
			while (Capture->InputCount < Capture->Trace.size())
			{
				auto& Entry = Capture->Trace[Capture->InputCount];
				const auto Status = Runtime.TryExtractAdmissionTrace(Owner, Id, Entry.Buffers(), Entry.Record);
				if (Status == ERuntimeStatus::Empty) { break; }
				REQUIRE(Status == ERuntimeStatus::Ready); Capture->Inputs[Capture->InputCount++] = Entry.View();
			}
		}
		while (Capture->ControlCount < Capture->Controls.size())
		{
			const auto Status = Runtime.TryExtractAdmissionControl(Owner, Capture->Controls[Capture->ControlCount]);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture->ControlCount;
		}
		REQUIRE(Capture->InputCount == (bLocal ? 6 : 4) && Capture->Setup.VisionProviderCount == (bLocal ? 1 : 2)
			&& Capture->Setup.VisionDispatchCount == (bLocal ? 3 : 2));
		for (std::uint32_t Index = 0; Index < Capture->Setup.VisionDispatchCount; ++Index)
		{
			std::size_t Written = 0;
			REQUIRE(Runtime.CopyPerceptionVisionDispatch(Owner, Index, Capture->DispatchBytes[Index], Capture->Dispatches[Index].Record, Written) == ERuntimeStatus::Ready);
			Capture->Dispatches[Index].Bytes = std::span{Capture->DispatchBytes[Index]}.first(Written);
		}
	}
	if (bLocal)
	{
		const auto PrepareReplay = [&](FRuntimeInstance& Runtime, FRuntimeOwner Owner, const FPerceptionReplaySetup& Setup)
		{
			return Runtime.PreparePerceptionReplay(Owner, Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
				std::span{Capture->Controls}.first(Capture->ControlCount), std::span{Scenes}.first(Setup.SceneManifestCount),
				std::span{Visibility}.first(VisibilityCount), std::span{Capture->Dispatches}.first(Setup.VisionDispatchCount));
		};
		std::uint64_t Sites = 0;
		{
			auto Observer = RuntimeSupport::TryMakeShared<FVisionIntegrationObserver>(); REQUIRE(Observer);
			const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
			FRuntimeInstance Runtime; FRuntimeOwner Owner;
			REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
			auto Bad = Capture->Setup; Bad.VisionProviders[0].Descriptor.Capabilities = 128;
			FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
			const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			REQUIRE(PrepareReplay(Runtime, Owner, Bad) == ERuntimeStatus::InvalidReplay
				&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
			REQUIRE(PrepareReplay(Runtime, Owner, Capture->Setup) == ERuntimeStatus::Ready);
			Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
		}
		REQUIRE(Sites);
		for (std::uint64_t Index = 0; Index < Sites; ++Index)
		{
			auto Observer = RuntimeSupport::TryMakeShared<FVisionIntegrationObserver>(); REQUIRE(Observer);
			const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
			FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
			REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
				&& Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			const auto Status = PrepareReplay(Runtime, Owner, Capture->Setup);
			if (Status != ERuntimeStatus::AllocationFailure && Status != ERuntimeStatus::CapacityExceeded) { std::fprintf(stderr, "Replay fault index=%llu sites=%llu status=%u\n", static_cast<unsigned long long>(Index), static_cast<unsigned long long>(Sites), unsigned(Status)); }
			REQUIRE((Status == ERuntimeStatus::AllocationFailure || Status == ERuntimeStatus::CapacityExceeded)
				&& Runtime.ValidateOwner(Owner) == ERuntimeStatus::Ready && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		}
		{
			auto Observer = RuntimeSupport::TryMakeShared<FVisionIntegrationObserver>(); REQUIRE(Observer);
			const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
			FRuntimeCapacity Base; REQUIRE(FRuntimeInstance::Measure(Config, Base, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready);
			FChannelCapacity Lane;
			REQUIRE(FOwnedMessageLane::Measure({4, 32768, 1024 * 1024}, Lane) == ETransportStatus::Success);
			auto Budgeted = Capture->Setup; Budgeted.Config.MaxReservedBytes = Base.ReservedBytes + Lane.ReservedBytes - 1;
			FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
			REQUIRE(Runtime.Prepare(Budgeted.Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
				&& Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
			const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			REQUIRE(PrepareReplay(Runtime, Owner, Budgeted) == ERuntimeStatus::CapacityExceeded
				&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		}
	}
	for (bool bNative : {false, true})
	{
		auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Observer = RuntimeSupport::TryMakeShared<FVisionIntegrationObserver>(); REQUIRE(Runtime && Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer}; FRuntimeOwner Owner;
		REQUIRE(Runtime->Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
			&& Runtime->PreparePerceptionReplay(Owner, Capture->Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
				std::span{Capture->Controls}.first(Capture->ControlCount), std::span{Scenes}.first(Capture->Setup.SceneManifestCount),
				std::span{Visibility}.first(VisibilityCount), std::span{Capture->Dispatches}.first(Capture->Setup.VisionDispatchCount)) == ERuntimeStatus::Ready);
		FRuntimeObservation Observation;
		if (bNative)
		{
			FRuntimeWorker Worker; REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation WorkerObservation; REQUIRE(Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready && WorkerObservation.Status == ERuntimeWorkerStatus::Ready);
			Observation = WorkerObservation.Runtime;
		}
		else { REQUIRE(VisionIntegrationStep(*Runtime, Owner, TickCount) && Runtime->TryObserve(Observation) == ERuntimeStatus::Ready); }
		REQUIRE(Observation.Clock.Tick == TickCount && Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0 && Observer->Count == TickCount);
		for (std::size_t Index = 0; Index < TickCount; ++Index)
		{
			const auto& Expected = Capture->Frames[Index]; const auto& Actual = Observer->Frames[Index];
			REQUIRE(Expected.Publication == Actual.Publication && std::equal(Expected.Bytes.begin(), Expected.Bytes.begin() + Expected.Publication.ByteCount, Actual.Bytes.begin()));
		}
	}
	return true;
}
struct FVisionJointFrame
{
	std::array<FVisionIntegrationFrame, 3> Stages;
};
class FVisionJointObserver final : public IRuntimeStage
{
public:
	std::array<FVisionJointFrame, 4> Frames;
	std::size_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Count == Frames.size()) { return ERuntimeStatus::CapacityExceeded; }
		const std::array<std::uint64_t, 3> Ids{StimulusStageId, HearingStageId, VisionStageId};
		for (std::size_t Index = 0; Index < Ids.size(); ++Index)
		{
			FStageReadView Read; auto& Frame = Frames[Count].Stages[Index];
			if (Context.Read(Ids[Index], Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick()
				|| Read.Bytes.size() > Frame.Bytes.size()) { return ERuntimeStatus::InvalidTransition; }
			Frame.Publication = Read.Publication; std::copy(Read.Bytes.begin(), Read.Bytes.end(), Frame.Bytes.begin());
		}
		++Count; return ERuntimeStatus::Ready;
	}
};
struct FVisionJointCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FVisionJointFrame, 4> Frames;
	std::array<FVisionIntegrationTrace, 12> Trace;
	std::array<FAdmissionReplayRecord, 12> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t InputCount = 0, ControlCount = 0;
	FVisionReplayDispatch Dispatch;
	std::array<std::byte, 32768> DispatchBytes;
};
bool VisionIntegrationJoint()
{
	auto Capture = RuntimeSupport::TryMakeUnique<FVisionJointCapture>(); REQUIRE(Capture);
	auto Config = VisionIntegrationConfig(); Config.MaxStages = 4; Config.MaxStageDependencies = 4; Config.StageBudget = 1;
	Config.Stimulus.bEnabled = true; Config.Stimulus.CategoryCount = 1;
	Config.Stimulus.Categories[0] = {1, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Config.Hearing.bEnabled = true; Config.Hearing.CategoryCount = 1;
	Config.Hearing.Categories[0] = {1, Hearing::EHearingBand::Low, 1000, 0, 0}; Config.Hearing.PathPolicy = EHearingPathPolicy::Flat;
	const std::array<FStageEdge, 3> Edges{{{StimulusStageId, 99, EStageVisibility::SameTick}, {HearingStageId, 99, EStageVisibility::SameTick}, {VisionStageId, 99, EStageVisibility::SameTick}}};
	{
		auto Observer = RuntimeSupport::TryMakeShared<FVisionJointObserver>(); REQUIRE(Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationPort Source; FVisionIntegrationProvider Solid;
		REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, Edges) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Source.Prepare(Runtime, Owner, 10) && Solid.Prepare(Runtime, Owner, false, false));
		Solid.Descriptor.MaxInFlight = 1;
		REQUIRE(Runtime.AttachVisionProvider(Owner, Solid.Descriptor, Solid.Context, std::move(Solid.Outbound), Solid.Handle) == ERuntimeStatus::Ready
			&& Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
		FHearingCommandView Listener; Listener.Kind = EHearingCommand::RegisterListener; Listener.ListenerId = 7;
		Listener.Sample.Tick = 1; Listener.Sample.Revision = 1; Listener.Sample.Reception.SampleTimeUs = 14285;
		Listener.Sample.Reception.EnvironmentDb = -100; Listener.Sample.Reception.ThresholdDb = 0;
		std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
		REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
		FStimulusCommandView Emit; Emit.Kind = EStimulusCommand::Emit; Emit.Event.Emitter = 5; Emit.Event.Generation = 1;
		Emit.Event.Sequence = 1; Emit.Event.EmissionTick = 0; Emit.Event.Category = 1; Emit.Event.Strength = 1; Emit.Event.Payload = std::span{Acoustic}.first(Written);
		FVisionIntegrationPose Pose;
		REQUIRE(Source.Send(Listener, 1) && Source.Send(Emit, 1) && Source.Send(Pose.Command(1), 1) && VisionIntegrationStep(Runtime, Owner));
		bool bListener = false, bEmit = false, bVision = false;
		for (unsigned Index = 0; Index < 3; ++Index)
		{
			REQUIRE(Source.Replies.TryReceive(Source.Reply) == ETransportStatus::Success && Source.Reply.Completion.Outcome == ERequestOutcome::Completed);
			FHearingCommandReply Heard; FStimulusCommandReply Emitted; FVisionCommandReply Accepted;
			if (DecodeHearingReply(Source.Reply.GetPayload(), Heard) == ERuntimeStatus::Ready) { REQUIRE(!bListener && Heard.Disposition == EHearingDisposition::Ready); bListener = true; }
			else if (DecodeStimulusReply(Source.Reply.GetPayload(), Emitted) == ERuntimeStatus::Ready) { REQUIRE(!bEmit && Emitted.Disposition == EStimulusDisposition::Selected); bEmit = true; }
			else { REQUIRE(!bVision && DecodeVisionReply(Source.Reply.GetPayload(), Accepted) == ERuntimeStatus::Ready && Accepted.Disposition == EVisionDisposition::Ready); bVision = true; }
		}
		REQUIRE(bListener && bEmit && bVision && Solid.Pump() && Solid.Dispatches == 1);
		FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 1;
		REQUIRE(Source.Send(Read, 2) && VisionIntegrationStep(Runtime, Owner) && Solid.Input.Drain()
			&& Source.Replies.TryReceive(Source.Reply) == ETransportStatus::Success);
		FHearingCommandReply Result;
		REQUIRE(DecodeHearingReply(Source.Reply.GetPayload(), Result) == ERuntimeStatus::Ready && Result.Disposition == EHearingDisposition::Ready
			&& Result.Result.Disposition == EHearingDisposition::Heard && Result.Result.Sound.Source == FAgentSourceKey{10, 1, 10});
		auto Release = Read; Release.Kind = EHearingCommand::ReleaseResult; FVisionCommandView Counters;
		REQUIRE(Source.Send(Release, 3) && Source.Send(Counters, 3) && VisionIntegrationStep(Runtime, Owner));
		bool bRelease = false, bCounters = false;
		for (unsigned Index = 0; Index < 2; ++Index)
		{
			REQUIRE(Source.Replies.TryReceive(Source.Reply) == ETransportStatus::Success && Source.Reply.Completion.Outcome == ERequestOutcome::Completed);
			FVisionCommandReply Vision;
			if (DecodeHearingReply(Source.Reply.GetPayload(), Result) == ERuntimeStatus::Ready) { REQUIRE(!bRelease && Result.Disposition == EHearingDisposition::Ready); bRelease = true; }
			else { REQUIRE(!bCounters && DecodeVisionReply(Source.Reply.GetPayload(), Vision) == ERuntimeStatus::Ready && Vision.Disposition == EVisionDisposition::Ready && Vision.Counters.ActivePairs == 1 && Vision.Counters.InFlight == 0 && Vision.Counters.FailedResults == 0); bCounters = true; }
		}
		REQUIRE(bRelease && bCounters);
		std::array<Vision::FVisionObservation, 1> Observations; std::array<Vision::FVisionTransition, 16> Transitions;
		FRuntimeVisionOutputView Output; const auto& Decision = Observer->Frames[2].Stages[2];
		REQUIRE(DecodeVisionOutput(std::span{Decision.Bytes}.first(Decision.Publication.ByteCount), {Observations, Transitions}, Output) == ERuntimeStatus::Ready
			&& Output.Observations.size() == 1 && Output.Observations[0].bHasFreshVisibility && Output.Observations[0].PositionEstimate
			&& Output.Observations[0].PositionEstimate->SampleUs == 14285 && Output.Observations[0].PositionEstimate->PositionM.X == 5);
		Source.Producer.RequestClose();
		REQUIRE(VisionIntegrationStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready && Observer->Count == 4
			&& Runtime.ReadPerceptionReplaySetup(Owner, Capture->Setup) == ERuntimeStatus::Ready);
		Capture->Frames = Observer->Frames;
		REQUIRE(Capture->Setup.VisionProviderCount == 1 && Capture->Setup.VisionProviders[0].Descriptor.MaxInFlight == 1 && Capture->Setup.VisionDispatchCount == 1);
		for (const auto Id : {10u, 20u})
		{
			while (Capture->InputCount < Capture->Trace.size())
			{
				auto& Entry = Capture->Trace[Capture->InputCount]; const auto Status = Runtime.TryExtractAdmissionTrace(Owner, Id, Entry.Buffers(), Entry.Record);
				if (Status == ERuntimeStatus::Empty) { break; }
				REQUIRE(Status == ERuntimeStatus::Ready); Capture->Inputs[Capture->InputCount++] = Entry.View();
			}
		}
		while (Capture->ControlCount < Capture->Controls.size())
		{
			const auto Status = Runtime.TryExtractAdmissionControl(Owner, Capture->Controls[Capture->ControlCount]);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture->ControlCount;
		}
		REQUIRE(Capture->InputCount == 7);
		REQUIRE(Runtime.CopyPerceptionVisionDispatch(Owner, 0, Capture->DispatchBytes, Capture->Dispatch.Record, Written) == ERuntimeStatus::Ready);
		Capture->Dispatch.Bytes = std::span{Capture->DispatchBytes}.first(Written);
	}
	for (bool bNative : {false, true})
	{
		auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Observer = RuntimeSupport::TryMakeShared<FVisionJointObserver>(); REQUIRE(Runtime && Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer}; FRuntimeOwner Owner;
		REQUIRE(Runtime->Prepare(Config, std::span{&Registration, 1}, Edges) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready);
		const auto Replay = [&](const FPerceptionReplaySetup& Setup) { return Runtime->PreparePerceptionReplay(Owner, Setup,
			std::span{Capture->Inputs}.first(Capture->InputCount), std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, std::span{&Capture->Dispatch, 1}); };
		FRuntimeObservation Before, After; REQUIRE(Runtime->TryObserve(Before) == ERuntimeStatus::Ready);
		auto Wrong = Capture->Setup; Wrong.VisionProviders[0].Descriptor.MaxInFlight = Config.Vision.LogicalCreditsPerLink + 1;
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Replay(Wrong) == ERuntimeStatus::InvalidReplay && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts
			&& Runtime->TryObserve(After) == ERuntimeStatus::Ready && Before == After && Runtime->ValidateOwner(Owner) == ERuntimeStatus::Ready);
		Wrong.VisionProviders[0].Descriptor.MaxInFlight = 0;
		REQUIRE(Replay(Wrong) == ERuntimeStatus::InvalidReplay && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
		const auto OriginalOutcome = Capture->Dispatch.Record.Outcome;
		Capture->Dispatch.Record.Outcome = static_cast<EVisionDispatchOutcome>(255);
		REQUIRE(Replay(Capture->Setup) == ERuntimeStatus::InvalidReplay && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
		Capture->Dispatch.Record.Outcome = OriginalOutcome;
		const std::array<FVisionReplayDispatch, 2> Repeated{Capture->Dispatch, Capture->Dispatch};
		auto RepeatedSetup = Capture->Setup; RepeatedSetup.VisionDispatchCount = 2;
		REQUIRE(Runtime->PreparePerceptionReplay(Owner, RepeatedSetup, std::span{Capture->Inputs}.first(Capture->InputCount),
			std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, Repeated) == ERuntimeStatus::InvalidReplay
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		REQUIRE(Replay(Capture->Setup) == ERuntimeStatus::Ready);
		if (bNative)
		{
			FRuntimeWorker Worker; REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation Observation; REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
				&& Observation.Status == ERuntimeWorkerStatus::Ready && Observation.Runtime.Admission.ReplayMismatches == 0 && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped);
		}
		else { REQUIRE(VisionIntegrationStep(*Runtime, Owner, 4)); }
		REQUIRE(Observer->Count == 4);
		for (std::size_t Tick = 0; Tick < 4; ++Tick)
		{
			for (std::size_t Stage = 0; Stage < 3; ++Stage)
			{
				const auto& Expected = Capture->Frames[Tick].Stages[Stage]; const auto& Actual = Observer->Frames[Tick].Stages[Stage];
				REQUIRE(Expected.Publication == Actual.Publication && std::equal(Expected.Bytes.begin(), Expected.Bytes.begin() + Expected.Publication.ByteCount, Actual.Bytes.begin()));
			}
		}
	}
	return true;
}
class FVisionPressureObserver final : public IRuntimeStage
{
public:
	std::array<FVisionIntegrationFrame, 14> Frames;
	std::size_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		FStageReadView Read;
		if (Count == Frames.size() || Context.Read(VisionStageId, Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick()
			|| Read.Bytes.size() > Frames[Count].Bytes.size()) { return ERuntimeStatus::InvalidTransition; }
		auto& Frame = Frames[Count++]; Frame.Publication = Read.Publication;
		std::copy(Read.Bytes.begin(), Read.Bytes.end(), Frame.Bytes.begin()); return ERuntimeStatus::Ready;
	}
};
struct FVisionPressureCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FVisionIntegrationFrame, 14> Frames;
	std::array<FVisionIntegrationTrace, 24> Trace;
	std::array<FAdmissionReplayRecord, 24> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::array<FVisionReplayDispatch, 8> Dispatches;
	std::array<std::array<std::byte, 32768>, 8> DispatchBytes;
	std::size_t InputCount = 0, ControlCount = 0;
};
bool VisionIntegrationPressure()
{
	auto Capture = RuntimeSupport::TryMakeUnique<FVisionPressureCapture>(); REQUIRE(Capture);
	auto Config = VisionIntegrationConfig(); Config.MaxStages = 2; Config.MaxStageDependencies = 1; Config.StageBudget = 1;
	const FStageEdge Edge{VisionStageId, 99, EStageVisibility::SameTick};
	{
		auto Observer = RuntimeSupport::TryMakeShared<FVisionPressureObserver>(); REQUIRE(Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FVisionIntegrationPort Source; FVisionIntegrationProvider Solid;
		REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Source.Prepare(Runtime, Owner, 10) && Solid.Prepare(Runtime, Owner) && Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
		FVisionIntegrationPose Pose; FVisionCommandReply Reply;
		for (std::uint64_t Tick = 1; Tick <= 14; ++Tick)
		{
			if (Tick == 13) { Solid.Lane.Close(); }
			if (Tick % 2 == 1) { REQUIRE(Source.Send(Pose.Command(Tick), Tick)); }
			else if (Tick <= 12)
			{
				FVisionCommandView Cancel; Cancel.Kind = EVisionCommand::CancelFrame; Cancel.ExpectedSequence = Tick - 1;
				REQUIRE(Source.Send(Cancel, Tick));
				if (Tick != 10)
				{
					// Adversarial early ACK violates consume-before-ACK; the later drain verifies these public seed identities.
					const std::uint64_t Sequence = Tick <= 8 ? Tick / 2 : 5;
					std::array<std::byte, 128> Bytes; std::size_t Written = 0;
					REQUIRE(EncodeVisionProviderAck({20, 1, Sequence}, Bytes, Written) == ERuntimeStatus::Ready
						&& Solid.Input.Send(VisionProviderAckSchema, std::span{Bytes}.first(Written), Tick));
				}
			}
			else { FVisionCommandView Read; REQUIRE(Source.Send(Read, Tick)); }
			REQUIRE(VisionIntegrationStep(Runtime, Owner) && Source.Receive(Reply));
			if (Tick % 2 == 1 || Tick == 14) { REQUIRE(Reply.Disposition == EVisionDisposition::Ready); }
			else { REQUIRE(Reply.Disposition == EVisionDisposition::Cancelled); }
			if (Tick == 14) { REQUIRE(Reply.Counters.InFlight == 0); }
			REQUIRE(Solid.Input.Drain());
			if (Tick == 10 || Tick == 11)
			{
				const std::uint64_t Count = Tick == 10 ? 4 : 1;
				for (std::uint64_t Index = 0; Index < Count; ++Index)
				{
					FOwnedMessage Message; std::array<Vision::FVisionRayRequest, 8> Rays;
					FVisionProviderRequestView Request;
					REQUIRE(Solid.Consumer.TryReceive(Message) == ETransportStatus::Success
						&& DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), {Rays, {}, {}, {}}, Request) == ERuntimeStatus::Ready
						&& Request.Record.Key == FProviderWireKey{20, 1, Tick == 10 ? Index + 1 : 5});
				}
			}
		}
		REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready && Observer->Count == 14 && Runtime.ReadPerceptionReplaySetup(Owner, Capture->Setup) == ERuntimeStatus::Ready
			&& Capture->Setup.VisionDispatchCount == 7);
		Capture->Frames = Observer->Frames;
		for (const auto Id : {10u, 20u})
		{
			while (Capture->InputCount < Capture->Trace.size())
			{
				auto& Entry = Capture->Trace[Capture->InputCount]; const auto Status = Runtime.TryExtractAdmissionTrace(Owner, Id, Entry.Buffers(), Entry.Record);
				if (Status == ERuntimeStatus::Empty) { break; }
				REQUIRE(Status == ERuntimeStatus::Ready); Capture->Inputs[Capture->InputCount++] = Entry.View();
			}
		}
		while (Capture->ControlCount < Capture->Controls.size())
		{
			const auto Status = Runtime.TryExtractAdmissionControl(Owner, Capture->Controls[Capture->ControlCount]);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture->ControlCount;
		}
		REQUIRE(Capture->InputCount == 19);
		for (std::uint32_t Index = 0; Index < 7; ++Index)
		{
			std::size_t Written = 0;
			REQUIRE(Runtime.CopyPerceptionVisionDispatch(Owner, Index, Capture->DispatchBytes[Index], Capture->Dispatches[Index].Record, Written) == ERuntimeStatus::Ready);
			Capture->Dispatches[Index].Bytes = std::span{Capture->DispatchBytes[Index]}.first(Written);
			const auto Expected = Index == 4 ? EVisionDispatchOutcome::Full : Index == 6 ? EVisionDispatchOutcome::Closed : EVisionDispatchOutcome::Published;
			REQUIRE(Capture->Dispatches[Index].Record.Outcome == Expected);
		}
		REQUIRE(Capture->Dispatches[4].Record.Key == Capture->Dispatches[5].Record.Key && Capture->Dispatches[4].Record.Key.Sequence == 5
			&& Capture->Dispatches[4].Record.Tick == 9 && Capture->Dispatches[5].Record.Tick == 11 && Capture->Dispatches[6].Record.Key.Sequence == 6);
	}
	for (bool bNative : {false, true})
	{
		auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Observer = RuntimeSupport::TryMakeShared<FVisionPressureObserver>(); REQUIRE(Runtime && Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer}; FRuntimeOwner Owner;
		REQUIRE(Runtime->Prepare(Config, std::span{&Registration, 1}, std::span{&Edge, 1}) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
			&& Runtime->PreparePerceptionReplay(Owner, Capture->Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
				std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, std::span{Capture->Dispatches}.first(7)) == ERuntimeStatus::Ready);
		if (bNative)
		{
			FRuntimeWorker Worker; REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation Observation; REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
				&& Observation.Status == ERuntimeWorkerStatus::Ready && Observation.Runtime.Admission.ReplayMismatches == 0 && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped);
		}
		else
		{
			for (std::size_t Tick = 0; Tick < 14; ++Tick) { REQUIRE(VisionIntegrationStep(*Runtime, Owner)); }
		}
		REQUIRE(Observer->Count == 14);
		for (std::size_t Tick = 0; Tick < 14; ++Tick)
		{
			const auto& Expected = Capture->Frames[Tick]; const auto& Actual = Observer->Frames[Tick];
			REQUIRE(Expected.Publication == Actual.Publication && std::equal(Expected.Bytes.begin(), Expected.Bytes.begin() + Expected.Publication.ByteCount, Actual.Bytes.begin()));
		}
	}
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	if (Case == "config") { return VisionIntegrationConfigChecks() ? 0 : 1; }
	if (Case == "faults") { return VisionIntegrationFaults() ? 0 : 1; }
	if (Case == "solid") { return VisionIntegrationPipeline(false) ? 0 : 1; }
	if (Case == "media") { return VisionIntegrationPipeline(true) ? 0 : 1; }
	if (Case == "roles") { return VisionIntegrationRoleBudget() ? 0 : 1; }
	if (Case == "replay") { return VisionIntegrationReplay() ? 0 : 1; }
	if (Case == "scenes") { return VisionIntegrationReplay(true) ? 0 : 1; }
	if (Case == "hot") { return VisionIntegrationHot() ? 0 : 1; }
	if (Case == "lifecycle") { return VisionIntegrationLifecycle() ? 0 : 1; }
	if (Case == "joint") { return VisionIntegrationJoint() ? 0 : 1; }
	if (Case == "pressure") { return VisionIntegrationPressure() ? 0 : 1; }
	return 2;
}
