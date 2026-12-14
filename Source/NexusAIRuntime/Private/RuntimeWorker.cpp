#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeWorkerState.h"

namespace Nexus::AIRuntime
{
namespace
{
class FGate
{
public:
	explicit FGate(std::atomic_flag& InGate, bool bWait = false) noexcept : Gate(InGate)
	{
		do { bHeld = !Gate.test_and_set(std::memory_order_acquire); if (!bHeld && bWait) { FWorkerPlatform::Yield(); } } while (!bHeld && bWait);
	}
	~FGate() { if (bHeld) { Gate.clear(std::memory_order_release); } }
	[[nodiscard]] bool Held() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld = false;
};
ERuntimeWorkerStatus MapWorkerRuntime(ERuntimeStatus Status) noexcept
{
	if (Status == ERuntimeStatus::Ready) { return ERuntimeWorkerStatus::Ready; }
	if (Status == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	return ERuntimeWorkerStatus::RuntimeFailure;
}
void Run(void* Context) noexcept
{
	auto* Raw = static_cast<FRuntimeWorkerState*>(Context);
	RuntimeSupport::TShared<FRuntimeWorkerState> State = std::move(Raw->ThreadReference);
	EWorkerStartup Startup = State->Startup.load(std::memory_order_acquire);
	while (Startup == EWorkerStartup::Starting)
	{
		State->Startup.wait(Startup, std::memory_order_acquire);
		Startup = State->Startup.load(std::memory_order_acquire);
	}
	if (Startup == EWorkerStartup::Abort) { return; }
	for (;;)
	{
		FRuntimeHostDecision Decision;
		{
			const FGate Guard(State->LoopGate);
			if (!Guard.Held()) { FWorkerPlatform::Yield(); continue; }
			const ERuntimeWorkerStatus Fault = State->Status.load(std::memory_order_acquire);
			if (State->StopRequested.load(std::memory_order_acquire) || Fault != ERuntimeWorkerStatus::Ready)
			{
				const ERuntimeStatus Stopped = State->Loop.Stop();
				if (Stopped == ERuntimeStatus::Busy) { continue; }
				const ERuntimeWorkerStatus StopFault = Stopped == ERuntimeStatus::Ready ? Fault : ERuntimeWorkerStatus::RuntimeFailure;
				State->Status.store(StopFault, std::memory_order_release);
				State->LastDecision = {StopFault == ERuntimeWorkerStatus::Ready ? ERuntimeHostDecision::Stopped : ERuntimeHostDecision::Fault,
					0, false, {}, Stopped, StopFault};
				break;
			}
			std::uint64_t Now;
			const ERuntimeWorkerStatus Clock = FWorkerPlatform::ReadNowNanoseconds(Now);
			if (Clock != ERuntimeWorkerStatus::Ready) { State->Status.store(Clock, std::memory_order_release); continue; }
			const ERuntimeWorkerStatus Polled = State->Loop.Poll(Now, {false, State->DesiredPaused.load(std::memory_order_acquire)}, Decision);
			if (Polled == ERuntimeWorkerStatus::Busy) { continue; }
			State->LastDecision = Decision;
			if (Polled != ERuntimeWorkerStatus::Ready) { State->Status.store(Polled, std::memory_order_release); break; }
			if (Decision.Kind == ERuntimeHostDecision::Stopped) { break; }
		}
		const ERuntimeWorkerStatus Waited = Decision.Kind == ERuntimeHostDecision::PausedWait
			? State->Platform.WaitIndefinitely() : State->Platform.WaitUntil(Decision.DeadlineNanoseconds);
		if (Waited != ERuntimeWorkerStatus::Ready) { State->Status.store(Waited, std::memory_order_release); }
	}
	State->Platform.CloseSignal();
	// The thread lease is released after every instance operation and loop guard has ended.
}
}

RuntimeSupport::TShared<FRuntimeWorkerState> FRuntimeWorker::PinState() const noexcept
{
	const FGate Guard(ReferenceGate, true);
	return State;
}
FRuntimeWorker::~FRuntimeWorker() noexcept
{
	static_cast<void>(RequestStop());
	ERuntimeWorkerStatus Joined;
	do
	{
		Joined = Join();
		if (Joined != ERuntimeWorkerStatus::Ready && Joined != ERuntimeWorkerStatus::NotStarted && Joined != ERuntimeWorkerStatus::SelfJoin) { FWorkerPlatform::Yield(); }
	} while (Joined != ERuntimeWorkerStatus::Ready && Joined != ERuntimeWorkerStatus::NotStarted && Joined != ERuntimeWorkerStatus::SelfJoin);
	if (Joined == ERuntimeWorkerStatus::SelfJoin)
	{
		RuntimeSupport::TShared<FRuntimeWorkerState> Released;
		{ const FGate Guard(ReferenceGate, true); Released = std::move(State); }
		return;
	}
	while (Reset() == ERuntimeWorkerStatus::Busy) { FWorkerPlatform::Yield(); }
}
ERuntimeWorkerStatus FRuntimeWorker::Start(RuntimeSupport::TShared<FRuntimeInstance> Instance, FRuntimeOwner Previous, FRuntimeWorkerConfig Config) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	{ const FGate Reference(ReferenceGate, true); if (State) { return State.IsUnique() ? ERuntimeWorkerStatus::InvalidTransition : ERuntimeWorkerStatus::Busy; } }
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeWorkerState>();
	if (!Candidate) { return ERuntimeWorkerStatus::AllocationFailure; }
	const ERuntimeWorkerStatus Prepared = Candidate->Platform.Prepare();
	if (Prepared != ERuntimeWorkerStatus::Ready) { return Prepared; }
	Candidate->DesiredPaused.store(!Config.bResumeOnStart, std::memory_order_relaxed);
	Candidate->ThreadReference = Candidate;
	const ERuntimeWorkerStatus Started = Candidate->Platform.Start(Run, Candidate.get());
	if (Started != ERuntimeWorkerStatus::Ready) { Candidate->ThreadReference.reset(); return Started; }
	const ERuntimeWorkerStatus Claimed = Candidate->Loop.Start(std::move(Instance), Previous, Config);
	if (Claimed != ERuntimeWorkerStatus::Ready)
	{
		Candidate->Startup.store(EWorkerStartup::Abort, std::memory_order_release);
		Candidate->Startup.notify_one();
		// Startup rollback cannot release native storage before the aborted entry has actually exited.
		while (Candidate->Platform.Join() != ERuntimeWorkerStatus::Ready) { FWorkerPlatform::Yield(); }
		return Claimed;
	}
	{ const FGate Reference(ReferenceGate, true); State = Candidate; }
	Candidate->Startup.store(EWorkerStartup::Go, std::memory_order_release);
	Candidate->Startup.notify_one();
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FRuntimeWorker::RequestPause() noexcept
{
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	Current->DesiredPaused.store(true, std::memory_order_release);
	return Current->Platform.Signal();
}
ERuntimeWorkerStatus FRuntimeWorker::RequestResume() noexcept
{
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	Current->DesiredPaused.store(false, std::memory_order_release);
	return Current->Platform.Signal();
}
ERuntimeWorkerStatus FRuntimeWorker::RequestStop() noexcept
{
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	Current->StopRequested.store(true, std::memory_order_release);
	return Current->Platform.Signal();
}
ERuntimeWorkerStatus FRuntimeWorker::Notify() noexcept
{
	auto Current = PinState();
	return Current ? Current->Platform.Signal() : ERuntimeWorkerStatus::NotStarted;
}
ERuntimeWorkerStatus FRuntimeWorker::Join() noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->bJoined) { return ERuntimeWorkerStatus::Ready; }
	const ERuntimeWorkerStatus Joined = Current->Platform.Join();
	if (Joined == ERuntimeWorkerStatus::Ready) { Current->bJoined = true; }
	return Joined;
}
ERuntimeWorkerStatus FRuntimeWorker::Reset() noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	RuntimeSupport::TShared<FRuntimeWorkerState> Released;
	{
		const FGate Reference(ReferenceGate, true);
		if (!State) { return ERuntimeWorkerStatus::Ready; }
		if (!State->bJoined) { return ERuntimeWorkerStatus::InvalidTransition; }
		if (!State.IsUnique()) { return ERuntimeWorkerStatus::Busy; }
		Released = std::move(State);
	}
	const ERuntimeStatus Status = Released->Loop.Release();
	if (Status != ERuntimeStatus::Ready)
	{
		const FGate Reference(ReferenceGate, true);
		State = std::move(Released);
		return MapWorkerRuntime(Status);
	}
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FRuntimeWorker::TryObserve(FRuntimeWorkerObservation& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeWorkerStatus::Busy; }
	FRuntimeWorkerObservation Candidate;
	const ERuntimeStatus Status = Current->Loop.TryObserve(Candidate.Runtime);
	if (Status != ERuntimeStatus::Ready) { return MapWorkerRuntime(Status); }
	Candidate.LastDecision = Current->LastDecision;
	Candidate.Status = Current->Status.load(std::memory_order_acquire);
	Candidate.bJoined = Current->bJoined;
	Out = Candidate;
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeStatus FRuntimeWorker::ReadStageObservation(std::uint64_t Id, FStageObservation& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadStageObservation(Id, Out);
}
ERuntimeStatus FRuntimeWorker::CopyStagePublication(std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyStagePublication(Id, Bytes, Out);
}
ERuntimeStatus FRuntimeWorker::ReadUtilityReplaySetup(FUtilityReplaySetup& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadUtilityReplaySetup(Out);
}
ERuntimeStatus FRuntimeWorker::CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyUtilityCatalogVisibility(Out, OutCount);
}
ERuntimeStatus FRuntimeWorker::CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyUtilityCatalogRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.TryExtractAdmissionTrace(Source, Buffers, Out);
}
ERuntimeStatus FRuntimeWorker::TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.TryExtractAdmissionControl(Out);
}
ERuntimeStatus FRuntimeWorker::BeginRuntimeRecording() noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.BeginRuntimeRecording();
}
ERuntimeStatus FRuntimeWorker::ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadRuntimeReplaySetup(Out);
}
ERuntimeStatus FRuntimeWorker::PrepareRuntimeReplay(const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.PrepareRuntimeReplay(Setup, Inputs);
}
ERuntimeStatus FRuntimeWorker::AcquirePlanningProgramPublisher(FPlanningProgramPublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquirePlanningProgramPublisher(Out);
}
ERuntimeStatus FRuntimeWorker::CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlanningProgramRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlanningProgramVisibility(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlans(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireHfsmProgramPublisher(Out);
}
ERuntimeStatus FRuntimeWorker::CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyHfsmProgramRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyHfsmProgramVisibility(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyActionIntentionJournal(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::AcquireConditionBundlePublisher(FConditionBundlePublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireConditionBundlePublisher(Out);
}
ERuntimeStatus FRuntimeWorker::CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyConditionBundleRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyConditionBundleVisibility(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::AcquireBeliefNavigationPublisher(FBeliefNavigationPublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireBeliefNavigationPublisher(Out);
}
ERuntimeStatus FRuntimeWorker::CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionNavigationRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionNavigationVisibility(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::AcquireFoliagePublisher(FRuntimeFoliagePublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireFoliagePublisher(Out);
}

ERuntimeStatus FRuntimeWorker::ReadPerceptionReplaySetup(FPerceptionReplaySetup& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadPerceptionReplaySetup(Out);
}

ERuntimeStatus FRuntimeWorker::CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionScene(Index, Bytes, OutKey, OutWritten);
}

ERuntimeStatus FRuntimeWorker::CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionSceneVisibility(Values, OutCount);
}

ERuntimeStatus FRuntimeWorker::CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionVisionDispatch(Index, Bytes, Out, OutWritten);
}

ERuntimeStatus FRuntimeWorker::AcquireSpatialSourcePublisher(FSpatialSourcePublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireSpatialSourcePublisher(Out);
}
ERuntimeStatus FRuntimeWorker::AcquireSpatialExposurePublisher(FSpatialExposurePublisher& Out) noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireSpatialExposurePublisher(Out);
}
ERuntimeStatus FRuntimeWorker::CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialExposureRevision(Index, Bytes, OutKey, OutWritten, OutStorageOrdinal);
}
ERuntimeStatus FRuntimeWorker::ReadSpatialReplaySetup(FSpatialReplaySetup& Out) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadSpatialReplaySetup(Out);
}
ERuntimeStatus FRuntimeWorker::CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialSourceRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FRuntimeWorker::CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialSourceVisibility(Values, OutCount);
}
ERuntimeStatus FRuntimeWorker::CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	const FGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialDispatch(Index, Bytes, Out, OutWritten);
}
}
