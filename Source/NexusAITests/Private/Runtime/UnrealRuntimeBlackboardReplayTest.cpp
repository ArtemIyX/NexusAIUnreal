#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "Blackboard/BlackboardLayout.h"
#include "NexusRuntimeSupport/ScopedFloatingPointEnvironment.h"
#include "CoreGlobals.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfenv>
#include <thread>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace Nexus::AIRuntime::Tests
{
namespace UnrealBlackboardProof
{
constexpr uint32 BlackboardWatchdogMilliseconds = 10'000;
constexpr double BlackboardWatchdogSeconds = 10;
constexpr std::uint64_t SourceId = 10;
constexpr std::uint32_t SubnormalBits = 0x00400000;
constexpr std::uint32_t MinimumNormalBits = 0x00800000;
constexpr std::uint32_t OneBits = 0x3f800000;
constexpr std::size_t CommandCount = 6;

struct FTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, BlackboardCommandBytes> Request{};
	std::array<std::byte, BlackboardReplyBytes> Reply{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, {}, Reply, {}}; }
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), {}, std::span{Reply}.first(Record.ReplyBytes), {}};
	}
};
struct FCapture
{
	FPerceptionReplaySetup Setup;
	std::array<FTrace, 8> Trace;
	std::array<FAdmissionReplayRecord, 8> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::size_t InputCount = 0, ControlCount = 0;
	std::array<std::byte, 4096> Bundle{}, UnseenBundle{}, Frame{};
	ConditionVM::FConditionBundleKey BundleKey, UnseenBundleKey;
	std::size_t BundleBytes = 0, UnseenBundleBytes = 0, VisibilityCount = 0;
	std::array<FConditionBundleVisibility, 8> Visibility;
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
FRuntimeConfig Config()
{
	FRuntimeConfig Value;
	Value.MaxAgents = 2;
	Value.MaxStages = 1;
	Value.StageBudget = 0;
	Value.MaxStageOutputBytes = 4096;
	Value.MaxReservedBytes = 32 * 1024 * 1024;
	Value.Blackboard.bEnabled = true;
	Value.Blackboard.MaxSources = 1;
	Value.Blackboard.MaxBoards = 1;
	Value.Blackboard.MaxBoardsPerSource = 1;
	Value.Blackboard.MaxFields = 1;
	Value.Blackboard.MaxBatchWrites = 1;
	Value.Blackboard.WritesPerSource = 4;
	Value.Blackboard.WritesPerTick = 4;
	Value.Blackboard.EvaluationsPerSource = 4;
	Value.Blackboard.EvaluationsPerTick = 4;
	Value.Blackboard.PendingEvaluationsPerSource = 4;
	Value.Blackboard.InstructionsPerTick = 32;
	Value.Blackboard.MaxOutputBytes = 4096;
	Value.ConditionBundles.bEnabled = true;
	Value.Admission.MaxStreams = 1;
	Value.Admission.MaxPendingPerStream = 8;
	Value.Admission.IntakePerStream = 8;
	Value.Admission.StageAdmissionsPerStream = 8;
	Value.Admission.TraceRecordsPerStream = 8;
	Value.Admission.MaxReplayRecords = 8;
	Value.Admission.MaxSnapshotBytes = 65536;
	Value.Admission.MaxSnapshotClonesPerRequest = 0;
	return Value;
}
ConditionVM::FConditionBundleLease MakeBundle(std::uint64_t Revision = 1)
{
	using namespace Blackboard;
	using namespace ConditionVM;
	const std::array<FBlackboardKeyDefinition, 1> Fields{{{"Value", EBlackboardValueType::Float32, std::bit_cast<float>(SubnormalBits), 1}}};
	FBlackboardLayout Layout;
	if (Layout.Prepare({EBlackboardKind::Agent, Fields}).Error != EBlackboardLayoutError::None)
	{
		return {};
	}
	const auto Offset = Layout.GetKey(0)->Offset;
	const std::array<std::uint8_t, 10> InputSubnormal{
		0x12, static_cast<std::uint8_t>(Offset), static_cast<std::uint8_t>(Offset >> 8), 0x03, 0, 0, 0, 0x7f, 0x2a, 0x7f};
	const std::array<std::uint8_t, 10> OutputSubnormal{
		0x12, static_cast<std::uint8_t>(Offset), static_cast<std::uint8_t>(Offset >> 8), 0x03, 0, 0, 0, 0x40, 0x2b, 0x7f};
	const std::array<FConditionBundleProgramInput, 2> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{InputSubnormal}), Layout.GetHash(), {}}},
		{2, {FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{OutputSubnormal}), Layout.GetHash(), {}}}}};
	FConditionBundleLease Result;
	if (FConditionBundle::Prepare({{2301, Revision}, Fields, {}, Programs}, {}, Result).Status != EConditionBundleStatus::Ready)
	{
		return {};
	}
	return Result;
}
struct FPort
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply WireReply;
	std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> Fields{};
	std::uint64_t Sequence = 0;
	bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner)
	{
		AITransport::FRequestLimits Limits;
		Limits.MaxOutstanding = 8;
		Limits.RequestQueueSlots = 8;
		Limits.CancelQueueSlots = 8;
		Limits.MaxRequestBytes = BlackboardCommandBytes;
		Limits.MaxReplyBytes = BlackboardReplyBytes;
		Limits.MaxSnapshotBytes = 65536;
		Limits.InputSnapshotClones = 0;
		Limits.TraceRecords = 8;
		AITransport::FRequestReader Reader;
		AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {2301, 1, 0}, {2301, SourceId, 1}, {2301, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	bool Call(const FRuntimeBlackboardCommand& Command, std::uint64_t Target, FRuntimeBlackboardReply& Out,
		double Deadline, const std::atomic_bool& Abort) noexcept
	{
		std::array<std::byte, BlackboardCommandBytes> Bytes{};
		std::size_t Written = 0;
		AITransport::FRequestTicket Ticket;
		if (EncodeBlackboardCommand(Command, Bytes, Written) != ERuntimeStatus::Ready
			|| Producer.TryRequest({Sequence + 1, Target, BlackboardStageId, BlackboardCommandSchema, std::span{Bytes}.first(Written)}, nullptr, Ticket) != AITransport::ETransportStatus::Success)
		{
			return false;
		}
		++Sequence;
		while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
		{
			const auto Status = Replies.TryReceive(WireReply);
			if (Status == AITransport::ETransportStatus::Success)
			{
				return WireReply.Completion.Outcome == AITransport::ERequestOutcome::Completed
					&& DecodeBlackboardReply(WireReply.GetPayload(), Fields, Out) == ERuntimeStatus::Ready
					&& Out.Disposition == EBlackboardDisposition::Ready;
			}
			if (Status != AITransport::ETransportStatus::Empty)
			{
				return false;
			}
			std::this_thread::yield();
		}
		return false;
	}
};
bool ObserveTick(FUnrealRuntimeHost& Host, std::uint64_t& Out, double Deadline, const std::atomic_bool& Abort) noexcept
{
	while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Host.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready)
		{
			Out = Observation.Runtime.Clock.Tick;
			return Observation.Status == ERuntimeWorkerStatus::Ready;
		}
		if (Status != ERuntimeWorkerStatus::Busy)
		{
			return false;
		}
		std::this_thread::yield();
	}
	return false;
}
bool Drive(FUnrealRuntimeHost& Host, FPort& Port, ConditionVM::FConditionBundleKey Bundle,
	FConditionBundlePublisher& Publisher, const ConditionVM::FConditionBundleLease& UnseenBundle,
	std::uint64_t& Before, std::uint64_t& After, const std::atomic_bool& Abort) noexcept
{
	const double Deadline = FPlatformTime::Seconds() + BlackboardWatchdogSeconds;
	if (!ObserveTick(Host, Before, Deadline, Abort))
	{
		return false;
	}
	auto Call = [&](const FRuntimeBlackboardCommand& Command, FRuntimeBlackboardReply& Out)
	{
		return Port.Call(Command, 0, Out, Deadline, Abort);
	};
	FRuntimeBlackboardCommand Command;
	Command.Kind = ERuntimeBlackboardCommand::RegisterSubject;
	Command.Subject.Id = 1;
	Command.Board.Id = 1;
	Command.Bundle = Bundle;
	const FRuntimeBoardWriterBinding Writer{1, EBlackboardWriterBinding::ExternalPeer, {SourceId, 1, 1}, 0};
	Command.Writers = std::span{&Writer, 1};
	FRuntimeBlackboardReply Reply;
	if (!Call(Command, Reply))
	{
		return false;
	}
	const auto Board = Reply.Board;
	Command = {};
	Command.Kind = ERuntimeBlackboardCommand::ReadBoard;
	Command.Board = Board;
	if (!Call(Command, Reply) || Reply.Values.size() != 1 || Reply.Values[0].Value.Bits != SubnormalBits)
	{
		return false;
	}
	const auto Initial = Reply.Revision;
	Command = {};
	Command.Kind = ERuntimeBlackboardCommand::Evaluate;
	Command.Board = Board;
	Command.Program = 1;
	if (!Call(Command, Reply) || Reply.Evaluation.ResultKind != ConditionVM::EConditionResultKind::Float32
		|| Reply.Evaluation.ResultBits != OneBits || Reply.Evaluation.Epoch <= Initial.Epoch)
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeBlackboardCommand::WriteBatch;
	Command.Board = Board;
	Command.Bundle = Bundle;
	const FRuntimeBoardFieldValue Value{0, {Blackboard::EBlackboardValueType::Float32, MinimumNormalBits}};
	Command.Writes = std::span{&Value, 1};
	if (!Call(Command, Reply))
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeBlackboardCommand::ReadBoard;
	Command.Board = Board;
	if (!Call(Command, Reply) || Reply.Values.size() != 1 || Reply.Values[0].Value.Bits != MinimumNormalBits
		|| Reply.Revision.Revision != Initial.Revision + 1 || Reply.Revision.CommitTick <= Initial.CommitTick)
	{
		return false;
	}
	Command = {};
	Command.Kind = ERuntimeBlackboardCommand::Evaluate;
	Command.Board = Board;
	Command.Program = 2;
	if (!Call(Command, Reply) || Reply.Evaluation.ResultKind != ConditionVM::EConditionResultKind::Float32
		|| Reply.Evaluation.ResultBits != SubnormalBits)
	{
		return false;
	}
	if (!ObserveTick(Host, After, Deadline, Abort) || After <= Before || Host.RequestPause() != ERuntimeWorkerStatus::Ready)
	{
		return false;
	}
	while (!Abort.load(std::memory_order_acquire) && FPlatformTime::Seconds() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Host.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.bPaused)
		{
			ConditionVM::FConditionBundleKey Published;
			return Observation.Status == ERuntimeWorkerStatus::Ready
				&& Publisher.TryPublish(UnseenBundle, Published) == EConditionBundlePublicationStatus::Ready
				&& Published == UnseenBundle->GetKey();
		}
		if (Status != ERuntimeWorkerStatus::Ready && Status != ERuntimeWorkerStatus::Busy)
		{
			return false;
		}
		std::this_thread::yield();
	}
	return false;
}
ERuntimeStatus PrepareReplay(FRuntimeInstance& Runtime, FRuntimeOwner Owner, const FCapture& Capture) noexcept
{
	const std::array<FPerceptionReplayConditionBundle, 2> Manifest{{
		{Capture.BundleKey, std::span{Capture.Bundle}.first(Capture.BundleBytes)},
		{Capture.UnseenBundleKey, std::span{Capture.UnseenBundle}.first(Capture.UnseenBundleBytes)}}};
	return Runtime.PreparePerceptionReplay(Owner, Capture.Setup, std::span{Capture.Inputs}.first(Capture.InputCount),
		std::span{Capture.Controls}.first(Capture.ControlCount), {}, {}, {}, {}, {}, Manifest,
		std::span{Capture.Visibility}.first(Capture.VisibilityCount));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeBlackboardReplayTest, "NexusAI.Runtime.Blackboard.GameThreadStallReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeBlackboardReplayTest::RunTest(const FString&)
{
	using namespace UnrealBlackboardProof;
	if (!TestTrue(TEXT("The external game thread performs the blocking handshake"), IsInGameThread()))
	{
		return false;
	}
#if defined(_M_X64) || defined(__x86_64__)
	AddInfo(FString::Printf(TEXT("Measured test game-thread entry MXCSR=0x%08x rounding=%d; worker defaults are not inferred"), _mm_getcsr(), std::fegetround()));
#endif
	auto Capture = RuntimeSupport::TryMakeUnique<FCapture>();
	auto Live = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	const auto Settings = Config();
	const auto Bundle = MakeBundle();
	const auto UnseenBundle = MakeBundle(2);
	FRuntimeOwner Owner;
	FPort Port;
	if (!TestTrue(TEXT("Prepare public Blackboard recording before ownership transfer"), Capture && Live && Bundle && UnseenBundle
		&& Live->Prepare(Settings) == ERuntimeStatus::Ready && Live->Start(Owner) == ERuntimeStatus::Ready
		&& Port.Prepare(*Live, Owner) && Live->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready
		&& Live->Pause(Owner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Transfer paused owner to an actual automatic FRunnable"), Host.Start(Live, Owner, {false}) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	FConditionBundlePublisher Publisher;
	auto Acquired = ERuntimeStatus::Busy;
	const double AcquireDeadline = FPlatformTime::Seconds() + BlackboardWatchdogSeconds;
	while (Acquired == ERuntimeStatus::Busy && FPlatformTime::Seconds() < AcquireDeadline)
	{
		Acquired = Host.AcquireConditionBundlePublisher(Publisher);
	}
	ConditionVM::FConditionBundleKey Published;
	if (!TestTrue(TEXT("Publish immutable VM bundle through retained host ownership"), Acquired == ERuntimeStatus::Ready
		&& Publisher.TryPublish(Bundle, Published) == EConditionBundlePublicationStatus::Ready))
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
	std::uint64_t Before = 0, After = 0;
	std::thread Client([&]
	{
		if (Barrier.Begin->Wait(BlackboardWatchdogMilliseconds))
		{
			Driven = Drive(Host, Port, Published, Publisher, UnseenBundle, Before, After, Abort);
		}
		static_cast<void>(Host.RequestStop());
		Barrier.Release->Trigger();
	});
	const auto Resumed = Host.RequestResume();
	Barrier.Begin->Trigger();
	const bool Released = Barrier.Release->Wait(BlackboardWatchdogMilliseconds + 2000);
	Abort.store(true, std::memory_order_release);
	static_cast<void>(Host.RequestStop());
	Client.join();
	const auto Joined = Host.Join();
	if (!TestTrue(TEXT("Committed board revisions and both subnormal VM paths progress while game thread is blocked"),
		Resumed == ERuntimeWorkerStatus::Ready && Released && Driven && After > Before && Joined == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	FRuntimeWorkerObservation LiveObservation;
	if (!TestTrue(TEXT("Export complete bundle history and canonical publication after Stop and Join"),
		Host.TryObserve(LiveObservation) == ERuntimeWorkerStatus::Ready && LiveObservation.Status == ERuntimeWorkerStatus::Ready
		&& Host.ReadPerceptionReplaySetup(Capture->Setup) == ERuntimeStatus::Ready && Capture->Setup.ConditionBundleManifestCount == 2
		&& Host.CopyConditionBundleRevision(0, Capture->Bundle, Capture->BundleKey, Capture->BundleBytes) == ERuntimeStatus::Ready
		&& Host.CopyConditionBundleRevision(1, Capture->UnseenBundle, Capture->UnseenBundleKey, Capture->UnseenBundleBytes) == ERuntimeStatus::Ready
		&& Host.CopyConditionBundleVisibility(Capture->Visibility, Capture->VisibilityCount) == ERuntimeStatus::Ready
		&& Capture->VisibilityCount != 0 && Capture->Visibility[Capture->VisibilityCount - 1].PublishedPrefix == 1
		&& Capture->BundleKey == Bundle->GetKey() && Capture->UnseenBundleKey == UnseenBundle->GetKey()
		&& std::equal(Capture->Bundle.begin(), Capture->Bundle.begin() + Capture->BundleBytes, Bundle->GetCanonicalBytes().begin(), Bundle->GetCanonicalBytes().end())
		&& std::equal(Capture->UnseenBundle.begin(), Capture->UnseenBundle.begin() + Capture->UnseenBundleBytes, UnseenBundle->GetCanonicalBytes().begin(), UnseenBundle->GetCanonicalBytes().end())
		&& Host.CopyStagePublication(BlackboardStageId, Capture->Frame, Capture->Publication) == ERuntimeStatus::Ready))
	{
		return false;
	}
	Capture->FinalTick = LiveObservation.Runtime.Clock.Tick;
	std::array<std::byte, 1> Tiny{std::byte{0xcc}};
	ConditionVM::FConditionBundleKey PreservedKey{99, 77};
	std::size_t PreservedBytes = 9998, PreservedCount = 17;
	if (!TestTrue(TEXT("Stopped catalog failures preserve caller output and retained publisher is closed"),
		Host.CopyConditionBundleRevision(0, Tiny, PreservedKey, PreservedBytes) == ERuntimeStatus::CapacityExceeded
		&& Tiny[0] == std::byte{0xcc} && PreservedKey == ConditionVM::FConditionBundleKey{99, 77} && PreservedBytes == 9998
		&& Host.CopyConditionBundleVisibility({}, PreservedCount) == ERuntimeStatus::CapacityExceeded && PreservedCount == 17
		&& Publisher.TryPublish(Bundle, PreservedKey) == EConditionBundlePublicationStatus::Closed
		&& PreservedKey == ConditionVM::FConditionBundleKey{99, 77}))
	{
		return false;
	}
	for (; Capture->InputCount < Capture->Trace.size(); ++Capture->InputCount)
	{
		auto& Row = Capture->Trace[Capture->InputCount];
		const auto Status = Host.TryExtractAdmissionTrace(SourceId, Row.Buffers(), Row.Record);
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
		if (!TestTrue(TEXT("Export recorded owner stop and close controls"), Status == ERuntimeStatus::Ready))
		{
			return false;
		}
	}
	if (!TestTrue(TEXT("Every live command and terminal stop was recorded"), Capture->InputCount == CommandCount && Capture->ControlCount != 0
		&& LiveObservation.Runtime.Admission.Intake == CommandCount && LiveObservation.Runtime.Admission.StageAdmissions == CommandCount
		&& LiveObservation.Runtime.Admission.Terminals == CommandCount && LiveObservation.Runtime.Admission.Pending == 0))
	{
		return false;
	}
	auto Actual = RuntimeSupport::TryMakeUnique<std::array<std::byte, 4096>>();
	auto ManualInstance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeExecutionSession Manual;
	FRuntimeOwner ManualOwner;
	if (!TestTrue(TEXT("Prepare one transactional replay candidate and transfer to a manual session with stopped history ownership"), Actual && ManualInstance
		&& ManualInstance->Prepare(Settings) == ERuntimeStatus::Ready && ManualInstance->Start(ManualOwner) == ERuntimeStatus::Ready
		&& PrepareReplay(*ManualInstance, ManualOwner, *Capture) == ERuntimeStatus::Ready
		&& ManualInstance->Pause(ManualOwner) == ERuntimeStatus::Ready
		&& FRuntimeExecutionSession::Claim(ManualInstance, ManualOwner, Manual, true) == ERuntimeStatus::Ready))
	{
		return false;
	}
	bool ManualMatches = true;
	std::uint64_t FailedTick = UINT64_MAX;
	ERuntimeStatus LastStepStatus = ERuntimeStatus::Ready, LastFirstFailure = ERuntimeStatus::Ready;
	std::uint32_t LastSteps = 0, ExpectedControl = 0, LastControl = 0;
	int LastRounding = 0;
	auto RestoreStatus = RuntimeSupport::EFloatingPointEnvironmentStatus::Ready;
	{
		RuntimeSupport::FScopedFloatingPointEnvironment RestoreCaller;
		if (!TestTrue(TEXT("Capture caller FP controls for altered-environment replay"), RestoreCaller.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready
			&& std::fesetround(FE_UPWARD) == 0))
		{
			return false;
		}
#if defined(_M_X64) || defined(__x86_64__)
		_mm_setcsr(_mm_getcsr() | 0x8040U);
		ExpectedControl = _mm_getcsr();
#endif
		for (std::uint64_t Tick = 0; Tick < Capture->FinalTick; ++Tick)
		{
			FRuntimeAdvanceResult Advanced;
			LastStepStatus = Manual.StepTicks(1, Advanced);
#if defined(_M_X64) || defined(__x86_64__)
			LastControl = _mm_getcsr();
#endif
			LastRounding = std::fegetround();
			LastFirstFailure = Advanced.FirstFailure;
			LastSteps = Advanced.Steps;
			ManualMatches &= LastStepStatus == ERuntimeStatus::Ready && LastFirstFailure == ERuntimeStatus::Ready
				&& LastSteps == 1 && LastRounding == FE_UPWARD && LastControl == ExpectedControl;
			if (!ManualMatches)
			{
				FailedTick = Tick + 1;
				break;
			}
		}
		RestoreStatus = RestoreCaller.Restore();
		ManualMatches &= RestoreStatus == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready;
	}
	FRuntimeObservation ManualObservation;
	FStagePublication Publication;
	const auto ObserveStatus = Manual.TryObserve(ManualObservation);
	const auto CopyStatus = Manual.CopyStagePublication(BlackboardStageId, *Actual, Publication);
	const bool PublicationMatches = Publication == Capture->Publication;
	const bool BytesMatch = CopyStatus == ERuntimeStatus::Ready && Publication.ByteCount == Capture->Publication.ByteCount
		&& Publication.ByteCount <= Actual->size()
		&& std::equal(Actual->begin(), Actual->begin() + Publication.ByteCount, Capture->Frame.begin());
	const bool CompleteManualMatches = ManualMatches && ObserveStatus == ERuntimeStatus::Ready
		&& ManualObservation.Lifecycle == ERuntimeLifecycle::Stopped && ManualObservation.Clock.Tick == Capture->FinalTick
		&& ManualObservation.Admission.ReplayMismatches == 0 && ManualObservation.Admission.Intake == CommandCount
		&& ManualObservation.Admission.StageAdmissions == CommandCount && ManualObservation.Admission.Terminals == CommandCount
		&& ManualObservation.Admission.Pending == 0 && CopyStatus == ERuntimeStatus::Ready && PublicationMatches && BytesMatch;
	if (!TestTrue(TEXT("Manual altered FP environment restores exactly and reproduces canonical commands, replies and board state"), CompleteManualMatches))
	{
		std::size_t FirstDifferentByte = Actual->size();
		if (CopyStatus == ERuntimeStatus::Ready)
		{
			const auto ComparedBytes = (std::min)({Publication.ByteCount, Capture->Publication.ByteCount, Actual->size()});
			for (std::size_t Index = 0; Index < ComparedBytes; ++Index)
			{
				if ((*Actual)[Index] != Capture->Frame[Index])
				{
					FirstDifferentByte = Index;
					break;
				}
			}
		}
		AddInfo(FString::Printf(TEXT("Blackboard manual failure: matches=%d failedTick=%llu stepStatus=%u firstFailure=%u steps=%u rounding=%d expectedRounding=%d MXCSR=0x%08x expectedMXCSR=0x%08x restoreStatus=%u"),
			ManualMatches ? 1 : 0, static_cast<unsigned long long>(FailedTick), static_cast<uint32>(LastStepStatus), static_cast<uint32>(LastFirstFailure), LastSteps,
			LastRounding, FE_UPWARD, LastControl, ExpectedControl, static_cast<uint32>(RestoreStatus)));
		AddInfo(FString::Printf(TEXT("Blackboard manual observation: status=%u lifecycle=%u tick=%llu expectedTick=%llu intake=%llu admissions=%llu terminals=%llu pending=%u mismatches=%llu"),
			static_cast<uint32>(ObserveStatus), static_cast<uint32>(ManualObservation.Lifecycle), static_cast<unsigned long long>(ManualObservation.Clock.Tick),
			static_cast<unsigned long long>(Capture->FinalTick), static_cast<unsigned long long>(ManualObservation.Admission.Intake),
			static_cast<unsigned long long>(ManualObservation.Admission.StageAdmissions), static_cast<unsigned long long>(ManualObservation.Admission.Terminals),
			ManualObservation.Admission.Pending, static_cast<unsigned long long>(ManualObservation.Admission.ReplayMismatches)));
		AddInfo(FString::Printf(TEXT("Blackboard manual publication: copyStatus=%u metadataMatches=%d bytesMatch=%d revision=%llu/%llu tick=%llu/%llu bytes=%llu/%llu firstDifferentByte=%llu"),
			static_cast<uint32>(CopyStatus), PublicationMatches ? 1 : 0, BytesMatch ? 1 : 0, static_cast<unsigned long long>(Publication.Revision),
			static_cast<unsigned long long>(Capture->Publication.Revision), static_cast<unsigned long long>(Publication.Tick), static_cast<unsigned long long>(Capture->Publication.Tick),
			static_cast<unsigned long long>(Publication.ByteCount), static_cast<unsigned long long>(Capture->Publication.ByteCount), static_cast<unsigned long long>(FirstDifferentByte)));
		return false;
	}
	auto Replay = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner ReplayOwner;
	if (!TestTrue(TEXT("Prepare the same candidate for a fresh Unreal worker"), Replay && Replay->Prepare(Settings) == ERuntimeStatus::Ready
		&& Replay->Start(ReplayOwner) == ERuntimeStatus::Ready && PrepareReplay(*Replay, ReplayOwner, *Capture) == ERuntimeStatus::Ready
		&& Replay->Pause(ReplayOwner) == ERuntimeStatus::Ready))
	{
		return false;
	}
	FUnrealRuntimeHost ReplayHost;
	if (!TestTrue(TEXT("Start actual automatic Unreal replay"), ReplayHost.Start(Replay, ReplayOwner) == ERuntimeWorkerStatus::Ready))
	{
		return false;
	}
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog([&]
	{
		const double Deadline = FPlatformTime::Seconds() + BlackboardWatchdogSeconds;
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
	return TestTrue(TEXT("Actual Unreal replay matches live FRunnable and manual canonical publication and terminal traces"),
		ReplayJoined == ERuntimeWorkerStatus::Ready && !TimedOut.load(std::memory_order_acquire)
		&& ReplayHost.TryObserve(ReplayObservation) == ERuntimeWorkerStatus::Ready && ReplayObservation.Status == ERuntimeWorkerStatus::Ready
		&& ReplayObservation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && ReplayObservation.Runtime.Clock.Tick == Capture->FinalTick
		&& ReplayObservation.Runtime.Admission.ReplayMismatches == 0
		&& ReplayObservation.Runtime.Admission.Intake == CommandCount && ReplayObservation.Runtime.Admission.StageAdmissions == CommandCount
		&& ReplayObservation.Runtime.Admission.Terminals == CommandCount && ReplayObservation.Runtime.Admission.Pending == 0
		&& ReplayHost.CopyStagePublication(BlackboardStageId, *Actual, Publication) == ERuntimeStatus::Ready
		&& Publication == Capture->Publication && std::equal(Actual->begin(), Actual->begin() + Publication.ByteCount, Capture->Frame.begin()));
}
}
#endif
