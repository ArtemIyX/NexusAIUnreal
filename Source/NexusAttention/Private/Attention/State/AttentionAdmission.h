#pragma once

#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionScore.h"

#include <cstddef>
#include <limits>

namespace Nexus::Attention
{
struct FAttentionCue;

struct FAttentionAdmission
{
	static constexpr std::size_t NoBucket = (std::numeric_limits<std::size_t>::max)();

	const FAttentionCue* Cue = nullptr;
	FAttentionScore Score;
	std::size_t Bucket = NoBucket;
	FAttentionHabituation Increment = 0;
	FAttentionTimeUs ReflexReadyUs = 0;
	FAttentionTimeUs CognitiveReadyUs = 0;
};
}
