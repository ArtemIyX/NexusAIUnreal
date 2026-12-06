#pragma once

#include <cstdint>

namespace Nexus::HTN
{
enum class EHtnDomainTable : std::uint8_t
{
	None,
	Primitives,
	Compounds,
	Methods,
	Subtasks
};
}
