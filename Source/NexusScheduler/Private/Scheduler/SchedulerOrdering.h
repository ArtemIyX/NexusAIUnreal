#pragma once

#include "SchedulerCandidate.h"
#include "SchedulerIdOrder.h"
#include "SchedulerSimd.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Scheduler
{
class FSchedulerOrdering final
{
public:
	static void SortIds(std::span<FSchedulerIdOrder> Order, ESchedulerBackend Backend);
	static void SortCandidates(std::span<FSchedulerCandidate> Candidates, ESchedulerBackend Backend);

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
	[[nodiscard]] static std::uint64_t MedianKey(
		std::uint64_t First, std::uint64_t Middle, std::uint64_t Last) noexcept;

	template <typename T, bool (*Less)(const T&, const T&) noexcept, std::uint64_t (*Key)(const T&) noexcept>
	static void PartitionSort(std::span<T> Items, std::span<T> Scratch, ESchedulerBackend Backend, unsigned Depth);

	template <typename T, std::uint64_t (*Key)(const T&) noexcept>
	[[nodiscard]] static std::size_t PartitionByKey(
		std::span<const T> Items, std::span<T> Scratch, ESchedulerBackend Backend, std::uint64_t Pivot);
};
}
