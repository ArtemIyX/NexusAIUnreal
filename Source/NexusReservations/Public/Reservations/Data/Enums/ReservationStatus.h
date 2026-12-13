#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationStatus : std::uint8_t
{
	Success,
	Acquired,
	AlreadyOwned,
	UnknownResource,
	InvalidInput,
	Full,
	StaleHandle,
	WrongOwner,
	Expired,
	Contention,
	ScratchExhausted,
	GenerationExhausted,
	WrongPhase,
	NotInitialized,
	UnsupportedConfiguration,
	InsufficientOutput,
	ByteCapacity,
	AllocationFailure,
};
} // namespace Nexus::Reservations
