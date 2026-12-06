#include "BlackboardBenchmarkBaseline.h"

#include <bit>
#include <cstring>

namespace Nexus::Blackboard::Tests
{
static_assert(std::endian::native == std::endian::little, "This baseline copies the canonical little-endian bytes.");

std::int32_t FBlackboardBenchmarkBaseline::Read(const std::byte* const Slot) noexcept
{
	std::int32_t Value = 0;
	std::memcpy(&Value, Slot, sizeof(Value));
	return Value;
}

void FBlackboardBenchmarkBaseline::Write(std::byte* const Slot, const std::int32_t Value) noexcept
{
	std::memcpy(Slot, &Value, sizeof(Value));
}
}
