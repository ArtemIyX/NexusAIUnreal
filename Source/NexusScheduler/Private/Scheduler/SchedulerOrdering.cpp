#include "SchedulerOrdering.h"

#include <algorithm>
#include <iterator>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Scheduler
{
bool FSchedulerOrdering::IdLess(const FSchedulerIdOrder& First, const FSchedulerIdOrder& Second) noexcept
{
	return First.WorkId < Second.WorkId;
}

bool FSchedulerOrdering::CandidateLess(const FSchedulerCandidate& First, const FSchedulerCandidate& Second) noexcept
{
	const std::uint32_t FirstGroup = First.ReadGroup();
	const std::uint32_t SecondGroup = Second.ReadGroup();
	if (FirstGroup != SecondGroup)
	{
		return FirstGroup < SecondGroup;
	}
	if (First.AgedSince != Second.AgedSince)
	{
		return First.AgedSince < Second.AgedSince;
	}
	if (First.PackedRank != Second.PackedRank)
	{
		return First.PackedRank < Second.PackedRank;
	}
	return First.WorkId < Second.WorkId;
}

bool FSchedulerOrdering::IsProtected(const FSchedulerCandidate& Candidate) noexcept
{
	return Candidate.ReadGroup() == FSchedulerCandidate::ProtectedGroup;
}

bool FSchedulerOrdering::IsAged(const FSchedulerCandidate& Candidate) noexcept
{
	return Candidate.ReadGroup() == FSchedulerCandidate::AgedGroup;
}

std::uint64_t FSchedulerOrdering::IdKey(const FSchedulerIdOrder& Item) noexcept
{
	return Item.WorkId;
}

std::uint64_t FSchedulerOrdering::AgeKey(const FSchedulerCandidate& Item) noexcept
{
	return Item.AgedSince;
}

std::uint64_t FSchedulerOrdering::PriorityKey(const FSchedulerCandidate& Item) noexcept
{
	return Item.ReadClassPriority();
}

std::uint64_t FSchedulerOrdering::MedianKey(
	const std::uint64_t First, const std::uint64_t Middle, const std::uint64_t Last) noexcept
{
	return (std::max)((std::min)(First, Middle), (std::min)((std::max)(First, Middle), Last));
}

void FSchedulerOrdering::SortIds(
	const std::span<FSchedulerIdOrder> Order, RuntimeSupport::FBuffer<FSchedulerIdOrder>& Scratch, const ESchedulerBackend Backend)
{
	if (Order.size() < SimdSortMin || Backend == ESchedulerBackend::ScalarFast)
	{
		std::ranges::sort(Order, FSchedulerOrdering::IdLess);
		return;
	}
	Scratch.resize(Order.size());
	FSchedulerOrdering::PartitionSort<FSchedulerIdOrder, FSchedulerOrdering::IdLess, FSchedulerOrdering::IdKey>(
		Order, Scratch, Backend, MaxPartitionDepth);
}

void FSchedulerOrdering::SortCandidates(const std::span<FSchedulerCandidate> Candidates,
	RuntimeSupport::FBuffer<FSchedulerCandidate>& Scratch, const ESchedulerBackend Backend)
{
	if (Candidates.size() < SimdSortMin || Backend == ESchedulerBackend::ScalarFast)
	{
		std::ranges::sort(Candidates, FSchedulerOrdering::CandidateLess);
		return;
	}

	const std::span<FSchedulerCandidate>::iterator ProtectedEnd =
		std::partition(Candidates.begin(), Candidates.end(), FSchedulerOrdering::IsProtected);
	const std::span<FSchedulerCandidate>::iterator AgedEnd =
		std::partition(ProtectedEnd, Candidates.end(), FSchedulerOrdering::IsAged);
	Scratch.resize(Candidates.size());
	FSchedulerOrdering::PartitionSort<FSchedulerCandidate, FSchedulerOrdering::CandidateLess,
		FSchedulerOrdering::PriorityKey>(
		std::span{Candidates.begin(), ProtectedEnd}, Scratch, Backend, MaxPartitionDepth);
	FSchedulerOrdering::PartitionSort<FSchedulerCandidate, FSchedulerOrdering::CandidateLess,
		FSchedulerOrdering::AgeKey>(std::span{ProtectedEnd, AgedEnd}, Scratch, Backend, MaxPartitionDepth);
	FSchedulerOrdering::PartitionSort<FSchedulerCandidate, FSchedulerOrdering::CandidateLess,
		FSchedulerOrdering::PriorityKey>(std::span{AgedEnd, Candidates.end()}, Scratch, Backend, MaxPartitionDepth);
}

template <typename T, bool (*Less)(const T&, const T&) noexcept, std::uint64_t (*Key)(const T&) noexcept>
void FSchedulerOrdering::PartitionSort(
	const std::span<T> Items, const std::span<T> Scratch, const ESchedulerBackend Backend, const unsigned Depth)
{
	if (Items.size() < SimdSortMin || Depth == 0)
	{
		std::ranges::sort(Items, Less);
		return;
	}

	// Only partition on a leading key. Complete comparisons resolve all ties at the leaves.
	const std::uint64_t Pivot =
		FSchedulerOrdering::MedianKey(Key(Items.front()), Key(Items[Items.size() / 2]), Key(Items.back()));
	const std::size_t Left = FSchedulerOrdering::PartitionByKey<T, Key>(Items, Scratch, Backend, Pivot);
	if (Left == 0 || Left == Items.size())
	{
		std::ranges::sort(Items, Less);
		return;
	}
	std::ranges::copy(Scratch.first(Items.size()), Items.begin());
	FSchedulerOrdering::PartitionSort<T, Less, Key>(Items.first(Left), Scratch, Backend, Depth - 1);
	FSchedulerOrdering::PartitionSort<T, Less, Key>(Items.subspan(Left), Scratch, Backend, Depth - 1);
}

template <typename T, std::uint64_t (*Key)(const T&) noexcept>
std::size_t FSchedulerOrdering::PartitionByKey(const std::span<const T> Items, const std::span<T> Scratch,
	const ESchedulerBackend Backend, const std::uint64_t Pivot)
{
	const FSchedulerSimd::FLessMask Classify = FSchedulerSimd::SelectLess(Backend);
	const FSchedulerCount Width = FSchedulerSimd::LaneCount(Backend);
	std::size_t Read = 0;
	std::size_t Left = 0;
	std::size_t Right = Items.size();
	if (Classify != nullptr)
	{
		for (; Read + Width <= Items.size(); Read += Width)
		{
			FSchedulerLaneValues Keys;
			for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
			{
				Keys[Lane] = Key(Items[Read + Lane]);
			}
			const FSchedulerLaneMask Mask = Classify(Keys, Pivot);
			for (FSchedulerCount Lane = 0; Lane < Width; ++Lane)
			{
				const std::size_t Write = (Mask & (1U << Lane)) != 0 ? Left++ : --Right;
				Scratch[Write] = Items[Read + Lane];
			}
		}
	}
	for (; Read < Items.size(); ++Read)
	{
		const std::size_t Write = Key(Items[Read]) < Pivot ? Left++ : --Right;
		Scratch[Write] = Items[Read];
	}
	return Left;
}
}
