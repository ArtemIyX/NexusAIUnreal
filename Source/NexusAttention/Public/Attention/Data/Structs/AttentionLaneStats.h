#pragma once

#include <cstddef>

namespace Nexus::Attention
{
struct FAttentionLaneStats
{
	std::size_t Dropped = 0;
	std::size_t Replaced = 0;
	std::size_t Released = 0;
	std::size_t Deferred = 0;
	std::size_t ExpiredGeneration = 0;
	std::size_t ClearedOnRebind = 0;

	[[nodiscard]] bool operator==(const FAttentionLaneStats&) const noexcept = default;
};
}
