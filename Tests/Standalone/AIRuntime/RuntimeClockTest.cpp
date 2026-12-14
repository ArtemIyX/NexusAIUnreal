#include "AIRuntime/RuntimeInstance.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] bool Near(double Left, double Right) noexcept
{
	return std::abs(Left - Right) <= 1.0e-12;
}

[[nodiscard]] bool InvalidAndBoundaries() noexcept
{
	FRuntimeClock Clock;
	const FRuntimeAdvanceResult Sentinel{91, 92, 3, 0.25, 0.5, true};
	FRuntimeAdvanceResult Out = Sentinel;
	if (!Check(Clock.Advance(0.0, Out) == ERuntimeStatus::NotPrepared && Out == Sentinel
		&& Clock.StepTicks(0, Out) == ERuntimeStatus::NotPrepared && Out == Sentinel
		&& Clock.Pause() == ERuntimeStatus::NotPrepared && Clock.Resume() == ERuntimeStatus::NotPrepared,
		"unprepared helper rejects all operations without changing output")
		|| !Check(Clock.Prepare() == ERuntimeStatus::Ready, "default clock prepares"))
	{
		return false;
	}
	const FRuntimeClockObservation Prior = Clock.Observe();
	const std::array<double, 4> Invalid{{-1.0, std::numeric_limits<double>::quiet_NaN(),
		std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()}};
	for (double Delta : Invalid)
	{
		if (!Check(Clock.Advance(Delta, Out) == ERuntimeStatus::InvalidDelta && Out == Sentinel && Clock.Observe() == Prior,
			"negative and nonfinite elapsed values preserve state and output"))
		{
			return false;
		}
	}
	if (!Check(Clock.Advance(0.0, Out) == ERuntimeStatus::Ready && Out.StartTick == 0 && Out.EndTick == 0
		&& Out.Steps == 0 && Clock.Observe() == Prior, "zero elapsed is a successful no-op")
		|| !Check(Clock.Advance(1.0 / 70.0, Out) == ERuntimeStatus::Ready && Out.Steps == 1 && Out.EndTick == 1
			&& Out.CarrySeconds == 0.0 && Out.DiscardedSeconds == 0.0, "default interval advances exactly one tick"))
	{
		return false;
	}
	constexpr double Epsilon = std::numeric_limits<double>::epsilon();
	const std::array<double, 4> Deltas{{std::nextafter(1.0, 0.0), 1.0, std::nextafter(1.0, 2.0), 1.0 - 16.0 * Epsilon}};
	constexpr std::array<std::uint32_t, 4> ExpectedSteps{{1, 1, 1, 0}};
	for (std::size_t Index = 0; Index < Deltas.size(); ++Index)
	{
		if (!Check(Clock.Prepare(1) == ERuntimeStatus::Ready && Clock.Advance(Deltas[Index], Out) == ERuntimeStatus::Ready
			&& Out.Steps == ExpectedSteps[Index], "adjacent representable boundaries snap; beyond tolerance stays below"))
		{
			return false;
		}
		if (!Check(Index == 3 ? Near(Out.CarrySeconds, Deltas[Index]) : Out.CarrySeconds == 0.0,
			"boundary snapping has the documented bounded carry effect"))
		{
			return false;
		}
	}
	constexpr double TinyDelta = Epsilon / 4.0;
	constexpr std::uint32_t TinyCount = 64;
	constexpr double Accumulated = TinyDelta * TinyCount;
	if (!Check(Clock.Prepare(1) == ERuntimeStatus::Ready, "tiny positive interval fixture prepares"))
	{
		return false;
	}
	for (std::uint32_t Index = 0; Index < TinyCount; ++Index)
	{
		if (!Check(Clock.Advance(TinyDelta, Out) == ERuntimeStatus::Ready && Out.Steps == 0
			&& Out.DiscardedSeconds == 0.0, "tiny positive phases accumulate without silent loss"))
		{
			return false;
		}
	}
	FRuntimeClock Combined;
	FRuntimeAdvanceResult CombinedResult;
	return Check(Combined.Prepare(1) == ERuntimeStatus::Ready
		&& Combined.Advance(Accumulated, CombinedResult) == ERuntimeStatus::Ready
		&& std::abs(Out.CarrySeconds - Accumulated) <= Accumulated * Epsilon * 4.0
		&& std::abs(Out.CarrySeconds - CombinedResult.CarrySeconds) <= Accumulated * Epsilon * 4.0
		&& Clock.Observe().Tick == 0 && CombinedResult.Steps == 0
		&& Clock.Observe().TotalDiscardedSeconds == 0.0 && Clock.Observe().OverloadEvents == 0,
		"repeated tiny positive deltas retain the same carry as their combined interval");
}

