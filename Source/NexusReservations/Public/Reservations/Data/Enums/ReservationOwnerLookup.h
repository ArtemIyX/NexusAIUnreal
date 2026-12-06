#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationOwnerLookup : std::uint8_t
{
	Auto,
	Linear,
	IndexedScalar,
	Avx2,
	Avx512,
};
}
