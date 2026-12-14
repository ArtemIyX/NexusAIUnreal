#pragma once

#include <cstdint>

namespace Nexus::Attention
{
enum class EAttentionStatus : std::uint8_t
{
	Ok,
	Unprepared,
	InvalidProfile,
	InvalidConfig,
	StaleBinding,
	ClockRegression,
	DuplicateTick,
	IngressCapacity,
	OutputCapacity,
	OutputOverlap,
	InvalidSnapshot,
	InvalidCue,
	UnknownCategory,
	DuplicateCue,
	TimeOverflow,
	AllocationFailure,
};
}
