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
struct FRuntimeAgentTestAccess
{
	static bool HoldOperation(FRuntimeInstance& Instance) noexcept { return !Instance.Operation.test_and_set(std::memory_order_acquire); }
	static void ReleaseOperation(FRuntimeInstance& Instance) noexcept { Instance.Operation.clear(std::memory_order_release); }
};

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
	bool Prepare(bool bRequests = false, RuntimeSupport::TShared<FUnrealHostTestGate> Gate = {}, bool bReplay = false) noexcept
	{
		Stage = RuntimeSupport::TryMakeShared<FUnrealHostTestStage>(std::move(Gate));
		FRuntimeConfig Config;
		Config.MaxAgents = 0; Config.MaxStages = 1; Config.MaxStageDependencies = 0; Config.MaxStageOutputBytes = 1;
		Config.Admission.MaxStreams = 1; Config.Admission.MaxPendingPerStream = 4;
		Config.Admission.IntakePerStream = 4; Config.Admission.StageAdmissionsPerStream = 4;
		Config.Admission.MaxReplayRecords = bReplay ? 4 : 0;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostManualTest, "NexusAI.Runtime.Unreal.HostManual",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostManualTest::RunTest(const FString&)
{
	FUnrealHostFixture Fixture;
	if (!TestTrue(TEXT("Prepare request fixture"), Fixture.Prepare(true) && Fixture.Submit())) { return false; }
	FUnrealRuntimeHost Host;
	const auto Before = FUnrealRuntimeHostTestAccess::ReadResources();
	FRuntimeObservation BeforeContention, AfterContention;
	if (!TestTrue(TEXT("Acquire deterministic public observer contention"), Fixture.Instance->TryObserve(BeforeContention) == ERuntimeStatus::Ready
		&& FRuntimeAgentTestAccess::HoldOperation(*Fixture.Instance))) { return false; }
	const auto Busy = Host.Start(Fixture.Instance, Fixture.Owner, {}, EUnrealRuntimeHostMode::Manual);
	FRuntimeAgentTestAccess::ReleaseOperation(*Fixture.Instance);
	TestTrue(TEXT("Busy startup preserves owner, runtime and queued input"), Busy == ERuntimeWorkerStatus::Busy
		&& Fixture.Instance->ValidateOwner(Fixture.Owner) == ERuntimeStatus::Ready
		&& Fixture.Instance->TryObserve(AfterContention) == ERuntimeStatus::Ready && BeforeContention == AfterContention
		&& FUnrealRuntimeHostTestAccess::ReadResources() == Before);
	const auto SavedFailures = FUnrealRuntimeHostTestAccess::SetFailures(static_cast<std::uint32_t>(EUnrealRuntimeHostFault::RunStateAllocation));
	const auto Rejected = Host.Start(Fixture.Instance, Fixture.Owner, {}, EUnrealRuntimeHostMode::Manual);
	static_cast<void>(FUnrealRuntimeHostTestAccess::SetFailures(SavedFailures));
	TestTrue(TEXT("Failed manual candidate preserves owner and queued input"), Rejected == ERuntimeWorkerStatus::AllocationFailure
		&& Fixture.Instance->ValidateOwner(Fixture.Owner) == ERuntimeStatus::Ready && FUnrealRuntimeHostTestAccess::ReadResources() == Before);
	const auto Failures = FUnrealRuntimeHostTestAccess::SetFailures(
		static_cast<std::uint32_t>(EUnrealRuntimeHostFault::UnsupportedThreading)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::WakeResource)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::RunnableAllocation)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::ThreadCreate)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::Clock)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::Wait)
		| static_cast<std::uint32_t>(EUnrealRuntimeHostFault::Signal));
	const auto Started = Host.Start(Fixture.Instance, Fixture.Owner, {}, EUnrealRuntimeHostMode::Manual);
	static_cast<void>(FUnrealRuntimeHostTestAccess::SetFailures(Failures));
	if (!TestTrue(TEXT("Manual host needs no native worker platform resources"), Started == ERuntimeWorkerStatus::Ready)) { return false; }
	const auto During = FUnrealRuntimeHostTestAccess::ReadResources();
	TestTrue(TEXT("Only pure run state retained"), During.States == Before.States + 1
		&& During.Events == Before.Events && During.Runnables == Before.Runnables && During.Threads == Before.Threads);
	TestTrue(TEXT("Manual host rejects automatic controls and premature join"), Host.RequestPause() == ERuntimeWorkerStatus::InvalidTransition
		&& Host.RequestResume() == ERuntimeWorkerStatus::InvalidTransition && Host.Notify() == ERuntimeWorkerStatus::InvalidTransition
		&& Host.Join() == ERuntimeWorkerStatus::InvalidTransition && Host.Reset() == ERuntimeWorkerStatus::InvalidTransition);
	FRuntimeAdvanceResult Advanced;
	bool bOffThread = false;
	std::thread Owner([&] { bOffThread = Host.AdvanceTicks(3, Advanced) == ERuntimeStatus::Ready && Advanced.EndTick == 3; });
	Owner.join();
	AITransport::FRequestReply Reply;
	TestTrue(TEXT("Explicit pure steps admit actual queued request off game thread"), bOffThread
		&& Fixture.Replies.TryReceive(Reply) == AITransport::ETransportStatus::Success
		&& Reply.Completion.Outcome == AITransport::ERequestOutcome::Completed && Reply.GetPayload().size() == 1
		&& Reply.GetPayload()[0] == std::byte{3});
	TestTrue(TEXT("Stop join idempotently without native pumping"), Host.RequestStop() == ERuntimeWorkerStatus::Ready
		&& Host.RequestStop() == ERuntimeWorkerStatus::Ready && Host.Join() == ERuntimeWorkerStatus::Ready && Host.Join() == ERuntimeWorkerStatus::Ready);
	FRuntimeWorkerObservation Stopped;
	TestTrue(TEXT("Manual stop observation retains actual lifecycle"), Host.TryObserve(Stopped) == ERuntimeWorkerStatus::Ready
		&& Stopped.bJoined && Stopped.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Stopped.LastDecision.Kind == ERuntimeHostDecision::Stopped);
	Advanced.EndTick = 999;
	TestTrue(TEXT("Stopped manual step preserves output"), Host.AdvanceTicks(1, Advanced) == ERuntimeStatus::InvalidTransition && Advanced.EndTick == 999);
	TestTrue(TEXT("Reset frees pure run state"), Host.Reset() == ERuntimeWorkerStatus::Ready && FUnrealRuntimeHostTestAccess::ReadResources() == Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostManualZeroReplayTest, "NexusAI.Runtime.Unreal.HostManualZeroReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostManualZeroReplayTest::RunTest(const FString&)
{
	FUnrealHostFixture Fixture;
	const FAdmissionControlRecord Stop{EAdmissionControlKind::Stop, 0, 0, 0, 0, 0, 1};
	if (!TestTrue(TEXT("Prepare stopped tick-zero replay"), Fixture.Prepare(false, {}, true)
		&& Fixture.Instance->Resume(Fixture.Owner) == ERuntimeStatus::Ready
		&& Fixture.Instance->PrepareAdmissionReplay(Fixture.Owner, {}, std::span{&Stop, 1}) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Manual startup accepts stopped history without resuming"), Host.Start(Fixture.Instance, Fixture.Owner, {}, EUnrealRuntimeHostMode::Manual) == ERuntimeWorkerStatus::Ready)) { return false; }
	FRuntimeWorkerObservation Observation;
	TestTrue(TEXT("Transferred stopped history remains readable"), Host.TryObserve(Observation) == ERuntimeWorkerStatus::Ready
		&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Clock.Tick == 0
		&& Observation.Runtime.Admission.ReplayMismatches == 0);
	TestTrue(TEXT("Stopped history closes without acknowledgements"), Host.RequestStop() == ERuntimeWorkerStatus::Ready && Host.Join() == ERuntimeWorkerStatus::Ready);
	FStageObservation Stage;
	std::byte Byte{99};
	FStagePublication Publication;
	TestTrue(TEXT("Joined initial publication survives stopped-history transfer"),
		Host.ReadStageObservation(10, Stage) == ERuntimeStatus::Ready
		&& Host.CopyStagePublication(10, std::span{&Byte, 1}, Publication) == ERuntimeStatus::Ready
		&& Publication.ByteCount == 0 && Byte == std::byte{99} && Host.Reset() == ERuntimeWorkerStatus::Ready);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealRuntimeHostManualDiagnosticsTest, "NexusAI.Runtime.Unreal.HostManualDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUnrealRuntimeHostManualDiagnosticsTest::RunTest(const FString&)
{
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeConfig Config;
	Config.MaxAgents = 0; Config.MaxStages = 1; Config.MaxStageDependencies = 0;
	Config.Spatial.bEnabled = true; Config.Spatial.MaxTiles = 1;
	Config.Spatial.CoverPublicationSlots = 1; Config.Spatial.TerrainPublicationSlots = 1; Config.Spatial.MaxTerrainCells = 1;
	Config.Spatial.Sources.MaxRevisions = 1; Config.Spatial.Sources.MaxRetainedBytes = 1024;
	FRuntimeOwner Owner;
	if (!TestTrue(TEXT("Prepare Spatial manual fixture"), Instance && Instance->Prepare(Config) == ERuntimeStatus::Ready
		&& Instance->Start(Owner) == ERuntimeStatus::Ready)) { return false; }
	const Spatial::FSpatialRevision Revision{{1, 1}, 1, 1, 1};
	FSpatialSourcePublisher Publisher;
	Spatial::FSpatialNavLease Nav;
	FSpatialSourceKey Key;
	FSpatialTileHandle Tile;
	if (!TestTrue(TEXT("Publish actual empty source before transfer"), Instance->AcquireSpatialSourcePublisher(Owner, Publisher) == ERuntimeStatus::Ready
		&& Spatial::FSpatialNavSnapshot::Create(Revision, {}, Nav) == Spatial::ESpatialStatus::Ready
		&& Publisher.TryPublish(Nav, Key) == ESpatialSourcePublicationStatus::Ready
		&& Instance->RegisterSpatialTile(Owner, {Revision, {}}, Tile).Status == ERuntimeStatus::Ready
		&& Instance->Pause(Owner) == ERuntimeStatus::Ready)) { return false; }
	FUnrealRuntimeHost Host;
	if (!TestTrue(TEXT("Start manual Spatial host"), Host.Start(Instance, Owner, {}, EUnrealRuntimeHostMode::Manual) == ERuntimeWorkerStatus::Ready)) { return false; }
	FSpatialServiceDiagnostics Diagnostics;
	FRuntimeAdvanceResult Advanced;
	TestTrue(TEXT("Manual copied diagnostics reflect actual work begin"), Host.AdvanceTicks(1, Advanced) == ERuntimeStatus::Ready
		&& Host.ReadSpatialServiceDiagnostics(Diagnostics) == ERuntimeStatus::Ready && Diagnostics.Tick == 1
		&& Diagnostics.Frame.Tick == 1 && Diagnostics.CoverBeginCalls == 1 && Diagnostics.CoverAdvanceCalls == 0);
	TestTrue(TEXT("Next step reports actual busy visit and publication"), Host.AdvanceTicks(1, Advanced) == ERuntimeStatus::Ready
		&& Host.ReadSpatialServiceDiagnostics(Diagnostics) == ERuntimeStatus::Ready && Diagnostics.Tick == 2
		&& Diagnostics.CoverBeginCalls == 0 && Diagnostics.CoverAdvanceCalls == 1 && Diagnostics.Frame.CoverPublications == 1);
	TestTrue(TEXT("Stop join retains diagnostics"), Host.RequestStop() == ERuntimeWorkerStatus::Ready && Host.Join() == ERuntimeWorkerStatus::Ready
		&& Host.ReadSpatialServiceDiagnostics(Diagnostics) == ERuntimeStatus::Ready && Diagnostics.Tick == 2
		&& Host.Reset() == ERuntimeWorkerStatus::Ready);
	const auto StoppedOwner = Owner;
	if (!TestTrue(TEXT("Stopped Spatial runtime requires preparation and preserves rejected owner"),
		Instance->Start(Owner) == ERuntimeStatus::InvalidTransition && Owner == StoppedOwner
		&& Instance->Prepare(Config) == ERuntimeStatus::Busy)) { return false; }
	Publisher = {};
	if (!TestTrue(TEXT("Reprepare after releasing the retained publisher, then restart automatic paused host"),
		Instance->Prepare(Config) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready
		&& Instance->Pause(Owner) == ERuntimeStatus::Ready && Host.Start(Instance, Owner, {false}) == ERuntimeWorkerStatus::Ready)) { return false; }
	Diagnostics.Tick = 999; Advanced.EndTick = 999;
	TestTrue(TEXT("Running automatic host rejects manual steps and owner-local diagnostics"),
		Host.AdvanceTicks(1, Advanced) == ERuntimeStatus::InvalidTransition && Advanced.EndTick == 999
		&& Host.ReadSpatialServiceDiagnostics(Diagnostics) == ERuntimeStatus::InvalidTransition && Diagnostics.Tick == 999);
	TestTrue(TEXT("Joined automatic host permits copied diagnostic read"), Host.RequestStop() == ERuntimeWorkerStatus::Ready
		&& Host.Join() == ERuntimeWorkerStatus::Ready && Host.ReadSpatialServiceDiagnostics(Diagnostics) == ERuntimeStatus::Ready);
	return true;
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
