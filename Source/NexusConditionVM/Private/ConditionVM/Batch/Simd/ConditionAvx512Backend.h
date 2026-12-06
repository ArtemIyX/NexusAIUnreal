#pragma once

#include "ConditionVM/Batch/ConditionBatchPlatform.h"

#if NEXUSCONDITIONVM_USE_BOUND_BYTES
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::ConditionVM
{
struct FConditionContext;
struct FConditionInstruction;
struct FConditionLayoutBindings;

class FConditionAvx512Backend
{
public:
	static constexpr std::size_t LaneCount = 16;
	using FContexts = std::span<const FConditionContext, LaneCount>;
	using FWords = std::array<std::uint32_t, LaneCount>;

	[[nodiscard]] static bool CanUse() noexcept;
	[[nodiscard]] static bool Evaluate(std::span<const FConditionInstruction> Instructions,
		const FConditionLayoutBindings& Layouts, FContexts Contexts, FWords& OutWords) noexcept;

private:
	[[nodiscard]] static bool Detect() noexcept;
};
}
#endif
