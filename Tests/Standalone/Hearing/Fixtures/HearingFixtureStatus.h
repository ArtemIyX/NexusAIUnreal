#pragma once

#include <cstdint>

namespace Nexus::Hearing::Tests
{
enum class EHearingFixtureStatus : std::uint8_t
{
	Ok,
	Empty,
	InvalidInput,
	SoundCap,
	PairCap,
	QueueCap,
	OutputTooSmall,
	BusFailure,
};
}
