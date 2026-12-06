#pragma once

#include <cstdint>

enum class EHfsmExitReason : std::uint8_t
{
	Transition,
	Stopped,
	Interrupted
};
