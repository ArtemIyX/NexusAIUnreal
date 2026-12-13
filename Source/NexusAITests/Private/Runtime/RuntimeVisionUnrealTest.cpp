#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "Runtime/UnrealRuntimeHost.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <thread>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
namespace
{
struct FUnrealVisionPort
{
	AITransport::FRequestChannel Channel; AITransport::FRequestProducer Producer; AITransport::FReplyConsumer Replies;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id) noexcept
	{
		AITransport::FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
		Limits.MaxSnapshotBytes = 32768; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 8;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {80, Id, 0}, {80, Id, 1}, {80, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(std::uint64_t Sequence, std::uint32_t Schema, std::span<const std::byte> Bytes, const AITransport::FSnapshotLease* Input = nullptr) noexcept
	{
		AITransport::FRequestTicket Ticket;
		return Producer.TryRequest({Sequence, 0, VisionStageId, Schema, Bytes}, Input, Ticket) == AITransport::ETransportStatus::Success;
	}
};
struct FUnrealVisionTrace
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
struct FUnrealVisionCapture
{
	std::array<FUnrealVisionTrace, 8> Trace;
	std::array<FAdmissionReplayRecord, 8> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::array<std::byte, 32768> DispatchBytes;
	FVisionReplayDispatch Dispatch;
	std::size_t InputCount = 0, ControlCount = 0;
	std::array<std::byte, 65536> FinalFrame;
	FStagePublication Publication;
};
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuntimeVisionWorkerReplayTest, "NexusAI.Runtime.Vision.WorkerReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuntimeVisionWorkerReplayTest::RunTest(const FString&)
{
	using namespace Nexus; using namespace AIRuntime; using namespace AIRuntime::Tests; using namespace AITransport;
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Capture = RuntimeSupport::TryMakeUnique<FUnrealVisionCapture>();
	if (!TestTrue(TEXT("Prepared storage"), bool(Runtime) && bool(Capture))) { return false; }
	FRuntimeConfig Config; Config.MaxAgents = 0; Config.MaxStages = 1; Config.StageBudget = 0; Config.MaxStageDependencies = 0;
	Config.MaxStageOutputBytes = 65536; Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = 8;
	Config.Admission.TraceRecordsPerStream = 8; Config.Admission.MaxReplayRecords = 16;
	Config.Admission.MaxSnapshotBytes = 32768; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Vision.bEnabled = true; Config.Vision.Profile.Limits = {1, 1, 1, 4, 8, 0, 2, 1, 1024 * 1024};
	Config.Vision.Profile.NearCandidates = 1; Config.Vision.Profile.FarCandidates = 1;
	Config.Vision.Profile.PointWeights.fill(0); Config.Vision.Profile.PointWeights[0] = 1;
	Config.Vision.Profile.MinimumHoldUs = 0; Config.Vision.Profile.Hysteresis = 0; Config.Vision.Profile.Thresholds = {0, .001, .002, .003, .004};
	Config.Vision.MaxDispatchRecords = 8; Config.Vision.MaxDispatchBytes = 65536;
	FRuntimeOwner Owner; FUnrealVisionPort Source, Provider;
	FOwnedMessageLane Lane; FOwnedMessageProducer Outbound; FOwnedMessageConsumer Consumer;
	FProviderDataLease Context; const std::array<std::byte, 2> Revision{std::byte{1}, std::byte{20}};
	FVisionProviderHandle Handle;
	const FProviderDescriptor Descriptor{20, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres, {20, 1, 20}, VisionSolidRequestSchema, VisionSolidResultSchema, 4};
	if (!TestTrue(TEXT("Independent pure solid provider without foliage"), Runtime->Prepare(Config) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
		&& Source.Prepare(*Runtime, Owner, 10) && Provider.Prepare(*Runtime, Owner, 20)
		&& Lane.Prepare({4, 32768, 1024 * 1024}, {80, 99, 1}, {80, 20, 1}) == ETransportStatus::Success
		&& Lane.OpenRoles(Outbound, Consumer) == ETransportStatus::Success
		&& FProviderData::Prepare(VisionProviderContextSchema, Revision, {}, Context) == EProviderStatus::Ready
		&& Runtime->AttachVisionProvider(Owner, Descriptor, Context, std::move(Outbound), Handle) == ERuntimeStatus::Ready
		&& Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready)) { return false; }
	Vision::FVisionCandidateRef Candidate{{2, 1}, 0, Vision::EVisionPrefilter::Unknown};
	Vision::FVisionObserver Observer; Observer.Entity = {1, 1}; Observer.Audience = 77; Observer.Nearby = std::span{&Candidate, 1};
	Vision::FVisionTarget Target; Target.Entity = Candidate.Expected; Target.Points[0] = {5, 0, 0};
	FVisionCommandView Submit; Submit.Kind = EVisionCommand::SubmitFrame; Submit.Frame.Sequence = 1; Submit.Frame.SampleTick = 1; Submit.Frame.SolidProvider = 20;
	Submit.Frame.Observers = std::span{&Observer, 1}; Submit.Frame.Targets = std::span{&Target, 1};
	std::array<std::byte, 4096> Bytes; std::array<std::byte, 32768> Snapshot; std::size_t Written = 0, SnapshotBytes = 0;
	FSnapshotStore Store; FSnapshotLease Input;
	if (!TestTrue(TEXT("Owned complete frame before worker transfer"), Store.Prepare({2, 32768, 8, 128 * 1024}) == ETransportStatus::Success
		&& EncodeVisionCommand(Submit, Bytes, Snapshot, Written, SnapshotBytes) == ERuntimeStatus::Ready
		&& Store.TryPublish(VisionCommandSchema, 1, std::span{Snapshot}.first(SnapshotBytes)) == ETransportStatus::Success
		&& Store.TryAcquireLatest(Input) == ETransportStatus::Success && Source.Send(1, VisionCommandSchema, std::span{Bytes}.first(Written), &Input)
		&& Runtime->Pause(Owner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Automatic host"), Host.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready)) { return false; }
	FEvent* Start = FPlatformProcess::GetSynchEventFromPool(true); FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);
	bool bObserved = false; std::uint64_t ObservedTick = 0;
	std::thread External([&Source, &Provider, &Consumer, Start, Release, &bObserved, &ObservedTick]
	{
		Start->Wait();
		const double Deadline = FPlatformTime::Seconds() + 10;
		bool bAccepted = false, bResultSent = false, bResultAccepted = false, bReadSent = false;
		FRequestReply Reply; FOwnedMessage Message;
		std::array<std::byte, 4096> RequestBytes;
		while (FPlatformTime::Seconds() < Deadline)
		{
			if (!bAccepted && Source.Replies.TryReceive(Reply) == ETransportStatus::Success)
			{
				FVisionCommandReply Result;
				if (DecodeVisionReply(Reply.GetPayload(), Result) != ERuntimeStatus::Ready || Result.Disposition != EVisionDisposition::Ready) { break; }
				bAccepted = true;
			}
			if (!bResultSent && Consumer.TryReceive(Message) == ETransportStatus::Success)
			{
				std::array<Vision::FVisionRayRequest, 8> Rays; std::array<Vision::FVisionRayResult, 8> Results;
				FVisionProviderRequestView Request;
				if (DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), {Rays, {}, Results, {}}, Request) != ERuntimeStatus::Ready || Request.Solid.size() != 1) { break; }
				Results[0] = {Request.Solid[0].Sequence, Vision::EVisionRayOutcome::Clear, 1.0};
				FVisionProviderResultView Result; Result.Key = Request.Record.Key; Result.Capability = 1; Result.Schema = VisionSolidResultSchema;
				Result.Outcome = EProviderStatus::Ready; Result.ContextRevision = Request.ContextRevision; Result.Solid = std::span{Results}.first(1);
				std::size_t Count = 0;
				if (EncodeVisionProviderResult(Result, RequestBytes, Count) != ERuntimeStatus::Ready || !Provider.Send(1, VisionSolidResultSchema, std::span{RequestBytes}.first(Count))) { break; }
				bResultSent = true;
			}
			if (bResultSent && !bResultAccepted && Provider.Replies.TryReceive(Reply) == ETransportStatus::Success)
			{
				if (Reply.Completion.Outcome != ERequestOutcome::Completed) { break; }
				bResultAccepted = true;
			}
			if (bAccepted && bResultAccepted && !bReadSent)
			{
				FVisionCommandView Read; std::array<std::byte, 1> Empty; std::size_t Count = 0, Unused = 0;
				if (EncodeVisionCommand(Read, RequestBytes, Empty, Count, Unused) != ERuntimeStatus::Ready || !Source.Send(2, VisionCommandSchema, std::span{RequestBytes}.first(Count))) { break; }
				bReadSent = true;
			}
			if (bReadSent && Source.Replies.TryReceive(Reply) == ETransportStatus::Success)
			{
				FVisionCommandReply Result;
				if (DecodeVisionReply(Reply.GetPayload(), Result) == ERuntimeStatus::Ready && Result.Disposition == EVisionDisposition::Ready
					&& Result.Tick > 1 && Result.Counters.ActivePairs == 1 && Result.Counters.InFlight == 0 && Result.Counters.FailedResults == 0)
				{ bObserved = true; ObservedTick = Result.Tick; }
				break;
			}
			std::this_thread::yield();
		}
		Release->Trigger();
	});
	Start->Trigger(); Release->Wait(); External.join();
	FPlatformProcess::ReturnSynchEventToPool(Start); FPlatformProcess::ReturnSynchEventToPool(Release);
	const auto StopStatus = Host.RequestStop(); const auto JoinStatus = Host.Join();
	if (!TestTrue(TEXT("Pure external provider and actual decision completed while game thread blocked"), bObserved && ObservedTick > 1
		&& StopStatus == ERuntimeWorkerStatus::Ready && JoinStatus == ERuntimeWorkerStatus::Ready)) { return false; }
	FPerceptionReplaySetup Setup;
	if (!TestTrue(TEXT("Automatic recording exports nonempty dispatch"), Host.ReadPerceptionReplaySetup(Setup) == ERuntimeStatus::Ready && Setup.VisionDispatchCount == 1
		&& Host.CopyStagePublication(VisionStageId, Capture->FinalFrame, Capture->Publication) == ERuntimeStatus::Ready)) { return false; }
	std::array<Vision::FVisionObservation, 1> Observations; std::array<Vision::FVisionTransition, 16> Transitions;
	FRuntimeVisionOutputView Output;
	if (!TestTrue(TEXT("Actual visible decision retains original source sample"), DecodeVisionOutput(std::span{Capture->FinalFrame}.first(Capture->Publication.ByteCount),
		{Observations, Transitions}, Output) == ERuntimeStatus::Ready && Output.Observations.size() == 1 && Output.Observations[0].bHasFreshVisibility
		&& Output.Observations[0].PositionEstimate && Output.Observations[0].PositionEstimate->SampleUs == 14285
		&& Output.Observations[0].PositionEstimate->PositionM.X == 5 && Output.Observations[0].Audience == 77)) { return false; }
	for (const auto Id : {10u, 20u})
	{
		while (Capture->InputCount < Capture->Trace.size())
		{
			auto& Entry = Capture->Trace[Capture->InputCount]; const auto Status = Host.TryExtractAdmissionTrace(Id, Entry.Buffers(), Entry.Record);
			if (Status == ERuntimeStatus::Empty) { break; }
			if (!TestTrue(TEXT("Accepted trace"), Status == ERuntimeStatus::Ready)) { return false; }
			Capture->Inputs[Capture->InputCount++] = Entry.View();
		}
	}
	while (Capture->ControlCount < Capture->Controls.size())
	{
		const auto Status = Host.TryExtractAdmissionControl(Capture->Controls[Capture->ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		if (!TestTrue(TEXT("Control trace"), Status == ERuntimeStatus::Ready)) { return false; }
		++Capture->ControlCount;
	}
	std::size_t Count = 0;
	if (!TestTrue(TEXT("Canonical owned outbound bytes"), Host.CopyPerceptionVisionDispatch(0, Capture->DispatchBytes, Capture->Dispatch.Record, Count) == ERuntimeStatus::Ready)) { return false; }
	Capture->Dispatch.Bytes = std::span{Capture->DispatchBytes}.first(Count);
	auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner ReplayOwner;
	if (!TestTrue(TEXT("Whole-candidate replay"), Replay && Replay->Prepare(Config) == ERuntimeStatus::Ready && Replay->Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay->PreparePerceptionReplay(ReplayOwner, Setup, std::span{Capture->Inputs}.first(Capture->InputCount), std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, std::span{&Capture->Dispatch, 1}) == ERuntimeStatus::Ready
		&& Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost ReplayHost;
	if (!TestTrue(TEXT("Unreal replay worker"), ReplayHost.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready)) { return false; }
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog([&ReplayHost, &Finished, &TimedOut]
	{
		const double Deadline = FPlatformTime::Seconds() + 10;
		while (!Finished.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline) { std::this_thread::yield(); }
		if (!Finished.load(std::memory_order_acquire)) { TimedOut.store(true); static_cast<void>(ReplayHost.RequestStop()); }
	});
	const auto Joined = ReplayHost.Join(); Finished.store(true, std::memory_order_release); Watchdog.join();
	if (!TestTrue(TEXT("Replay completes without game-thread work"), Joined == ERuntimeWorkerStatus::Ready && !TimedOut)) { return false; }
	std::array<std::byte, 65536> Actual; FStagePublication Publication; FRuntimeWorkerObservation Observation;
	return TestTrue(TEXT("Exact native canonical replay and stop"), ReplayHost.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.Runtime.Admission.ReplayMismatches == 0 && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
		&& ReplayHost.CopyStagePublication(VisionStageId, Actual, Publication) == ERuntimeStatus::Ready && Publication == Capture->Publication
		&& std::equal(Actual.begin(), Actual.begin() + Publication.ByteCount, Capture->FinalFrame.begin()));
}
#endif
