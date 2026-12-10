#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionRayOutcome : std::uint8_t
{
	Clear,
	Blocked,
	Failed,
	Cancelled
};
}
