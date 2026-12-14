#include "AIRuntime/RuntimeHostLoop.h"

#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint64_t NanosecondsPerSecond = 1'000'000'000;
bool Add(std::uint64_t Left, std::uint64_t Right, std::uint64_t& Out) noexcept
{
	if (Right > std::numeric_limits<std::uint64_t>::max() - Left) { return false; }
	Out = Left + Right;
	return true;
}
bool Multiply(std::uint64_t Left, std::uint64_t Right, std::uint64_t& Out) noexcept
{
	if (Left != 0 && Right > std::numeric_limits<std::uint64_t>::max() / Left) { return false; }
	Out = Left * Right;
	return true;
}
ERuntimeWorkerStatus MapHostRuntime(ERuntimeStatus Status) noexcept
{
	if (Status == ERuntimeStatus::Ready) { return ERuntimeWorkerStatus::Ready; }
	if (Status == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	if (Status == ERuntimeStatus::InvalidTransition) { return ERuntimeWorkerStatus::InvalidTransition; }
	return ERuntimeWorkerStatus::RuntimeFailure;
}
}

ERuntimeWorkerStatus FRuntimeHostLoop::Start(RuntimeSupport::TShared<FRuntimeInstance> Instance,
	FRuntimeOwner Previous, FRuntimeWorkerConfig Config, bool bResumeAtClaim) noexcept
{
	if (Session.IsValid()) { return ERuntimeWorkerStatus::InvalidTransition; }
	const ERuntimeStatus Status = FRuntimeExecutionSession::Claim(std::move(Instance), Previous, Session, bResumeAtClaim);
	if (Status != ERuntimeStatus::Ready) { return MapHostRuntime(Status); }
	Numerator = Session.InitialConfig.RateNumerator;
	Denominator = Session.InitialConfig.RateDenominator;
	bDesiredPaused = !Config.bResumeOnStart;
	bPaused = true;
	bHavePoll = false;
	bActiveEpoch = false;
	bStopped = false;
	return ERuntimeWorkerStatus::Ready;
}

bool FRuntimeHostLoop::Deadline(std::uint64_t Index, std::uint64_t& Out) const noexcept
{
	const std::uint64_t Base = NanosecondsPerSecond * Denominator;
	const std::uint64_t Quotient = Base / Numerator;
	const std::uint64_t Remainder = Base % Numerator;
	std::uint64_t Whole, Fraction, Offset;
	const std::uint64_t SmallProduct = (Index % Numerator) * Remainder;
	return Multiply(Index, Quotient, Whole) && Multiply(Index / Numerator, Remainder, Fraction)
		&& Add(Whole, Fraction, Offset) && Add(Offset, SmallProduct / Numerator + (SmallProduct % Numerator != 0), Offset)
		&& Add(Epoch, Offset, Out);
}

bool FRuntimeHostLoop::NextDeadline(std::uint64_t Now, std::uint64_t& Out) const noexcept
{
	// A bounded integer search avoids overflowing elapsed*N and works on targets without uint128.
	std::uint64_t Low = 1;
	std::uint64_t High = std::numeric_limits<std::uint64_t>::max();
	while (Low < High)
	{
		const std::uint64_t Middle = Low + (High - Low) / 2;
		std::uint64_t Candidate;
		if (Deadline(Middle, Candidate) && Candidate <= Now) { Low = Middle + 1; }
		else { High = Middle; }
	}
	return Deadline(Low, Out);
}

