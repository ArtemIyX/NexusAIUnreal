#pragma once

#include <cstdint>

namespace Nexus::HFSM
{
enum class EHfsmExitReason : std::uint8_t
{
	Transition,
	Stopped,
	Interrupted
};
}
