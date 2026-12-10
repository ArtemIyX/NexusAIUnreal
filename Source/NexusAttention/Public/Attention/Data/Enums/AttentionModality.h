#pragma once

#include <cstdint>

namespace Nexus::Attention
{
enum class EAttentionModality : std::uint8_t
{
	Hearing,
	Vision,
	Smell,
};
}