ERuntimeWorkerStatus FRuntimeHostLoop::Fault(ERuntimeWorkerStatus Status, ERuntimeStatus RuntimeStatus, FRuntimeHostDecision& Out) noexcept
{
	const ERuntimeStatus Stopped = Session.Stop();
	if (Stopped == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	bStopped = true;
	Out = {ERuntimeHostDecision::Fault, 0, false, {}, RuntimeStatus, Status};
	return Status;
}

ERuntimeWorkerStatus FRuntimeHostLoop::Poll(std::uint64_t Now, FRuntimeHostControls Controls, FRuntimeHostDecision& Out) noexcept
{
	if (!Session.IsValid()) { return ERuntimeWorkerStatus::NotStarted; }
	if (bStopped) { Out = {ERuntimeHostDecision::Stopped}; return ERuntimeWorkerStatus::Ready; }
	if (Controls.bStop)
	{
		const ERuntimeStatus Status = Session.Stop();
		if (Status == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
		if (Status != ERuntimeStatus::Ready) { return Fault(ERuntimeWorkerStatus::RuntimeFailure, Status, Out); }
		bStopped = true;
		Out = {ERuntimeHostDecision::Stopped};
		return ERuntimeWorkerStatus::Ready;
	}
	if (bHavePoll && Now < LastPoll) { return Fault(ERuntimeWorkerStatus::ClockFailure, ERuntimeStatus::InvalidDelta, Out); }
	FRuntimeObservation Observation;
	const ERuntimeStatus Observed = Session.TryObserve(Observation);
	if (Observed == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	if (Observed != ERuntimeStatus::Ready) { return Fault(ERuntimeWorkerStatus::RuntimeFailure, Observed, Out); }
	if (Observation.Lifecycle == ERuntimeLifecycle::Stopped) { bStopped = true; Out = {ERuntimeHostDecision::Stopped}; return ERuntimeWorkerStatus::Ready; }
	const bool bWantPaused = Controls.bPaused.value_or(bDesiredPaused);
	if (bWantPaused != bPaused)
	{
		const ERuntimeStatus Status = bWantPaused ? Session.Pause() : Session.Resume();
		if (Status == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
		if (Status != ERuntimeStatus::Ready) { return Fault(ERuntimeWorkerStatus::RuntimeFailure, Status, Out); }
		bPaused = bWantPaused;
		bActiveEpoch = false;
	}
	bDesiredPaused = bWantPaused;
	LastPoll = Now;
	bHavePoll = true;
	if (bPaused) { Out = {ERuntimeHostDecision::PausedWait}; return ERuntimeWorkerStatus::Ready; }
	if (!bActiveEpoch)
	{
		Epoch = Now;
		LastAdvance = Now;
		if (!Deadline(1, Next)) { return Fault(ERuntimeWorkerStatus::CounterOverflow, ERuntimeStatus::CounterOverflow, Out); }
		bActiveEpoch = true;
	}
	if (Now < Next) { Out = {ERuntimeHostDecision::WaitUntil, Next}; return ERuntimeWorkerStatus::Ready; }
	std::uint64_t Future;
	if (!NextDeadline(Now, Future)) { return Fault(ERuntimeWorkerStatus::CounterOverflow, ERuntimeStatus::CounterOverflow, Out); }
	FRuntimeAdvanceResult Result;
	const ERuntimeStatus Advanced = Session.Advance(static_cast<double>(Now - LastAdvance) / NanosecondsPerSecond, Result);
	if (Advanced == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
	if (Advanced != ERuntimeStatus::Ready) { return Fault(ERuntimeWorkerStatus::RuntimeFailure, Advanced, Out); }
	LastAdvance = Now;
	if (Result.DiscardedSeconds != 0.0)
	{
		Epoch = Now;
		if (!Deadline(1, Future)) { return Fault(ERuntimeWorkerStatus::CounterOverflow, ERuntimeStatus::CounterOverflow, Out); }
	}
	Next = Future;
	FRuntimeObservation After;
	if (Session.TryObserve(After) == ERuntimeStatus::Ready && After.Lifecycle == ERuntimeLifecycle::Stopped) { bStopped = true; }
	Out = {bStopped ? ERuntimeHostDecision::Stopped : ERuntimeHostDecision::WaitUntil, Next, true, Result};
	return ERuntimeWorkerStatus::Ready;
}

ERuntimeStatus FRuntimeHostLoop::Stop() noexcept
{
	const ERuntimeStatus Status = Session.Stop();
	if (Status == ERuntimeStatus::Ready || Status == ERuntimeStatus::StageShutdownFailure || Status == ERuntimeStatus::AdmissionFailure) { bStopped = true; }
	return Status;
}
ERuntimeStatus FRuntimeHostLoop::Release() noexcept { return Session.Release(); }
}
