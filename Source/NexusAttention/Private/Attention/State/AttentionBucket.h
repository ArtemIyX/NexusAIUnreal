#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionBucket
{
	FAttentionTimeUs LastStimulationUs = 0;
	FAttentionHabituation Level = 0;
};
}
