#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionLatency;

class FAttentionDeadline
{
public:
	[[nodiscard]] static bool TryCalculate(
		const FAttentionLatency& Limits, double Factor, FAttentionTimeUs ArrivalUs, FAttentionTimeUs& ReadyUs) noexcept;
};
}
