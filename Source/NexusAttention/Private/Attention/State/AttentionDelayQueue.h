#pragma once

#include "Attention/Data/AttentionTypes.h"
#include "Attention/Data/Structs/AttentionLaneStats.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace Nexus::Attention
{
class FAttentionDelayQueue
{
public:
	template <typename FEntry>
	static void Insert(std::vector<FEntry>& Queue, const std::size_t Capacity, const FEntry& Entry,
		FAttentionLaneStats& Stats) noexcept
	{
		if (Queue.size() < Capacity)
		{
			Queue.push_back(Entry);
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
