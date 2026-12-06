#pragma once

#include <cstdint>

namespace NexusHFSM
{
enum class EHfsmExitReason : std::uint8_t
{
	Transition,
	Stopped,
	Interrupted
};
}
