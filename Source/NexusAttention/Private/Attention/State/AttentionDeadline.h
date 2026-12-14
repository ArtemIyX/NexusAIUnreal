#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionLatency;

class FAttentionDeadline
{
public:
	[[nodiscard]] static FAttentionTimeUs CalculateDelay(const FAttentionLatency& Limits, double Factor) noexcept;
	[[nodiscard]] static bool TryAdd(
		FAttentionTimeUs DelayUs, FAttentionTimeUs ArrivalUs, FAttentionTimeUs& ReadyUs) noexcept;
};
}
