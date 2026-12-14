#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
struct FBeliefCoverageMembership
{
	std::uint64_t Bits = 0;

	void Add(std::uint64_t Node, std::uint64_t Region) noexcept;
	[[nodiscard]] bool MayContain(std::uint64_t Node, std::uint64_t Region) const noexcept;

private:
	[[nodiscard]] static std::uint64_t Bit(std::uint64_t Key) noexcept;
	[[nodiscard]] static std::uint64_t PairKey(std::uint64_t Node, std::uint64_t Region) noexcept;
};
}
