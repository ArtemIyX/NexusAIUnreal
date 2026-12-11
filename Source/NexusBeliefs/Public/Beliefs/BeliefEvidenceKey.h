#pragma once

#include <compare>
#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefEvidenceKey
{
	std::uint64_t Stream = 0;
	std::uint64_t Epoch = 0;
	std::uint64_t Sequence = 0;

	[[nodiscard]] std::strong_ordering operator<=>(const FBeliefEvidenceKey&) const noexcept = default;
	[[nodiscard]] bool operator==(const FBeliefEvidenceKey&) const noexcept = default;
};
}
