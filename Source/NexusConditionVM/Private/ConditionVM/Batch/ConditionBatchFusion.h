#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionBatchFusion : std::uint8_t
{
	None,
	BoolLoadLogic,
	BoolPairLogic,
	BoolPairCompare,
	Int32PairCompare,
	Float32PairCompare,
};
}
