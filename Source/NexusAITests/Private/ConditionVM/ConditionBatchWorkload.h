#pragma once

#include <cstdint>

namespace Nexus::ConditionVM::Tests
{
enum class EConditionBatchWorkload : std::uint8_t
{
	LiteralBool,
	BlackboardBool,
	BlackboardFloat,
	ShortCircuit,
};
}
