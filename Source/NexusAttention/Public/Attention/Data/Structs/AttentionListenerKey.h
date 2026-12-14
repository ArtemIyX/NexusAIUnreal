#pragma once

#include "Attention/Data/AttentionTypes.h"

#include <compare>

namespace Nexus::Attention
{
struct FAttentionListenerKey
{
	FAttentionListenerId Id = 0;
	FAttentionGeneration Generation = 0;

	[[nodiscard]] bool operator==(const FAttentionListenerKey&) const noexcept = default;
	[[nodiscard]] std::strong_ordering operator<=>(const FAttentionListenerKey&) const noexcept = default;
};
}