[[nodiscard]] bool FractionalAndInteger() noexcept
{
	FRuntimeClock Whole;
	FRuntimeClock Partitioned;
	FRuntimeAdvanceResult Out;
	if (!Check(Whole.Prepare() == ERuntimeStatus::Ready && Partitioned.Prepare() == ERuntimeStatus::Ready
		&& Whole.Advance(3.75 / 70.0, Out) == ERuntimeStatus::Ready && Out.Steps == 3,
		"below-cap elapsed can retain a fractional tick"))
	{
		return false;
	}
	std::uint64_t Steps = 0;
	for (std::uint32_t Index = 0; Index < 15; ++Index)
	{
		if (!Check(Partitioned.Advance(0.25 / 70.0, Out) == ERuntimeStatus::Ready, "fractional partition is accepted"))
		{
			return false;
		}
		Steps += Out.Steps;
	}
	if (!Check(Steps == 3 && Whole.Observe().Tick == Partitioned.Observe().Tick
		&& Near(Whole.Observe().CarrySeconds, Partitioned.Observe().CarrySeconds)
		&& Near(Out.CarrySeconds, 0.75 / 70.0), "equivalent below-cap partitions match integer ticks within carry tolerance"))
	{
		return false;
	}
	const FRuntimeClockObservation Prior = Partitioned.Observe();
	if (!Check(Partitioned.StepTicks(8, Out) == ERuntimeStatus::Ready && Out.StartTick == 3 && Out.EndTick == 11
		&& Out.Steps == 8 && Out.CarrySeconds == Prior.CarrySeconds && Out.DiscardedSeconds == 0.0,
		"integer stepping is exact and preserves fractional carry"))
	{
		return false;
	}
	const FRuntimeClockObservation After = Partitioned.Observe();
	const FRuntimeAdvanceResult Sentinel = Out;
	return Check(Partitioned.StepTicks(9, Out) == ERuntimeStatus::CapacityExceeded && Out == Sentinel
		&& Partitioned.Observe() == After, "integer count beyond cap rejects the entire call")
		&& Check(Partitioned.StepTicks(0, Out) == ERuntimeStatus::Ready && Out.Steps == 0
			&& Partitioned.Observe() == After, "zero integer steps preserve all clock state");
}

