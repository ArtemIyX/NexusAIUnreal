#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
using FReservationKind = std::uint16_t;
using FReservationId = std::uint64_t;
using FReservationOwnerId = std::uint64_t;
using FReservationIncarnation = std::uint64_t;
using FReservationPhase = std::uint64_t;
using FReservationTick = std::uint64_t;
using FReservationGeneration = std::uint32_t;
using FReservationResourceIndex = std::uint32_t;
using FReservationSlotIndex = std::uint32_t;
using FReservationWorkerIndex = std::uint32_t;
using FReservationPriority = std::int32_t;
}
