#pragma once

#include <cstdint>

namespace NexusHFSM
{
enum class EHfsmTrigger : std::uint8_t
{
	PerStep,
	Event,
	Success,
	Failure
};
}
