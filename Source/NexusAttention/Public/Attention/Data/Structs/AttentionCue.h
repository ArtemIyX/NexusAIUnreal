#pragma once

#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionCueKey.h"
#include "Attention/Data/Structs/AttentionDirection.h"
#include "Attention/Data/Structs/AttentionDistance.h"

#include <optional>

namespace Nexus::Attention
{
struct FAttentionCue
{
	FAttentionCueKey Key;
	FAttentionCategoryId Category = 0;
	FAttentionTimeUs ArrivalUs = 0;
	double SnrDb = 0.0;
	// Supplied from a frozen belief snapshot. One means unexplained.
	double ExplanationFactor = 1.0;
	std::optional<FAttentionDirection> Direction;
	std::optional<FAttentionDistance> Distance;
};
}
