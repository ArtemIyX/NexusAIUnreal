#pragma once

#include <cstdint>

namespace Nexus::Attention
{
enum class EAttentionBand : std::uint8_t
{
	None,
	Notice,
	Orient,
	Startle,
};
}
