#pragma once

#include "BeliefRetainedEvidence.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <span>

namespace Nexus::Beliefs
{
class FBeliefEvidenceIndex final
{
public:
	[[nodiscard]] static std::size_t EntryCount(std::size_t Capacity) noexcept;
	[[nodiscard]] bool TryPrepare(std::size_t Capacity) noexcept;
	void Rebuild(std::span<const FBeliefRetainedEvidence> Rows, std::size_t BatchSize) noexcept;
	void Insert(std::span<const FBeliefRetainedEvidence> Rows, std::size_t Index) noexcept;
	[[nodiscard]] const FBeliefRetainedEvidence* Find(std::span<const FBeliefRetainedEvidence> Rows,
		const FBeliefRetainedEvidence& Query, bool bVisual) const noexcept;

private:
	[[nodiscard]] static bool Matches(
		const FBeliefRetainedEvidence& A, const FBeliefRetainedEvidence& B, bool bVisual) noexcept;
	[[nodiscard]] static std::size_t Hash(const FBeliefRetainedEvidence& Row, bool bVisual) noexcept;
	[[nodiscard]] static std::size_t FindBucket(std::span<const std::uint32_t> Table,
		std::span<const FBeliefRetainedEvidence> Rows, const FBeliefRetainedEvidence& Query, bool bVisual) noexcept;
	[[nodiscard]] std::span<std::uint32_t> Table(bool bVisual) noexcept;
	[[nodiscard]] std::span<const std::uint32_t> Table(bool bVisual) const noexcept;

	RuntimeSupport::FBuffer<std::uint32_t> Entries;
	std::size_t ActiveBuckets = 0;
};
}
