#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
enum class ESchedulerDisposition : std::uint8_t
{
	Run,
	WaitingForCadence,
	PolicyDeferred,
	BudgetDeferred,
	ProtectedBudgetShortfall,
};
}
