#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionSubmitStatus : std::uint8_t
{
	Accepted,
	Backpressure,
	Unavailable
};
}
