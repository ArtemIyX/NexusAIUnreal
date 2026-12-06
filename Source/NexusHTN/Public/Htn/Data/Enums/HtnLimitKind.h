#pragma once

#include <cstdint>

namespace Nexus::HTN
{
enum class EHtnLimitKind : std::uint8_t
{
	None,
	Operations,
	Depth,
	AgendaNodes,
	Choices,
	Steps,
	TraceEntries,
	Output
};
}
