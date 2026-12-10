#pragma once

#include "Attention/Data/Structs/AttentionListenerKey.h"

#include <cstddef>

namespace Nexus::Attention
{
struct FAttentionListenerConfig
{
	FAttentionListenerKey Listener;
	std::size_t InputCapacity = 64;
	std::size_t ReflexCapacity = 16;
	std::size_t CognitiveCapacity = 16;
};
}
