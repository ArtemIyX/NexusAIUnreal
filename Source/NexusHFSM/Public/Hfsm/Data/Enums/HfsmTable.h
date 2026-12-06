#pragma once

#include <cstdint>

namespace NexusHFSM
{
enum class EHfsmTable : std::uint8_t
{
	None,
	States,
	Bindings,
	Tasks,
	Guards,
	Transitions
};
}
