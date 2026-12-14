#pragma once

#include "Attention/Data/Structs/AttentionCue.h"

namespace Nexus::Attention::Tests
{
struct FAttentionHearingEstimate
{
	FAttentionCueKey Key;
	FAttentionCategoryId Category = 0;
	double ExplanationFactor = 1.0;
	std::optional<FAttentionDirection> Direction;
	std::optional<FAttentionDistance> Distance;
};
}
