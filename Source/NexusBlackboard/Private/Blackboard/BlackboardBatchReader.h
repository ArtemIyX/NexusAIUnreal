#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Blackboard
{
class FBlackboardBatchReader
{
public:
	static void Read(const std::byte* First, std::size_t Stride, std::span<std::int32_t> Output) noexcept;

private:
	static constexpr std::size_t VectorWidth = 8;
	static constexpr std::size_t MinimumVectorCount = 2 * VectorWidth;

	[[nodiscard]] static bool DetectAvx2() noexcept;
	[[nodiscard]] static std::size_t ReadAvx2(
		const std::byte* First, std::size_t Stride, std::span<std::int32_t> Output) noexcept;
};
}
