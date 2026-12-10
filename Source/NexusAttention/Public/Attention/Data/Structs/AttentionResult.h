#pragma once

#include "Attention/Data/Enums/AttentionStatus.h"
#include "Attention/Data/Structs/AttentionLaneStats.h"

namespace Nexus::Attention
{
struct FAttentionResult
{
	EAttentionStatus Status = EAttentionStatus::Unprepared;
	std::size_t InboxDropped = 0;
	FAttentionLaneStats Reflex{};
	FAttentionLaneStats Cognitive{};

	[[nodiscard]] bool operator==(const FAttentionResult&) const noexcept = default;
};
}
