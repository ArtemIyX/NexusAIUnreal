#include "AIRuntime/RuntimeClock.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Nexus::AIRuntime
{
ERuntimeStatus FRuntimeClock::ValidateConfiguration(std::uint32_t Numerator, std::uint32_t Denominator,
	std::uint32_t MaxCatchUpSteps) noexcept
{
	constexpr std::uint32_t MaxRateTerm = 1000000;
	constexpr std::uint32_t MaxCatchUp = 1024;
	return Numerator != 0 && Numerator <= MaxRateTerm && Denominator != 0 && Denominator <= MaxRateTerm
		&& MaxCatchUpSteps != 0 && MaxCatchUpSteps <= MaxCatchUp ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidConfiguration;
}

ERuntimeStatus FRuntimeClock::Prepare(std::uint32_t Numerator, std::uint32_t Denominator,
	std::uint32_t MaxCatchUpSteps, std::uint64_t InitialTick) noexcept
{
	const ERuntimeStatus Valid = ValidateConfiguration(Numerator, Denominator, MaxCatchUpSteps);
	if (Valid != ERuntimeStatus::Ready)
	{
		return Valid;
	}
	const std::uint32_t Divisor = std::gcd(Numerator, Denominator);
	RateNumerator = Numerator / Divisor;
	RateDenominator = Denominator / Divisor;
	CatchUpLimit = MaxCatchUpSteps;
	Tick = InitialTick;
	Phase = 0.0L;
	DiscardedSeconds = 0.0;
	OverloadEvents = 0;
	bPrepared = true;
	bPaused = false;
	return ERuntimeStatus::Ready;
}

double FRuntimeClock::CarrySeconds() const noexcept
{
	return static_cast<double>(Phase * RateDenominator / RateNumerator);
}

FRuntimeClockObservation FRuntimeClock::Observe() const noexcept
{
	return {Tick, CarrySeconds(), DiscardedSeconds, OverloadEvents, bPaused};
}

FRuntimeAdvanceResult FRuntimeClock::NoSteps() const noexcept
{
	return {Tick, Tick, 0, 0.0, CarrySeconds(), bPaused};
}

ERuntimeStatus FRuntimeClock::Advance(double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept
{
	if (!bPrepared)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (!std::isfinite(DeltaSeconds) || DeltaSeconds < 0.0)
	{
		return ERuntimeStatus::InvalidDelta;
	}
	if (bPaused)
	{
		Out = NoSteps();
		return ERuntimeStatus::Ready;
	}
	const long double Rate = static_cast<long double>(RateNumerator) / RateDenominator;
	const long double RemainingSeconds = (CatchUpLimit - Phase) / Rate;
	long double NextPhase;
	double LostSeconds = 0.0;
	if (static_cast<long double>(DeltaSeconds) > RemainingSeconds)
	{
		// Bound elapsed time before conversion so even the largest finite double cannot overflow phase arithmetic.
		NextPhase = CatchUpLimit;
		LostSeconds = static_cast<double>(static_cast<long double>(DeltaSeconds) - RemainingSeconds);
	}
	else
	{
		NextPhase = (std::min)(static_cast<long double>(CatchUpLimit), Phase + static_cast<long double>(DeltaSeconds) * Rate);
	}
	constexpr long double SnapFactor = 8.0L * std::numeric_limits<double>::epsilon();
	const long double Tolerance = SnapFactor * (std::max)(1.0L, NextPhase);
	const long double Nearest = std::round(NextPhase);
	if (Nearest > 0.0L && std::abs(NextPhase - Nearest) <= Tolerance)
	{
		NextPhase = Nearest;
	}
	const std::uint32_t Steps = static_cast<std::uint32_t>(std::floor(NextPhase));
	if (Steps > std::numeric_limits<std::uint64_t>::max() - Tick)
	{
		return ERuntimeStatus::TickOverflow;
	}
	if (LostSeconds > 0.0 && (OverloadEvents == std::numeric_limits<std::uint64_t>::max()
		|| LostSeconds > std::numeric_limits<double>::max() - DiscardedSeconds))
	{
		return ERuntimeStatus::CounterOverflow;
	}
	const double TotalLost = DiscardedSeconds + LostSeconds;
	if (!std::isfinite(TotalLost))
	{
		return ERuntimeStatus::CounterOverflow;
	}
	const long double Carry = NextPhase - Steps;
	const FRuntimeAdvanceResult Result{Tick, Tick + Steps, Steps, LostSeconds,
		static_cast<double>(Carry / Rate), false};
	Tick += Steps;
	Phase = Carry;
	DiscardedSeconds = TotalLost;
	OverloadEvents += LostSeconds > 0.0 ? 1 : 0;
	Out = Result;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeClock::AdvanceToBoundary(double DeltaSeconds, std::uint64_t TargetTick, FRuntimeAdvanceResult& Out) noexcept
{
	if (!bPrepared) { return ERuntimeStatus::NotPrepared; }
	if (!std::isfinite(DeltaSeconds) || DeltaSeconds < 0.0) { return ERuntimeStatus::InvalidDelta; }
	if (bPaused || TargetTick < Tick || TargetTick - Tick > CatchUpLimit) { return ERuntimeStatus::InvalidTransition; }
	const std::uint64_t Remaining = TargetTick - Tick;
	const long double Required = (static_cast<long double>(Remaining) - Phase) * RateDenominator / RateNumerator;
	if (Required < 0.0L || static_cast<long double>(DeltaSeconds) < Required) { return ERuntimeStatus::InvalidTransition; }
	FRuntimeAdvanceResult Result{Tick, TargetTick, static_cast<std::uint32_t>(Remaining), 0.0, 0.0, false};
	Result.ReplayStopDiscardedSeconds = static_cast<double>(static_cast<long double>(DeltaSeconds) - Required);
	Tick = TargetTick;
	Phase = 0.0L;
	Out = Result;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeClock::StepTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept
{
	if (!bPrepared)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Count > CatchUpLimit)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (bPaused)
	{
		Out = NoSteps();
		return ERuntimeStatus::Ready;
	}
	if (Count > std::numeric_limits<std::uint64_t>::max() - Tick)
	{
		return ERuntimeStatus::TickOverflow;
	}
	const FRuntimeAdvanceResult Result{Tick, Tick + Count, static_cast<std::uint32_t>(Count), 0.0, CarrySeconds(), false};
	Tick += Count;
	Out = Result;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeClock::Pause() noexcept
{
	if (!bPrepared)
	{
		return ERuntimeStatus::NotPrepared;
	}
	bPaused = true;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeClock::Resume() noexcept
{
	if (!bPrepared)
	{
		return ERuntimeStatus::NotPrepared;
	}
	bPaused = false;
	return ERuntimeStatus::Ready;
}
}
