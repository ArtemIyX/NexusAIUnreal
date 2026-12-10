#pragma once

#include "Attention/Data/AttentionTypes.h"

namespace Nexus::Attention
{
struct FAttentionLatency
{
	FAttentionTimeUs MinUs = 0;
	FAttentionTimeUs MaxUs = 0;
};
}
