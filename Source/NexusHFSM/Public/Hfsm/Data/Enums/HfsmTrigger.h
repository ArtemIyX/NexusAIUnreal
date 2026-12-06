#pragma once

#include <cstdint>

namespace Nexus::HFSM
{
enum class EHfsmTrigger : std::uint8_t
{
	PerStep,
	Event,
	Success,
	Failure
};
}
