#include "Runtime/UnrealRuntimeHost.h"
#include "Runtime/UnrealRuntimeHostTestHooks.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include "CoreGlobals.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <thread>
#include <utility>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AIRuntime::Tests
{
namespace
{
constexpr uint32 HostTestWatchdogMilliseconds = 10'000;
constexpr double HostTestWatchdogSeconds = 10.0;

struct FUnrealHostTestGate
{
	FUnrealHostTestGate() noexcept : Entered(FPlatformProcess::GetSynchEventFromPool(true)), Release(FPlatformProcess::GetSynchEventFromPool(true)) {}
	FEvent* Entered;
	FEvent* Release;
	std::atomic_bool TimedOut{false};
	~FUnrealHostTestGate()
	{
		if (Entered) { FPlatformProcess::ReturnSynchEventToPool(Entered); }
		if (Release) { FPlatformProcess::ReturnSynchEventToPool(Release); }
	}
	bool IsValid() const noexcept { return Entered && Release; }
};

class FUnrealHostTestStage final : public IRuntimeStage
{
public:
	explicit FUnrealHostTestStage(RuntimeSupport::TShared<FUnrealHostTestGate> InGate = {}) noexcept : Gate(std::move(InGate)) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this) + (Gate ? sizeof(FUnrealHostTestGate) : 0); }
	std::uint64_t Stops = 0;
private:
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Gate && Context.Tick() == 1)
		{
			Gate->Entered->Trigger();
			if (!Gate->Release->Wait(HostTestWatchdogMilliseconds)) { Gate->TimedOut.store(true); return ERuntimeStatus::InvalidTransition; }
		}
		for (const FRuntimeRequestView& Request : Context.Requests())
		{
			if (Context.CompleteRequest(Request.Key, 7, Request.Payload) != ERuntimeStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
		}
		const std::byte Byte{static_cast<unsigned char>(Context.Tick())};
		return Context.Publish(std::span{&Byte, 1});
	}
	ERuntimeStatus StopForInstance() noexcept override { ++Stops; return ERuntimeStatus::Ready; }
	RuntimeSupport::TShared<FUnrealHostTestGate> Gate;
};

