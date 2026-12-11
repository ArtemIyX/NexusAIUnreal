#pragma once

#include <cstdint>

namespace Nexus::Perception
{
enum class EBeliefCaptureStatus : std::uint8_t
{
	Captured,
	Duplicate,
	Unknown,
	Rejected,
	CapacityExceeded
};
}
