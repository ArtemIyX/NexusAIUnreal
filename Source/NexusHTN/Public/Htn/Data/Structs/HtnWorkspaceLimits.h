#pragma once

#include <cstddef>

namespace Nexus::HTN
{
struct FHtnWorkspaceLimits
{
	std::size_t AgendaNodes = 0;
	std::size_t Choices = 0;
	std::size_t Steps = 0;
	std::size_t TraceEntries = 0;
};
}
