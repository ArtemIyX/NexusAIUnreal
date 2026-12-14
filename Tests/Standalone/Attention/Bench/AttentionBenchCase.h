#pragma once

#include "AttentionBenchWorkload.h"

#include <cstddef>

namespace Nexus::Attention::Tests
{
struct FAttentionBenchCase
{
	const char* Name = nullptr;
	EAttentionBenchWorkload Workload = EAttentionBenchWorkload::IdleDiffuse;
	std::size_t NearCount = 0;
	std::size_t FarCount = 0;
	std::size_t CueCount = 0;
	std::size_t LaneCapacity = 0;
	bool bIsReplacementPressure = false;
};
}
