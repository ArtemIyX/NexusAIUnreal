#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeStageFixture.h"
#include "RuntimeWorkerState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <barrier>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

struct FRuntimeAgentTestAccess
{
	static bool HoldOperation(FRuntimeInstance& Instance) noexcept { return !Instance.Operation.test_and_set(std::memory_order_acquire); }
	static void ReleaseOperation(FRuntimeInstance& Instance) noexcept { Instance.Operation.clear(std::memory_order_release); }
};

struct FRuntimeWorkerTestAccess
{
	static bool ControllerHeld(FRuntimeWorker& Worker) noexcept
	{
		return Worker.ControllerGate.test(std::memory_order_acquire);
	}
	static void HoldController(FRuntimeWorker& Worker) noexcept { static_cast<void>(Worker.ControllerGate.test_and_set(std::memory_order_acquire)); }
	static void ReleaseController(FRuntimeWorker& Worker) noexcept { Worker.ControllerGate.clear(std::memory_order_release); }
	static auto Pin(FRuntimeWorker& Worker) noexcept { return Worker.PinState(); }
};

struct FHostFixture
{
	RuntimeSupport::TShared<FRuntimeInstance> Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	bool Prepare(std::uint32_t N = 70, std::uint32_t D = 1, ETransformMode Mode = ETransformMode::Normal) noexcept
	{
		FRuntimeConfig Config = StageConfig(); Config.RateNumerator = N; Config.RateDenominator = D;
		const FStageRegistration Stage = Registration(10, RuntimeSupport::TryMakeShared<FTransformStage>(0, Mode));
		return Instance && Instance->Prepare(Config, std::span{&Stage, 1}) == ERuntimeStatus::Ready
			&& Instance->Start(Owner) == ERuntimeStatus::Ready && Instance->Pause(Owner) == ERuntimeStatus::Ready;
	}
};

