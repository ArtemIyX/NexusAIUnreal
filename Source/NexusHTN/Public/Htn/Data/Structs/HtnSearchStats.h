#pragma once

#include "Htn/HtnTypes.h"
#include <cstddef>

namespace Nexus::HTN
{
struct FHtnSearchStats
{
	FHtnOperationCount Operations = 0;
	FHtnOperationCount Backtracks = 0;
	std::size_t PeakAgendaNodes = 0;
	std::size_t PeakChoices = 0;
	std::size_t PeakSteps = 0;
	std::size_t PeakTraceEntries = 0;

	[[nodiscard]] bool operator==(const FHtnSearchStats&) const = default;
};
}
