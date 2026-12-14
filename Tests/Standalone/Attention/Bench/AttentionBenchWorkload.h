#pragma once

#include <cstdint>

namespace Nexus::Attention::Tests
{
enum class EAttentionBenchWorkload : std::uint8_t
{
	IdleDiffuse,
	FocusedCrowd,
	Repetition,
	Saturation,
};
}
