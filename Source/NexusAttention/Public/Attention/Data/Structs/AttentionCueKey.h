#pragma once

#include "Attention/Data/Enums/AttentionModality.h"

#include <compare>

namespace Nexus::Attention
{
struct FAttentionCueKey
{
	EAttentionModality Modality = EAttentionModality::Hearing;
	std::uint64_t Ordinal = 0;

	[[nodiscard]] bool operator==(const FAttentionCueKey&) const noexcept = default;
	[[nodiscard]] std::strong_ordering operator<=>(const FAttentionCueKey&) const noexcept = default;
};
}