bool Deadlines() noexcept
{
	FHostFixture F; REQUIRE(F.Prepare());
	FRuntimeHostLoop Loop; REQUIRE(Loop.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::Ready);
	FRuntimeHostDecision Decision;
	constexpr std::uint64_t Epoch = 1234567;
	REQUIRE(Loop.Poll(Epoch, {}, Decision) == ERuntimeWorkerStatus::Ready && !Decision.bAdvanced && Decision.DeadlineNanoseconds == Epoch + 14285715);
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::uint64_t Tick = 1; Tick <= 700; ++Tick)
	{
		const std::uint64_t Deadline = Epoch + (Tick * 1'000'000'000 + 69) / 70;
		REQUIRE(Loop.Poll(Deadline - 1, {}, Decision) == ERuntimeWorkerStatus::Ready && !Decision.bAdvanced && Decision.DeadlineNanoseconds == Deadline);
		REQUIRE(Loop.Poll(Deadline + 13, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.bAdvanced
			&& Decision.Advance.Steps == 1 && Decision.Advance.EndTick == Tick
			&& Decision.DeadlineNanoseconds == Epoch + ((Tick + 1) * 1'000'000'000 + 69) / 70);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRuntimeObservation Observation; REQUIRE(Loop.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Clock.Tick == 700);
	std::array<std::byte, StageValueBytes> Bytes; FStagePublication Publication;
	REQUIRE(Loop.CopyStagePublication(10, Bytes, Publication) == ERuntimeStatus::Ready && Decode(Bytes).Value == 700);
	return true;
}

bool PauseAndOverload() noexcept
{
	FHostFixture F; REQUIRE(F.Prepare());
	FRuntimeHostLoop Loop; REQUIRE(Loop.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::Ready);
	FRuntimeHostDecision D;
	REQUIRE(Loop.Poll(0, {}, D) == ERuntimeWorkerStatus::Ready);
	REQUIRE(Loop.Poll(20'000'000, {}, D) == ERuntimeWorkerStatus::Ready && D.Advance.Steps == 1);
	FRuntimeObservation Before, After;
	REQUIRE(Loop.TryObserve(Before) == ERuntimeStatus::Ready);
	REQUIRE(Loop.Poll(25'000'000, {false, true}, D) == ERuntimeWorkerStatus::Ready && D.Kind == ERuntimeHostDecision::PausedWait);
	REQUIRE(Loop.Poll(9'000'000'000, {}, D) == ERuntimeWorkerStatus::Ready && D.Kind == ERuntimeHostDecision::PausedWait);
	REQUIRE(Loop.Poll(10'000'000'000, {false, false}, D) == ERuntimeWorkerStatus::Ready && !D.bAdvanced && D.DeadlineNanoseconds == 10'014'285'715);
	REQUIRE(Loop.TryObserve(After) == ERuntimeStatus::Ready && After.Clock.Tick == Before.Clock.Tick && After.Clock.CarrySeconds == Before.Clock.CarrySeconds);
	REQUIRE(Loop.Poll(11'000'000'000, {}, D) == ERuntimeWorkerStatus::Ready && D.Advance.Steps == 8
		&& D.Advance.DiscardedSeconds > 0 && D.DeadlineNanoseconds == 11'014'285'715);
	REQUIRE(Loop.Poll(11'000'000'000, {}, D) == ERuntimeWorkerStatus::Ready && !D.bAdvanced);
	REQUIRE(Loop.Poll(11'000'000'000, {true, true}, D) == ERuntimeWorkerStatus::Ready && D.Kind == ERuntimeHostDecision::Stopped);
	return true;
}

bool FaultsAndRates() noexcept
{
	FHostFixture F; REQUIRE(F.Prepare(35));
	FRuntimeHostLoop Loop; REQUIRE(Loop.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::Ready);
	FRuntimeHostDecision D;
	REQUIRE(Loop.Poll(0, {}, D) == ERuntimeWorkerStatus::Ready && D.DeadlineNanoseconds == 28'571'429);
	REQUIRE(Loop.Poll(100'000'003, {}, D) == ERuntimeWorkerStatus::Ready && D.Advance.Steps == 3 && D.DeadlineNanoseconds == 114'285'715);
	REQUIRE(Loop.Poll(100'000'002, {}, D) == ERuntimeWorkerStatus::ClockFailure && D.Kind == ERuntimeHostDecision::Fault);
	FRuntimeObservation Observation; REQUIRE(Loop.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped);
	FHostFixture Large; REQUIRE(Large.Prepare(1, 1'000'000));
	FRuntimeHostLoop Overflow; REQUIRE(Overflow.Start(Large.Instance, Large.Owner) == ERuntimeWorkerStatus::Ready);
	REQUIRE(Overflow.Poll(std::numeric_limits<std::uint64_t>::max() - 3, {}, D) == ERuntimeWorkerStatus::CounterOverflow && D.Kind == ERuntimeHostDecision::Fault);
	FHostFixture Fail; REQUIRE(Fail.Prepare(70, 1, ETransformMode::FailSecondTick));
	FRuntimeHostLoop Failure; REQUIRE(Failure.Start(Fail.Instance, Fail.Owner) == ERuntimeWorkerStatus::Ready);
	REQUIRE(Failure.Poll(0, {}, D) == ERuntimeWorkerStatus::Ready && Failure.Poll(28'571'429, {}, D) == ERuntimeWorkerStatus::Ready && D.Advance.StageFailures == 1);
	REQUIRE(Failure.Poll(42'857'143, {}, D) == ERuntimeWorkerStatus::Ready && D.Advance.EndTick == 3 && D.Kind == ERuntimeHostDecision::WaitUntil);
	return true;
}

bool Claims() noexcept
{
	FHostFixture F; REQUIRE(F.Prepare());
	FRuntimeOwner Copy = F.Owner;
	FRuntimeExecutionSession Session;
	REQUIRE(FRuntimeExecutionSession::Claim(F.Instance, F.Owner, Session) == ERuntimeStatus::Ready);
	FRuntimeOwner Unchanged = Copy;
	FRuntimeObservation Observation; Observation.Config.MaxAgents = 99;
	FRuntimeAdvanceResult Result; Result.EndTick = 99;
	REQUIRE(F.Instance->Start(Unchanged) == ERuntimeStatus::OwnerConflict && Unchanged == Copy
		&& F.Instance->Prepare({}) == ERuntimeStatus::OwnerConflict && F.Instance->Reset() == ERuntimeStatus::OwnerConflict
		&& F.Instance->Stop() == ERuntimeStatus::OwnerConflict && F.Instance->TryObserve(Observation) == ERuntimeStatus::OwnerConflict
		&& Observation.Config.MaxAgents == 99);
	REQUIRE(F.Instance->StepTicks(Copy, 1, Result) == ERuntimeStatus::StaleOwner && Result.EndTick == 99
		&& F.Instance->Resume(Copy) == ERuntimeStatus::StaleOwner && F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::StaleOwner);
	FRuntimeExecutionSession Moved(std::move(Session));
	REQUIRE(!Session.IsValid() && Moved.Release() == ERuntimeStatus::InvalidTransition && Moved.Stop() == ERuntimeStatus::Ready);
	REQUIRE(F.Instance->Start(Unchanged) == ERuntimeStatus::OwnerConflict && Moved.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped);
	REQUIRE(Moved.Release() == ERuntimeStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready);
	Moved = {};
	REQUIRE(F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready && F.Instance->ValidateOwner(Copy) == ERuntimeStatus::StaleOwner);
	return true;
}

bool CanonicalManual() noexcept
{
	FHostFixture Manual, Host; REQUIRE(Manual.Prepare() && Host.Prepare());
	REQUIRE(Manual.Instance->Resume(Manual.Owner) == ERuntimeStatus::Ready);
	FRuntimeHostLoop Loop; REQUIRE(Loop.Start(Host.Instance, Host.Owner) == ERuntimeWorkerStatus::Ready);
	FRuntimeHostDecision Decision;
	REQUIRE(Loop.Poll(0, {}, Decision) == ERuntimeWorkerStatus::Ready);
	std::uint64_t Last = 0;
	for (std::uint64_t Now : std::array<std::uint64_t, 4>{{14'285'715, 57'142'860, 100'000'003, 1'000'000'000}})
	{
		FRuntimeAdvanceResult Expected;
		REQUIRE(Manual.Instance->Advance(Manual.Owner, static_cast<double>(Now - Last) / 1'000'000'000, Expected) == ERuntimeStatus::Ready);
		REQUIRE(Loop.Poll(Now, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.Advance == Expected);
		std::array<std::byte, StageValueBytes> A, B; FStagePublication PA, PB;
		REQUIRE(Manual.Instance->CopyStagePublication(Manual.Owner, 10, A, PA) == ERuntimeStatus::Ready
			&& Loop.CopyStagePublication(10, B, PB) == ERuntimeStatus::Ready && A == B && PA == PB);
		Last = Now;
	}
	return true;
}

bool StartupRollback() noexcept
{
	FHostFixture F; REQUIRE(F.Prepare());
	FRuntimeWorker Calibrate;
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Calibrate.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready);
	const std::size_t StartupAllocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	REQUIRE(Calibrate.RequestStop() == ERuntimeWorkerStatus::Ready && Calibrate.Join() == ERuntimeWorkerStatus::Ready && Calibrate.Reset() == ERuntimeWorkerStatus::Ready
		&& F.Instance->Start(F.Owner) == ERuntimeStatus::Ready && F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After; REQUIRE(F.Instance->TryObserve(Before) == ERuntimeStatus::Ready);
	for (std::size_t Index = 0; Index < StartupAllocations; ++Index)
	{
		FRuntimeWorker Worker;
		{ RuntimeSupport::FAllocationFailureScope Failure(Index); REQUIRE(Worker.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::AllocationFailure); }
		REQUIRE(F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready && F.Instance->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	for (EWorkerPlatformFault Fault : std::array<EWorkerPlatformFault, 2>{{EWorkerPlatformFault::SignalResource, EWorkerPlatformFault::ThreadStart}})
	{
		FRuntimeWorker Worker;
		const auto Old = FWorkerPlatformTestAccess::SetFailures(static_cast<std::uint32_t>(Fault));
		const auto Status = Worker.Start(F.Instance, F.Owner);
		static_cast<void>(FWorkerPlatformTestAccess::SetFailures(Old));
		REQUIRE(Status == (Fault == EWorkerPlatformFault::ThreadStart ? ERuntimeWorkerStatus::ThreadStartFailure : ERuntimeWorkerStatus::PlatformFailure));
		REQUIRE(F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready && F.Instance->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	REQUIRE(F.Instance->Resume(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Invalid;
	REQUIRE(Invalid.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::InvalidTransition && F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready);
	REQUIRE(FWorkerPlatformTestAccess::ReadResources() == FWorkerPlatformResources{});
	return true;
}

class FNativeStage final : public IRuntimeStage
{
public:
	explicit FNativeStage(std::barrier<>* InBarrier) noexcept : Barrier(InBarrier) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	std::atomic_size_t Allocations{99};
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Context.Tick() == 1) { Barrier->arrive_and_wait(); AITransport::Tests::AllocationProbe::Begin(); Barrier->arrive_and_wait(); }
		if (Context.Tick() == 2) { Allocations.store(AITransport::Tests::AllocationProbe::End()); Barrier->arrive_and_wait(); Barrier->arrive_and_wait(); }
		const std::byte Byte{static_cast<unsigned char>(Context.Tick())};
		return Context.Publish(std::span{&Byte, 1});
	}
	std::barrier<>* Barrier;
};

class FNativeWatchdog
{
public:
	FNativeWatchdog() : Thread([this]
	{
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!Done.load() && std::chrono::steady_clock::now() < Deadline) { std::this_thread::yield(); }
		if (!Done.load()) { std::fprintf(stderr, "Native watchdog: %s\n", Phase.load()); std::fflush(stderr); std::_Exit(3); }
	}) {}
	~FNativeWatchdog() { Done.store(true); Thread.join(); }
	void At(const char* Value) noexcept { Phase.store(Value); }
private:
	std::atomic_bool Done{false};
	std::atomic<const char*> Phase{"setup"};
	std::thread Thread;
};

bool Native() noexcept
{
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	FNativeWatchdog Watchdog;
	std::barrier Barrier(2);
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Stage = RuntimeSupport::TryMakeShared<FNativeStage>(&Barrier);
	const auto Registration = Tests::Registration(10, Stage);
	FRuntimeOwner Owner;
	REQUIRE(Instance && Stage && Instance->Prepare(StageConfig(), std::span{&Registration, 1}) == ERuntimeStatus::Ready
		&& Instance->Start(Owner) == ERuntimeStatus::Ready && Instance->Pause(Owner) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Instance, Owner, {false}) == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Observation;
	Watchdog.At("initial observation");
	while (Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Busy) { FWorkerPlatform::Yield(); }
	REQUIRE(Observation.Runtime.Clock.Tick == 0 && Observation.Runtime.Clock.bPaused && Worker.Notify() == ERuntimeWorkerStatus::Ready);
	REQUIRE(Worker.RequestResume() == ERuntimeWorkerStatus::Ready);
	Watchdog.At("waiting tick1 barrier");
	Barrier.arrive_and_wait();
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Barrier.arrive_and_wait();
	Watchdog.At("waiting tick2 barrier");
	Barrier.arrive_and_wait();
	const bool bSteady = Stage->Allocations.load() == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before;
	FRuntimeAdvanceResult Unchanged; Unchanged.EndTick = 99;
	const bool bOldOwnerRejected = Instance->StepTicks(Owner, 1, Unchanged) == ERuntimeStatus::StaleOwner && Unchanged.EndTick == 99;
	Observation.Runtime.Clock.Tick = 99;
	const bool bOutputPreserved = Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Busy && Observation.Runtime.Clock.Tick == 99;
	Watchdog.At("checking retryable join contention");
	FRuntimeWorkerTestAccess::HoldController(Worker);
	ERuntimeWorkerStatus Contended = ERuntimeWorkerStatus::NotStarted;
	std::thread Contender([&] { Contended = Worker.Join(); });
	Contender.join();
	FRuntimeWorkerTestAccess::ReleaseController(Worker);
	ERuntimeWorkerStatus Joined = ERuntimeWorkerStatus::NotStarted;
	std::thread Joiner([&] { Joined = Worker.Join(); });
	Watchdog.At("waiting controller gate");
	while (!FRuntimeWorkerTestAccess::ControllerHeld(Worker)) { FWorkerPlatform::Yield(); }
	const auto StopStatus = Worker.RequestStop();
	Barrier.arrive_and_wait();
	Watchdog.At("joining native owner");
	Joiner.join();
	REQUIRE(Contended == ERuntimeWorkerStatus::Busy);
	REQUIRE(bSteady);
	REQUIRE(bOldOwnerRejected);
	REQUIRE(bOutputPreserved);
	REQUIRE(StopStatus == ERuntimeWorkerStatus::Ready);
	REQUIRE(Joined == ERuntimeWorkerStatus::Ready && Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.bJoined && Observation.Runtime.Clock.Tick >= 2
		&& Observation.Runtime.Clock.Tick <= 2 + Observation.Runtime.Config.MaxCatchUpSteps - 1 && Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped);
	auto Retained = FRuntimeWorkerTestAccess::Pin(Worker);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Busy);
	Retained.reset();
	REQUIRE(Instance->Start(Owner) == ERuntimeStatus::OwnerConflict && Worker.Reset() == ERuntimeWorkerStatus::Ready
		&& Instance->Start(Owner) == ERuntimeStatus::Ready && Instance->Stop() == ERuntimeStatus::Ready);
	return true;
}

class FHostRequestStage final : public IRuntimeStage
{
public:
	explicit FHostRequestStage(std::barrier<>* InBarrier = nullptr) noexcept : Barrier(InBarrier) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Sum = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Context.Tick() == 1 && Barrier) { Barrier->arrive_and_wait(); Barrier->arrive_and_wait(); }
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			const std::byte Byte{static_cast<unsigned char>(std::to_integer<unsigned>(Request.Payload[0]) + Context.Tick())};
			if (Context.CompleteRequest(Request.Key, 17, std::span{&Byte, 1}) != ERuntimeStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
			Sum += std::to_integer<unsigned>(Byte);
		}
		const std::byte Byte{static_cast<unsigned char>(Sum)};
		return Context.Publish(std::span{&Byte, 1});
	}
	std::uint64_t Sum = 0;
	std::barrier<>* Barrier;
};

struct FHostRequests
{
	RuntimeSupport::TShared<FRuntimeInstance> Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	FRuntimeOwner Owner;
	bool Prepare(bool bLive = true, std::barrier<>* Barrier = nullptr) noexcept
	{
		FRuntimeConfig Config = StageConfig();
		Config.Admission.MaxStreams = 1; Config.Admission.MaxPendingPerStream = 4;
		Config.Admission.IntakePerStream = 4; Config.Admission.StageAdmissionsPerStream = 4;
		Config.Admission.TraceRecordsPerStream = 4; Config.Admission.MaxReplayRecords = 4;
		Config.Admission.MaxRequestBytes = 4; Config.Admission.MaxReplyBytes = 4; Config.Admission.MaxSnapshotBytes = 8;
		const FStageRegistration Stage = Registration(10, RuntimeSupport::TryMakeShared<FHostRequestStage>(Barrier));
		if (!Instance || Instance->Prepare(Config, std::span{&Stage, 1}) != ERuntimeStatus::Ready || Instance->Start(Owner) != ERuntimeStatus::Ready) { return false; }
		if (bLive)
		{
			AITransport::FRequestLimits Limits;
			Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4; Limits.TraceRecords = 4;
			Limits.MaxRequestBytes = 4; Limits.MaxReplyBytes = 4; Limits.MaxSnapshotBytes = 8;
			AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
			if (Channel.Prepare(Limits, {1, 1, 0}, {1, 20, 1}, {1, 99, 1}) != AITransport::ETransportStatus::Success
				|| Channel.OpenRoles(Producer, Replies, Reader, Writer) != AITransport::ETransportStatus::Success
				|| Instance->AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready) { return false; }
		}
		return Instance->Pause(Owner) == ERuntimeStatus::Ready;
	}
	bool Submit() noexcept
	{
		AITransport::FRequestTicket Ticket;
		const std::array<std::byte, 1> First{{std::byte{3}}}, Second{{std::byte{5}}};
		return Producer.TryRequest({1, 0, 10, 9, First}, nullptr, Ticket) == AITransport::ETransportStatus::Success
			&& Producer.TryRequest({2, 3, 10, 9, Second}, nullptr, Ticket) == AITransport::ETransportStatus::Success;
	}
};
struct FHostTrace
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 8> Request{}, Input{}, Reply{}, Snapshot{};
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord Replay() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
			std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};

bool ManualStartTransaction() noexcept
{
	FHostRequests Fixture;
	REQUIRE(Fixture.Prepare() && Fixture.Submit());
	FRuntimeObservation Before, After;
	REQUIRE(Fixture.Instance->TryObserve(Before) == ERuntimeStatus::Ready);
	FRuntimeExecutionSession Session;
	REQUIRE(FRuntimeAgentTestAccess::HoldOperation(*Fixture.Instance));
	const auto Busy = FRuntimeExecutionSession::Claim(Fixture.Instance, Fixture.Owner, Session, true);
	FRuntimeAgentTestAccess::ReleaseOperation(*Fixture.Instance);
	REQUIRE(Busy == ERuntimeStatus::Busy && !Session.IsValid()
		&& Fixture.Instance->ValidateOwner(Fixture.Owner) == ERuntimeStatus::Ready
		&& Fixture.Instance->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	FRuntimeAdvanceResult Advanced;
	REQUIRE(Fixture.Instance->Resume(Fixture.Owner) == ERuntimeStatus::Ready
		&& Fixture.Instance->StepTicks(Fixture.Owner, 3, Advanced) == ERuntimeStatus::Ready && Advanced.AdmissionFailures == 0);
	for (const auto Expected : {std::byte{4}, std::byte{8}})
	{
		AITransport::FRequestReply Reply;
		REQUIRE(Fixture.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success
			&& Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed
			&& Reply.GetPayload().size() == 1 && Reply.GetPayload()[0] == Expected);
	}
	REQUIRE(Fixture.Instance->Pause(Fixture.Owner) == ERuntimeStatus::Ready);
	const auto Allocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeExecutionSession::Claim(Fixture.Instance, Fixture.Owner, Session, true) == ERuntimeStatus::Ready
		&& Session.TryObserve(After) == ERuntimeStatus::Ready && !After.Clock.bPaused && After.Clock.Tick == 3
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Allocations);
	REQUIRE(Session.Stop() == ERuntimeStatus::Ready && Session.Release() == ERuntimeStatus::Ready);
	return true;
}

bool AdmissionParity(bool bHostedManual = false) noexcept
{
	FHostRequests Manual, Host;
	REQUIRE(Manual.Prepare() && Host.Prepare() && Manual.Submit() && Host.Submit());
	FRuntimeExecutionSession ManualSession;
	if (bHostedManual) { REQUIRE(FRuntimeExecutionSession::Claim(Manual.Instance, Manual.Owner, ManualSession, true) == ERuntimeStatus::Ready); }
	FRuntimeHostLoop Loop; REQUIRE(Loop.Start(Host.Instance, Host.Owner) == ERuntimeWorkerStatus::Ready);
	FRuntimeHostDecision Decision;
	REQUIRE(Loop.Poll(0, {}, Decision) == ERuntimeWorkerStatus::Ready);
	REQUIRE(Loop.Poll(14'285'714, {}, Decision) == ERuntimeWorkerStatus::Ready && !Decision.bAdvanced);
	FRuntimeObservation Observation; REQUIRE(Loop.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Admission.Intake == 0);
	if (!bHostedManual) { REQUIRE(Manual.Instance->Resume(Manual.Owner) == ERuntimeStatus::Ready); }
	for (std::uint64_t Tick = 1; Tick <= 3; ++Tick)
	{
		FRuntimeAdvanceResult Result;
		REQUIRE((bHostedManual ? ManualSession.StepTicks(1, Result) : Manual.Instance->StepTicks(Manual.Owner, 1, Result)) == ERuntimeStatus::Ready
			&& Loop.Poll((Tick * 1'000'000'000 + 69) / 70, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.Advance.Steps == 1);
	}
	REQUIRE((bHostedManual ? ManualSession.Stop() : Manual.Instance->Stop()) == ERuntimeStatus::Ready && Loop.Stop() == ERuntimeStatus::Ready);
	std::array<FHostTrace, 2> Trace;
	std::array<FAdmissionReplayRecord, 2> Inputs;
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		FHostTrace Other;
		REQUIRE((bHostedManual ? ManualSession.TryExtractAdmissionTrace(20, Trace[Index].Buffers(), Trace[Index].Record)
			: Manual.Instance->TryExtractAdmissionTrace(Manual.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record)) == ERuntimeStatus::Ready
			&& Loop.TryExtractAdmissionTrace(20, Other.Buffers(), Other.Record) == ERuntimeStatus::Ready
			&& Trace[Index].Record == Other.Record && Trace[Index].Request == Other.Request && Trace[Index].Reply == Other.Reply);
		Inputs[Index] = Trace[Index].Replay();
	}
	FAdmissionControlRecord Stop, OtherStop;
	REQUIRE((bHostedManual ? ManualSession.TryExtractAdmissionControl(Stop) : Manual.Instance->TryExtractAdmissionControl(Manual.Owner, Stop)) == ERuntimeStatus::Ready
		&& Loop.TryExtractAdmissionControl(OtherStop) == ERuntimeStatus::Ready && Stop == OtherStop);
	FHostRequests Playback; REQUIRE(Playback.Prepare(false)
		&& Playback.Instance->PrepareAdmissionReplay(Playback.Owner, Inputs, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	FRuntimeHostLoop Replay; REQUIRE(Replay.Start(Playback.Instance, Playback.Owner) == ERuntimeWorkerStatus::Ready && Replay.Poll(0, {}, Decision) == ERuntimeWorkerStatus::Ready);
	for (std::uint64_t Tick = 1; Tick <= 3; ++Tick)
	{
		REQUIRE(Replay.Poll((Tick * 1'000'000'000 + 69) / 70, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.Advance.AdmissionFailures == 0);
	}
	REQUIRE(Decision.Kind == ERuntimeHostDecision::Stopped);
	std::byte A{}, B{}; FStagePublication PA, PB;
	REQUIRE(Loop.CopyStagePublication(10, std::span{&A, 1}, PA) == ERuntimeStatus::Ready
		&& Replay.CopyStagePublication(10, std::span{&B, 1}, PB) == ERuntimeStatus::Ready && A == B && PA == PB);
	for (std::uint32_t Seed = 0; Seed < 6; ++Seed)
	{
		const std::uint64_t StopTick = Seed < 2 ? 1 : 3;
		FAdmissionControlRecord Boundary = Stop; Boundary.Tick = StopTick;
		const auto Records = std::span{Inputs}.first(StopTick == 1 ? 1 : 2);
		FHostRequests Late; REQUIRE(Late.Prepare(false)
			&& Late.Instance->PrepareAdmissionReplay(Late.Owner, Records, std::span{&Boundary, 1}) == ERuntimeStatus::Ready);
		REQUIRE(Late.Instance->Resume(Late.Owner) == ERuntimeStatus::Ready);
		FRuntimeAdvanceResult Preserved; Preserved.EndTick = 99;
		REQUIRE(Late.Instance->Advance(Late.Owner, 1.0, Preserved) == ERuntimeStatus::InvalidReplay && Preserved.EndTick == 99);
		REQUIRE(Late.Instance->Pause(Late.Owner) == ERuntimeStatus::Ready);
		FRuntimeHostLoop LateLoop; REQUIRE(LateLoop.Start(Late.Instance, Late.Owner) == ERuntimeWorkerStatus::Ready && LateLoop.Poll(0, {}, Decision) == ERuntimeWorkerStatus::Ready);
		if (StopTick == 3 && Seed % 2 != 0) { REQUIRE(LateLoop.Poll(20'000'000 + Seed, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.Advance.Steps == 1); }
		REQUIRE(LateLoop.Poll(1'000'000'000 + Seed, {}, Decision) == ERuntimeWorkerStatus::Ready
			&& Decision.Kind == ERuntimeHostDecision::Stopped && Decision.Advance.EndTick == StopTick
			&& Decision.Advance.ReplayStopDiscardedSeconds > 0.9 && Decision.Advance.DiscardedSeconds == 0.0
			&& Decision.Advance.AdmissionFailures == 0);
		REQUIRE(LateLoop.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Clock.CarrySeconds == 0.0
			&& Observation.Clock.OverloadEvents == 0 && Observation.Clock.TotalDiscardedSeconds == 0.0);
	}
	std::barrier NativeBarrier(2);
	FHostRequests Native; REQUIRE(Native.Prepare(false, &NativeBarrier)
		&& Native.Instance->PrepareAdmissionReplay(Native.Owner, Inputs, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	FRuntimeWorker Worker; REQUIRE(Worker.Start(Native.Instance, Native.Owner) == ERuntimeWorkerStatus::Ready);
	NativeBarrier.arrive_and_wait();
	FRuntimeAdvanceResult OldManual;
	REQUIRE(Native.Instance->StepTicks(Native.Owner, 1, OldManual) == ERuntimeStatus::StaleOwner);
	NativeBarrier.arrive_and_wait();
	REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation NativeObservation;
	REQUIRE(Worker.TryObserve(NativeObservation) == ERuntimeWorkerStatus::Ready && NativeObservation.Status == ERuntimeWorkerStatus::Ready
		&& NativeObservation.Runtime.Clock.Tick == 3 && NativeObservation.Runtime.Admission.ReplayMismatches == 0
		&& Worker.CopyStagePublication(10, std::span{&B, 1}, PB) == ERuntimeStatus::Ready && A == B && PA == PB);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}

bool JoinedHistory() noexcept
{
	FHostRequests F; REQUIRE(F.Prepare() && F.Submit());
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready
		&& Worker.RequestStop() == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		FHostTrace Trace;
		REQUIRE(Worker.TryExtractAdmissionTrace(20, Trace.Buffers(), Trace.Record) == ERuntimeStatus::Ready
			&& Trace.Record.IntakeTick == 0 && Trace.Record.CompletionTick == 0 && Trace.Record.Outcome == AITransport::ERequestOutcome::Stopped);
	}
	FAdmissionControlRecord Stop;
	REQUIRE(Worker.TryExtractAdmissionControl(Stop) == ERuntimeStatus::Ready && Stop.Kind == EAdmissionControlKind::Stop && Stop.Tick == 0);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready);
	return true;
}

bool StartupInputRollback() noexcept
{
	FHostRequests F; REQUIRE(F.Prepare() && F.Submit());
	FRuntimeWorker Worker;
	const auto Old = FWorkerPlatformTestAccess::SetFailures(static_cast<std::uint32_t>(EWorkerPlatformFault::ThreadStart));
	const auto Failed = Worker.Start(F.Instance, F.Owner);
	static_cast<void>(FWorkerPlatformTestAccess::SetFailures(Old));
	REQUIRE(Failed == ERuntimeWorkerStatus::ThreadStartFailure && F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready);
	AITransport::FRequestReply Reply;
	REQUIRE(F.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Empty && F.Instance->Resume(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Result;
	REQUIRE(F.Instance->StepTicks(F.Owner, 3, Result) == ERuntimeStatus::Ready && Result.AdmissionFailures == 0);
	REQUIRE(F.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Metadata.Sequence == 1 && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed);
	REQUIRE(F.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Metadata.Sequence == 2 && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed);
	REQUIRE(F.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Empty);
	return true;
}

bool JoinRollback() noexcept
{
	const FWorkerPlatformResources Baseline = FWorkerPlatformTestAccess::ReadResources();
	FHostFixture F; REQUIRE(F.Prepare() && F.Instance->Resume(F.Owner) == ERuntimeStatus::Ready);
	FRuntimeObservation Before, After;
	REQUIRE(F.Instance->TryObserve(Before) == ERuntimeStatus::Ready);
	const auto Old = FWorkerPlatformTestAccess::SetFailures(static_cast<std::uint32_t>(EWorkerPlatformFault::Join));
	{
		FRuntimeWorker Failed;
		REQUIRE(Failed.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::InvalidTransition);
	}
	static_cast<void>(FWorkerPlatformTestAccess::SetFailures(Old));
	REQUIRE(FWorkerPlatformTestAccess::ReadResources() == Baseline && F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready
		&& F.Instance->TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	REQUIRE(F.Instance->Pause(F.Owner) == ERuntimeStatus::Ready);
	{
		FRuntimeWorker Worker;
		REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready);
		static_cast<void>(FWorkerPlatformTestAccess::SetFailures(static_cast<std::uint32_t>(EWorkerPlatformFault::Join)));
	}
	static_cast<void>(FWorkerPlatformTestAccess::SetFailures(Old));
	REQUIRE(FWorkerPlatformTestAccess::ReadResources() == Baseline
		&& F.Instance->TryObserve(After) == ERuntimeStatus::Ready && After.Lifecycle == ERuntimeLifecycle::Stopped
		&& F.Instance->Start(F.Owner) == ERuntimeStatus::Ready);
	return true;
}

bool NativeFailures() noexcept
{
	for (EWorkerPlatformFault Fault : std::array<EWorkerPlatformFault, 2>{{EWorkerPlatformFault::Clock, EWorkerPlatformFault::Wait}})
	{
		FHostFixture F; REQUIRE(F.Prepare());
		FRuntimeWorker Worker;
		const auto Old = FWorkerPlatformTestAccess::SetFailures(static_cast<std::uint32_t>(Fault));
		const auto Started = Worker.Start(F.Instance, F.Owner, {false});
		const auto Joined = Worker.Join();
		static_cast<void>(FWorkerPlatformTestAccess::SetFailures(Old));
		REQUIRE(Started == ERuntimeWorkerStatus::Ready && Joined == ERuntimeWorkerStatus::Ready);
		FRuntimeWorkerObservation Observation;
		REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.Tick == 0
			&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
			&& Observation.Status == (Fault == EWorkerPlatformFault::Clock ? ERuntimeWorkerStatus::ClockFailure : ERuntimeWorkerStatus::WaitFailure));
		REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready);
	}
	return true;
}

bool NaturalReplayZero(bool bManualHost = false) noexcept
{
	FHostRequests Manual; REQUIRE(Manual.Prepare() && Manual.Submit()
		&& Manual.Instance->Resume(Manual.Owner) == ERuntimeStatus::Ready && Manual.Instance->Stop() == ERuntimeStatus::Ready);
	std::array<FHostTrace, 2> Trace;
	std::array<FAdmissionReplayRecord, 2> Inputs;
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		REQUIRE(Manual.Instance->TryExtractAdmissionTrace(Manual.Owner, 20, Trace[Index].Buffers(), Trace[Index].Record) == ERuntimeStatus::Ready);
		Inputs[Index] = Trace[Index].Replay();
	}
	FAdmissionControlRecord Stop;
	REQUIRE(Manual.Instance->TryExtractAdmissionControl(Manual.Owner, Stop) == ERuntimeStatus::Ready && Stop.Tick == 0);
	FHostRequests Playback;
	REQUIRE(Playback.Prepare(false) && Playback.Instance->Resume(Playback.Owner) == ERuntimeStatus::Ready
		&& Playback.Instance->PrepareAdmissionReplay(Playback.Owner, Inputs, std::span{&Stop, 1}) == ERuntimeStatus::Ready);
	if (bManualHost)
	{
		FRuntimeHostLoop Loop;
		REQUIRE(Loop.Start(Playback.Instance, Playback.Owner, {}, true) == ERuntimeWorkerStatus::Ready);
		FRuntimeObservation Observation;
		REQUIRE(Loop.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Clock.Tick == 0
			&& Observation.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Admission.ReplayMismatches == 0);
		FStageObservation Stage;
		REQUIRE(Loop.ReadStageObservation(10, Stage) == ERuntimeStatus::Ready);
		std::byte Byte{99};
		FStagePublication Publication;
		REQUIRE(Loop.CopyStagePublication(10, std::span{&Byte, 1}, Publication) == ERuntimeStatus::Ready
			&& Publication.ByteCount == 0 && Byte == std::byte{99}
			&& Loop.Stop() == ERuntimeStatus::Ready && Loop.Release() == ERuntimeStatus::Ready);
		return true;
	}
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(Playback.Instance, Playback.Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Observation;
	REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.Tick == 0
		&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Admission.ReplayMismatches == 0);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}

bool PausedStop(bool bSignalFailure = false) noexcept
{
	FHostFixture F; REQUIRE(F.Prepare());
	FRuntimeWorker Worker;
	REQUIRE(Worker.Start(F.Instance, F.Owner, {false}) == ERuntimeWorkerStatus::Ready);
	F.Instance.reset();
	REQUIRE(Worker.RequestPause() == ERuntimeWorkerStatus::Ready);
	const auto OldFaults = FWorkerPlatformTestAccess::SetFailures(bSignalFailure ? static_cast<std::uint32_t>(EWorkerPlatformFault::Signal) : 0);
	const auto Stopped = Worker.RequestStop();
	REQUIRE(Stopped == (bSignalFailure ? ERuntimeWorkerStatus::PlatformFailure : ERuntimeWorkerStatus::Ready));
	REQUIRE(Worker.Join() == ERuntimeWorkerStatus::Ready);
	static_cast<void>(FWorkerPlatformTestAccess::SetFailures(OldFaults));
	FRuntimeWorkerObservation Observation;
	REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Runtime.Clock.Tick == 0 && Observation.Runtime.Clock.bPaused);
	REQUIRE(Worker.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	return (Case == "deadlines" ? Deadlines() : Case == "pause" ? PauseAndOverload() : Case == "faults" ? FaultsAndRates()
		: Case == "manual" ? (ManualStartTransaction() && AdmissionParity(true) && NaturalReplayZero(true)) : Case == "claims" ? Claims() : Case == "canonical" ? CanonicalManual() : Case == "rollback" ? StartupRollback()
		: Case == "joinrollback" ? JoinRollback() : Case == "inputrollback" ? StartupInputRollback() : Case == "nativefailures" ? NativeFailures()
		: Case == "replayzero" ? NaturalReplayZero() : Case == "admission" ? AdmissionParity() : Case == "history" ? JoinedHistory()
		: Case == "signalfailure" ? PausedStop(true) : Case == "native" ? Native() : Case == "pausedstop" ? PausedStop() : false) ? 0 : 1;
}
