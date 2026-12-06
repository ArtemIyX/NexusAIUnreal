#pragma once

#include "ConditionBatchPlatform.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionContext;
struct FConditionBatchBindings;

class FConditionBatchPacket
{
public:
	static constexpr std::size_t LaneCount = 8;
	using FContexts = std::span<const FConditionContext, LaneCount>;
	using FWords = std::array<std::uint32_t, LaneCount>;
	using FMask = unsigned;
	static constexpr FMask AllLanes = (1U << LaneCount) - 1U;

	[[nodiscard]] static constexpr FMask LaneBit(const std::size_t Lane) noexcept { return 1U << Lane; }

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
	using FInputs = const FConditionBatchBindings&;
#else
	using FInputs = FContexts;
#endif
};
}
