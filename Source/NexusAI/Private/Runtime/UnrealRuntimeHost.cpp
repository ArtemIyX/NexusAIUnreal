#include "Runtime/UnrealRuntimeHost.h"
#include "Runtime/UnrealRuntimeHostTestHooks.h"
#include "UnrealRuntimeRunnable.h"

#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint64_t UnrealNanosecondsPerSecond = 1'000'000'000;
constexpr std::uint64_t UnrealNanosecondsPerMillisecond = 1'000'000;
constexpr std::uint64_t UnrealMaxWaitNanoseconds = 100'000'000;
#if WITH_DEV_AUTOMATION_TESTS
std::atomic_uint32_t HostFailures{0}, HostStates{0}, HostEvents{0}, HostRunnables{0}, HostThreads{0};
bool HostFails(Tests::EUnrealRuntimeHostFault Fault) noexcept
{
	return (HostFailures.load(std::memory_order_relaxed) & static_cast<std::uint32_t>(Fault)) != 0;
}
#define NEXUS_UNREAL_HOST_FAILS(Name) HostFails(Tests::EUnrealRuntimeHostFault::Name)
#else
#define NEXUS_UNREAL_HOST_FAILS(Name) false
#endif
class FUnrealHostGate
{
public:
	explicit FUnrealHostGate(std::atomic_flag& InGate, bool bWait = false) noexcept : Gate(InGate)
	{
		do { bHeld = !Gate.test_and_set(std::memory_order_acquire); if (!bHeld && bWait) { FPlatformProcess::YieldThread(); } } while (!bHeld && bWait);
	}
	~FUnrealHostGate() { if (bHeld) { Gate.clear(std::memory_order_release); } }
	bool Held() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld = false;
};
ERuntimeWorkerStatus UnrealRuntimeStatus(ERuntimeStatus Status) noexcept
{
	if (Status == ERuntimeStatus::Ready) { return ERuntimeWorkerStatus::Ready; }
	if (Status == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	return ERuntimeWorkerStatus::RuntimeFailure;
}
}

