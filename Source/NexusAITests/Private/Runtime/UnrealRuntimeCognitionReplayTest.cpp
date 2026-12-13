#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runtime/UnrealRuntimeHost.h"
#include "../Beliefs/BeliefRuntimeFixture.h"
#include "../../../../Tests/Standalone/AIRuntime/RuntimeCognitionFixture.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "CoreGlobals.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
namespace Nexus::AIRuntime::Tests
{
namespace
{
constexpr uint32 CognitionWatchdogMilliseconds = 10'000;
constexpr double CognitionWatchdogSeconds = 10;
struct FUnrealCognitionTrace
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
struct FUnrealCognitionCapture
{
	FPerceptionReplaySetup Setup;
	std::array<std::byte, 65536> Attention{};
	std::array<std::byte, 262144> Beliefs{};
	FStagePublication AttentionPublication, BeliefsPublication;
	std::array<FUnrealCognitionTrace, 8> Trace;
	std::array<FAdmissionReplayRecord, 8> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t InputCount = 0, ControlCount = 0;
	std::array<std::byte, 4096> Navigation{};
	Beliefs::FBeliefNavigationKey NavigationKey;
	std::size_t NavigationBytes = 0, VisibilityCount = 0;
	std::array<FBeliefNavigationVisibility, 8> Visibility;
};
struct FUnrealCognitionBarrier
{
	FEvent* Begin = FPlatformProcess::GetSynchEventFromPool(true);
	FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);
	~FUnrealCognitionBarrier()
	{
		if (Begin != nullptr) { FPlatformProcess::ReturnSynchEventToPool(Begin); }
		if (Release != nullptr) { FPlatformProcess::ReturnSynchEventToPool(Release); }
	}
};
FRuntimeConfig UnrealCognitionConfig()
{
	auto Value = Nexus::Perception::Tests::FBeliefRuntimeFixture::Config(true, true); Value.Vision.bEnabled = false;
	Value.Admission.TraceRecordsPerStream = 8; Value.Admission.MaxReplayRecords = 8; Value.Admission.MaxSnapshotBytes = 65536;
	return Value;
}
template <class T, class Decode> bool ReceiveCognitionReply(FCognitionPort& Port, T& Out, Decode Decoder,
	double Deadline, const std::atomic_bool& Abort) noexcept
{
	while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
	{
		const auto Status = Port.Replies.TryReceive(Port.Reply);
		if (Status == AITransport::ETransportStatus::Success)
		{
			return Port.Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed && Decoder(Port.Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
		}
		if (Status != AITransport::ETransportStatus::Empty) { return false; }
		std::this_thread::yield();
	}
	return false;
}
bool ObserveCognitionTick(FUnrealRuntimeHost& Host, std::uint64_t& Out, double Deadline, const std::atomic_bool& Abort) noexcept
{
	while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Host.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready) { Out = Observation.Runtime.Clock.Tick; return Observation.Status == ERuntimeWorkerStatus::Ready; }
		if (Status != ERuntimeWorkerStatus::Busy) { return false; }
		std::this_thread::yield();
	}
	return false;
}
bool DriveCognitionDuringBarrier(FUnrealRuntimeHost& Host, FCognitionPort& Port, Beliefs::FBeliefNavigationKey Navigation,
	std::uint64_t& Before, std::uint64_t& After, const std::atomic_bool& Abort) noexcept
{
	const double Deadline = FPlatformTime::Seconds() + CognitionWatchdogSeconds;
	if (!ObserveCognitionTick(Host, Before, Deadline, Abort)) { return false; }
	std::uint64_t Target = Before + 4, SampleUs = 0;
	if (SimulationTickToMicroseconds(Target, 70, 1, SampleUs) != ERuntimeStatus::Ready) { return false; }
	auto ListenerCommand = CognitionListener(); ListenerCommand.Sample.Tick = Target; ListenerCommand.Sample.Revision = Target; ListenerCommand.Sample.Reception.SampleTimeUs = SampleUs;
	FHearingCommandReply Listener;
	if (!Port.Send(ListenerCommand, Target) || !ReceiveCognitionReply(Port, Listener, DecodeHearingReply, Deadline, Abort) || Listener.Disposition != EHearingDisposition::Ready) { return false; }
	if (!ObserveCognitionTick(Host, Target, Deadline, Abort)) { return false; } Target += 4;
	auto Register = CognitionRegister(Listener.Listener, 77, Target); Register.AbsenceAuthority = EBeliefAbsenceAuthority::ConfirmedSearch;
	FRuntimeAttentionReply Attention;
	if (!Port.Send(Register, Target) || !ReceiveCognitionReply(Port, Attention, DecodeAttentionReply, Deadline, Abort) || Attention.Disposition != ECognitionDisposition::Ready) { return false; }
	const auto Audience = Attention.Audience;
	if (!ObserveCognitionTick(Host, Target, Deadline, Abort)) { return false; } Target += 4;
	FRuntimeBeliefsCommand Select; Select.Kind = ERuntimeBeliefsCommand::SelectNavigation; Select.Audience = Audience; Select.Navigation = Navigation;
	FRuntimeBeliefsReply Selected;
	if (!Port.Send(Select, Target) || !ReceiveCognitionReply(Port, Selected, DecodeBeliefsReply, Deadline, Abort) || Selected.Disposition != ECognitionDisposition::Ready) { return false; }
	if (!ObserveCognitionTick(Host, Target, Deadline, Abort)) { return false; } Target += 4;
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	if (EncodeHearingAcousticPayload({2, 120}, Acoustic, Written) != ERuntimeStatus::Ready) { return false; }
	FStimulusCommandView Emit; Emit.Kind = EStimulusCommand::Emit; Emit.Event.Emitter = 5; Emit.Event.Generation = 1; Emit.Event.Sequence = 1;
	Emit.Event.EmissionTick = Target; Emit.Event.Category = 7; Emit.Event.Position = {2, 0, 0}; Emit.Event.Strength = 1; Emit.Event.Payload = std::span{Acoustic}.first(Written);
	auto Update = ListenerCommand; Update.Kind = EHearingCommand::UpdateListener; Update.ListenerIncarnation = Listener.Listener.Incarnation;
	Update.Sample.Tick = Target + 2; Update.Sample.Revision = Target + 2;
	if (SimulationTickToMicroseconds(Target + 2, 70, 1, Update.Sample.Reception.SampleTimeUs) != ERuntimeStatus::Ready) { return false; }
	FStimulusCommandReply Emitted; FHearingCommandReply Updated;
	if (!Port.Send(Emit, Target) || !Port.Send(Update, Target + 2)
		|| !ReceiveCognitionReply(Port, Emitted, DecodeStimulusReply, Deadline, Abort) || Emitted.Disposition != EStimulusDisposition::Selected
		|| !ReceiveCognitionReply(Port, Updated, DecodeHearingReply, Deadline, Abort) || Updated.Disposition != EHearingDisposition::Ready) { return false; }
	const auto EmissionTick = Target;
	do
	{
		if (!ObserveCognitionTick(Host, Target, Deadline, Abort)) { return false; }
		std::this_thread::yield();
	} while (Target < EmissionTick + 8);
	Target += 4;
	FRuntimeAttentionCommand Read; Read.Kind = ERuntimeAttentionCommand::ReadCue; Read.Audience = Audience; Read.Cue = {Audience, 1};
	if (!Port.Send(Read, Target) || !ReceiveCognitionReply(Port, Attention, DecodeAttentionReply, Deadline, Abort)
		|| Attention.Disposition != ECognitionDisposition::Ready || !Attention.Cue.bCommitted || !Attention.Cue.bHasCognitive
		|| Attention.Cue.Cognitive.ReadyUs <= Attention.Cue.ArrivalUs) { return false; }
	if (!ObserveCognitionTick(Host, Target, Deadline, Abort)) { return false; } Target += 4;
	FRuntimeBeliefsCommand ReadAudience; ReadAudience.Kind = ERuntimeBeliefsCommand::ReadAudience; ReadAudience.Audience = Audience;
	FRuntimeBeliefsReply BeliefsReply;
	if (!Port.Send(ReadAudience, Target) || !ReceiveCognitionReply(Port, BeliefsReply, DecodeBeliefsReply, Deadline, Abort)
		|| BeliefsReply.Disposition != ECognitionDisposition::Ready || BeliefsReply.State.Counters.TrackHighWater == 0) { return false; }
	return ObserveCognitionTick(Host, After, Deadline, Abort) && After > Before;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeCognitionReplayTest, "NexusAI.Runtime.Cognition.GameThreadStallReplay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeCognitionReplayTest::RunTest(const FString&)
{
	if (!TestTrue(TEXT("The external game thread runs the blocking handshake"), IsInGameThread())) { return false; }
	auto Capture = RuntimeSupport::TryMakeUnique<FUnrealCognitionCapture>();
	auto Live = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner; FCognitionPort Port;
	const auto Config = UnrealCognitionConfig();
	if (!TestTrue(TEXT("Prepare live automatic cognition recording"), Capture && Live && Live->Prepare(Config) == ERuntimeStatus::Ready
		&& Live->Start(Owner) == ERuntimeStatus::Ready && Port.Prepare(*Live, Owner, 10, 8)
		&& Live->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Live->Pause(Owner) == ERuntimeStatus::Ready)) { return false; }
	std::array<Beliefs::FBeliefNavigationCell, 2> Cells{};
	Cells[0].State = Beliefs::EBeliefNavigationCellState::Walkable; Cells[0].Count = 1; Cells[0].Neighbours[0] = 1;
	Cells[1].State = Beliefs::EBeliefNavigationCellState::Walkable; Cells[1].PositionM = {1, 0, 0}; Cells[1].Count = 1; Cells[1].Neighbours[0] = 0;
	const Beliefs::FBeliefNavigationInput Input{{1, 1}, 2, 1, 0, 0, 1, Cells}; Beliefs::FBeliefNavigationLease Navigation;
	if (!TestTrue(TEXT("Prepare immutable navigation outside the host"), Beliefs::FBeliefNavigationSnapshot::Prepare(Input, {}, Navigation) == Beliefs::EBeliefStatus::Ok)) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Transfer paused owner to actual Unreal worker"), Host.Start(Live, Owner, {false}) == ERuntimeWorkerStatus::Ready)) { return false; }
	FBeliefNavigationPublisher Publisher; auto Acquired = ERuntimeStatus::Busy;
	const double AcquireDeadline = FPlatformTime::Seconds() + CognitionWatchdogSeconds;
	while (Acquired == ERuntimeStatus::Busy && FPlatformTime::Seconds() < AcquireDeadline) { Acquired = Host.AcquireBeliefNavigationPublisher(Publisher); }
	Beliefs::FBeliefNavigationKey Published;
	if (!TestTrue(TEXT("Publish through the actual host's retained owner"), Acquired == ERuntimeStatus::Ready && Publisher.TryPublish(Navigation, Published) == EBeliefNavigationPublicationStatus::Ready)) { return false; }
	FUnrealCognitionBarrier Barrier;
	if (!TestTrue(TEXT("Prepare explicit game-thread stall handshake"), Barrier.Begin != nullptr && Barrier.Release != nullptr)) { return false; }
	Barrier.Begin->Reset(); Barrier.Release->Reset();
	std::atomic_bool Abort{false}; bool Driven = false; std::uint64_t Before = 0, After = 0;
	std::thread Client([&]
	{
		if (Barrier.Begin->Wait(CognitionWatchdogMilliseconds)) { Driven = DriveCognitionDuringBarrier(Host, Port, Published, Before, After, Abort); }
		static_cast<void>(Host.RequestStop()); Barrier.Release->Trigger();
	});
	const auto Resumed = Host.RequestResume(); Barrier.Begin->Trigger();
	const bool Released = Barrier.Release->Wait(CognitionWatchdogMilliseconds + 2000);
	Abort.store(true, std::memory_order_release); static_cast<void>(Host.RequestStop()); Client.join();
	const auto Joined = Host.Join();
	if (!TestTrue(TEXT("Actual hearing, delayed Attention and belief commit finish before blocked game thread resumes"), Resumed == ERuntimeWorkerStatus::Ready
		&& Released && Driven && After > Before && Joined == ERuntimeWorkerStatus::Ready)) { return false; }
	if (!TestTrue(TEXT("Export automatic live setup, canonical cognition and navigation history"), Host.ReadPerceptionReplaySetup(Capture->Setup) == ERuntimeStatus::Ready
		&& Capture->Setup.NavigationManifestCount == 1 && Host.CopyStagePublication(AttentionStageId, Capture->Attention, Capture->AttentionPublication) == ERuntimeStatus::Ready
		&& Host.CopyStagePublication(BeliefsStageId, Capture->Beliefs, Capture->BeliefsPublication) == ERuntimeStatus::Ready
		&& Host.CopyPerceptionNavigationRevision(0, Capture->Navigation, Capture->NavigationKey, Capture->NavigationBytes) == ERuntimeStatus::Ready
		&& Host.CopyPerceptionNavigationVisibility(Capture->Visibility, Capture->VisibilityCount) == ERuntimeStatus::Ready && Capture->VisibilityCount != 0)) { return false; }
	for (; Capture->InputCount < Capture->Trace.size(); ++Capture->InputCount)
	{
		auto& Row = Capture->Trace[Capture->InputCount]; const auto Status = Host.TryExtractAdmissionTrace(10, Row.Buffers(), Row.Record);
		if (Status == ERuntimeStatus::Empty) { break; }
		if (!TestTrue(TEXT("Export complete actual admission and reply bytes"), Status == ERuntimeStatus::Ready)) { return false; }
		Capture->Inputs[Capture->InputCount] = Row.View();
	}
	for (; Capture->ControlCount < Capture->Controls.size(); ++Capture->ControlCount)
	{
		const auto Status = Host.TryExtractAdmissionControl(Capture->Controls[Capture->ControlCount]);
		if (Status == ERuntimeStatus::Empty) { break; }
		if (!TestTrue(TEXT("Export recorded owner controls"), Status == ERuntimeStatus::Ready)) { return false; }
	}
	if (!TestTrue(TEXT("Every live command and stop was recorded"), Capture->InputCount == 7 && Capture->ControlCount != 0)) { return false; }
	auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner ReplayOwner;
	const FPerceptionReplayNavigation Manifest{Capture->NavigationKey, std::span{Capture->Navigation}.first(Capture->NavigationBytes)};
	if (!TestTrue(TEXT("Prepare complete cognition and navigation replay candidate"), Replay && Replay->Prepare(Config) == ERuntimeStatus::Ready && Replay->Start(ReplayOwner) == ERuntimeStatus::Ready
		&& Replay->PreparePerceptionReplay(ReplayOwner, Capture->Setup, std::span{Capture->Inputs}.first(Capture->InputCount), std::span{Capture->Controls}.first(Capture->ControlCount),
			{}, {}, {}, std::span{&Manifest, std::size_t{1}}, std::span{Capture->Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::Ready && Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost ReplayHost;
	if (!TestTrue(TEXT("Start actual Unreal replay worker"), ReplayHost.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready)) { return false; }
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog([&]
	{
		const double Deadline = FPlatformTime::Seconds() + CognitionWatchdogSeconds;
		while (!Finished.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline) { std::this_thread::yield(); }
		if (!Finished.load(std::memory_order_acquire)) { TimedOut.store(true); static_cast<void>(ReplayHost.RequestStop()); }
	});
	const auto ReplayJoined = ReplayHost.Join(); Finished.store(true, std::memory_order_release); Watchdog.join();
	FRuntimeWorkerObservation Observation; auto Actual = RuntimeSupport::TryMakeUnique<std::array<std::byte, 262144>>(); FStagePublication Publication;
	if (!TestTrue(TEXT("Canonical cognition, admission, replies, controls and navigation match live worker while GT is blocked"), ReplayJoined == ERuntimeWorkerStatus::Ready && !TimedOut.load()
		&& Actual && ReplayHost.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Admission.ReplayMismatches == 0
		&& ReplayHost.CopyStagePublication(AttentionStageId, *Actual, Publication) == ERuntimeStatus::Ready && Publication == Capture->AttentionPublication
		&& std::equal(Actual->begin(), Actual->begin() + Publication.ByteCount, Capture->Attention.begin())
		&& ReplayHost.CopyStagePublication(BeliefsStageId, *Actual, Publication) == ERuntimeStatus::Ready && Publication == Capture->BeliefsPublication
		&& std::equal(Actual->begin(), Actual->begin() + Publication.ByteCount, Capture->Beliefs.begin()))) { return false; }
	return true;
}
}
#endif
