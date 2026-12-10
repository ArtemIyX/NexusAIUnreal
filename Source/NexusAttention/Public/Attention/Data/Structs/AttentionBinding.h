#pragma once

#include "Attention/Data/Structs/AttentionListenerKey.h"

namespace Nexus::Attention
{
struct FAttentionBinding
{
	FAttentionListenerKey Listener;
	FAttentionRevision ProfileRevision = 0;

	[[nodiscard]] bool operator==(const FAttentionBinding&) const noexcept = default;
};
}