[[nodiscard]] bool CatchUpAndCounters() noexcept
{
	FRuntimeClock Clock;
	FRuntimeAdvanceResult Out;
	if (!Check(Clock.Prepare() == ERuntimeStatus::Ready && Clock.Advance(1.0, Out) == ERuntimeStatus::Ready
		&& Out.StartTick == 0 && Out.EndTick == 8 && Out.Steps == 8 && Out.CarrySeconds == 0.0
		&& Near(Out.DiscardedSeconds, 1.0 - 8.0 / 70.0) && Clock.Observe().OverloadEvents == 1,
		"long stall preserves exactly eight default steps and reports discarded elapsed time")
		|| !Check(Clock.Prepare(2) == ERuntimeStatus::Ready && Clock.Advance(0.25, Out) == ERuntimeStatus::Ready
			&& Out.Steps == 0 && Out.CarrySeconds == 0.25 && Clock.Advance(4.0, Out) == ERuntimeStatus::Ready
			&& Out.Steps == 8 && Out.CarrySeconds == 0.0 && Out.DiscardedSeconds == 0.25
			&& Clock.Observe().TotalDiscardedSeconds == 0.25,
			"prior half-tick carry is included before catch-up clamp and is discarded above eight steps"))
	{
		return false;
	}
	constexpr double Max = std::numeric_limits<double>::max();
	for (std::uint32_t Numerator : std::array<std::uint32_t, 2>{{1, 1000000}})
	{
		const std::uint32_t Denominator = Numerator == 1 ? 1000000 : 1;
		if (!Check(Clock.Prepare(Numerator, Denominator) == ERuntimeStatus::Ready
			&& Clock.Advance(Max, Out) == ERuntimeStatus::Ready && Out.Steps == 8
			&& Out.DiscardedSeconds == Max && std::isfinite(Clock.Observe().TotalDiscardedSeconds),
			"largest finite elapsed value clamps before conversion at both supported rate extremes"))
		{
			return false;
		}
		const FRuntimeClockObservation Prior = Clock.Observe();
		const FRuntimeAdvanceResult Sentinel = Out;
		if (!Check(Clock.Advance(Max, Out) == ERuntimeStatus::CounterOverflow && Clock.Observe() == Prior && Out == Sentinel,
			"discard counter overflow rejects before ticks, carry, counters or output change"))
		{
			return false;
		}
		if (!Check(Clock.StepTicks(1, Out) == ERuntimeStatus::Ready && Out.Steps == 1
			&& Clock.Observe().TotalDiscardedSeconds == Prior.TotalDiscardedSeconds
			&& Clock.Observe().OverloadEvents == Prior.OverloadEvents, "integer steps preserve loss accounting"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool OverflowAndPause() noexcept
{
	FRuntimeClock Clock;
	FRuntimeAdvanceResult Out;
	constexpr std::uint64_t Max = std::numeric_limits<std::uint64_t>::max();
	if (!Check(Clock.Prepare(2, 1, 8, Max - 1) == ERuntimeStatus::Ready
		&& Clock.Advance(0.25, Out) == ERuntimeStatus::Ready && Out.CarrySeconds == 0.25,
		"replay clock can start near the maximum logical tick with fractional carry"))
	{
		return false;
	}
	const FRuntimeClockObservation Prior = Clock.Observe();
	const FRuntimeAdvanceResult Sentinel = Out;
	if (!Check(Clock.Advance(100.0, Out) == ERuntimeStatus::TickOverflow && Clock.Observe() == Prior && Out == Sentinel,
		"overflowing catch-up rejects ticks and discarded-time accounting transactionally")
		|| !Check(Clock.StepTicks(2, Out) == ERuntimeStatus::TickOverflow && Clock.Observe() == Prior && Out == Sentinel,
			"integer tick overflow preserves complete state and output")
		|| !Check(Clock.StepTicks(1, Out) == ERuntimeStatus::Ready && Out.EndTick == Max,
			"last representable tick can be advanced exactly"))
	{
		return false;
	}
	const FRuntimeClockObservation AtMax = Clock.Observe();
	if (!Check(Clock.Advance(0.0, Out) == ERuntimeStatus::Ready && Out.Steps == 0 && Clock.Observe() == AtMax,
		"zero elapsed remains valid at maximum tick")
		|| !Check(Clock.Pause() == ERuntimeStatus::Ready && Clock.Pause() == ERuntimeStatus::Ready,
			"pause is repeatable"))
	{
		return false;
	}
	const FRuntimeClockObservation Paused = Clock.Observe();
	if (!Check(Clock.Advance(std::numeric_limits<double>::max(), Out) == ERuntimeStatus::Ready
		&& Out.bPaused && Out.Steps == 0 && Out.DiscardedSeconds == 0.0 && Clock.Observe() == Paused
		&& Clock.StepTicks(1, Out) == ERuntimeStatus::Ready && Out.bPaused && Out.Steps == 0 && Clock.Observe() == Paused,
		"paused clock ignores elapsed and integer steps without accruing lost time"))
	{
		return false;
	}
	const FRuntimeAdvanceResult PausedResult = Out;
	return Check(Clock.Advance(-1.0, Out) == ERuntimeStatus::InvalidDelta && Out == PausedResult
		&& Clock.Observe() == Paused, "paused clock still validates elapsed input")
		&& Check(Clock.Resume() == ERuntimeStatus::Ready && Clock.Resume() == ERuntimeStatus::Ready
			&& Clock.Advance(0.25, Out) == ERuntimeStatus::TickOverflow && Out == PausedResult,
			"resume retains carry but has no hidden wall-time accrual");
}

[[nodiscard]] bool Configuration() noexcept
{
	FRuntimeInstance Instance;
	const FRuntimeCapacity Sentinel{11, 12, 13, 14};
	FRuntimeCapacity Out = Sentinel;
	const std::array<std::array<std::uint32_t, 3>, 6> Invalid{{
		{0, 1, 8}, {1, 0, 8}, {1000001, 1, 8}, {1, 1000001, 8}, {70, 1, 0}, {70, 1, 1025}
	}};
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (const std::array<std::uint32_t, 3>& Values : Invalid)
	{
		FRuntimeConfig Config;
		Config.RateNumerator = Values[0];
		Config.RateDenominator = Values[1];
		Config.MaxCatchUpSteps = Values[2];
		if (!Check(FRuntimeInstance::Measure(Config, Out) == ERuntimeStatus::InvalidConfiguration && Out == Sentinel
			&& Instance.Prepare(Config) == ERuntimeStatus::InvalidConfiguration,
			"invalid rate and catch-up limits are rejected before allocation"))
		{
			return false;
		}
	}
	if (!Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "invalid clock preparation allocates nothing"))
	{
		return false;
	}
	FRuntimeClock Clock;
	FRuntimeAdvanceResult Result;
	if (!Check(Clock.Prepare(140, 2, 3) == ERuntimeStatus::Ready && Clock.Advance(1.0 / 70.0, Result) == ERuntimeStatus::Ready
		&& Result.Steps == 1, "equivalent rational rate normalizes without changing ticks"))
	{
		return false;
	}
	const FRuntimeClockObservation Prior = Clock.Observe();
	return Check(Clock.Prepare(0) == ERuntimeStatus::InvalidConfiguration && Clock.Observe() == Prior,
		"failed clock replacement preserves previously usable clock")
		&& Check(Clock.Advance(1.0, Result) == ERuntimeStatus::Ready && Result.Steps == 3
			&& Near(Result.DiscardedSeconds, 1.0 - 3.0 / 70.0), "configured catch-up cap replaces the default");
}

[[nodiscard]] bool Instances() noexcept
{
	FRuntimeInstance First;
	FRuntimeInstance Second;
	FRuntimeConfig Other;
	Other.RateNumerator = 35;
	Other.RateDenominator = 2;
	FRuntimeOwner FirstOwner;
	FRuntimeOwner SecondOwner;
	FRuntimeAdvanceResult Result;
	if (!Check(First.Prepare({}) == ERuntimeStatus::Ready && Second.Prepare(Other) == ERuntimeStatus::Ready
		&& First.Start(FirstOwner) == ERuntimeStatus::Ready && Second.Start(SecondOwner) == ERuntimeStatus::Ready,
		"independent instances accept different rational clock rates")
		|| !Check(First.Advance(FirstOwner, 1.0 / 70.0, Result) == ERuntimeStatus::Ready && Result.Steps == 1
			&& Second.Advance(SecondOwner, 2.0 / 35.0, Result) == ERuntimeStatus::Ready && Result.Steps == 1,
			"each instance advances at its configured frequency"))
	{
		return false;
	}
	const FRuntimeAdvanceResult Sentinel = Result;
	if (!Check(First.Advance(SecondOwner, 1.0, Result) == ERuntimeStatus::StaleOwner && Result == Sentinel
		&& First.StepTicks({}, 1, Result) == ERuntimeStatus::StaleOwner && Result == Sentinel
		&& First.Pause(SecondOwner) == ERuntimeStatus::StaleOwner && First.Resume(SecondOwner) == ERuntimeStatus::StaleOwner,
		"foreign or invalid owners cannot change clock state or caller output"))
	{
		return false;
	}
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(First.Pause(FirstOwner) == ERuntimeStatus::Ready
		&& First.Advance(FirstOwner, 1.0, Result) == ERuntimeStatus::Ready && Result.bPaused && Result.Steps == 0,
		"instance pause freezes owner-driven simulation"))
	{
		return false;
	}
	FRuntimeObservation Paused;
	if (!Check(First.TryObserve(Paused) == ERuntimeStatus::Ready && Paused.Clock.bPaused && Paused.Clock.Tick == 1
		&& First.Stop() == ERuntimeStatus::Ready && First.Start(FirstOwner) == ERuntimeStatus::Ready
		&& First.TryObserve(Paused) == ERuntimeStatus::Ready && Paused.Clock.bPaused && Paused.Clock.Tick == 1
		&& First.Resume(FirstOwner) == ERuntimeStatus::Ready, "stop and restart retain the prepared clock and pause state"))
	{
		return false;
	}
	ERuntimeStatus WorkerStatus = ERuntimeStatus::Busy;
	bool bWorkerAllocated = false;
	std::thread External([&First, FirstOwner, &Result, &WorkerStatus, &bWorkerAllocated]
	{
		const std::size_t WorkerBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		WorkerStatus = First.StepTicks(FirstOwner, 4, Result);
		bWorkerAllocated = RuntimeSupport::FFallibleAllocation::AllocationAttempts() != WorkerBefore;
	});
	External.join();
	FRuntimeObservation Observation;
	return Check(WorkerStatus == ERuntimeStatus::Ready && Result.StartTick == 1 && Result.EndTick == 5
		&& Result.Steps == 4 && !bWorkerAllocated, "integer stepping succeeds allocation-free on an arbitrary external thread")
		&& Check(Second.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Clock.Tick == 1
			&& !Observation.Clock.bPaused, "independent instance clock remains unchanged")
		&& Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "clock operations allocate no RuntimeSupport storage")
		&& Check(First.Stop() == ERuntimeStatus::Ready && First.Prepare({}) == ERuntimeStatus::Ready
			&& First.TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Clock == FRuntimeClockObservation{}
			&& Second.Stop() == ERuntimeStatus::Ready, "successful preparation resets clock history");
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "boundaries" || Selected == "all")
	{
		bPassed &= InvalidAndBoundaries();
	}
	if (Selected == "fractional" || Selected == "all")
	{
		bPassed &= FractionalAndInteger();
	}
	if (Selected == "catchup" || Selected == "all")
	{
		bPassed &= CatchUpAndCounters();
	}
	if (Selected == "overflow" || Selected == "all")
	{
		bPassed &= OverflowAndPause();
	}
	if (Selected == "configuration" || Selected == "all")
	{
		bPassed &= Configuration();
	}
	if (Selected == "instances" || Selected == "all")
	{
		bPassed &= Instances();
	}
	if (Selected != "all" && Selected != "boundaries" && Selected != "fractional" && Selected != "catchup"
		&& Selected != "overflow" && Selected != "configuration" && Selected != "instances")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
