#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionPollStatus : std::uint8_t
{
	Pending,
	Complete,
	Cancelled
};
}
