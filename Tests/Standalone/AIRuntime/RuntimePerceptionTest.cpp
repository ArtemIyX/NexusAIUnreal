#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

FRuntimeConfig PerceptionConfig()
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 2; Config.MaxStageDependencies = 1; Config.StageBudget = 0;
	Config.MaxStageOutputBytes = 65536; Config.MaxReservedBytes = 128ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = 8;
	Config.Admission.IntakePerStream = 8; Config.Admission.StageAdmissionsPerStream = 8;
	Config.Admission.MaxSnapshotBytes = 4096; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Admission.TraceRecordsPerStream = 32; Config.Admission.MaxReplayRecords = 64;
	auto& Stimulus = Config.Stimulus;
	Stimulus.bEnabled = true; Stimulus.CategoryCount = 1; Stimulus.Categories[0] = {1, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Stimulus.MaxSources = 2; Stimulus.MaxEmittersPerSource = 2; Stimulus.MaxEventsPerSource = 4;
	Stimulus.MaxPayloadBytesPerSource = 128; Stimulus.MaxAmbientKeysPerSource = 2; Stimulus.MaxAmbientControlsPerSource = 4;
	Stimulus.MaxFrameEvents = 8; Stimulus.MaxFramePayloadBytes = 256; Stimulus.MaxFrameAmbientControls = 8;
	Stimulus.MaxOutputEvents = 8; Stimulus.RecentInputs = 32; Stimulus.RecentPayloadBytes = 4096;
	Stimulus.MaxFramePins = 2; Stimulus.MaxPinsPerSource = 1;
	auto& Hearing = Config.Hearing;
	Hearing.bEnabled = true; Hearing.CategoryCount = 1; Hearing.Categories[0] = {1, Hearing::EHearingBand::Low, 1000, 0, 0};
	Hearing.MaxSources = 2; Hearing.MaxListeners = 2; Hearing.MaxListenersPerSource = 1;
	Hearing.MaxSampleHistoryPerListener = 128; Hearing.MaxPendingPairs = 8; Hearing.MaxPathFacts = 8;
	Hearing.MaxResults = 8; Hearing.MaxResultsPerSource = 4; Hearing.MaxInputEvents = 8;
	Hearing.WorkPerTick = 8; Hearing.ArrivalsPerTick = 8; Hearing.PathPolicy = EHearingPathPolicy::Flat;
	Hearing.Domain.MaxPairs = 8;
	return Config;
}
bool PerceptionStep(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint32_t Count = 1)
{
	FRuntimeAdvanceResult Out;
	return Runtime.StepTicks(Owner, Count, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready && Out.Steps == Count;
}
struct FPerceptionPort
{
	FRequestChannel Channel;
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReply Reply;
	FSnapshotStore Snapshots;
	std::uint64_t SnapshotRevision = 0;
	std::uint64_t Sequence = 0;
	std::uint64_t Source = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id, std::uint32_t TraceRecords = 32)
	{
		Source = Id;
		FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.TraceRecords = TraceRecords; Limits.MaxSnapshotBytes = 4096; Limits.InputSnapshotClones = 0;
		FRequestReader Reader; FReplyWriter Writer;
		return Channel.Prepare(Limits, {80, Id, 0}, {80, Id, 1}, {80, 99, 1}) == ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
			&& Snapshots.Prepare({4, 4096, 32, 128 * 1024}) == ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint64_t Route, std::uint32_t Schema, std::span<const std::byte> Bytes, std::uint64_t Target = 0, const FSnapshotLease* Input = nullptr)
	{
		FRequestTicket Ticket;
		if (Producer.TryRequest({Sequence + 1, Target, Route, Schema, Bytes}, Input, Ticket) != ETransportStatus::Success) { return false; }
		++Sequence; return true;
	}
	bool Send(const FHearingCommandView& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
		return EncodeHearingCommand(Command, Bytes, Written) == ERuntimeStatus::Ready
			&& Send(HearingStageId, HearingCommandSchema, std::span{Bytes}.first(Written), Target);
	}
	bool Send(const FStimulusCommandView& Command, std::uint64_t Target = 0)
	{
		std::array<std::byte, 4096> Bytes, Snapshot; std::size_t Written = 0, SnapshotBytes = 0;
		if (EncodeStimulusCommand(Command, Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready) { return false; }
		FSnapshotLease Input;
		if (SnapshotBytes != 0 && (Snapshots.TryPublish(StimulusCommandSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Input) != ETransportStatus::Success)) { return false; }
		return Send(StimulusStageId, StimulusCommandSchema, std::span{Bytes}.first(Written), Target, Input.IsValid() ? &Input : nullptr);
	}
	bool Receive(FHearingCommandReply& Out)
	{
		return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeHearingReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
	bool Receive(FStimulusCommandReply& Out)
	{
		return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed
			&& DecodeStimulusReply(Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
	}
};
FHearingCommandView PerceptionListener(std::uint64_t SampleTick = 0, bool bMasked = false)
{
	FHearingCommandView Command; Command.Kind = EHearingCommand::RegisterListener; Command.ListenerId = 7;
	Command.Sample.Tick = SampleTick; Command.Sample.Revision = SampleTick + 1;
	Command.Sample.Position = {343, 0, 0}; Command.Sample.Reception.EnvironmentDb = bMasked ? 100.0 : -100.0;
	Command.Sample.Reception.ThresholdDb = 0;
	static_cast<void>(SimulationTickToMicroseconds(SampleTick, 70, 1, Command.Sample.Reception.SampleTimeUs));
	return Command;
}
FStimulusCommandView PerceptionSound(std::span<const std::byte> Payload, std::uint64_t Sequence = 1)
{
	FStimulusCommandView Command; Command.Kind = EStimulusCommand::Emit;
	Command.Event.Emitter = 5; Command.Event.Generation = 1; Command.Event.Sequence = Sequence; Command.Event.EmissionTick = 0;
	Command.Event.Category = 1; Command.Event.Strength = 1; Command.Event.Payload = Payload;
	return Command;
}
class FPerceptionCustomStage final : public IRuntimeStage
{
public:
	std::uint64_t Calls = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Calls = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override { ++Calls; return ERuntimeStatus::Ready; }
};
bool PerceptionAllBuiltins()
{
	auto Settings = PerceptionConfig(); Settings.MaxStages = 6; Settings.MaxAgents = 1;
	Settings.Utility.bEnabled = true; Settings.Spatial.bEnabled = true; Settings.Vision.bEnabled = true;
	Settings.Admission.MaxSnapshotBytes = Settings.Vision.MaxFrameInputBytes;
	Settings.Spatial.MaxTiles = 1; Settings.Spatial.CoverPublicationSlots = 1; Settings.Spatial.TerrainPublicationSlots = 1;
	Settings.Spatial.MaxProviderLinks = 1; Settings.Spatial.LogicalCreditsPerLink = 1;
	Settings.Spatial.Providers.MaxBindings = 1; Settings.Spatial.Providers.MaxTicketsPerBinding = 1;
	auto Custom = RuntimeSupport::TryMakeShared<FPerceptionCustomStage>();
	REQUIRE(Custom);
	FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Custom};
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings, std::span{&Registration, 1}) == ERuntimeStatus::Ready
		&& Runtime.Start(Owner) == ERuntimeStatus::Ready && PerceptionStep(Runtime, Owner));
	for (const auto Id : {UtilityStageId, SpatialStageId, StimulusStageId, HearingStageId, VisionStageId})
	{
		FStageObservation Observation;
		REQUIRE(Runtime.ReadStageObservation(Owner, Id, Observation) == ERuntimeStatus::Ready && Observation.ExecutionCount == 1);
	}
	REQUIRE(Custom->Calls == 0 && Runtime.SetStageBudget(Owner, UINT32_MAX - 4) == ERuntimeStatus::CapacityExceeded
		&& Runtime.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready && PerceptionStep(Runtime, Owner) && Custom->Calls == 1);
	FPerceptionReplaySetup Setup;
	REQUIRE(Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::InvalidReplay
		&& Runtime.BeginUtilityRecording(Owner) == ERuntimeStatus::InvalidReplay
		&& Runtime.BeginSpatialRecording(Owner) == ERuntimeStatus::InvalidReplay);
	return true;
}
bool PerceptionConfigChecks()
{
	REQUIRE(PerceptionAllBuiltins());
	auto Settings = PerceptionConfig(); FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(Settings, Capacity) == ERuntimeStatus::Ready && Capacity.StimulusBytes != 0 && Capacity.HearingBytes != 0);
	auto Exact = Settings; Exact.MaxReservedBytes = Capacity.ReservedBytes;
	FRuntimeCapacity Sentinel; Sentinel.ReservedBytes = 987;
	REQUIRE(FRuntimeInstance::Measure(Exact, Sentinel) == ERuntimeStatus::Ready && Sentinel == Capacity);
	Exact.MaxReservedBytes--; Sentinel.ReservedBytes = 987;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeInstance::Measure(Exact, Sentinel) == ERuntimeStatus::CapacityExceeded && Sentinel.ReservedBytes == 987);
	for (unsigned Case = 0; Case < 9; ++Case)
	{
		auto Invalid = Settings;
		switch (Case)
		{
			case 0: Invalid.Stimulus.bEnabled = false; break;
			case 1: Invalid.MaxStageOutputBytes = 65535; break;
			case 2: Invalid.MaxStages = 1; break;
			case 3: Invalid.MaxStageDependencies = 0; break;
			case 4: Invalid.Hearing.MaxInputEvents = 7; break;
			case 5: Invalid.Hearing.MaxSources = 1; break;
			case 6: Invalid.Hearing.MaxSampleAgeTicks = 139; break;
			case 7: Invalid.StageBudget = UINT32_MAX - 1; break;
			case 8: Invalid.Hearing.MaxInputAmbientControls = 7; break;
		}
		Sentinel.ReservedBytes = 987;
		REQUIRE(FRuntimeInstance::Measure(Invalid, Sentinel) != ERuntimeStatus::Ready && Sentinel.ReservedBytes == 987);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	auto Tail = Settings; Tail.Stimulus.Categories[255].Id = 90; Tail.Hearing.Categories[255].Id = 90;
	REQUIRE(Tail == Settings);
	auto Disabled = FRuntimeConfig{};
	REQUIRE(FRuntimeInstance::Measure(Disabled, Sentinel) == ERuntimeStatus::Ready && Sentinel.StimulusBytes == 0 && Sentinel.HearingBytes == 0);
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& PerceptionStep(Runtime, Owner));
	FStageObservation Stimulus, Hearing;
	REQUIRE(Runtime.ReadStageObservation(Owner, StimulusStageId, Stimulus) == ERuntimeStatus::Ready
		&& Runtime.ReadStageObservation(Owner, HearingStageId, Hearing) == ERuntimeStatus::Ready
		&& Stimulus.ExecutionCount == 1 && Hearing.ExecutionCount == 1 && Stimulus.Publication.Tick == Hearing.Publication.Tick);
	FPerceptionReplaySetup Setup, Preserved;
	REQUIRE(Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::InvalidTransition
		&& Runtime.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::InvalidTransition && Setup == Preserved);
	return true;
}
bool PerceptionFaults()
{
	const auto Settings = PerceptionConfig();
	std::size_t Sites = 0;
	{
		FRuntimeInstance Runtime;
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready);
		Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(Sites != 0);
	for (std::size_t Fault = 0; Fault < Sites; ++Fault)
	{
		FRuntimeInstance Runtime; auto Prior = FRuntimeConfig{}; Prior.MaxAgents = 0;
		REQUIRE(Runtime.Prepare(Prior) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Failure(Fault); Status = Runtime.Prepare(Settings); }
		REQUIRE(Status == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
	}
	FPerceptionReplaySetup Setup; Setup.Config = Settings;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	std::size_t ReplaySites = 0;
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.PreparePerceptionReplay(Owner, Setup, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
		ReplaySites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	REQUIRE(ReplaySites != 0);
	for (std::size_t Fault = 0; Fault < ReplaySites; ++Fault)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		ERuntimeStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Failure(Fault); Status = Runtime.PreparePerceptionReplay(Owner, Setup, {}, std::span{&Stop, 1}); }
		REQUIRE(Status == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
	}
	std::printf("perception cold allocation sites=%zu replay=%zu\n", Sites, ReplaySites);
	return true;
}
bool PerceptionPipeline(bool bMasked = false)
{
	auto Settings = PerceptionConfig(); FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Runtime, Owner, 10) && Listener.Prepare(Runtime, Owner, 20));
	auto Register = PerceptionListener();
	REQUIRE(Listener.Send(Register));
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t AcousticBytes = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, AcousticBytes) == ERuntimeStatus::Ready);
	auto Emit = PerceptionSound(std::span{Acoustic}.first(AcousticBytes));
	REQUIRE(Sound.Send(Emit) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Registered; FStimulusCommandReply Emitted;
	REQUIRE(Listener.Receive(Registered) && Registered.Disposition == EHearingDisposition::Ready
		&& Sound.Receive(Emitted) && Emitted.Disposition == EStimulusDisposition::Selected);
	std::array<std::byte, 65536> Frame; FStagePublication Publication;
	REQUIRE(Runtime.CopyStagePublication(Owner, StimulusStageId, Frame, Publication) == ERuntimeStatus::Ready);
	std::array<FAgentSourceKey, 2> Sources; std::array<FStimulusFrameEvent, 8> Events; std::array<FStimulusFrameAmbient, 8> Ambient;
	FStimulusFrameView Sealed;
	REQUIRE(DecodeStimulusFrame(std::span{Frame}.first(Publication.ByteCount), {Sources, Events, Ambient}, Sealed) == ERuntimeStatus::Ready
		&& Sealed.Tick == 1 && Sealed.Events.size() == 1 && Sealed.Events[0].Source == FAgentSourceKey{10, 1, 10}
		&& Sealed.Events[0].EmissionTimeUs == 0);
	for (unsigned Tick = 0; Tick < 68; ++Tick) { REQUIRE(PerceptionStep(Runtime, Owner)); }
	FHearingCommandView Update = PerceptionListener(70, bMasked);
	Update.Kind = EHearingCommand::UpdateListener; Update.ListenerIncarnation = Registered.Listener.Incarnation;
	REQUIRE(Listener.Send(Update) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Updated;
	REQUIRE(Listener.Receive(Updated) && Updated.Disposition == EHearingDisposition::Ready);
	FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 1;
	REQUIRE(Listener.Send(Read) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Result;
	REQUIRE(Listener.Receive(Result) && Result.Disposition == EHearingDisposition::Ready
		&& Result.Result.Disposition == (bMasked ? EHearingDisposition::Masked : EHearingDisposition::Heard)
		&& Result.Result.Sound == FStimulusLogicalKey{{10, 1, 10}, 5, 1, 1} && Result.Result.Propagation.ArrivalUs == 1000000);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool PerceptionPhases()
{
	auto Settings = PerceptionConfig();
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Runtime, Owner, 10) && Listener.Prepare(Runtime, Owner, 20));
	auto Register = PerceptionListener(); Register.Sample.Position = {0, 0, 0};
	FHearingCommandReply Reply;
	REQUIRE(Listener.Send(Register) && PerceptionStep(Runtime, Owner) && Listener.Receive(Reply) && Reply.Disposition == EHearingDisposition::Ready);
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
	auto Emit = PerceptionSound(std::span{Acoustic}.first(Written));
	for (bool bReleaseFirst : {false, true})
	{
		const std::uint64_t Ordinal = bReleaseFirst ? 2 : 1;
		Emit.Event.Sequence = Ordinal;
		FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = Ordinal;
		FStimulusCommandReply Emitted;
		REQUIRE(Listener.Send(Read) && Sound.Send(Emit) && PerceptionStep(Runtime, Owner)
			&& Sound.Receive(Emitted) && Emitted.Disposition == EStimulusDisposition::Selected
			&& Listener.Receive(Reply) && Reply.Disposition == EHearingDisposition::Ready && Reply.Result.Disposition == EHearingDisposition::Heard);
		auto Release = Read; Release.Kind = EHearingCommand::ReleaseResult;
		if (bReleaseFirst) { REQUIRE(Listener.Send(Release) && Listener.Send(Read)); }
		else { REQUIRE(Listener.Send(Read) && Listener.Send(Release)); }
		REQUIRE(PerceptionStep(Runtime, Owner));
		bool bRead = false, bReleased = false;
		for (unsigned Index = 0; Index < 2; ++Index)
		{
			REQUIRE(Listener.Receive(Reply));
			if (Reply.Kind == EHearingCommand::ReadResult) { REQUIRE(!bRead && Reply.Disposition == EHearingDisposition::UnknownResult); bRead = true; }
			else { REQUIRE(Reply.Kind == EHearingCommand::ReleaseResult && !bReleased && Reply.Disposition == EHearingDisposition::Ready); bReleased = true; }
		}
		REQUIRE(bRead && bReleased);
	}
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool PerceptionPressure()
{
	auto Settings = PerceptionConfig();
	Settings.Hearing.MaxResults = 2; Settings.Hearing.MaxResultsPerSource = 1; Settings.Hearing.MaxPendingPairs = 2;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Silent, Healthy;
	REQUIRE(Silent.Prepare(Runtime, Owner, 10) && Healthy.Prepare(Runtime, Owner, 20));
	auto Register = PerceptionListener(); Register.Sample.Position = {0, 0, 0};
	REQUIRE(Silent.Send(Register) && Healthy.Send(Register) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply ListenerReply;
	REQUIRE(Silent.Receive(ListenerReply) && ListenerReply.Disposition == EHearingDisposition::Ready
		&& Healthy.Receive(ListenerReply) && ListenerReply.Disposition == EHearingDisposition::Ready);
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
	auto Emit = PerceptionSound(std::span{Acoustic}.first(Written));
	for (std::uint64_t Sequence = 1; Sequence <= 5; ++Sequence)
	{
		Emit.Event.Sequence = Sequence;
		FStimulusCommandReply Emitted;
		REQUIRE(Silent.Send(Emit) && PerceptionStep(Runtime, Owner) && Silent.Receive(Emitted)
			&& Emitted.Disposition == EStimulusDisposition::Selected);
		FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = Sequence + 1;
		auto Release = Read; Release.Kind = EHearingCommand::ReleaseResult;
		REQUIRE(Healthy.Send(Read) && PerceptionStep(Runtime, Owner)
			&& Healthy.Receive(ListenerReply) && ListenerReply.Disposition == EHearingDisposition::Ready
			&& ListenerReply.Result.Disposition == EHearingDisposition::Heard
			&& ListenerReply.Result.Sound.Sequence == Sequence && ListenerReply.Result.Listener.Source == FAgentSourceKey{20, 1, 20}
			&& Healthy.Send(Release) && PerceptionStep(Runtime, Owner) && Healthy.Receive(ListenerReply) && ListenerReply.Disposition == EHearingDisposition::Ready);
	}
	Silent.Producer.RequestClose();
	Emit.Event.Sequence = 1;
	FStimulusCommandReply Emitted;
	REQUIRE(Healthy.Send(Emit) && PerceptionStep(Runtime, Owner) && Healthy.Receive(Emitted)
		&& Emitted.Disposition == EStimulusDisposition::Selected);
	FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 7;
	REQUIRE(Healthy.Send(Read) && PerceptionStep(Runtime, Owner) && Healthy.Receive(ListenerReply)
		&& ListenerReply.Disposition == EHearingDisposition::Ready && ListenerReply.Result.Disposition == EHearingDisposition::Heard
		&& ListenerReply.Result.Sound.Source == FAgentSourceKey{20, 1, 20} && ListenerReply.Result.Listener.Source == FAgentSourceKey{20, 1, 20});
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
struct FPerceptionCloseTrace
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
struct FPerceptionCloseCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FPerceptionCloseTrace, 4> Trace;
	std::array<FAdmissionControlRecord, 4> Controls;
	std::size_t Count = 0, ControlCount = 0;
};
bool PerceptionSourceCloseRecord(bool bBulk, FPerceptionCloseCapture& Capture)
{
	auto Settings = PerceptionConfig();
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Runtime, Owner, 10) && Listener.Prepare(Runtime, Owner, 20)
		&& Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Listener.Send(PerceptionListener()));
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, Written) == ERuntimeStatus::Ready
		&& Sound.Send(PerceptionSound(std::span{Acoustic}.first(Written))) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Registered, Result; FStimulusCommandReply Emitted;
	REQUIRE(Listener.Receive(Registered) && Registered.Disposition == EHearingDisposition::Ready && Sound.Receive(Emitted));
	Sound.Producer.RequestClose();
	FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 1;
	REQUIRE(Listener.Send(Read, 4));
	if (bBulk) { REQUIRE(PerceptionStep(Runtime, Owner, 3)); }
	else { REQUIRE(PerceptionStep(Runtime, Owner) && PerceptionStep(Runtime, Owner) && PerceptionStep(Runtime, Owner)); }
	REQUIRE(Listener.Receive(Result) && Result.Disposition == EHearingDisposition::Ready
		&& Result.Result.Disposition == EHearingDisposition::Cancelled && Result.Result.TerminalTick == 2
		&& Runtime.Stop() == ERuntimeStatus::Ready && Runtime.ReadPerceptionReplaySetup(Owner, Capture.Setup) == ERuntimeStatus::Ready);
	for (const auto Source : {10u, 20u})
	{
		while (Capture.Count < Capture.Trace.size())
		{
			auto& Entry = Capture.Trace[Capture.Count];
			const auto Status = Runtime.TryExtractAdmissionTrace(Owner, Source, Entry.Buffers(), Entry.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.Count;
		}
	}
	while (Capture.ControlCount < Capture.Controls.size())
	{
		const auto Status = Runtime.TryExtractAdmissionControl(Owner, Capture.Controls[Capture.ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.ControlCount;
	}
	REQUIRE(Capture.Count == 3 && Capture.ControlCount == 2);
	return true;
}
bool PerceptionBulkSourceClose()
{
	auto Single = RuntimeSupport::TryMakeUnique<FPerceptionCloseCapture>();
	auto Bulk = RuntimeSupport::TryMakeUnique<FPerceptionCloseCapture>();
	REQUIRE(Single && Bulk && PerceptionSourceCloseRecord(false, *Single) && PerceptionSourceCloseRecord(true, *Bulk)
		&& Single->Setup == Bulk->Setup && Single->Count == Bulk->Count && Single->ControlCount == Bulk->ControlCount);
	std::array<FAdmissionReplayRecord, 4> Inputs;
	for (std::size_t Index = 0; Index < Single->Count; ++Index)
	{
		const auto A = Single->Trace[Index].View(), B = Bulk->Trace[Index].View();
		REQUIRE(A.Record == B.Record && std::ranges::equal(A.Request, B.Request) && std::ranges::equal(A.Reply, B.Reply)
			&& std::ranges::equal(A.InputSnapshot, B.InputSnapshot) && std::ranges::equal(A.ReplySnapshot, B.ReplySnapshot));
		Inputs[Index] = A;
	}
	REQUIRE(std::equal(Single->Controls.begin(), Single->Controls.begin() + Single->ControlCount, Bulk->Controls.begin()));
	for (bool bNative : {false, true})
	{
		auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner;
		REQUIRE(Replay && Replay->Prepare(Single->Setup.Config) == ERuntimeStatus::Ready && Replay->Start(Owner) == ERuntimeStatus::Ready
			&& Replay->PreparePerceptionReplay(Owner, Single->Setup, std::span{Inputs}.first(Single->Count),
				std::span{Single->Controls}.first(Single->ControlCount)) == ERuntimeStatus::Ready);
		FRuntimeObservation Observation;
		if (bNative)
		{
			FRuntimeWorker Worker;
			REQUIRE(Replay->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Replay, Owner) == ERuntimeWorkerStatus::Ready
				&& Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation WorkerObservation;
			REQUIRE(Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready && WorkerObservation.Status == ERuntimeWorkerStatus::Ready);
			Observation = WorkerObservation.Runtime;
		}
		else { REQUIRE(PerceptionStep(*Replay, Owner, 4) && Replay->TryObserve(Observation) == ERuntimeStatus::Ready); }
		REQUIRE(Observation.Clock.Tick == 4 && Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0);
	}
	return true;
}
bool PerceptionLifecycle()
{
	REQUIRE(PerceptionBulkSourceClose());
	auto Settings = PerceptionConfig();
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Runtime, Owner, 10) && Listener.Prepare(Runtime, Owner, 20)
		&& Listener.Send(PerceptionListener()) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Registered;
	REQUIRE(Listener.Receive(Registered) && Registered.Disposition == EHearingDisposition::Ready);
	FStimulusCommandView Pin; Pin.Kind = EStimulusCommand::PinFrame; Pin.FrameTick = 1;
	REQUIRE(Sound.Send(Pin) && PerceptionStep(Runtime, Owner));
	FStimulusCommandReply Pinned;
	REQUIRE(Sound.Receive(Pinned) && Pinned.Disposition == EStimulusDisposition::Ready && Pinned.Pin.Ordinal != 0
		&& Runtime.Stop() == ERuntimeStatus::Ready);
	auto Disabled = Settings; Disabled.Stimulus.bEnabled = false; Disabled.Hearing.bEnabled = false;
	REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::Ready && Runtime.Reset() == ERuntimeStatus::Ready
		&& Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	FPerceptionReplaySetup Setup;
	REQUIRE(Runtime.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::Ready
		&& Setup.Stimulus.NextFramePin > Pinned.Pin.Ordinal && Setup.Hearing.NextListener > Registered.Listener.Incarnation);
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	FRuntimeInstance Replay; FRuntimeOwner ReplayOwner;
	REQUIRE(Replay.Prepare(Settings) == ERuntimeStatus::Ready && Replay.Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay.PreparePerceptionReplay(ReplayOwner, Setup, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready
		&& Replay.Prepare(Settings) == ERuntimeStatus::Ready && Replay.Start(ReplayOwner) == ERuntimeStatus::Ready);
	for (unsigned Case = 0; Case < 5; ++Case)
	{
		auto Invalid = Setup;
		switch (Case)
		{
			case 0: Invalid.Stimulus.NextFramePin = 0; break;
			case 1: Invalid.Hearing.NextListener = 1; break;
			case 2: Invalid.Hearing.NextResult = UINT64_MAX; break;
			case 3: Invalid.Config.RateNumerator = 71; break;
			case 4: Invalid.Config.Hearing.Categories[0].MaxRangeM = 999; break;
		}
		FRuntimeObservation Before, After;
		REQUIRE(Replay.TryObserve(Before) == ERuntimeStatus::Ready);
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Replay.PreparePerceptionReplay(ReplayOwner, Invalid, {}, std::span{&Stop, 1}) == ERuntimeStatus::InvalidReplay
			&& Replay.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& Attempts == RuntimeSupport::FFallibleAllocation::AllocationAttempts());
	}
	REQUIRE(Replay.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool PerceptionHot()
{
	auto Settings = PerceptionConfig(); Settings.Admission.TraceRecordsPerStream = 0; Settings.Admission.MaxReplayRecords = 0;
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	REQUIRE(Runtime.Prepare(Settings) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Runtime, Owner, 10, 0) && Listener.Prepare(Runtime, Owner, 20, 0));
	auto Register = PerceptionListener(); Register.Sample.Position = {1, 0, 0};
	REQUIRE(Listener.Send(Register) && PerceptionStep(Runtime, Owner));
	FHearingCommandReply Registered, Reply;
	REQUIRE(Listener.Receive(Registered) && Registered.Disposition == EHearingDisposition::Ready);
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
	auto Emit = PerceptionSound(std::span{Acoustic}.first(Written));
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool Good = true; std::size_t Heap = 1; std::uint64_t Tick = 1;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		for (std::uint64_t Sequence = 1; Sequence <= 1100 && Good; ++Sequence)
		{
			auto Update = PerceptionListener(Tick + 1); Update.Sample.Position = {1, 0, 0};
			Update.Kind = EHearingCommand::UpdateListener; Update.ListenerIncarnation = Registered.Listener.Incarnation;
			Emit.Event.Sequence = Sequence; Emit.Event.EmissionTick = Tick;
			FStimulusCommandReply Emitted;
			Good = Listener.Send(Update) && Sound.Send(Emit) && PerceptionStep(Runtime, Owner)
				&& Listener.Receive(Reply) && Reply.Disposition == EHearingDisposition::Ready
				&& Sound.Receive(Emitted) && Emitted.Disposition == EStimulusDisposition::Selected;
			++Tick;
			FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = Sequence;
			auto Release = Read; Release.Kind = EHearingCommand::ReleaseResult;
			Good = Good && Listener.Send(Read) && PerceptionStep(Runtime, Owner)
				&& Listener.Receive(Reply) && Reply.Disposition == EHearingDisposition::Ready
				&& Reply.Result.Disposition == EHearingDisposition::Heard;
			++Tick;
			Good = Good && Listener.Send(Release) && PerceptionStep(Runtime, Owner)
				&& Listener.Receive(Reply) && Reply.Disposition == EHearingDisposition::Ready;
			++Tick;
		}
		Heap = AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
struct FPerceptionTrace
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
struct FPerceptionPublications
{
	std::array<std::byte, 65536> Stimulus{}, Hearing{};
	FStagePublication StimulusPublication, HearingPublication;
};
class FPerceptionObserverStage final : public IRuntimeStage
{
public:
	std::array<FPerceptionPublications, 6> Frames;
	std::size_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Count == Frames.size()) { return ERuntimeStatus::CapacityExceeded; }
		FStageReadView Stimulus, Hearing;
		if (Context.Read(StimulusStageId, Stimulus) != ERuntimeStatus::Ready || Context.Read(HearingStageId, Hearing) != ERuntimeStatus::Ready
			|| Stimulus.Publication.Tick != Context.Tick() || Hearing.Publication.Tick != Context.Tick()
			|| Stimulus.Bytes.size() > Frames[Count].Stimulus.size() || Hearing.Bytes.size() > Frames[Count].Hearing.size()) { return ERuntimeStatus::InvalidTransition; }
		auto& Frame = Frames[Count++];
		Frame.StimulusPublication = Stimulus.Publication; Frame.HearingPublication = Hearing.Publication;
		std::copy(Stimulus.Bytes.begin(), Stimulus.Bytes.end(), Frame.Stimulus.begin());
		std::copy(Hearing.Bytes.begin(), Hearing.Bytes.end(), Frame.Hearing.begin());
		return ERuntimeStatus::Ready;
	}
};
constexpr std::array<FStageEdge, 2> PerceptionObserverEdges{{
	{StimulusStageId, 99, EStageVisibility::SameTick}, {HearingStageId, 99, EStageVisibility::SameTick}}};
struct FPerceptionCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FPerceptionPublications, 6> Frames;
	std::array<FPerceptionTrace, 16> Trace;
	std::array<FAdmissionControlRecord, 16> Controls;
	std::size_t TraceCount = 0, ControlCount = 0;
};
bool PerceptionRecord(FPerceptionCapture& Capture, bool bReverse)
{
	auto Settings = PerceptionConfig(); Settings.MaxStages = 3; Settings.MaxStageDependencies = 3; Settings.StageBudget = 1;
	auto Observer = RuntimeSupport::TryMakeShared<FPerceptionObserverStage>(); REQUIRE(Observer);
	const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
	FRuntimeInstance Live; FRuntimeOwner Owner;
	REQUIRE(Live.Prepare(Settings, std::span{&Registration, 1}, PerceptionObserverEdges) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready);
	FPerceptionPort Sound, Listener;
	REQUIRE(Sound.Prepare(Live, Owner, 10) && Listener.Prepare(Live, Owner, 20)
		&& Live.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({1, std::numeric_limits<double>::denorm_min()}, Acoustic, Written) == ERuntimeStatus::Ready);
	const auto Emit = PerceptionSound(std::span{Acoustic}.first(Written));
	auto Register = PerceptionListener(3); Register.Sample.Position = {1, 0, 0};
	std::atomic_uint Phase{0}; std::atomic_bool SoundGood{false}, ListenerGood{false};
	auto Produce = [&](FPerceptionPort& Port, bool bSound)
	{
		const auto Required = (bSound == bReverse) ? 1u : 0u;
		while (Phase.load(std::memory_order_acquire) != Required) { std::this_thread::yield(); }
		const bool Good = bSound ? Port.Send(Emit, 3) : Port.Send(Register, 3);
		(bSound ? SoundGood : ListenerGood).store(Good, std::memory_order_release);
		Phase.fetch_add(1, std::memory_order_release);
	};
	std::thread First([&] { Produce(Sound, true); });
	std::thread Second([&] { Produce(Listener, false); });
	First.join(); Second.join();
	REQUIRE(SoundGood && ListenerGood);
	FHearingCommandReply Registered, Result; FStimulusCommandReply Emitted;
	for (std::size_t Index = 0; Index < Capture.Frames.size(); ++Index)
	{
		const std::uint64_t Tick = Index + 1;
		if (Tick == 4)
		{
			REQUIRE(Sound.Receive(Emitted) && Emitted.Disposition == EStimulusDisposition::Selected
				&& Listener.Receive(Registered) && Registered.Disposition == EHearingDisposition::Ready);
			FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 1;
			REQUIRE(Listener.Send(Read, Tick));
		}
		if (Tick == 5)
		{
			REQUIRE(Listener.Receive(Result) && Result.Disposition == EHearingDisposition::Ready
				&& Result.Result.Disposition == EHearingDisposition::Heard && Result.Result.Propagation.ReceivedDb > 0);
			FHearingCommandView Release; Release.Kind = EHearingCommand::ReleaseResult; Release.ResultOrdinal = 1;
			REQUIRE(Listener.Send(Release, Tick));
		}
		REQUIRE(PerceptionStep(Live, Owner));
		auto& Frame = Capture.Frames[Index];
		REQUIRE(Live.CopyStagePublication(Owner, StimulusStageId, Frame.Stimulus, Frame.StimulusPublication) == ERuntimeStatus::Ready
			&& Live.CopyStagePublication(Owner, HearingStageId, Frame.Hearing, Frame.HearingPublication) == ERuntimeStatus::Ready);
	}
	REQUIRE(Listener.Receive(Result) && Result.Disposition == EHearingDisposition::Ready && Live.Stop() == ERuntimeStatus::Ready
		&& Live.ReadPerceptionReplaySetup(Owner, Capture.Setup) == ERuntimeStatus::Ready);
	for (const auto Source : {10u, 20u})
	{
		while (Capture.TraceCount < Capture.Trace.size())
		{
			auto& Entry = Capture.Trace[Capture.TraceCount];
			const auto Status = Live.TryExtractAdmissionTrace(Owner, Source, Entry.Buffers(), Entry.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.TraceCount;
		}
	}
	while (Capture.ControlCount < Capture.Controls.size())
	{
		const auto Status = Live.TryExtractAdmissionControl(Owner, Capture.Controls[Capture.ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		REQUIRE(Status == ERuntimeStatus::Ready); ++Capture.ControlCount;
	}
	REQUIRE(Capture.TraceCount == 4 && Capture.ControlCount != 0);
	return true;
}
bool PerceptionReplay()
{
	auto Capture = RuntimeSupport::TryMakeUnique<FPerceptionCapture>();
	auto Reversed = RuntimeSupport::TryMakeUnique<FPerceptionCapture>();
	REQUIRE(Capture && Reversed && PerceptionRecord(*Capture, false) && PerceptionRecord(*Reversed, true));
	REQUIRE(Capture->Setup == Reversed->Setup && Capture->TraceCount == Reversed->TraceCount && Capture->ControlCount == Reversed->ControlCount);
	for (std::size_t Index = 0; Index < Capture->TraceCount; ++Index)
	{
		const auto Left = Capture->Trace[Index].View(), Right = Reversed->Trace[Index].View();
		REQUIRE(Left.Record == Right.Record && std::ranges::equal(Left.Request, Right.Request) && std::ranges::equal(Left.Reply, Right.Reply)
			&& std::ranges::equal(Left.InputSnapshot, Right.InputSnapshot) && std::ranges::equal(Left.ReplySnapshot, Right.ReplySnapshot));
	}
	REQUIRE(std::equal(Capture->Controls.begin(), Capture->Controls.begin() + Capture->ControlCount, Reversed->Controls.begin()));
	std::array<FAdmissionReplayRecord, 16> Records;
	for (std::size_t Index = 0; Index < Capture->TraceCount; ++Index) { Records[Index] = Capture->Trace[Index].View(); }
	const auto Inputs = std::span{Records}.first(Capture->TraceCount);
	const auto Controls = std::span{Capture->Controls}.first(Capture->ControlCount);
	for (bool bNative : {false, true})
	{
		auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner;
		auto Observer = RuntimeSupport::TryMakeShared<FPerceptionObserverStage>(); REQUIRE(Observer);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Observer};
		REQUIRE(Runtime && Runtime->Prepare(Capture->Setup.Config, std::span{&Registration, 1}, PerceptionObserverEdges) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
			&& Runtime->PreparePerceptionReplay(Owner, Capture->Setup, Inputs, Controls) == ERuntimeStatus::Ready
			&& Runtime->Pause(Owner) == ERuntimeStatus::Ready);
		FPerceptionPublications Frame;
		FRuntimeObservation Observation;
		if (bNative)
		{
			FRuntimeWorker Worker;
			REQUIRE(Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation WorkerObservation;
			REQUIRE(Worker.TryObserve(WorkerObservation) == ERuntimeWorkerStatus::Ready && WorkerObservation.Status == ERuntimeWorkerStatus::Ready
				&& Worker.CopyStagePublication(StimulusStageId, Frame.Stimulus, Frame.StimulusPublication) == ERuntimeStatus::Ready
				&& Worker.CopyStagePublication(HearingStageId, Frame.Hearing, Frame.HearingPublication) == ERuntimeStatus::Ready);
			Observation = WorkerObservation.Runtime;
		}
		else
		{
			FRuntimeExecutionSession Session;
			REQUIRE(FRuntimeExecutionSession::Claim(Runtime, Owner, Session, true) == ERuntimeStatus::Ready);
			for (std::size_t Index = 0; Index < Capture->Frames.size(); ++Index)
			{
				FRuntimeAdvanceResult Advanced;
				REQUIRE(Session.StepTicks(1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready
					&& Session.CopyStagePublication(StimulusStageId, Frame.Stimulus, Frame.StimulusPublication) == ERuntimeStatus::Ready
					&& Session.CopyStagePublication(HearingStageId, Frame.Hearing, Frame.HearingPublication) == ERuntimeStatus::Ready);
				const auto& Expected = Capture->Frames[Index];
				REQUIRE(Frame.StimulusPublication == Expected.StimulusPublication && Frame.HearingPublication == Expected.HearingPublication
					&& std::equal(Frame.Stimulus.begin(), Frame.Stimulus.begin() + Frame.StimulusPublication.ByteCount, Expected.Stimulus.begin())
					&& std::equal(Frame.Hearing.begin(), Frame.Hearing.begin() + Frame.HearingPublication.ByteCount, Expected.Hearing.begin()));
			}
			REQUIRE(Session.TryObserve(Observation) == ERuntimeStatus::Ready);
		}
		REQUIRE(Observer->Count == Capture->Frames.size());
		for (std::size_t Index = 0; Index < Observer->Count; ++Index)
		{
			const auto& Actual = Observer->Frames[Index]; const auto& ExpectedTick = Capture->Frames[Index];
			REQUIRE(Actual.StimulusPublication == ExpectedTick.StimulusPublication && Actual.HearingPublication == ExpectedTick.HearingPublication
				&& std::equal(Actual.Stimulus.begin(), Actual.Stimulus.begin() + Actual.StimulusPublication.ByteCount, ExpectedTick.Stimulus.begin())
				&& std::equal(Actual.Hearing.begin(), Actual.Hearing.begin() + Actual.HearingPublication.ByteCount, ExpectedTick.Hearing.begin()));
		}
		const auto& Expected = Capture->Frames.back();
		REQUIRE(Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Clock.Tick == Capture->Frames.size()
			&& Observation.Admission.ReplayMismatches == 0 && Frame.StimulusPublication == Expected.StimulusPublication
			&& Frame.HearingPublication == Expected.HearingPublication
			&& std::equal(Frame.Stimulus.begin(), Frame.Stimulus.begin() + Frame.StimulusPublication.ByteCount, Expected.Stimulus.begin())
			&& std::equal(Frame.Hearing.begin(), Frame.Hearing.begin() + Frame.HearingPublication.ByteCount, Expected.Hearing.begin()));
	}
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	return (Case == "config" ? PerceptionConfigChecks() : Case == "faults" ? PerceptionFaults()
		: Case == "pipeline" ? (PerceptionPipeline() && PerceptionPipeline(true)) : Case == "replay" ? PerceptionReplay() : Case == "hot" ? PerceptionHot() : Case == "lifecycle" ? PerceptionLifecycle() : Case == "pressure" ? PerceptionPressure() : Case == "phase" ? PerceptionPhases() : false) ? 0 : 1;
}
