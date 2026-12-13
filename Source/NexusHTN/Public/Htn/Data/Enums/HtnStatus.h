#pragma once

#include <cstdint>

namespace Nexus::HTN
{
enum class EHtnStatus : std::uint8_t
{
	Found,
	NoPlan,
	InvalidRequest,
	BudgetExceeded,
	WorkspaceTooSmall,
	OutputTooSmall,
	Ready,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure
};
} // namespace Nexus::HTN
