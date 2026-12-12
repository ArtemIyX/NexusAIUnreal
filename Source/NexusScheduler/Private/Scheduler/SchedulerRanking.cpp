#include "SchedulerOrdering.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Scheduler
{
std::uint64_t FSchedulerOrdering::PriorityRankKey(const FSchedulerCandidate& Item) noexcept
{
	return static_cast<std::uint32_t>(Item.PackedRank);
}

std::uint64_t FSchedulerOrdering::ClassRankKey(const FSchedulerCandidate& Item) noexcept
{
	return Item.ReadClassPriority() >> FSchedulerCandidate::PriorityBits;
}

FSchedulerOrdering::FGroupSizes FSchedulerOrdering::SeparateCanonicalGroups(
	RuntimeSupport::FBuffer<FSchedulerCandidate>& Candidates, RuntimeSupport::FBuffer<FSchedulerCandidate>& Scratch)
{
	FGroupSizes Sizes{};
	for (const FSchedulerCandidate& Candidate : Candidates)
	{
		++Sizes[Candidate.ReadGroup()];
	}

	Scratch.resize(Candidates.size());
	if (Sizes[FSchedulerCandidate::ProtectedGroup] == Candidates.size()
		|| Sizes[FSchedulerCandidate::AgedGroup] == Candidates.size()
		|| Sizes[FSchedulerCandidate::RegularGroup] == Candidates.size())
	{
		return Sizes;
	}

	FGroupSizes Write{};
	for (std::size_t Group = 1; Group < Write.size(); ++Group)
	{
		Write[Group] = Write[Group - 1] + Sizes[Group - 1];
	}
	for (const FSchedulerCandidate& Candidate : Candidates)
	{
		Scratch[Write[Candidate.ReadGroup()]++] = Candidate;
	}
	Candidates.swap(Scratch);
	return Sizes;
}

void FSchedulerOrdering::RankGroup(
	const std::span<FSchedulerCandidate> Group, const std::span<FSchedulerCandidate> Scratch, const bool bHasAge)
{
	constexpr std::size_t RadixGroupMinimum = 64;
	if (Group.size() < RadixGroupMinimum)
	{
		std::ranges::sort(Group, FSchedulerOrdering::CandidateLess);
		return;
	}

	const std::span<FSchedulerCandidate> Workspace = Scratch.first(Group.size());
	// Stable passes leave work ID last, after descending priority, class and optional age.
	bool bIsInScratch = false;
	FSchedulerOrdering::RankByKey<FSchedulerOrdering::PriorityRankKey>(Group, Workspace, bIsInScratch);
	FSchedulerOrdering::RankByKey<FSchedulerOrdering::ClassRankKey>(Group, Workspace, bIsInScratch);
	if (bHasAge)
	{
		FSchedulerOrdering::RankByKey<FSchedulerOrdering::AgeKey>(Group, Workspace, bIsInScratch);
	}
	if (bIsInScratch)
	{
		std::ranges::copy(Workspace, Group.begin());
	}
}

template <std::uint64_t (*Key)(const FSchedulerCandidate&) noexcept>
void FSchedulerOrdering::RankByKey(
	const std::span<FSchedulerCandidate> Items, const std::span<FSchedulerCandidate> Scratch, bool& bIsInScratch)
{
	constexpr unsigned DigitBits = 8;
	constexpr std::uint64_t DigitMask = (1ULL << DigitBits) - 1;
	const std::span<const FSchedulerCandidate> Original = bIsInScratch ? Scratch : Items;
	std::uint64_t Lowest = Key(Original.front());
	std::uint64_t Highest = Lowest;
	for (const FSchedulerCandidate& Candidate : Original.subspan(1))
	{
		const std::uint64_t Value = Key(Candidate);
		Lowest = (std::min)(Lowest, Value);
		Highest = (std::max)(Highest, Value);
	}

	std::uint64_t VaryingBits = Highest - Lowest;
	if (VaryingBits > DigitMask)
	{
		for (const FSchedulerCandidate& Candidate : Original)
		{
			VaryingBits |= Key(Candidate) - Lowest;
		}
	}

	for (unsigned Shift = 0; VaryingBits != 0; Shift += DigitBits)
	{
		const bool bHasVaryingDigit = (VaryingBits & DigitMask) != 0;
		VaryingBits >>= DigitBits;
		if (!bHasVaryingDigit)
		{
			continue;
		}
		const std::span<const FSchedulerCandidate> Source = bIsInScratch ? Scratch : Items;
		const std::span<FSchedulerCandidate> Destination = bIsInScratch ? Items : Scratch;
		FSchedulerOrdering::RadixPass<Key>(Source, Destination, Lowest, Shift);
		bIsInScratch = !bIsInScratch;
	}
}

template <std::uint64_t (*Key)(const FSchedulerCandidate&) noexcept>
void FSchedulerOrdering::RadixPass(const std::span<const FSchedulerCandidate> Source,
	const std::span<FSchedulerCandidate> Destination, const std::uint64_t Lowest, const unsigned Shift)
{
	constexpr std::size_t Buckets = 256;
	constexpr std::uint64_t Mask = Buckets - 1;
	std::array<FSchedulerCount, Buckets> Write{};
	for (const FSchedulerCandidate& Candidate : Source)
	{
		const std::size_t Digit = static_cast<std::size_t>(((Key(Candidate) - Lowest) >> Shift) & Mask);
		++Write[Digit];
	}
	FSchedulerCount Offset = 0;
	for (FSchedulerCount& Position : Write)
	{
		const FSchedulerCount Count = Position;
		Position = Offset;
		Offset += Count;
	}
	for (const FSchedulerCandidate& Candidate : Source)
	{
		const std::size_t Digit = static_cast<std::size_t>(((Key(Candidate) - Lowest) >> Shift) & Mask);
		Destination[Write[Digit]++] = Candidate;
	}
}
}
