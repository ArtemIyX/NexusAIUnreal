#pragma once

#include "SchedulerCandidate.h"
#include "SchedulerIdOrder.h"
#include "SchedulerSimd.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Scheduler
{
class FSchedulerOrdering final
{
public:
	using FGroupSizes = std::array<std::size_t, FSchedulerCandidate::GroupCount>;
	static constexpr std::size_t CanonicalSortMinimum = 256;

	static void SortIds(
		std::span<FSchedulerIdOrder> Order, RuntimeSupport::FBuffer<FSchedulerIdOrder>& Scratch, ESchedulerBackend Backend);
	static void SortCandidates(std::span<FSchedulerCandidate> Candidates, RuntimeSupport::FBuffer<FSchedulerCandidate>& Scratch,
		ESchedulerBackend Backend);

	// Groups and ranks arrive in ascending work-ID order. RankGroup preserves that last tie-break.
	[[nodiscard]] static FGroupSizes SeparateCanonicalGroups(
		RuntimeSupport::FBuffer<FSchedulerCandidate>& Candidates, RuntimeSupport::FBuffer<FSchedulerCandidate>& Scratch);
	static void RankGroup(std::span<FSchedulerCandidate> Group, std::span<FSchedulerCandidate> Scratch, bool bHasAge);

private:
	static constexpr std::size_t SimdSortMin = 64;
	static constexpr unsigned MaxPartitionDepth = 16;

	[[nodiscard]] static bool IdLess(const FSchedulerIdOrder& First, const FSchedulerIdOrder& Second) noexcept;
	[[nodiscard]] static bool CandidateLess(
		const FSchedulerCandidate& First, const FSchedulerCandidate& Second) noexcept;
	[[nodiscard]] static bool IsProtected(const FSchedulerCandidate& Candidate) noexcept;
	[[nodiscard]] static bool IsAged(const FSchedulerCandidate& Candidate) noexcept;
	[[nodiscard]] static std::uint64_t IdKey(const FSchedulerIdOrder& Item) noexcept;
	[[nodiscard]] static std::uint64_t AgeKey(const FSchedulerCandidate& Item) noexcept;
	[[nodiscard]] static std::uint64_t PriorityKey(const FSchedulerCandidate& Item) noexcept;
	[[nodiscard]] static std::uint64_t PriorityRankKey(const FSchedulerCandidate& Item) noexcept;
	[[nodiscard]] static std::uint64_t ClassRankKey(const FSchedulerCandidate& Item) noexcept;
	[[nodiscard]] static std::uint64_t MedianKey(
		std::uint64_t First, std::uint64_t Middle, std::uint64_t Last) noexcept;

	template <std::uint64_t (*Key)(const FSchedulerCandidate&) noexcept>
	static void RankByKey(
		std::span<FSchedulerCandidate> Items, std::span<FSchedulerCandidate> Scratch, bool& bIsInScratch);

	template <std::uint64_t (*Key)(const FSchedulerCandidate&) noexcept>
	static void RadixPass(std::span<const FSchedulerCandidate> Source, std::span<FSchedulerCandidate> Destination,
		std::uint64_t Lowest, unsigned Shift);

	template <typename T, bool (*Less)(const T&, const T&) noexcept, std::uint64_t (*Key)(const T&) noexcept>
	static void PartitionSort(std::span<T> Items, std::span<T> Scratch, ESchedulerBackend Backend, unsigned Depth);

	template <typename T, std::uint64_t (*Key)(const T&) noexcept>
	[[nodiscard]] static std::size_t PartitionByKey(
		std::span<const T> Items, std::span<T> Scratch, ESchedulerBackend Backend, std::uint64_t Pivot);
};
}
