#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeTypes.h"

#include <cstdint>

namespace Nexus::AIRuntime
{
struct FRuntimeClockObservation
{
	std::uint64_t Tick = 0;
	double CarrySeconds = 0.0;
	double TotalDiscardedSeconds = 0.0;
	std::uint64_t OverloadEvents = 0;
	bool bPaused = false;

	bool operator==(const FRuntimeClockObservation&) const = default;
};

struct FRuntimeAdvanceResult
{
	std::uint64_t StartTick = 0;
	std::uint64_t EndTick = 0;
	std::uint32_t Steps = 0;
	double DiscardedSeconds = 0.0;
	double CarrySeconds = 0.0;
	bool bPaused = false;
	std::uint32_t StageFailures = 0;
	std::uint64_t UtilityFailures = 0;
	std::uint32_t SchedulerFailures = 0;
	std::uint64_t AdmissionFailures = 0;
	ERuntimeStatus FirstFailure = ERuntimeStatus::Ready;
	// Host replay stops consume only elapsed time needed to reach the final recorded integer tick.
	// The unused tail is intentional and never contributes to overload counters or DiscardedSeconds.
	double ReplayStopDiscardedSeconds = 0.0;
	FRuntimeStopDiagnostics Stop;

	bool operator==(const FRuntimeAdvanceResult&) const = default;
};

// Owner-local arithmetic only. Positive integer boundaries snap within 8 * double epsilon * max(1, phase).
// Arbitrary floating-point elapsed partitions need not preserve carry bits; replay records admitted integer ticks.
class NEXUSAIRUNTIME_API FRuntimeClock
{
public:
	[[nodiscard]] static ERuntimeStatus ValidateConfiguration(std::uint32_t Numerator, std::uint32_t Denominator,
		std::uint32_t MaxCatchUpSteps) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(std::uint32_t Numerator = 70, std::uint32_t Denominator = 1,
		std::uint32_t MaxCatchUpSteps = 8, std::uint64_t InitialTick = 0) noexcept;
	[[nodiscard]] ERuntimeStatus Advance(double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus StepTicks(std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Pause() noexcept;
	[[nodiscard]] ERuntimeStatus Resume() noexcept;
	[[nodiscard]] FRuntimeClockObservation Observe() const noexcept;

private:
	friend class FRuntimeInstance;
	[[nodiscard]] ERuntimeStatus AdvanceToBoundary(double DeltaSeconds, std::uint64_t TargetTick, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] double CarrySeconds() const noexcept;
	[[nodiscard]] FRuntimeAdvanceResult NoSteps() const noexcept;

	std::uint64_t Tick = 0;
	long double Phase = 0.0L;
	double DiscardedSeconds = 0.0;
	std::uint64_t OverloadEvents = 0;
	std::uint32_t RateNumerator = 70;
	std::uint32_t RateDenominator = 1;
	std::uint32_t CatchUpLimit = 8;
	bool bPrepared = false;
	bool bPaused = false;
};
}
