#pragma once

#include "../AttentionInsights.h"
#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionLaneStats.h"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <span>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Attention
{
class FAttentionDelayQueue
{
public:
	using FIndex = RuntimeSupport::FBuffer<std::size_t>;
	// The 2- and 16-entry lanes use the scan. Replacement-heavy 64-entry lanes benefit from indexing.
	static constexpr std::size_t MinIndexedCapacity = 64;

	template <typename FEntry>
	static void Insert(RuntimeSupport::FBuffer<FEntry>& Queue, const std::size_t Capacity, const FEntry& Entry,
		FAttentionLaneStats& Stats, FIndex* const Index = nullptr) noexcept
	{
		if (Queue.size() < Capacity)
		{
			Queue.push_back(Entry);
			return;
		}
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueFullOffer);
		if (Index != nullptr && Capacity >= MinIndexedCapacity && Index->capacity() >= Capacity)
		{
			InsertIndexed(Queue, Entry, Stats, *Index);
			return;
		}
		typename RuntimeSupport::FBuffer<FEntry>::iterator Weakest;
		bool bShouldReplace;
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueCheckLinear);
			Weakest = std::max_element(Queue.begin(), Queue.end(), IsHigherPriority<FEntry>);
			bShouldReplace = Weakest != Queue.end() && IsHigherPriority(Entry, *Weakest);
		}
		if (bShouldReplace)
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueReplaceLinear);
			*Weakest = Entry;
			++Stats.Replaced;
			return;
		}
		++Stats.Dropped;
	}

	template <typename FEntry>
	[[nodiscard]] static std::size_t CountDue(
		const RuntimeSupport::FBuffer<FEntry>& Queue, const FAttentionTimeUs NowUs) noexcept
	{
		std::size_t Count = 0;
		for (const FEntry& Entry : Queue)
		{
			if (Entry.ReadyUs <= NowUs)
			{
				++Count;
			}
		}
		return Count;
	}

	template <typename FEntry>
	static void Release(RuntimeSupport::FBuffer<FEntry>& Queue, const std::span<FEntry> Output, const std::size_t Count,
		FIndex* const Index = nullptr) noexcept
	{
		if (Count == 0)
		{
			return;
		}
		std::sort(Queue.begin(), Queue.end(), IsDueBefore<FEntry>);
		std::copy_n(Queue.begin(), Count, Output.begin());
		Queue.erase(Queue.begin(), Queue.begin() + static_cast<std::ptrdiff_t>(Count));
		if (Index != nullptr)
		{
			// A sort and erase changes physical slot identities. The next full offer rebuilds the index.
			Index->clear();
		}
	}

private:
	template <typename FEntry> class FIndexOrder
	{
	public:
		explicit FIndexOrder(const RuntimeSupport::FBuffer<FEntry>& InQueue) noexcept
			: Queue(InQueue)
		{
		}

		[[nodiscard]] bool operator()(const std::size_t Left, const std::size_t Right) const noexcept
		{
			if (IsHigherPriority(Queue[Left], Queue[Right]))
			{
				return true;
			}
			// A linear weakest scan chooses the lowest slot on an exact tie.
			return Left > Right && !IsHigherPriority(Queue[Right], Queue[Left]);
		}

	private:
		const RuntimeSupport::FBuffer<FEntry>& Queue;
	};

	template <typename FEntry>
	static void InsertIndexed(
		RuntimeSupport::FBuffer<FEntry>& Queue, const FEntry& Entry, FAttentionLaneStats& Stats, FIndex& Index) noexcept
	{
		const FIndexOrder<FEntry> Order(Queue);
		if (Index.empty())
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueBuildIndex);
			Index.resize(Queue.size());
			std::iota(Index.begin(), Index.end(), std::size_t{0});
			std::make_heap(Index.begin(), Index.end(), Order);
		}
		const std::size_t Weakest = Index.front();
		{
			NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueCheckIndexed);
			if (!IsHigherPriority(Entry, Queue[Weakest]))
			{
				++Stats.Dropped;
				return;
			}
		}
		NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_QueueReplaceIndexed);
		Queue[Weakest] = Entry;
		SiftRootDown(Index, Weakest, Order);
		++Stats.Replaced;
	}

	template <typename FEntry>
	static void SiftRootDown(FIndex& Index, const std::size_t ReplacedSlot, const FIndexOrder<FEntry>& Order) noexcept
	{
		// The root now refers to a stronger entry. Only its path toward the leaves can be out of order.
		const std::size_t Size = Index.size();
		std::size_t Parent = 0;
		while (Parent < Size / 2)
		{
			std::size_t WeakerChild = Parent * 2 + 1;
			const std::size_t Right = WeakerChild + 1;
			if (Right < Size && Order(Index[WeakerChild], Index[Right]))
			{
				WeakerChild = Right;
			}
			if (!Order(ReplacedSlot, Index[WeakerChild]))
			{
				break;
			}
			Index[Parent] = Index[WeakerChild];
			Parent = WeakerChild;
		}
		Index[Parent] = ReplacedSlot;
	}

	template <typename FEntry>
	[[nodiscard]] static bool IsHigherPriority(const FEntry& Left, const FEntry& Right) noexcept
	{
		if (Left.Salience != Right.Salience)
		{
			return Left.Salience > Right.Salience;
		}
		if (Left.ArrivalUs != Right.ArrivalUs)
		{
			return Left.ArrivalUs < Right.ArrivalUs;
		}
		return Left.Cue < Right.Cue;
	}

	template <typename FEntry> [[nodiscard]] static bool IsDueBefore(const FEntry& Left, const FEntry& Right) noexcept
	{
		return Left.ReadyUs != Right.ReadyUs ? Left.ReadyUs < Right.ReadyUs : Left.Cue < Right.Cue;
	}
};
}
