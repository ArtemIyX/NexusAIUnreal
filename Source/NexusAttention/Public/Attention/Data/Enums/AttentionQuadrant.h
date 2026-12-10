#pragma once

#include <cstdint>

namespace Nexus::Attention
{
enum class EAttentionQuadrant : std::uint8_t
{
	Front,
	Right,
	Rear,
	Left,
	Unknown,
};
}
