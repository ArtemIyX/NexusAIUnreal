#pragma once

#include "ReservationOwnerBucket.h"
#include "Reservations/Data/Enums/ReservationOwnerLookup.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

#include <cstddef>
#include <span>

namespace Nexus::Reservations
{
class FReservationOwnerIndex
{
public:
	using FMatch = bool (*)(const FReservationOwnerBucket&, const FReservationOwner&) noexcept;
	static constexpr std::size_t MinAutomaticOwners = 32;
	static constexpr std::size_t MinAutomaticSlots = 32;

	[[nodiscard]] static std::size_t BucketCount(std::size_t OwnerCount) noexcept;
	[[nodiscard]] static bool IsSupported(EReservationOwnerLookup Mode) noexcept;
	[[nodiscard]] static FMatch SelectMatcher(EReservationOwnerLookup Mode) noexcept;
	static void Build(std::span<FReservationOwnerBucket> Buckets, std::span<const FReservationOwner> Owners) noexcept;
	[[nodiscard]] static bool Contains(
		std::span<const FReservationOwnerBucket> Buckets, const FReservationOwner& Owner, FMatch Match) noexcept;

private:
	[[nodiscard]] static std::size_t Hash(const FReservationOwner& Owner) noexcept;
	[[nodiscard]] static bool MatchScalar(
		const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept;
};
}