FUnrealRuntimeRunState::FUnrealRuntimeRunState() noexcept
{
#if WITH_DEV_AUTOMATION_TESTS
	HostStates.fetch_add(1, std::memory_order_relaxed);
#endif
}
FUnrealRuntimeRunState::~FUnrealRuntimeRunState() noexcept
{
	if (Wake)
	{
		FPlatformProcess::ReturnSynchEventToPool(Wake);
#if WITH_DEV_AUTOMATION_TESTS
		HostEvents.fetch_sub(1, std::memory_order_relaxed);
#endif
	}
#if WITH_DEV_AUTOMATION_TESTS
	HostStates.fetch_sub(1, std::memory_order_relaxed);
#endif
}
ERuntimeWorkerStatus FUnrealRuntimeRunState::Signal() noexcept
{
	if (SignalClosed.load(std::memory_order_acquire)) { return ERuntimeWorkerStatus::Closed; }
	if (NEXUS_UNREAL_HOST_FAILS(Signal)) { return ERuntimeWorkerStatus::PlatformFailure; }
	Wake->Trigger();
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FUnrealRuntimeRunState::ReadNow(std::uint64_t& Out) noexcept
{
	if (NEXUS_UNREAL_HOST_FAILS(Clock)) { return ERuntimeWorkerStatus::ClockFailure; }
	const double Seconds = FPlatformTime::Seconds();
	const long double ExclusiveLimit = std::ldexp(1.0L, std::numeric_limits<std::uint64_t>::digits);
	if (!std::isfinite(Seconds) || Seconds < 0.0 || static_cast<long double>(Seconds) >= ExclusiveLimit / UnrealNanosecondsPerSecond)
	{
		return ERuntimeWorkerStatus::ClockFailure;
	}
	const long double Nanoseconds = static_cast<long double>(Seconds) * UnrealNanosecondsPerSecond;
	if (Nanoseconds >= ExclusiveLimit) { return ERuntimeWorkerStatus::ClockFailure; }
	Out = static_cast<std::uint64_t>(Nanoseconds);
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FUnrealRuntimeRunState::Wait(std::uint64_t Deadline, bool bPaused) noexcept
{
	if (NEXUS_UNREAL_HOST_FAILS(Wait)) { return ERuntimeWorkerStatus::WaitFailure; }
	std::uint64_t Duration = UnrealMaxWaitNanoseconds;
	if (!bPaused)
	{
		std::uint64_t Now;
		const auto Clock = ReadNow(Now);
		if (Clock != ERuntimeWorkerStatus::Ready) { return Clock; }
		if (Now >= Deadline) { return ERuntimeWorkerStatus::Ready; }
		Duration = (std::min)(Deadline - Now, UnrealMaxWaitNanoseconds);
	}
	const auto Milliseconds = static_cast<uint32>((Duration + UnrealNanosecondsPerMillisecond - 1) / UnrealNanosecondsPerMillisecond);
	static_cast<void>(Wake->Wait(Milliseconds));
	return ERuntimeWorkerStatus::Ready;
}
void FUnrealRuntimeRunState::JoinAndDestroy() noexcept
{
	if (Thread)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
#if WITH_DEV_AUTOMATION_TESTS
		HostThreads.fetch_sub(1, std::memory_order_relaxed);
#endif
	}
	// FRunnableThread destruction may call Stop after Exit; keep Runnable and its strong state alive until then.
	Runnable.reset();
	bJoined = true;
}

FUnrealRuntimeRunnable::FUnrealRuntimeRunnable(RuntimeSupport::TShared<FUnrealRuntimeRunState> InState) noexcept : State(std::move(InState))
{
#if WITH_DEV_AUTOMATION_TESTS
	HostRunnables.fetch_add(1, std::memory_order_relaxed);
#endif
}
FUnrealRuntimeRunnable::~FUnrealRuntimeRunnable()
{
#if WITH_DEV_AUTOMATION_TESTS
	HostRunnables.fetch_sub(1, std::memory_order_relaxed);
#endif
}
uint32 FUnrealRuntimeRunnable::Run()
{
	auto Startup = State->Startup.load(std::memory_order_acquire);
	while (Startup == EUnrealRuntimeStartup::Starting)
	{
		State->Startup.wait(Startup, std::memory_order_acquire);
		Startup = State->Startup.load(std::memory_order_acquire);
	}
	if (Startup == EUnrealRuntimeStartup::Abort) { return 0; }
	for (;;)
	{
		FRuntimeHostDecision Decision;
		{
			const FUnrealHostGate Guard(State->LoopGate);
			if (!Guard.Held()) { FPlatformProcess::YieldThread(); continue; }
			const auto Fault = State->Status.load(std::memory_order_acquire);
			if (State->StopRequested.load(std::memory_order_acquire) || Fault != ERuntimeWorkerStatus::Ready)
			{
				const auto Stopped = State->Loop.Stop();
				if (Stopped == ERuntimeStatus::Busy) { continue; }
				const auto StopFault = Stopped == ERuntimeStatus::Ready ? Fault : ERuntimeWorkerStatus::RuntimeFailure;
				State->Status.store(StopFault, std::memory_order_release);
				State->LastDecision = {StopFault == ERuntimeWorkerStatus::Ready ? ERuntimeHostDecision::Stopped : ERuntimeHostDecision::Fault,
					0, false, {}, Stopped, StopFault};
				return 0;
			}
			std::uint64_t Now;
			const auto Clock = FUnrealRuntimeRunState::ReadNow(Now);
			if (Clock != ERuntimeWorkerStatus::Ready) { State->Status.store(Clock, std::memory_order_release); continue; }
			const auto Polled = State->Loop.Poll(Now, {false, State->DesiredPaused.load(std::memory_order_acquire)}, Decision);
			if (Polled == ERuntimeWorkerStatus::Busy) { continue; }
			State->LastDecision = Decision;
			if (Polled != ERuntimeWorkerStatus::Ready) { State->Status.store(Polled, std::memory_order_release); return 0; }
			if (Decision.Kind == ERuntimeHostDecision::Stopped) { return 0; }
		}
		const auto Waited = State->Wait(Decision.DeadlineNanoseconds, Decision.Kind == ERuntimeHostDecision::PausedWait);
		if (Waited != ERuntimeWorkerStatus::Ready) { State->Status.store(Waited, std::memory_order_release); }
	}
}
void FUnrealRuntimeRunnable::Stop()
{
	State->StopRequested.store(true, std::memory_order_release);
	static_cast<void>(State->Signal());
}
void FUnrealRuntimeRunnable::Exit()
{
	State->SignalClosed.store(true, std::memory_order_release);
	State->Wake->Trigger();
}

RuntimeSupport::TShared<FUnrealRuntimeRunState> FUnrealRuntimeHost::PinState() const noexcept
{
	const FUnrealHostGate Guard(ReferenceGate, true);
	return State;
}
FUnrealRuntimeHost::~FUnrealRuntimeHost() noexcept
{
	static_cast<void>(RequestStop());
	ERuntimeWorkerStatus Joined;
	do { Joined = Join(); if (Joined == ERuntimeWorkerStatus::Busy) { FPlatformProcess::YieldThread(); } } while (Joined == ERuntimeWorkerStatus::Busy);
	// Worker-side final controller release violates the management contract. Retain the runnable anchor rather than free a live engine thread.
	if (Joined == ERuntimeWorkerStatus::SelfJoin) { return; }
	while (Reset() == ERuntimeWorkerStatus::Busy) { FPlatformProcess::YieldThread(); }
}
ERuntimeWorkerStatus FUnrealRuntimeHost::Start(RuntimeSupport::TShared<FRuntimeInstance> Instance, FRuntimeOwner Previous, FRuntimeWorkerConfig Config, EUnrealRuntimeHostMode Mode) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	{ const FUnrealHostGate Reference(ReferenceGate, true); if (State) { return State.IsUnique() ? ERuntimeWorkerStatus::InvalidTransition : ERuntimeWorkerStatus::Busy; } }
	if (Mode != EUnrealRuntimeHostMode::AutomaticWorker && Mode != EUnrealRuntimeHostMode::Manual) { return ERuntimeWorkerStatus::InvalidTransition; }
	if (Mode == EUnrealRuntimeHostMode::AutomaticWorker && (NEXUS_UNREAL_HOST_FAILS(UnsupportedThreading) || !FPlatformProcess::SupportsMultithreading())) { return ERuntimeWorkerStatus::UnsupportedPlatform; }
	if (NEXUS_UNREAL_HOST_FAILS(RunStateAllocation)) { return ERuntimeWorkerStatus::AllocationFailure; }
	auto Candidate = RuntimeSupport::TryMakeShared<FUnrealRuntimeRunState>();
	if (!Candidate) { return ERuntimeWorkerStatus::AllocationFailure; }
	Candidate->Mode = Mode;
	if (Mode == EUnrealRuntimeHostMode::Manual)
	{
		Config.bResumeOnStart = true;
		const auto Claimed = Candidate->Loop.Start(std::move(Instance), Previous, Config, true);
		if (Claimed != ERuntimeWorkerStatus::Ready) { return Claimed; }
		const FUnrealHostGate Reference(ReferenceGate, true);
		State = std::move(Candidate);
		return ERuntimeWorkerStatus::Ready;
	}
	if (NEXUS_UNREAL_HOST_FAILS(WakeResource)) { return ERuntimeWorkerStatus::PlatformFailure; }
	Candidate->Wake = FPlatformProcess::GetSynchEventFromPool(false);
	if (!Candidate->Wake) { return ERuntimeWorkerStatus::PlatformFailure; }
#if WITH_DEV_AUTOMATION_TESTS
	HostEvents.fetch_add(1, std::memory_order_relaxed);
#endif
	if (NEXUS_UNREAL_HOST_FAILS(RunnableAllocation)) { return ERuntimeWorkerStatus::AllocationFailure; }
	Candidate->Runnable = RuntimeSupport::TryMakeUnique<FUnrealRuntimeRunnable>(Candidate);
	if (!Candidate->Runnable) { return ERuntimeWorkerStatus::AllocationFailure; }
	Candidate->DesiredPaused.store(!Config.bResumeOnStart, std::memory_order_relaxed);
	if (!NEXUS_UNREAL_HOST_FAILS(ThreadCreate))
	{
		Candidate->Thread = FRunnableThread::Create(Candidate->Runnable.get(), TEXT("NexusAI.Runtime"));
	}
	if (!Candidate->Thread) { Candidate->JoinAndDestroy(); return ERuntimeWorkerStatus::ThreadStartFailure; }
	Candidate->WorkerId.store(Candidate->Thread->GetThreadID(), std::memory_order_release);
#if WITH_DEV_AUTOMATION_TESTS
	HostThreads.fetch_add(1, std::memory_order_relaxed);
#endif
	const auto Claimed = Candidate->Loop.Start(std::move(Instance), Previous, Config);
	if (Claimed != ERuntimeWorkerStatus::Ready)
	{
		Candidate->Startup.store(EUnrealRuntimeStartup::Abort, std::memory_order_release);
		Candidate->Startup.notify_one();
		Candidate->JoinAndDestroy();
		return Claimed;
	}
	{ const FUnrealHostGate Reference(ReferenceGate, true); State = Candidate; }
	Candidate->Startup.store(EUnrealRuntimeStartup::Go, std::memory_order_release);
	Candidate->Startup.notify_one();
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeStatus FUnrealRuntimeHost::AdvanceTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (Current->Mode != EUnrealRuntimeHostMode::Manual || Current->bJoined || Current->StopRequested.load(std::memory_order_acquire)) { return ERuntimeStatus::InvalidTransition; }
	FRuntimeAdvanceResult Candidate;
	const auto Status = Current->Loop.StepTicks(Count, Candidate);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Current->LastDecision = {ERuntimeHostDecision::PausedWait, 0, Candidate.Steps != 0, Candidate};
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FUnrealRuntimeHost::ReadSpatialServiceDiagnostics(FSpatialServiceDiagnostics& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (Current->Mode == EUnrealRuntimeHostMode::AutomaticWorker && !Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadSpatialServiceDiagnostics(Out);
}
ERuntimeWorkerStatus FUnrealRuntimeHost::RequestPause() noexcept
{
	auto Current = PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->Mode == EUnrealRuntimeHostMode::Manual) { return ERuntimeWorkerStatus::InvalidTransition; }
	Current->DesiredPaused.store(true, std::memory_order_release); return Current->Signal();
}
ERuntimeWorkerStatus FUnrealRuntimeHost::RequestResume() noexcept
{
	auto Current = PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->Mode == EUnrealRuntimeHostMode::Manual) { return ERuntimeWorkerStatus::InvalidTransition; }
	Current->DesiredPaused.store(false, std::memory_order_release); return Current->Signal();
}
ERuntimeWorkerStatus FUnrealRuntimeHost::RequestStop() noexcept
{
	auto Current = PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->Mode == EUnrealRuntimeHostMode::Manual)
	{
		const FUnrealHostGate Control(ControllerGate);
		if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
		Current->StopRequested.store(true, std::memory_order_release);
		const auto Stopped = Current->Loop.Stop();
		const auto Status = UnrealRuntimeStatus(Stopped);
		if (Stopped != ERuntimeStatus::Busy)
		{
			Current->LastDecision = {Stopped == ERuntimeStatus::Ready ? ERuntimeHostDecision::Stopped : ERuntimeHostDecision::Fault,
				0, false, {}, Stopped, Status};
			Current->Status.store(Status, std::memory_order_release);
		}
		return Status;
	}
	Current->StopRequested.store(true, std::memory_order_release); return Current->Signal();
}
ERuntimeWorkerStatus FUnrealRuntimeHost::Notify() noexcept
{
	auto Current = PinState();
	if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->Mode == EUnrealRuntimeHostMode::Manual) { return ERuntimeWorkerStatus::InvalidTransition; }
	return Current->Signal();
}
ERuntimeWorkerStatus FUnrealRuntimeHost::Join() noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	if (Current->bJoined) { return ERuntimeWorkerStatus::Ready; }
	if (Current->Mode == EUnrealRuntimeHostMode::Manual)
	{
		if (!Current->StopRequested.load(std::memory_order_acquire)) { return ERuntimeWorkerStatus::InvalidTransition; }
		const auto Stopped = Current->Loop.Stop();
		if (Stopped == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
		Current->bJoined = true;
		return UnrealRuntimeStatus(Stopped);
	}
	if (Current->WorkerId.load(std::memory_order_acquire) == FPlatformTLS::GetCurrentThreadId()) { return ERuntimeWorkerStatus::SelfJoin; }
	Current->JoinAndDestroy();
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FUnrealRuntimeHost::Reset() noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	RuntimeSupport::TShared<FUnrealRuntimeRunState> Released;
	{
		const FUnrealHostGate Reference(ReferenceGate, true);
		if (!State) { return ERuntimeWorkerStatus::Ready; }
		if (!State->bJoined) { return ERuntimeWorkerStatus::InvalidTransition; }
		if (!State.IsUnique()) { return ERuntimeWorkerStatus::Busy; }
		Released = std::move(State);
	}
	const auto Status = Released->Loop.Release();
	if (Status != ERuntimeStatus::Ready)
	{
		const FUnrealHostGate Reference(ReferenceGate, true); State = std::move(Released); return UnrealRuntimeStatus(Status);
	}
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FUnrealRuntimeHost::TryObserve(FRuntimeWorkerObservation& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeWorkerStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	const FUnrealHostGate Loop(Current->LoopGate); if (!Loop.Held()) { return ERuntimeWorkerStatus::Busy; }
	FRuntimeWorkerObservation Candidate;
	const auto Status = Current->Loop.TryObserve(Candidate.Runtime); if (Status != ERuntimeStatus::Ready) { return UnrealRuntimeStatus(Status); }
	Candidate.LastDecision = Current->LastDecision; Candidate.Status = Current->Status.load(std::memory_order_acquire); Candidate.bJoined = Current->bJoined;
	Out = Candidate; return ERuntimeWorkerStatus::Ready;
}
ERuntimeStatus FUnrealRuntimeHost::ReadStageObservation(std::uint64_t Id, FStageObservation& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadStageObservation(Id, Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyStagePublication(std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyStagePublication(Id, Bytes, Out);
}
ERuntimeStatus FUnrealRuntimeHost::ReadUtilityReplaySetup(FUtilityReplaySetup& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadUtilityReplaySetup(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyUtilityCatalogVisibility(Out, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyUtilityCatalogRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.TryExtractAdmissionTrace(Source, Buffers, Out);
}
ERuntimeStatus FUnrealRuntimeHost::TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate); if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState(); if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.TryExtractAdmissionControl(Out);
}

ERuntimeStatus FUnrealRuntimeHost::BeginRuntimeRecording() noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.BeginRuntimeRecording();
}
ERuntimeStatus FUnrealRuntimeHost::ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadRuntimeReplaySetup(Out);
}
ERuntimeStatus FUnrealRuntimeHost::PrepareRuntimeReplay(const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.PrepareRuntimeReplay(Setup, Inputs);
}
ERuntimeStatus FUnrealRuntimeHost::AcquirePlanningProgramPublisher(FPlanningProgramPublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquirePlanningProgramPublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlanningProgramRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlanningProgramVisibility(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPlans(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireHfsmProgramPublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyHfsmProgramRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyHfsmProgramVisibility(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyActionIntentionJournal(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::AcquireConditionBundlePublisher(FConditionBundlePublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireConditionBundlePublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyConditionBundleRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyConditionBundleVisibility(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::AcquireBeliefNavigationPublisher(FBeliefNavigationPublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireBeliefNavigationPublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionNavigationRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionNavigationVisibility(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::AcquireFoliagePublisher(FRuntimeFoliagePublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireFoliagePublisher(Out);
}

ERuntimeStatus FUnrealRuntimeHost::ReadPerceptionReplaySetup(FPerceptionReplaySetup& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadPerceptionReplaySetup(Out);
}

ERuntimeStatus FUnrealRuntimeHost::CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionScene(Index, Bytes, OutKey, OutWritten);
}

ERuntimeStatus FUnrealRuntimeHost::CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionSceneVisibility(Values, OutCount);
}

ERuntimeStatus FUnrealRuntimeHost::CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopyPerceptionVisionDispatch(Index, Bytes, Out, OutWritten);
}

ERuntimeStatus FUnrealRuntimeHost::AcquireSpatialSourcePublisher(FSpatialSourcePublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireSpatialSourcePublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::AcquireSpatialExposurePublisher(FSpatialExposurePublisher& Out) noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	const FUnrealHostGate Loop(Current->LoopGate);
	if (!Loop.Held()) { return ERuntimeStatus::Busy; }
	return Current->Loop.AcquireSpatialExposurePublisher(Out);
}
ERuntimeStatus FUnrealRuntimeHost::ReadSpatialReplaySetup(FSpatialReplaySetup& Out) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.ReadSpatialReplaySetup(Out);
}
ERuntimeStatus FUnrealRuntimeHost::CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialSourceRevision(Index, Bytes, OutKey, OutWritten);
}
ERuntimeStatus FUnrealRuntimeHost::CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialExposureRevision(Index, Bytes, OutKey, OutWritten, OutStorageOrdinal);
}
ERuntimeStatus FUnrealRuntimeHost::CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialSourceVisibility(Values, OutCount);
}
ERuntimeStatus FUnrealRuntimeHost::CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	const FUnrealHostGate Control(ControllerGate);
	if (!Control.Held()) { return ERuntimeStatus::Busy; }
	auto Current = PinState();
	if (!Current) { return ERuntimeStatus::NotPrepared; }
	if (!Current->bJoined) { return ERuntimeStatus::InvalidTransition; }
	return Current->Loop.CopySpatialDispatch(Index, Bytes, Out, OutWritten);
}

#if WITH_DEV_AUTOMATION_TESTS
Tests::FUnrealRuntimeHostPin::~FUnrealRuntimeHostPin() noexcept = default;
Tests::FUnrealRuntimeHostPin::FUnrealRuntimeHostPin(FUnrealRuntimeHostPin&&) noexcept = default;
Tests::FUnrealRuntimeHostPin& Tests::FUnrealRuntimeHostPin::operator=(FUnrealRuntimeHostPin&&) noexcept = default;
void Tests::FUnrealRuntimeHostPin::Reset() noexcept { State.reset(); }
std::uint32_t Tests::FUnrealRuntimeHostTestAccess::SetFailures(std::uint32_t Mask) noexcept { return HostFailures.exchange(Mask); }
Tests::FUnrealRuntimeHostResources Tests::FUnrealRuntimeHostTestAccess::ReadResources() noexcept
{
	return {HostStates.load(), HostEvents.load(), HostRunnables.load(), HostThreads.load()};
}
bool Tests::FUnrealRuntimeHostTestAccess::ControllerHeld(const FUnrealRuntimeHost& Host) noexcept { return Host.ControllerGate.test(std::memory_order_acquire); }
ERuntimeWorkerStatus Tests::FUnrealRuntimeHostTestAccess::RetainRunState(const FUnrealRuntimeHost& Host, FUnrealRuntimeHostPin& Out) noexcept
{
	if (Out.State) { return ERuntimeWorkerStatus::InvalidTransition; }
	auto Current = Host.PinState(); if (!Current) { return ERuntimeWorkerStatus::NotStarted; }
	Out.State = std::move(Current); return ERuntimeWorkerStatus::Ready;
}
#endif
#undef NEXUS_UNREAL_HOST_FAILS
}
