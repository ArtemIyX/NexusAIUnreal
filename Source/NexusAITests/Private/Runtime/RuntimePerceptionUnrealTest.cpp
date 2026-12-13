#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "Runtime/UnrealRuntimeHost.h"

#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <thread>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
namespace
{
struct FUnrealPerceptionTrace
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
struct FUnrealPerceptionCapture
{
	std::array<std::byte, 65536> Stimulus{}, Hearing{};
	FStagePublication StimulusPublication, HearingPublication;
	std::array<FUnrealPerceptionTrace, 8> Trace;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::array<FAdmissionReplayRecord, 8> Inputs;
	std::size_t InputCount = 0, ControlCount = 0;
};
struct FUnrealPerceptionPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FSnapshotStore Snapshots;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Source) noexcept
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.TraceRecords = 8; Limits.InputSnapshotClones = 0; Limits.MaxSnapshotBytes = 4096;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {80, Source, 0}, {80, Source, 1}, {80, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Snapshots.Prepare({4, 4096, 32, 128 * 1024}) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint64_t Sequence, std::uint64_t Route, std::uint32_t Schema, std::span<const std::byte> Bytes, const AITransport::FSnapshotLease* Input = nullptr) noexcept
	{
		AITransport::FRequestTicket Ticket;
		return Producer.TryRequest({Sequence, 0, Route, Schema, Bytes}, Input, Ticket) == AITransport::ETransportStatus::Success;
	}
};
FRuntimeConfig UnrealPerceptionConfig()
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 2; Config.MaxStageDependencies = 1; Config.StageBudget = 0;
	Config.MaxStageOutputBytes = 65536;
	Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = 8;
	Config.Admission.TraceRecordsPerStream = 8; Config.Admission.MaxReplayRecords = 8;
	Config.Admission.MaxSnapshotBytes = 4096; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Stimulus.bEnabled = true; Config.Stimulus.CategoryCount = 1;
	Config.Stimulus.Categories[0] = {1, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Config.Hearing.bEnabled = true; Config.Hearing.CategoryCount = 1;
	Config.Hearing.Categories[0] = {1, Hearing::EHearingBand::Low, 1000, 0, 0};
	Config.Hearing.PathPolicy = EHearingPathPolicy::Flat;
	return Config;
}
bool UnrealPerceptionStep(FRuntimeInstance& Runtime, FRuntimeOwner Owner) noexcept
{
	FRuntimeAdvanceResult Out;
	return Runtime.StepTicks(Owner, 1, Out) == ERuntimeStatus::Ready && Out.FirstFailure == ERuntimeStatus::Ready;
}
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimePerceptionWorkerReplayTest, "NexusAI.Runtime.Perception.WorkerReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuntimePerceptionWorkerReplayTest::RunTest(const FString&)
{
	using namespace Nexus;
	using namespace AIRuntime;
	using namespace AIRuntime::Tests;
	auto Capture = RuntimeSupport::TryMakeUnique<FUnrealPerceptionCapture>();
	if (!TestTrue(TEXT("Capture storage"), bool(Capture))) { return false; }
	const auto Config = UnrealPerceptionConfig();
	FRuntimeInstance Live; FRuntimeOwner Owner;
	if (!TestTrue(TEXT("Prepare/start perception"), Live.Prepare(Config) == ERuntimeStatus::Ready && Live.Start(Owner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealPerceptionPort Sound, Listener;
	if (!TestTrue(TEXT("Independent sources"), Sound.Prepare(Live, Owner, 10) && Listener.Prepare(Live, Owner, 20)
		&& Live.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready)) { return false; }
	FHearingCommandView Register; Register.Kind = EHearingCommand::RegisterListener; Register.ListenerId = 7;
	Register.Sample.Tick = 1; Register.Sample.Revision = 1; Register.Sample.Position = {1, 0, 0};
	Register.Sample.Reception.SampleTimeUs = 14285; Register.Sample.Reception.EnvironmentDb = 0;
	std::array<std::byte, 4096> Bytes; std::size_t Written = 0;
	if (!TestTrue(TEXT("Register listener"), EncodeHearingCommand(Register, Bytes, Written) == ERuntimeStatus::Ready
		&& Listener.Send(1, HearingStageId, HearingCommandSchema, std::span{Bytes}.first(Written)))) { return false; }
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t AcousticBytes = 0;
	if (!TestTrue(TEXT("Acoustic payload"), EncodeHearingAcousticPayload({1, std::numeric_limits<double>::denorm_min()}, Acoustic, AcousticBytes) == ERuntimeStatus::Ready)) { return false; }
	FStimulusCommandView Emit; Emit.Kind = EStimulusCommand::Emit; Emit.Event.Emitter = 5; Emit.Event.Generation = 1;
	Emit.Event.Sequence = 1; Emit.Event.Category = 1; Emit.Event.Strength = 1; Emit.Event.Payload = std::span{Acoustic}.first(AcousticBytes);
	std::array<std::byte, 4096> SnapshotBytes; std::size_t Snapshot = 0;
	AITransport::FSnapshotLease Input;
	if (!TestTrue(TEXT("Publish sound"), EncodeStimulusCommand(Emit, Bytes, SnapshotBytes, Written, Snapshot) == ERuntimeStatus::Ready
		&& Sound.Snapshots.TryPublish(StimulusCommandSchema, 1, std::span{SnapshotBytes}.first(Snapshot)) == AITransport::ETransportStatus::Success
		&& Sound.Snapshots.TryAcquireLatest(Input) == AITransport::ETransportStatus::Success
		&& Sound.Send(1, StimulusStageId, StimulusCommandSchema, std::span{Bytes}.first(Written), &Input) && UnrealPerceptionStep(Live, Owner))) { return false; }
	AITransport::FRequestReply Raw;
	FHearingCommandReply Registered; FStimulusCommandReply Emitted;
	if (!TestTrue(TEXT("Canonical listener/sound acceptance"), Listener.Replies.TryReceive(Raw) == AITransport::ETransportStatus::Success
		&& DecodeHearingReply(Raw.GetPayload(), Registered) == ERuntimeStatus::Ready && Registered.Disposition == EHearingDisposition::Ready
		&& Sound.Replies.TryReceive(Raw) == AITransport::ETransportStatus::Success
		&& DecodeStimulusReply(Raw.GetPayload(), Emitted) == ERuntimeStatus::Ready && Emitted.Disposition == EStimulusDisposition::Selected)) { return false; }
	FHearingCommandView Read; Read.Kind = EHearingCommand::ReadResult; Read.ResultOrdinal = 1;
	if (!TestTrue(TEXT("Read heard result"), EncodeHearingCommand(Read, Bytes, Written) == ERuntimeStatus::Ready
		&& Listener.Send(2, HearingStageId, HearingCommandSchema, std::span{Bytes}.first(Written)) && UnrealPerceptionStep(Live, Owner)
		&& Listener.Replies.TryReceive(Raw) == AITransport::ETransportStatus::Success)) { return false; }
	FHearingCommandReply Result;
	if (!TestTrue(TEXT("Positive SPL stays above zero threshold"), DecodeHearingReply(Raw.GetPayload(), Result) == ERuntimeStatus::Ready
		&& Result.Disposition == EHearingDisposition::Ready && Result.Result.Disposition == EHearingDisposition::Heard
		&& Result.Result.Propagation.ReceivedDb > 0)) { return false; }
	if (!TestTrue(TEXT("Copied frames and bounded stop"), Live.CopyStagePublication(Owner, StimulusStageId, Capture->Stimulus, Capture->StimulusPublication) == ERuntimeStatus::Ready
		&& Live.CopyStagePublication(Owner, HearingStageId, Capture->Hearing, Capture->HearingPublication) == ERuntimeStatus::Ready
		&& Live.Stop() == ERuntimeStatus::Ready)) { return false; }
	FPerceptionReplaySetup Setup;
	if (!TestTrue(TEXT("Combined replay setup"), Live.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::Ready)) { return false; }
	for (const auto Source : {10u, 20u})
	{
		while (Capture->InputCount < Capture->Trace.size())
		{
			auto& Entry = Capture->Trace[Capture->InputCount];
			const auto Status = Live.TryExtractAdmissionTrace(Owner, Source, Entry.Buffers(), Entry.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			if (!TestTrue(TEXT("Input trace"), Status == ERuntimeStatus::Ready)) { return false; }
			Capture->Inputs[Capture->InputCount++] = Entry.View();
		}
	}
	while (Capture->ControlCount < Capture->Controls.size())
	{
		const auto Status = Live.TryExtractAdmissionControl(Owner, Capture->Controls[Capture->ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		if (!TestTrue(TEXT("Control trace"), Status == ERuntimeStatus::Ready)) { return false; }
		++Capture->ControlCount;
	}
	auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner ReplayOwner;
	if (!TestTrue(TEXT("Prepare worker replay"), Replay && Replay->Prepare(Config) == ERuntimeStatus::Ready && Replay->Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay->PreparePerceptionReplay(ReplayOwner, Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
			std::span{Capture->Controls}.first(Capture->ControlCount)) == ERuntimeStatus::Ready && Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Transfer to Unreal worker"), Host.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready)) { return false; }
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog([&]
	{
		const double Deadline = FPlatformTime::Seconds() + 10;
		while (!Finished.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline) { std::this_thread::yield(); }
		if (!Finished.load(std::memory_order_acquire)) { TimedOut.store(true); static_cast<void>(Host.RequestStop()); }
	});
	const auto Joined = Host.Join();
	Finished.store(true, std::memory_order_release); Watchdog.join();
	if (!TestTrue(TEXT("Worker finishes while game thread blocked"), Joined == ERuntimeWorkerStatus::Ready && !TimedOut)) { return false; }
	FRuntimeWorkerObservation Observation;
	std::array<std::byte, 65536> Actual; FStagePublication Publication;
	if (!TestTrue(TEXT("Stopped exact replay"), Host.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Clock.Tick == 2
		&& Observation.Runtime.Admission.ReplayMismatches == 0
		&& Host.CopyStagePublication(StimulusStageId, Actual, Publication) == ERuntimeStatus::Ready
		&& Publication == Capture->StimulusPublication
		&& std::equal(Actual.begin(), Actual.begin() + Publication.ByteCount, Capture->Stimulus.begin())
		&& Host.CopyStagePublication(HearingStageId, Actual, Publication) == ERuntimeStatus::Ready
		&& Publication == Capture->HearingPublication
		&& std::equal(Actual.begin(), Actual.begin() + Publication.ByteCount, Capture->Hearing.begin()))) { return false; }
	return true;
}
#endif
