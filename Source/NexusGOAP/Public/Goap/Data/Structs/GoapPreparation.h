#pragma once

#include "Goap/Data/Enums/GoapValidationReason.h"
#include "Goap/Data/Structs/GoapLimits.h"
#include <cstddef>
#include <limits>

namespace Nexus::GOAP
{
enum class EGoapPreparationStatus
{
	Ready,
	AlreadyPrepared,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure,
	InvalidActions
};
struct FGoapPreparationLimits
{
	static constexpr std::size_t DefaultPreparedBytes = 64 * 1024 * 1024;
	static constexpr std::size_t DefaultColdPeakBytes = 80 * 1024 * 1024;

	std::size_t MaxNodes = FGoapLimits::MaxSupportedNodes;
	std::size_t MaxActions = FGoapLimits::MaxActions;
	std::size_t MaxPreparedBytes = DefaultPreparedBytes;
	std::size_t MaxColdPeakBytes = DefaultColdPeakBytes;
};
// Reserved includes one facade. ColdPeak is candidate heap only, excluding caller input and old storage.
struct FGoapPreparationCapacity
{
	std::size_t ReservedBytes = 0;
	std::size_t ColdScratchBytes = 0;
	std::size_t ColdPeakBytes = 0;
	std::size_t AllocationCount = 0;
};
struct FGoapPreparationDiagnostic
{
	EGoapPreparationStatus Status = EGoapPreparationStatus::Ready;
	EGoapValidationReason ValidationReason = EGoapValidationReason::None;
	std::size_t InvalidActionIndex = (std::numeric_limits<std::size_t>::max)();
};
}
