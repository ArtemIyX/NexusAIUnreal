#pragma once

#include <cstdint>

namespace Nexus::StimulusBus
{
enum class EStimulusFrameState : std::uint8_t
{
	Idle,
	Open,
	Rejected,
	Sealed,
};
}
