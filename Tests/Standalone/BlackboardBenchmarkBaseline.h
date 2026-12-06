#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Blackboard::Tests
{
class FBlackboardBenchmarkBaseline
{
public:
	[[nodiscard]] static std::int32_t Read(const std::byte* Slot) noexcept;
	static void Write(std::byte* Slot, std::int32_t Value) noexcept;
};
}
