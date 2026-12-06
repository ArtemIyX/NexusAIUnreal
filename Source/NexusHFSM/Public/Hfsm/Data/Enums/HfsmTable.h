#pragma once

#include <cstdint>

namespace Nexus::HFSM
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
