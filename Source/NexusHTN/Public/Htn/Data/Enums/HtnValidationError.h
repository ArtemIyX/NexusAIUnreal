#pragma once

#include <cstdint>

namespace Nexus::HTN
{
enum class EHtnValidationError : std::uint8_t
{
	None,
	AlreadyPrepared,
	TableTooLarge,
	InvalidOperatorId,
	ContradictoryCondition,
	OverlappingEffects,
	UndeclaredFact,
	EmptyMethodRange,
	InvalidRange,
	OverlappingMethodOwnership,
	UnownedMethod,
	InvalidTaskKind,
	InvalidTaskIndex,
	RecursiveCompound,
	DepthExceeded,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure
};
} // namespace Nexus::HTN
