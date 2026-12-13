#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "CoreGlobals.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cfenv>
#include <thread>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace Nexus::AIRuntime::Tests
{
namespace UnrealActionsProof
{
constexpr uint32 ActionsWatchdogMilliseconds = 10'000;
constexpr double ActionsWatchdogSeconds = 10;
constexpr std::uint64_t PeerId = 10, ActionId = 2401;
constexpr std::size_t ExpectedCommands = 12;
constexpr Reservations::FReservationKey Resource{1, 42};
constexpr FAgentSourceKey Peer{PeerId, 1, 1};
constexpr std::array<std::byte, 3> Parameters{std::byte{0x12}, std::byte{0}, std::byte{0x7f}};

struct FTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, ActionsCommandBytes> Request{};
	std::array<std::byte, ActionsReplyBytes> Reply{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, {}, Reply, {}}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), {}, std::span{Reply}.first(Record.ReplyBytes), {}};
	}
};
struct FCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FTrace, 16> Trace;
	std::array<FAdmissionReplayRecord, 16> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t InputCount = 0, ControlCount = 0;
	std::array<std::byte, 4096> Program{}, UnseenProgram{}, Frame{};
	FRuntimeHfsmProgramKey ProgramKey, UnseenProgramKey;
	std::size_t ProgramBytes = 0, UnseenProgramBytes = 0, VisibilityCount = 0, JournalCount = 0;
	std::array<FHfsmProgramVisibility, 8> Visibility;
	std::array<FRuntimeActionIntention, 8> Journal;
	FStagePublication Publication;
	std::uint64_t FinalTick = 0;
};
struct FBarrier
{
	FEvent* Begin = FPlatformProcess::GetSynchEventFromPool(true);
	FEvent* Release = FPlatformProcess::GetSynchEventFromPool(true);
	~FBarrier()
	{
		if (Begin != nullptr)
		{
			FPlatformProcess::ReturnSynchEventToPool(Begin);
		}
		if (Release != nullptr)
		{
			FPlatformProcess::ReturnSynchEventToPool(Release);
		}
	}
};
FRuntimeHfsmProgramLease MakeProgram(std::uint64_t Revision)
{
	std::array<HFSM::FHfsmState, 1> States{};
	States[0].BindingCount = 1;
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ExternalAction, ActionId, 0, Parameters}}};
	FRuntimeHfsmProgramLease Result;
	if (FRuntimeHfsmProgram::Prepare({{2401, Revision}, States, Bindings, {}, Tasks, {}, {}}, {}, Result).Status != ERuntimeHfsmProgramStatus::Ready)
	{
		return {};
	}
	return Result;
}
FRuntimeReservationResourcesLease MakeResources()
{
	const std::array<Reservations::FReservationResourceDefinition, 1> Definitions{{{Resource, 1}}};
	FRuntimeReservationResourcesLease Result;
	if (FRuntimeReservationResources::Prepare(Definitions, {}, Result) != ERuntimeReservationResourceStatus::Ready)
	{
		return {};
	}
	return Result;
}
FRuntimeConfig Config(const FRuntimeReservationResourcesLease& Resources)
{
	FRuntimeConfig Value;
	Value.MaxAgents = 4;
	Value.MaxStages = 1;
	Value.StageBudget = 0;
	Value.MaxStageOutputBytes = 4096;
	Value.MaxReservedBytes = 32 * 1024 * 1024;
	Value.Actions.bHfsmEnabled = true;
	Value.Actions.bReservationsEnabled = true;
	Value.Actions.MaxSources = 1;
	Value.Actions.MaxMachines = 2;
	Value.Actions.MaxMachinesPerSource = 2;
	Value.Actions.MaxBindingsPerMachine = 1;
	Value.Actions.MaxInvocations = 4;
	Value.Actions.MaxInvocationsPerSource = 4;
	Value.Actions.BeginJournalPerPeer = 4;
	Value.Actions.MachineStepsPerSource = 2;
	Value.Actions.MachineStepsPerTick = 2;
	Value.Actions.MaxOutputBytes = 4096;
	Value.Actions.Resources = Resources;
	Value.HfsmPrograms.bEnabled = true;
	Value.Admission.MaxStreams = 1;
	Value.Admission.MaxPendingPerStream = 16;
	Value.Admission.IntakePerStream = 16;
	Value.Admission.StageAdmissionsPerStream = 16;
	Value.Admission.TraceRecordsPerStream = 16;
	Value.Admission.MaxReplayRecords = 16;
	Value.Admission.MaxSnapshotBytes = 65536;
	Value.Admission.MaxSnapshotClonesPerRequest = 0;
	return Value;
}
struct FPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply WireReply;
	std::array<FRuntimeActionIntention, ActionsMaxIntentionRead> Intentions{};
	std::array<FRuntimeReservationObservation, ActionsMaxResourceRead> Reservations{};
	std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		AITransport::FRequestLimits Limits;
		Limits.MaxOutstanding = 16;
		Limits.RequestQueueSlots = 16;
		Limits.CancelQueueSlots = 16;
		Limits.MaxRequestBytes = ActionsCommandBytes;
		Limits.MaxReplyBytes = ActionsReplyBytes;
		Limits.MaxSnapshotBytes = 65536;
		Limits.InputSnapshotClones = 0;
		Limits.TraceRecords = 16;
		AITransport::FRequestReader Reader;
		AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {2401, 1, 0}, {2401, PeerId, 1}, {2401, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Send(const FRuntimeActionCommand& Command) noexcept
	{
		std::array<std::byte, ActionsCommandBytes> Bytes{};
		std::size_t Written = 0;
		AITransport::FRequestTicket Ticket;
		if (EncodeActionsCommand(Command, Bytes, Written) != ERuntimeStatus::Ready
			|| Producer.TryRequest({Sequence + 1, 0, ActionsStageId, ActionsCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket) != AITransport::ETransportStatus::Success)
		{
			return false;
		}
		++Sequence;
		return true;
	}
	bool Receive(FRuntimeActionReply& Out, double Deadline, const std::atomic_bool& Abort) noexcept
	{
		while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
		{
			const auto Status = Replies.TryReceive(WireReply);
			if (Status == AITransport::ETransportStatus::Success)
			{
				return WireReply.Completion.Outcome == AITransport::ERequestOutcome::Completed
					&& DecodeActionsReply(WireReply.GetPayload(), {Intentions, Reservations}, Out) == ERuntimeStatus::Ready;
			}
			if (Status != AITransport::ETransportStatus::Empty)
			{
				return false;
			}
			std::this_thread::yield();
		}
		return false;
	}
	bool Call(const FRuntimeActionCommand& Command, FRuntimeActionReply& Out, double Deadline, const std::atomic_bool& Abort) noexcept
	{
		return Send(Command) && Receive(Out, Deadline, Abort) && Out.Disposition == EActionDisposition::Ready;
	}
};
bool Observe(FUnrealRuntimeHost& Host, FRuntimeWorkerObservation& Out, double Deadline, const std::atomic_bool& Abort) noexcept
{
	while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
	{
		const auto Status = Host.TryObserve(Out);
		if (Status == ERuntimeWorkerStatus::Ready)
		{
			return Out.Status == ERuntimeWorkerStatus::Ready;
		}
		if (Status != ERuntimeWorkerStatus::Busy)
		{
			return false;
		}
		std::this_thread::yield();
	}
	return false;
}
bool Pause(FUnrealRuntimeHost& Host, double Deadline, const std::atomic_bool& Abort) noexcept
{
	if (Host.RequestPause() != ERuntimeWorkerStatus::Ready)
	{
		return false;
	}
	FRuntimeWorkerObservation Observation;
	while (Observe(Host, Observation, Deadline, Abort))
	{
		if (Observation.Runtime.Clock.bPaused)
		{
			return true;
		}
		std::this_thread::yield();
	}
	return false;
}
struct FLiveResult
{
	uint32 Checkpoint = 0;
	std::uint64_t Before = 0, After = 0;
	FRuntimeActionIntention Begin;
	FRuntimeMachineKey Machine;
};
bool Drive(FUnrealRuntimeHost& Host, FPort& Port, FRuntimeHfsmProgramKey Program, FHfsmProgramPublisher& Publisher,
	const FRuntimeHfsmProgramLease& UnseenProgram, FLiveResult& Result, const std::atomic_bool& Abort) noexcept
{
	const double Deadline = FPlatformTime::Seconds() + ActionsWatchdogSeconds;
	FRuntimeWorkerObservation Observation;
	FRuntimeActionReply Reply;
	Result.Checkpoint = 1;
	if (!Observe(Host, Observation, Deadline, Abort))
	{
		return false;
	}
	Result.Before = Observation.Runtime.Clock.Tick;
	FRuntimeActionCommand Command;
	Command.Kind = ERuntimeActionCommand::RegisterSubject;
	Command.Subject.Id = 1;
	Result.Checkpoint = 2;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.Subject.Source != Peer || Reply.Subject.Id != 1 || Reply.Subject.Incarnation == 0)
	{
		return false;
	}
	const auto First = Reply.Subject;
	Command.Subject.Id = 2;
	Result.Checkpoint = 3;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.Subject.Source != Peer || Reply.Subject.Id != 2 || Reply.Subject.Incarnation == First.Incarnation)
	{
		return false;
	}
	const auto Second = Reply.Subject;
	Result.Checkpoint = 4;
	if (!Pause(Host, Deadline, Abort))
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeActionCommand::Claim;
	Command.Subject = First;
	Command.Resource = Resource;
	Command.LeaseTicks = 3;
	Command.Priority = 1;
	Result.Checkpoint = 5;
	if (!Port.Send(Command))
	{
		return false;
	}
	Command.Subject = Second;
	Command.Priority = 100;
	if (!Port.Send(Command))
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeActionCommand::Release;
	Command.Lease = {First, Resource, 1};
	if (!Port.Send(Command))
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeActionCommand::Claim;
	Command.Subject = Second;
	Command.Resource = Resource;
	Command.LeaseTicks = 3;
	if (!Port.Send(Command) || Host.RequestResume() != ERuntimeWorkerStatus::Ready)
	{
		return false;
	}
	Result.Checkpoint = 6;
	if (!Port.Receive(Reply, Deadline, Abort) || Reply.Disposition != EActionDisposition::Ready
		|| Reply.ReservationStatus != Reservations::EReservationStatus::Acquired || Reply.Lease != FRuntimeReservationLeaseKey{First, Resource, 1})
	{
		return false;
	}
	const auto ClaimTick = Reply.Tick;
	if (!Port.Receive(Reply, Deadline, Abort) || Reply.Disposition != EActionDisposition::Capacity
		|| Reply.ReservationStatus != Reservations::EReservationStatus::Full || Reply.Tick != ClaimTick
		|| !Port.Receive(Reply, Deadline, Abort) || Reply.Disposition != EActionDisposition::Ready
		|| Reply.ReservationStatus != Reservations::EReservationStatus::Success || Reply.Tick != ClaimTick
		|| !Port.Receive(Reply, Deadline, Abort) || Reply.Disposition != EActionDisposition::Ready
		|| Reply.ReservationStatus != Reservations::EReservationStatus::Acquired || Reply.Lease != FRuntimeReservationLeaseKey{Second, Resource, 2}
		|| Reply.Tick != ClaimTick)
	{
		return false;
	}
	Result.Checkpoint = 7;
	do
	{
		if (!Observe(Host, Observation, Deadline, Abort))
		{
			return false;
		}
		std::this_thread::yield();
	} while (Observation.Runtime.Clock.Tick < ClaimTick + 3);
	Command = {};
	Command.Kind = ERuntimeActionCommand::ReadReservations;
	Command.Resource = Resource;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.ReservationStatus != Reservations::EReservationStatus::Success
		|| Reply.Reservations.size() != 1 || Reply.Reservations[0].State != Reservations::EReservationSlotState::Free)
	{
		return false;
	}
	Result.Checkpoint = 8;
	Command = {};
	Command.Kind = ERuntimeActionCommand::BindMachine;
	Command.Subject = First;
	Command.Machine.Id = 1;
	Command.Program = Program;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.Machine.Key.Subject != First || Reply.Machine.Key.Id != 1 || Reply.Machine.Key.Incarnation == 0)
	{
		return false;
	}
	Result.Machine = Reply.Machine.Key;
	Result.Checkpoint = 9;
	Command = {};
	Command.Kind = ERuntimeActionCommand::StartMachine;
	Command.Machine = Result.Machine;
	if (!Port.Call(Command, Reply, Deadline, Abort))
	{
		return false;
	}
	Result.Checkpoint = 10;
	Command = {};
	Command.Kind = ERuntimeActionCommand::ReadIntentionsAfter;
	Command.Cursor = 0;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.Intentions.size() != 1 || Reply.ReleasedThrough != 0)
	{
		return false;
	}
	Result.Begin = Reply.Intentions[0];
	if (Result.Begin.Kind != ERuntimeActionIntentionKind::Begin || Result.Begin.Sequence == 0 || Result.Begin.Destination != Peer
		|| Result.Begin.Invocation.Machine != Result.Machine || Result.Begin.Invocation.Program != Program || Result.Begin.Invocation.Binding != 0
		|| Result.Begin.Invocation.Ordinal == 0 || Result.Begin.Action != ActionId || Result.Begin.ParameterCount != Parameters.size()
		|| !std::equal(Parameters.begin(), Parameters.end(), Result.Begin.Parameters.begin())
		|| !std::all_of(Result.Begin.Parameters.begin() + Parameters.size(), Result.Begin.Parameters.end(), [](std::byte Value) { return Value == std::byte{}; }))
	{
		return false;
	}
	const auto Highest = Reply.HighestEmitted, End = Reply.EndCursor;
	Result.Checkpoint = 11;
	if (!Port.Call(Command, Reply, Deadline, Abort) || Reply.Intentions.size() != 1 || Reply.Intentions[0] != Result.Begin
		|| Reply.ReleasedThrough != 0 || Reply.HighestEmitted != Highest || Reply.EndCursor != End)
	{
		return false;
	}
	Result.Checkpoint = 12;
	Command = {};
	Command.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough;
	Command.Cursor = Result.Begin.Sequence;
	if (!Port.Call(Command, Reply, Deadline, Abort))
	{
		return false;
	}
	Result.Checkpoint = 13;
	if (!Observe(Host, Observation, Deadline, Abort) || Observation.Runtime.Clock.Tick <= Result.Before || !Pause(Host, Deadline, Abort))
	{
		return false;
	}
	Result.After = Observation.Runtime.Clock.Tick;
	FRuntimeHfsmProgramKey Published;
	Result.Checkpoint = 14;
	return Publisher.TryPublish(UnseenProgram, Published) == EHfsmProgramPublicationStatus::Ready && Published == UnseenProgram->GetKey();
}
ERuntimeStatus PrepareReplay(FRuntimeInstance& Runtime, FRuntimeOwner Owner, const FCapture& Capture) noexcept
{
	const std::array<FPerceptionReplayHfsmProgram, 2> Manifest{{
		{Capture.ProgramKey, std::span{Capture.Program}.first(Capture.ProgramBytes)},
		{Capture.UnseenProgramKey, std::span{Capture.UnseenProgram}.first(Capture.UnseenProgramBytes)}}};
	return Runtime.PreparePerceptionReplay(Owner, Capture.Setup, std::span{Capture.Inputs}.first(Capture.InputCount),
		std::span{Capture.Controls}.first(Capture.ControlCount), {}, {}, {}, {}, {}, {}, {}, Manifest,
		std::span{Capture.Visibility}.first(Capture.VisibilityCount));
}
template<class THost>
bool CompareStopped(THost& Host, const FCapture& Capture) noexcept
{
	std::array<std::byte, 4096> Bytes{};
	FStagePublication Publication;
	std::array<FRuntimeActionIntention, 8> Journal{};
	std::size_t Count = 0;
	if (Host.CopyStagePublication(ActionsStageId, Bytes, Publication) != ERuntimeStatus::Ready || Publication != Capture.Publication
		|| !std::equal(Bytes.begin(), Bytes.begin() + Publication.ByteCount, Capture.Frame.begin())
		|| Host.CopyActionIntentionJournal(Journal, Count) != ERuntimeStatus::Ready || Count != Capture.JournalCount
		|| !std::equal(Journal.begin(), Journal.begin() + Count, Capture.Journal.begin()))
	{
		return false;
	}
	const std::array<FPerceptionReplayHfsmProgram, 2> ExpectedPrograms{{
		{Capture.ProgramKey, std::span{Capture.Program}.first(Capture.ProgramBytes)},
		{Capture.UnseenProgramKey, std::span{Capture.UnseenProgram}.first(Capture.UnseenProgramBytes)}}};
	std::array<std::byte, 4096> ProgramBytes{};
	for (std::uint32_t Index = 0; Index < ExpectedPrograms.size(); ++Index)
	{
		FRuntimeHfsmProgramKey Key;
		std::size_t Written = 0;
		if (Host.CopyHfsmProgramRevision(Index, ProgramBytes, Key, Written) != ERuntimeStatus::Ready
			|| Key != ExpectedPrograms[Index].Key || Written != ExpectedPrograms[Index].Bytes.size() || Written > ProgramBytes.size()
			|| !std::equal(ProgramBytes.begin(), ProgramBytes.begin() + Written, ExpectedPrograms[Index].Bytes.begin(), ExpectedPrograms[Index].Bytes.end()))
		{
			return false;
		}
	}
	const auto PreservedBytes = ProgramBytes;
	FRuntimeHfsmProgramKey PreservedKey{99, 77};
	std::size_t PreservedCount = 999;
	if (Host.CopyHfsmProgramRevision(2, ProgramBytes, PreservedKey, PreservedCount) != ERuntimeStatus::UnknownRequest
		|| PreservedKey != FRuntimeHfsmProgramKey{99, 77} || PreservedCount != 999 || ProgramBytes != PreservedBytes)
	{
		return false;
	}
	std::array<FHfsmProgramVisibility, 8> Visibility{};
	std::size_t VisibilityCount = 0;
	return Host.CopyHfsmProgramVisibility(Visibility, VisibilityCount) == ERuntimeStatus::Ready
		&& VisibilityCount == Capture.VisibilityCount && VisibilityCount <= Visibility.size()
		&& std::equal(Visibility.begin(), Visibility.begin() + VisibilityCount, Capture.Visibility.begin());
}
bool Complete(const FRuntimeObservation& Observation, const FCapture& Capture) noexcept
{
	return Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Clock.Tick == Capture.FinalTick
		&& Observation.Admission.ReplayMismatches == 0 && Observation.Admission.Intake == ExpectedCommands
		&& Observation.Admission.StageAdmissions == ExpectedCommands && Observation.Admission.Terminals == ExpectedCommands && Observation.Admission.Pending == 0;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeActionsReplayTest, "NexusAI.Runtime.Actions.GameThreadStallReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeActionsReplayTest::RunTest(const FString&)
{
	using namespace UnrealActionsProof;
	if (!TestTrue(TEXT("The external game thread performs the blocking actions handshake"), IsInGameThread()))
	{
		return false;
	}
	auto Capture = RuntimeSupport::TryMakeUnique<FCapture>();
	auto Live = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	const auto Program = MakeProgram(1), UnseenProgram = MakeProgram(2);
	const auto Resources = MakeResources();
	const auto Settings = Config(Resources);
	FRuntimeOwner Owner;
	FPort Port;
	if (!TestTrue(TEXT("Prepare callback-free declarative programs and required-only actions recording"), Capture && Live && Program && UnseenProgram && Resources
		&& Live->Prepare(Settings) == ERuntimeStatus::Ready && Live->Start(Owner) == ERuntimeStatus::Ready
		&& Port.Prepare(*Live, Owner) && Live->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Live->Pause(Owner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Transfer paused actions owner to an actual automatic FRunnable"), Host.Start(Live, Owner, {false}) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	FHfsmProgramPublisher Publisher;
	auto Acquired = ERuntimeStatus::Busy;
	const double AcquireDeadline = FPlatformTime::Seconds() + ActionsWatchdogSeconds;
	while (Acquired == ERuntimeStatus::Busy && FPlatformTime::Seconds() < AcquireDeadline)
	{
		Acquired = Host.AcquireHfsmProgramPublisher(Publisher);
	}
	FRuntimeHfsmProgramKey Published;
	if (!TestTrue(TEXT("Publish immutable guardless program through actual host ownership"), Acquired == ERuntimeStatus::Ready
		&& Publisher.TryPublish(Program, Published) == EHfsmProgramPublicationStatus::Ready && Published == Program->GetKey()))
	{
		return false;
	}
	FBarrier Barrier;
	if (!TestTrue(TEXT("Prepare explicit game-thread stall events"), Barrier.Begin != nullptr && Barrier.Release != nullptr))
	{
		return false;
	}
	std::atomic_bool Abort{false};
	bool Driven = false;
	FLiveResult LiveResult;
	std::thread Client([&]
	{
		if (Barrier.Begin->Wait(ActionsWatchdogMilliseconds))
		{
			Driven = Drive(Host, Port, Published, Publisher, UnseenProgram, LiveResult, Abort);
		}
		static_cast<void>(Host.RequestStop());
		Barrier.Release->Trigger();
	});
	const auto Resumed = Host.RequestResume();
	Barrier.Begin->Trigger();
	const bool Released = Barrier.Release->Wait(ActionsWatchdogMilliseconds + 2000);
	Abort.store(true, std::memory_order_release);
	static_cast<void>(Host.RequestStop());
	Client.join();
	const auto Joined = Host.Join();
	if (!TestTrue(TEXT("Claims, deterministic winner, expiry, action Begin and nonconsuming reads progress while game thread is blocked"),
		Resumed == ERuntimeWorkerStatus::Ready && Released && Driven && LiveResult.After > LiveResult.Before && Joined == ERuntimeWorkerStatus::Ready))
	{
		AddInfo(FString::Printf(TEXT("Actions live failure checkpoint=%u resumed=%u released=%d driven=%d before=%llu after=%llu joined=%u"),
			LiveResult.Checkpoint, static_cast<uint32>(Resumed), Released ? 1 : 0, Driven ? 1 : 0,
			static_cast<unsigned long long>(LiveResult.Before), static_cast<unsigned long long>(LiveResult.After), static_cast<uint32>(Joined)));
		return false;
	}
	FRuntimeWorkerObservation LiveObservation;
	if (!TestTrue(TEXT("Export complete program history, canonical stage9 and reserved shutdown journal after Stop and Join"),
		Host.TryObserve(LiveObservation) == ERuntimeWorkerStatus::Ready && LiveObservation.Status == ERuntimeWorkerStatus::Ready
		&& Host.ReadPerceptionReplaySetup(Capture->Setup) == ERuntimeStatus::Ready && Capture->Setup.HfsmProgramManifestCount == 2
		&& Host.CopyHfsmProgramRevision(0, Capture->Program, Capture->ProgramKey, Capture->ProgramBytes) == ERuntimeStatus::Ready
		&& Host.CopyHfsmProgramRevision(1, Capture->UnseenProgram, Capture->UnseenProgramKey, Capture->UnseenProgramBytes) == ERuntimeStatus::Ready
		&& Host.CopyHfsmProgramVisibility(Capture->Visibility, Capture->VisibilityCount) == ERuntimeStatus::Ready
		&& Capture->VisibilityCount != 0 && Capture->Visibility[Capture->VisibilityCount - 1].PublishedPrefix == 1
		&& Capture->ProgramKey == Program->GetKey() && Capture->UnseenProgramKey == UnseenProgram->GetKey()
		&& std::equal(Capture->Program.begin(), Capture->Program.begin() + Capture->ProgramBytes, Program->GetCanonicalBytes().begin(), Program->GetCanonicalBytes().end())
		&& std::equal(Capture->UnseenProgram.begin(), Capture->UnseenProgram.begin() + Capture->UnseenProgramBytes, UnseenProgram->GetCanonicalBytes().begin(), UnseenProgram->GetCanonicalBytes().end())
		&& Host.CopyStagePublication(ActionsStageId, Capture->Frame, Capture->Publication) == ERuntimeStatus::Ready
		&& Host.CopyActionIntentionJournal(Capture->Journal, Capture->JournalCount) == ERuntimeStatus::Ready && Capture->JournalCount == 1))
	{
		return false;
	}
	const auto& Cancel = Capture->Journal[0];
	if (!TestTrue(TEXT("Global Stop retains the reserved cancellation without external acknowledgment"),
		Cancel.Kind == ERuntimeActionIntentionKind::Cancel && Cancel.Reason == ERuntimeActionCancelReason::Shutdown
		&& Cancel.Sequence > LiveResult.Begin.Sequence && Cancel.Invocation == LiveResult.Begin.Invocation
		&& Cancel.Destination == Peer && Cancel.Action == 0 && Cancel.ParameterCount == 0
		&& std::all_of(Cancel.Parameters.begin(), Cancel.Parameters.end(), [](std::byte Value) { return Value == std::byte{}; })))
	{
		return false;
	}
	std::size_t PreservedCount = 999;
	FRuntimeHfsmProgramKey PreservedKey{99, 77};
	if (!TestTrue(TEXT("Stopped journal short output preserves count and retained publisher is closed"),
		Host.CopyActionIntentionJournal({}, PreservedCount) == ERuntimeStatus::CapacityExceeded && PreservedCount == 999
		&& Publisher.TryPublish(Program, PreservedKey) == EHfsmProgramPublicationStatus::Closed && PreservedKey == FRuntimeHfsmProgramKey{99, 77}))
	{
		return false;
	}
	Capture->FinalTick = LiveObservation.Runtime.Clock.Tick;
	for (; Capture->InputCount < Capture->Trace.size(); ++Capture->InputCount)
	{
		auto& Row = Capture->Trace[Capture->InputCount];
		const auto Status = Host.TryExtractAdmissionTrace(PeerId, Row.Buffers(), Row.Record);
		if (Status == ERuntimeStatus::Empty)
		{
			break;
		}
		if (!TestTrue(TEXT("Export actual admitted commands and terminal bytes"), Status == ERuntimeStatus::Ready))
		{
			return false;
		}
		Capture->Inputs[Capture->InputCount] = Row.View();
	}
	for (; Capture->ControlCount < Capture->Controls.size(); ++Capture->ControlCount)
	{
		const auto Status = Host.TryExtractAdmissionControl(Capture->Controls[Capture->ControlCount]);
		if (Status == ERuntimeStatus::Empty)
		{
			break;
		}
		if (!TestTrue(TEXT("Export complete recorded close and stop controls"), Status == ERuntimeStatus::Ready))
		{
			return false;
		}
	}
	if (!TestTrue(TEXT("Every live command and terminal stop was recorded"), Capture->InputCount == ExpectedCommands && Capture->ControlCount != 0
		&& LiveObservation.Runtime.Admission.Intake == ExpectedCommands && LiveObservation.Runtime.Admission.StageAdmissions == ExpectedCommands
		&& LiveObservation.Runtime.Admission.Terminals == ExpectedCommands && LiveObservation.Runtime.Admission.Pending == 0))
	{
		return false;
	}
	auto ManualInstance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeExecutionSession Manual;
	FRuntimeOwner ManualOwner;
	if (!TestTrue(TEXT("Prepare same candidate under an explicit manual session with stopped history ownership"), ManualInstance
		&& ManualInstance->Prepare(Settings) == ERuntimeStatus::Ready && ManualInstance->Start(ManualOwner) == ERuntimeStatus::Ready
		&& PrepareReplay(*ManualInstance, ManualOwner, *Capture) == ERuntimeStatus::Ready && ManualInstance->Pause(ManualOwner) == ERuntimeStatus::Ready
		&& FRuntimeExecutionSession::Claim(ManualInstance, ManualOwner, Manual, true) == ERuntimeStatus::Ready))
	{
		return false;
	}
	bool ManualMatches = true;
	{
		RuntimeSupport::FScopedFloatingPointEnvironment RestoreCaller;
		if (!TestTrue(TEXT("Capture caller FP state before altered-environment actions replay"), RestoreCaller.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready
			&& std::fesetround(FE_DOWNWARD) == 0))
		{
			return false;
		}
		std::uint32_t ExpectedControl = 0;
#if defined(_M_X64) || defined(__x86_64__)
		_mm_setcsr(_mm_getcsr() | 0x8040U);
		ExpectedControl = _mm_getcsr();
#endif
		for (std::uint64_t Tick = 0; Tick < Capture->FinalTick; ++Tick)
		{
			FRuntimeAdvanceResult Advanced;
			const auto StepStatus = Manual.StepTicks(1, Advanced);
			std::uint32_t ActualControl = 0;
#if defined(_M_X64) || defined(__x86_64__)
			ActualControl = _mm_getcsr();
#endif
			ManualMatches &= StepStatus == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready && Advanced.Steps == 1
				&& std::fegetround() == FE_DOWNWARD && ActualControl == ExpectedControl;
			if (!ManualMatches)
			{
				break;
			}
		}
		ManualMatches &= RestoreCaller.Restore() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready;
	}
	FRuntimeObservation ManualObservation;
	if (!TestTrue(TEXT("Manual replay restores caller FP controls and matches canonical commands, replies, stage9 and shutdown journal"),
		ManualMatches && Manual.TryObserve(ManualObservation) == ERuntimeStatus::Ready && Complete(ManualObservation, *Capture) && CompareStopped(Manual, *Capture)))
	{
		return false;
	}
	auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner ReplayOwner;
	if (!TestTrue(TEXT("Prepare same complete candidate for a fresh Unreal worker"), Replay && Replay->Prepare(Settings) == ERuntimeStatus::Ready
		&& Replay->Start(ReplayOwner) == ERuntimeStatus::Ready && PrepareReplay(*Replay, ReplayOwner, *Capture) == ERuntimeStatus::Ready
		&& Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FUnrealRuntimeHost ReplayHost;
	if (!TestTrue(TEXT("Start actual automatic Unreal actions replay"), ReplayHost.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog([&]
	{
		const double Deadline = FPlatformTime::Seconds() + ActionsWatchdogSeconds;
		while (!Finished.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
		{
			std::this_thread::yield();
		}
		if (!Finished.load(std::memory_order_acquire))
		{
			TimedOut.store(true, std::memory_order_release);
			static_cast<void>(ReplayHost.RequestStop());
		}
	});
	const auto ReplayJoined = ReplayHost.Join();
	Finished.store(true, std::memory_order_release);
	Watchdog.join();
	FRuntimeWorkerObservation ReplayObservation;
	return TestTrue(TEXT("Actual Unreal replay matches live FRunnable and manual canonical state, terminal bytes and reserved cancellation"),
		ReplayJoined == ERuntimeWorkerStatus::Ready && !TimedOut.load(std::memory_order_acquire)
		&& ReplayHost.TryObserve(ReplayObservation) == ERuntimeWorkerStatus::Ready && ReplayObservation.Status == ERuntimeWorkerStatus::Ready
		&& Complete(ReplayObservation.Runtime, *Capture) && CompareStopped(ReplayHost, *Capture));
}
}
#endif
