#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionStage : std::uint8_t
{
	None,
	Glimpse,
	Noticed,
	Identified,
	Recognized
};
}
