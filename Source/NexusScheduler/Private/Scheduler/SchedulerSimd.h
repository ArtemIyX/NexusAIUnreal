#pragma once

#include "SchedulerEligibilityMasks.h"
#include "SchedulerSimdPlatform.h"
#include "Scheduler/Data/Enums/ESchedulerBackend.h"
#include "Scheduler/Data/SchedulerTypes.h"

#include <cstdint>

namespace Nexus::Scheduler
{
struct FSchedulerEligibilityLanes;
struct FSchedulerValidationLanes;

class FSchedulerSimd final
{
public:
	using FInvalidMask = FSchedulerLaneMask (*)(const FSchedulerValidationLanes&, FSchedulerTick) noexcept;
	using FEligibilityMasks = FSchedulerEligibilityMasks (*)(
		const FSchedulerEligibilityLanes&, FSchedulerBudgetUnits) noexcept;
	using FLessMask = FSchedulerLaneMask (*)(const FSchedulerLaneValues&, std::uint64_t) noexcept;

	[[nodiscard]] static FSchedulerCount LaneCount(ESchedulerBackend Backend) noexcept;
	[[nodiscard]] static FInvalidMask SelectValidation(ESchedulerBackend Backend) noexcept;
	[[nodiscard]] static FEligibilityMasks SelectEligibility(ESchedulerBackend Backend) noexcept;
	[[nodiscard]] static FLessMask SelectLess(ESchedulerBackend Backend) noexcept;

private:
#if NEXUSSCHEDULER_X64_SIMD
	[[nodiscard]] static FSchedulerLaneMask ValidateAvx2(
		const FSchedulerValidationLanes& Lanes, FSchedulerTick Tick) noexcept;
	[[nodiscard]] static FSchedulerLaneMask ValidateAvx512(
		const FSchedulerValidationLanes& Lanes, FSchedulerTick Tick) noexcept;
	[[nodiscard]] static FSchedulerEligibilityMasks EligibleAvx2(
		const FSchedulerEligibilityLanes& Lanes, FSchedulerBudgetUnits GlobalCapacity) noexcept;
	[[nodiscard]] static FSchedulerEligibilityMasks EligibleAvx512(
		const FSchedulerEligibilityLanes& Lanes, FSchedulerBudgetUnits GlobalCapacity) noexcept;
	[[nodiscard]] static FSchedulerLaneMask LessAvx2(const FSchedulerLaneValues& Keys, std::uint64_t Pivot) noexcept;
	[[nodiscard]] static FSchedulerLaneMask LessAvx512(const FSchedulerLaneValues& Keys, std::uint64_t Pivot) noexcept;
#endif
};
}
