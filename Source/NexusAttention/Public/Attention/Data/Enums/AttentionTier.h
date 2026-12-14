#pragma once

#include <cstdint>

namespace Nexus::Attention
{
enum class EAttentionTier : std::uint8_t
{
	Near,
	Far,
};
}
