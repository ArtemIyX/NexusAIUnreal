#pragma once

#include <cstdint>

namespace Nexus::Vision
{
enum class EVisionPrefilter : std::uint8_t
{
	Unknown,
	Visible,
	Occluded
};
}
