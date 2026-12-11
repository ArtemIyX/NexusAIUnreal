#include "BeliefEvidenceIndex.h"

#include <algorithm>
#include <bit>

namespace Nexus::Beliefs
{
std::size_t FBeliefEvidenceIndex::EntryCount(const std::size_t Capacity) noexcept
{
	return 2 * std::bit_ceil(2 * Capacity);
}

bool FBeliefEvidenceIndex::TryPrepare(const std::size_t Capacity) noexcept
{
	return Entries.TryResize(EntryCount(Capacity));
}

void FBeliefEvidenceIndex::Rebuild(
	const std::span<const FBeliefRetainedEvidence> Rows, const std::size_t BatchSize) noexcept
{
	constexpr std::size_t LinearSearchBudget = 128;
	ActiveBuckets = 0;
	if (Rows.size() * BatchSize < LinearSearchBudget)
	{
		return;
	}
	const std::size_t IndexedCapacity = (std::min)(Entries.size() / 4, Rows.size() + BatchSize);
	ActiveBuckets = std::bit_ceil(2 * IndexedCapacity);
	std::fill_n(Entries.data(), 2 * ActiveBuckets, 0);
	for (std::size_t Index = 0; Index < Rows.size(); ++Index)
	{
		Insert(Rows, Index);
	}
}

bool FBeliefEvidenceIndex::Matches(
	const FBeliefRetainedEvidence& A, const FBeliefRetainedEvidence& B, const bool bVisual) noexcept
{
	if (!bVisual)
	{
		return A.Key == B.Key;
	}
	return A.Key.Stream == B.Key.Stream && A.Key.Epoch == B.Key.Epoch && A.VisualSample == B.VisualSample;
}

std::size_t FBeliefEvidenceIndex::Hash(const FBeliefRetainedEvidence& Row, const bool bVisual) noexcept
{
	constexpr std::uint64_t Multiplier = 0x9e3779b97f4a7c15ULL;
	const std::uint64_t Sequence =
		bVisual ? Row.VisualSample.RaySequence ^ std::rotl(Row.VisualSample.Observation, 13) : Row.Key.Sequence;
	std::uint64_t Value = (Sequence ^ (Row.Key.Stream * Multiplier) ^ std::rotl(Row.Key.Epoch, 31)) * Multiplier;
	Value ^= Value >> 32;
	return static_cast<std::size_t>(Value);
}

std::size_t FBeliefEvidenceIndex::FindBucket(const std::span<const std::uint32_t> Buckets,
	const std::span<const FBeliefRetainedEvidence> Rows, const FBeliefRetainedEvidence& Query,
	const bool bVisual) noexcept
{
	const std::size_t Mask = Buckets.size() - 1;
	std::size_t Bucket = Hash(Query, bVisual) & Mask;
	while (Buckets[Bucket] != 0 && !Matches(Rows[Buckets[Bucket] - 1], Query, bVisual))
	{
		Bucket = (Bucket + 1) & Mask;
	}
	return Bucket;
}

std::span<std::uint32_t> FBeliefEvidenceIndex::Table(const bool bVisual) noexcept
{
	return {Entries.data() + (bVisual ? ActiveBuckets : 0), ActiveBuckets};
}

std::span<const std::uint32_t> FBeliefEvidenceIndex::Table(const bool bVisual) const noexcept
{
	return {Entries.data() + (bVisual ? ActiveBuckets : 0), ActiveBuckets};
}

void FBeliefEvidenceIndex::Insert(const std::span<const FBeliefRetainedEvidence> Rows, const std::size_t Index) noexcept
{
	if (ActiveBuckets == 0)
	{
		return;
	}
	const FBeliefRetainedEvidence& Row = Rows[Index];
	const std::uint32_t Entry = static_cast<std::uint32_t>(Index + 1);
	std::span<std::uint32_t> Keys = Table(false);
	Keys[FindBucket(Keys, Rows, Row, false)] = Entry;
	if (Row.VisualSample.Observation != 0)
	{
		std::span<std::uint32_t> Visual = Table(true);
		std::uint32_t& Slot = Visual[FindBucket(Visual, Rows, Row, true)];
		if (Slot == 0)
		{
			Slot = Entry;
		}
	}
}

const FBeliefRetainedEvidence* FBeliefEvidenceIndex::Find(const std::span<const FBeliefRetainedEvidence> Rows,
	const FBeliefRetainedEvidence& Query, const bool bVisual) const noexcept
{
	if (ActiveBuckets != 0)
	{
		const std::span<const std::uint32_t> Buckets = Table(bVisual);
		const std::uint32_t Entry = Buckets[FindBucket(Buckets, Rows, Query, bVisual)];
		return Entry == 0 ? nullptr : &Rows[Entry - 1];
	}
	for (const FBeliefRetainedEvidence& Row : Rows)
	{
		if (Matches(Row, Query, bVisual))
		{
			return &Row;
		}
	}
	return nullptr;
}
}
