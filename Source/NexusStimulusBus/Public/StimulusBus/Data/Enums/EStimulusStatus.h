#pragma once

#include <cstdint>

namespace Nexus::StimulusBus
{
enum class EStimulusStatus : std::uint8_t
{
	Ok,
	UnknownCategory,
	InvalidInput,
	LaneFull,
	CandidateLimit,
	DuplicateKey,
	WrongState,
	InvalidConfig,
	AllocationFailure,
	UnsupportedPlatform,
	RingFull,
	Empty,
	LeaseActive,
	AmbientLimit,
	AmbientReconciliationRequired,
	ActiveGroupsFull,
	PendingOutputsFull,
};
}
