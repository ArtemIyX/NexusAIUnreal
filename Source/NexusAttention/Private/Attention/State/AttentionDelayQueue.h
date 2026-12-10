#pragma once

#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionLaneStats.h"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <span>
#include <vector>

namespace Nexus::Attention
{
class FAttentionDelayQueue
{
public:
	using FIndex = std::vector<std::size_t>;
	// The 2- and 16-entry lanes use the scan. Replacement-heavy 64-entry lanes benefit from indexing.
	static constexpr std::size_t MinIndexedCapacity = 64;

	template <typename FEntry>
	static void Insert(std::vector<FEntry>& Queue, const std::size_t Capacity, const FEntry& Entry,
		FAttentionLaneStats& Stats, FIndex* const Index = nullptr) noexcept
	{
		if (Queue.size() < Capacity)
		{
			Queue.push_back(Entry);
			return;
		}
		if (Index != nullptr && Capacity >= MinIndexedCapacity && Index->capacity() >= Capacity)
		{
			InsertIndexed(Queue, Entry, Stats, *Index);
			return;
		}
		const typename std::vector<FEntry>::iterator Weakest =
			std::max_element(Queue.begin(), Queue.end(), IsHigherPriority<FEntry>);
		if (Weakest != Queue.end() && IsHigherPriority(Entry, *Weakest))
		{
			*Weakest = Entry;
			++Stats.Replaced;
			return;
		}
		++Stats.Dropped;
	}

	template <typename FEntry>
	[[nodiscard]] static std::size_t CountDue(const std::vector<FEntry>& Queue, const FAttentionTimeUs NowUs) noexcept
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
	static void Release(std::vector<FEntry>& Queue, const std::span<FEntry> Output, const std::size_t Count) noexcept
	{
		if (Count == 0)
		{
			return;
		}
		std::sort(Queue.begin(), Queue.end(), IsDueBefore<FEntry>);
		std::copy_n(Queue.begin(), Count, Output.begin());
		Queue.erase(Queue.begin(), Queue.begin() + static_cast<std::ptrdiff_t>(Count));
	}

private:
	template <typename FEntry> class FIndexOrder
	{
	public:
		explicit FIndexOrder(const std::vector<FEntry>& InQueue) noexcept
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
		const std::vector<FEntry>& Queue;
	};

	template <typename FEntry>
	static void InsertIndexed(
		std::vector<FEntry>& Queue, const FEntry& Entry, FAttentionLaneStats& Stats, FIndex& Index) noexcept
	{
		const FIndexOrder<FEntry> Order(Queue);
		if (Index.empty())
		{
			Index.resize(Queue.size());
			std::iota(Index.begin(), Index.end(), std::size_t{0});
			std::make_heap(Index.begin(), Index.end(), Order);
		}
		const std::size_t Weakest = Index.front();
		if (!IsHigherPriority(Entry, Queue[Weakest]))
		{
			++Stats.Dropped;
			return;
		}
		std::pop_heap(Index.begin(), Index.end(), Order);
		Queue[Weakest] = Entry;
		std::push_heap(Index.begin(), Index.end(), Order);
		++Stats.Replaced;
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
