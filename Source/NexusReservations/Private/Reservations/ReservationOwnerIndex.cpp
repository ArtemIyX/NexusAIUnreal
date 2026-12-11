#include "ReservationOwnerIndex.h"

#include "ReservationOwnerSimd.h"

#include <bit>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <cstdint>

namespace Nexus::Reservations
{
std::size_t FReservationOwnerIndex::BucketCount(const std::size_t OwnerCount) noexcept
{
	// Keep the maximum load at one half. Owner counts admitted here fit in a reservation slot index.
	constexpr std::size_t OwnersPerBucket = FReservationOwnerBucket::Width / 2;
	const std::size_t Needed = OwnerCount / OwnersPerBucket + (OwnerCount % OwnersPerBucket != 0);
	return OwnerCount == 0 ? 0 : std::bit_ceil(Needed);
}

bool FReservationOwnerIndex::IsSupported(const EReservationOwnerLookup Mode) noexcept
{
	switch (Mode)
	{
		case EReservationOwnerLookup::Auto:
		case EReservationOwnerLookup::Linear:
		case EReservationOwnerLookup::IndexedScalar:
			return true;
		case EReservationOwnerLookup::Avx2:
			return FReservationOwnerSimd::HasAvx2();
		case EReservationOwnerLookup::Avx512:
			return FReservationOwnerSimd::HasAvx512();
	}
	return false;
}

FReservationOwnerIndex::FMatch FReservationOwnerIndex::SelectMatcher(const EReservationOwnerLookup Mode) noexcept
{
	switch (Mode)
	{
		case EReservationOwnerLookup::Avx2:
			return &FReservationOwnerSimd::MatchAvx2;
		case EReservationOwnerLookup::Avx512:
			return &FReservationOwnerSimd::MatchAvx512;
		case EReservationOwnerLookup::Auto:
			if (FReservationOwnerSimd::HasAvx512())
			{
				return &FReservationOwnerSimd::MatchAvx512;
			}
			if (FReservationOwnerSimd::HasAvx2())
			{
				return &FReservationOwnerSimd::MatchAvx2;
			}
			return &FReservationOwnerIndex::MatchScalar;
		case EReservationOwnerLookup::IndexedScalar:
			return &FReservationOwnerIndex::MatchScalar;
		case EReservationOwnerLookup::Linear:
			return nullptr;
	}
	return nullptr;
}

void FReservationOwnerIndex::Build(
	const std::span<FReservationOwnerBucket> Buckets, const std::span<const FReservationOwner> Owners) noexcept
{
	NEXUS_CHECKF(Buckets.size() == BucketCount(Owners.size()), "Reservation owner table has an invalid bucket count");
	for (FReservationOwnerBucket& Bucket : Buckets)
	{
		Bucket.Ids.fill(0);
		Bucket.Count = 0;
	}
	const std::size_t Mask = Buckets.size() - 1;
	for (const FReservationOwner& Owner : Owners)
	{
		std::size_t Index = Hash(Owner) & Mask;
		for (;;)
		{
			FReservationOwnerBucket& Bucket = Buckets[Index];
			if (MatchScalar(Bucket, Owner))
			{
				break;
			}
			if (Bucket.Count < FReservationOwnerBucket::Width)
			{
				Bucket.Ids[Bucket.Count] = Owner.Id;
				Bucket.Generations[Bucket.Count] = Owner.Generation;
				++Bucket.Count;
				break;
			}
			Index = (Index + 1) & Mask;
		}
	}
}

bool FReservationOwnerIndex::Contains(
	const std::span<const FReservationOwnerBucket> Buckets, const FReservationOwner& Owner, const FMatch Match) noexcept
{
	NEXUS_CHECKF(!Buckets.empty() && Match != nullptr, "Reservation owner index requires a matching entry");
	const std::size_t Mask = Buckets.size() - 1;
	std::size_t Index = Hash(Owner) & Mask;
	for (;;)
	{
		const FReservationOwnerBucket& Bucket = Buckets[Index];
		if (Bucket.Count == 0)
		{
			return false;
		}
		if (Match(Bucket, Owner))
		{
			return true;
		}
		if (Bucket.Count < FReservationOwnerBucket::Width)
		{
			return false;
		}
		Index = (Index + 1) & Mask;
	}
}

std::size_t FReservationOwnerIndex::Hash(const FReservationOwner& Owner) noexcept
{
	constexpr std::uint64_t GenerationMix = 0x9E3779B97F4A7C15ULL;
	constexpr std::uint64_t Mix = 0xD6E8FEB86659FD93ULL;
	constexpr unsigned HalfBits = 32;
	std::uint64_t Bits = Owner.Id ^ (static_cast<std::uint64_t>(Owner.Generation) * GenerationMix);
	Bits = (Bits ^ (Bits >> HalfBits)) * Mix;
	Bits = (Bits ^ (Bits >> HalfBits)) * Mix;
	return static_cast<std::size_t>(Bits ^ (Bits >> HalfBits));
}

bool FReservationOwnerIndex::MatchScalar(const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept
{
	for (std::size_t Lane = 0; Lane < Bucket.Count; ++Lane)
	{
		if (Bucket.Ids[Lane] == Owner.Id && Bucket.Generations[Lane] == Owner.Generation)
		{
			return true;
		}
	}
	return false;
}
}
