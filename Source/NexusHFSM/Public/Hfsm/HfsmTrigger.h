#pragma once

#include <cstdint>

enum class EHfsmTrigger : std::uint8_t
{
	PerStep,
	Event,
	Success,
	Failure
};