struct FUnrealHostFixture
{
	RuntimeSupport::TShared<FRuntimeInstance> Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	RuntimeSupport::TShared<FUnrealHostTestStage> Stage;
	FRuntimeOwner Owner;
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	bool Prepare(bool bRequests = false, RuntimeSupport::TShared<FUnrealHostTestGate> Gate = {}) noexcept
	{
		Stage = RuntimeSupport::TryMakeShared<FUnrealHostTestStage>(std::move(Gate));
		FRuntimeConfig Config;
		Config.MaxAgents = 0; Config.MaxStages = 1; Config.MaxStageDependencies = 0; Config.MaxStageOutputBytes = 1;
		Config.Admission.MaxStreams = 1; Config.Admission.MaxPendingPerStream = 4;
		Config.Admission.IntakePerStream = 4; Config.Admission.StageAdmissionsPerStream = 4;
		Config.Admission.TraceRecordsPerStream = 4; Config.Admission.MaxRequestBytes = 8; Config.Admission.MaxReplyBytes = 8; Config.Admission.MaxSnapshotBytes = 16;
		const FStageRegistration Registration{{10, 0, 1, 1, 0, EStageWorkClass::Normal}, Stage};
		if (!Instance || !Stage || Instance->Prepare(Config, std::span{&Registration, 1}) != ERuntimeStatus::Ready || Instance->Start(Owner) != ERuntimeStatus::Ready) { return false; }
		if (bRequests)
		{
			AITransport::FRequestLimits Limits;
			Limits.MaxOutstanding = 4; Limits.RequestQueueSlots = 4; Limits.CancelQueueSlots = 4; Limits.TraceRecords = 4;
			Limits.MaxRequestBytes = 8; Limits.MaxReplyBytes = 8; Limits.MaxSnapshotBytes = 16;
			AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
			if (Channel.Prepare(Limits, {1, 1, 0}, {1, 20, 1}, {1, 99, 1}) != AITransport::ETransportStatus::Success
				|| Channel.OpenRoles(Producer, Replies, Reader, Writer) != AITransport::ETransportStatus::Success
				|| Instance->AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) != ERuntimeStatus::Ready) { return false; }
		}
		return Instance->Pause(Owner) == ERuntimeStatus::Ready;
	}
	bool Submit() noexcept
	{
		const std::byte Byte{3}; AITransport::FRequestTicket Ticket;
		return Producer.TryRequest({1, 0, 10, 5, std::span{&Byte, 1}}, nullptr, Ticket) == AITransport::ETransportStatus::Success;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostManagementTest, "NexusAI.Runtime.Unreal.HostManagement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostManagementTest::RunTest(const FString&)
{
	const auto Baseline = FUnrealRuntimeHostTestAccess::ReadResources();
	FUnrealHostFixture Fixture;
	if (!TestTrue(TEXT("Portable fixture prepares with queued request"), Fixture.Prepare(true) && Fixture.Submit())) { return false; }
	auto Host = RuntimeSupport::TryMakeShared<FUnrealRuntimeHost>();
	if (!TestTrue(TEXT("Pure host allocates"), static_cast<bool>(Host))) { return false; }
	bool bPassed = false, bOffGameThread = false;
	std::thread Management([&, OwnedHost = std::move(Host)]() mutable
	{
		bOffGameThread = !IsInGameThread();
		bPassed = OwnedHost->Start(Fixture.Instance, Fixture.Owner, {false}) == ERuntimeWorkerStatus::Ready
			&& OwnedHost->Notify() == ERuntimeWorkerStatus::Ready && OwnedHost->RequestPause() == ERuntimeWorkerStatus::Ready
			&& OwnedHost->RequestStop() == ERuntimeWorkerStatus::Ready && OwnedHost->Join() == ERuntimeWorkerStatus::Ready;
		FRuntimeWorkerObservation O; FStageObservation S;
		std::array<std::byte, 8> Request{}, Reply{};
		FAdmissionTraceRecord Record; FAdmissionControlRecord Control;
		bPassed = bPassed && OwnedHost->TryObserve(O) == ERuntimeWorkerStatus::Ready && O.Runtime.Clock.Tick == 0
			&& O.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && O.bJoined
			&& OwnedHost->ReadStageObservation(10, S) == ERuntimeStatus::Ready && S.LastStopStatus == ERuntimeStatus::Ready
			&& OwnedHost->TryExtractAdmissionTrace(20, {Request, {}, Reply, {}}, Record) == ERuntimeStatus::Ready
			&& Record.Outcome == AITransport::ERequestOutcome::Stopped && Record.IntakeTick == 0 && Request[0] == std::byte{3}
			&& OwnedHost->TryExtractAdmissionControl(Control) == ERuntimeStatus::Ready && Control.Kind == EAdmissionControlKind::Stop;
		FUnrealRuntimeHostPin Pin;
		bPassed = bPassed && FUnrealRuntimeHostTestAccess::RetainRunState(*OwnedHost, Pin) == ERuntimeWorkerStatus::Ready
			&& OwnedHost->Reset() == ERuntimeWorkerStatus::Busy;
		Pin.Reset();
		bPassed = bPassed && OwnedHost->Reset() == ERuntimeWorkerStatus::Ready;
		OwnedHost.reset();
	});
	Management.join();
	TestTrue(TEXT("Startup, joined readout and final release execute on a non-game management thread"), bOffGameThread && bPassed);
	TestTrue(TEXT("Stop hook runs once; every native wrapper resource is reclaimed"), Fixture.Stage->Stops == 1 && FUnrealRuntimeHostTestAccess::ReadResources() == Baseline);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostRollbackTest, "NexusAI.Runtime.Unreal.HostRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostRollbackTest::RunTest(const FString&)
{
	const auto Baseline = FUnrealRuntimeHostTestAccess::ReadResources();
	FUnrealHostFixture F;
	if (!TestTrue(TEXT("Rollback fixture retains queued work"), F.Prepare(true) && F.Submit())) { return false; }
	FRuntimeObservation Before, After;
	if (!TestTrue(TEXT("Initial owner remains observable"), F.Instance->TryObserve(Before) == ERuntimeStatus::Ready)) { return false; }
	const std::array<std::pair<EUnrealRuntimeHostFault, ERuntimeWorkerStatus>, 5> Faults{{
		{EUnrealRuntimeHostFault::RunStateAllocation, ERuntimeWorkerStatus::AllocationFailure},
		{EUnrealRuntimeHostFault::WakeResource, ERuntimeWorkerStatus::PlatformFailure},
		{EUnrealRuntimeHostFault::RunnableAllocation, ERuntimeWorkerStatus::AllocationFailure},
		{EUnrealRuntimeHostFault::ThreadCreate, ERuntimeWorkerStatus::ThreadStartFailure},
		{EUnrealRuntimeHostFault::UnsupportedThreading, ERuntimeWorkerStatus::UnsupportedPlatform}}};
	for (const auto& Fault : Faults)
	{
		ERuntimeWorkerStatus Status = ERuntimeWorkerStatus::Ready;
		const auto Previous = FUnrealRuntimeHostTestAccess::SetFailures(static_cast<std::uint32_t>(Fault.first));
		std::thread Management([&] { FUnrealRuntimeHost Host; Status = Host.Start(F.Instance, F.Owner); });
		Management.join();
		static_cast<void>(FUnrealRuntimeHostTestAccess::SetFailures(Previous));
		TestTrue(TEXT("Each startup resource fault preserves manual state and has no retained cycle"), Status == Fault.second
			&& F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready && F.Instance->TryObserve(After) == ERuntimeStatus::Ready && After == Before
			&& F.Stage->Stops == 0 && FUnrealRuntimeHostTestAccess::ReadResources() == Baseline);
	}
	for (std::size_t Index = 0; Index < 2; ++Index)
	{
		FUnrealRuntimeHost Host;
		ERuntimeWorkerStatus Status;
		{ RuntimeSupport::FAllocationFailureScope Failure(Index); Status = Host.Start(F.Instance, F.Owner); }
		TestTrue(TEXT("Actual fallible state/runnable allocation failure cleans the wake resource"), Status == ERuntimeWorkerStatus::AllocationFailure
			&& F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready && FUnrealRuntimeHostTestAccess::ReadResources() == Baseline);
	}
	TestTrue(TEXT("Unpaused claim fails after native creation without stopping manual execution"), F.Instance->Resume(F.Owner) == ERuntimeStatus::Ready);
	{
		FUnrealRuntimeHost Host;
		TestTrue(TEXT("Init completed before claim validation; abort rollback joins and deletes resources"),
			Host.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::InvalidTransition && F.Instance->ValidateOwner(F.Owner) == ERuntimeStatus::Ready
			&& F.Stage->Stops == 0 && FUnrealRuntimeHostTestAccess::ReadResources() == Baseline);
	}
	FRuntimeAdvanceResult Result; AITransport::FRequestReply Reply;
	TestTrue(TEXT("Prebound accepted request survives every failed startup"), F.Instance->StepTicks(F.Owner, 1, Result) == ERuntimeStatus::Ready
		&& F.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success && Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostPriorityTest, "NexusAI.Runtime.Unreal.HostPriorityStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostPriorityTest::RunTest(const FString&)
{
	const auto Baseline = FUnrealRuntimeHostTestAccess::ReadResources();
	auto Gate = RuntimeSupport::TryMakeShared<FUnrealHostTestGate>();
	FUnrealHostFixture F;
	if (!TestTrue(TEXT("Bounded native barrier fixture prepares"), Gate && Gate->IsValid() && F.Prepare(false, Gate))) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Unreal Run advances portable stages independently"), Host.Start(F.Instance, F.Owner) == ERuntimeWorkerStatus::Ready)) { return false; }
	const bool bEntered = Gate->Entered->Wait(HostTestWatchdogMilliseconds);
	FRuntimeWorkerObservation Preserved; Preserved.Runtime.Clock.Tick = 999;
	const bool bBusyPreserves = Host.TryObserve(Preserved) == ERuntimeWorkerStatus::Busy && Preserved.Runtime.Clock.Tick == 999;
	ERuntimeWorkerStatus Joined = ERuntimeWorkerStatus::NotStarted;
	std::thread Joiner([&] { Joined = Host.Join(); });
	const double Deadline = FPlatformTime::Seconds() + HostTestWatchdogSeconds;
	while (!FUnrealRuntimeHostTestAccess::ControllerHeld(Host) && FPlatformTime::Seconds() < Deadline) { FPlatformProcess::YieldThread(); }
	const bool bJoinWaiting = FUnrealRuntimeHostTestAccess::ControllerHeld(Host);
	const auto StopStatus = Host.RequestStop();
	// Cleanup is unconditional; assertions cannot strand the execution barrier or joining thread.
	Gate->Release->Trigger();
	Joiner.join();
	FRuntimeWorkerObservation O;
	TestTrue(TEXT("Priority stop bypasses controller Join and preserves Busy output"), bEntered && bJoinWaiting && bBusyPreserves
		&& StopStatus == ERuntimeWorkerStatus::Ready && Joined == ERuntimeWorkerStatus::Ready && !Gate->TimedOut.load());
	TestTrue(TEXT("Only already accepted bounded work finishes before stop"), Host.TryObserve(O) == ERuntimeWorkerStatus::Ready
		&& O.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && O.Runtime.Clock.Tick >= 1 && O.Runtime.Clock.Tick <= O.Runtime.Config.MaxCatchUpSteps);
	const auto JoinedResources = FUnrealRuntimeHostTestAccess::ReadResources();
	TestTrue(TEXT("Engine thread and runnable are deleted before management state release"), JoinedResources.Threads == Baseline.Threads
		&& JoinedResources.Runnables == Baseline.Runnables && JoinedResources.States == Baseline.States + 1 && JoinedResources.Events == Baseline.Events + 1);
	TestTrue(TEXT("Explicit Reset releases the matching claim and remaining state"), Host.Reset() == ERuntimeWorkerStatus::Ready
		&& FUnrealRuntimeHostTestAccess::ReadResources() == Baseline && F.Instance->Start(F.Owner) == ERuntimeStatus::Ready);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostFaultStopTest, "NexusAI.Runtime.Unreal.HostFaultStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostFaultStopTest::RunTest(const FString&)
{
	const auto Baseline = FUnrealRuntimeHostTestAccess::ReadResources();
	for (const auto Fault : std::array<EUnrealRuntimeHostFault, 3>{{EUnrealRuntimeHostFault::Clock, EUnrealRuntimeHostFault::Wait, EUnrealRuntimeHostFault::Signal}})
	{
		FUnrealHostFixture F;
		if (!TestTrue(TEXT("Fault-stop fixture prepares"), F.Prepare())) { return false; }
		FUnrealRuntimeHost Host;
		const auto Previous = FUnrealRuntimeHostTestAccess::SetFailures(static_cast<std::uint32_t>(Fault));
		const auto Started = Host.Start(F.Instance, F.Owner, {false});
		const auto StopStatus = Fault == EUnrealRuntimeHostFault::Signal ? Host.RequestStop() : ERuntimeWorkerStatus::Ready;
		const auto Joined = Host.Join();
		static_cast<void>(FUnrealRuntimeHostTestAccess::SetFailures(Previous));
		FRuntimeWorkerObservation O;
		TestTrue(TEXT("Fault or lost signal cannot strand paused shutdown"), Started == ERuntimeWorkerStatus::Ready && Joined == ERuntimeWorkerStatus::Ready
			&& StopStatus == (Fault == EUnrealRuntimeHostFault::Signal ? ERuntimeWorkerStatus::PlatformFailure : ERuntimeWorkerStatus::Ready)
			&& Host.TryObserve(O) == ERuntimeWorkerStatus::Ready && O.Runtime.Clock.Tick == 0 && O.Runtime.Lifecycle == ERuntimeLifecycle::Stopped
			&& O.Status == (Fault == EUnrealRuntimeHostFault::Clock ? ERuntimeWorkerStatus::ClockFailure
				: Fault == EUnrealRuntimeHostFault::Wait ? ERuntimeWorkerStatus::WaitFailure : ERuntimeWorkerStatus::Ready));
		TestTrue(TEXT("Fault shutdown resources remain bounded and reclaim after readout"), Host.Reset() == ERuntimeWorkerStatus::Ready
			&& F.Stage->Stops == 1 && FUnrealRuntimeHostTestAccess::ReadResources() == Baseline);
	}
	return true;
}
}
#endif
