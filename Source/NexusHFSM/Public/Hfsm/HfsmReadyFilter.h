#pragma once

#include "Hfsm/Data/Structs/HfsmReadinessBatch.h"

#include <cstddef>
#include <limits>
#include <optional>

namespace Nexus::HFSM
{
class FHfsmReadyFilter
{
public:
	static constexpr std::size_t MaxAgents = std::numeric_limits<FHfsmReadyMask>::digits;

	// Use a stable scheduling snapshot for the batch. Results are indexed in input order.
	// Mismatched or oversized spans return no value. Bits past the end are ignored.
	// Uses AVX2 for supported x64 batches, with scalar handling for smaller batches and other CPUs.
	[[nodiscard]] static NEXUSHFSM_API std::optional<FHfsmReadyMask> GetReadyMask(
		const FHfsmReadinessBatch& Batch) noexcept;

private:
	[[nodiscard]] static FHfsmReadyMask MatchEventsScalar(const FHfsmReadinessBatch& Batch, std::size_t First) noexcept;
	[[nodiscard]] static FHfsmReadyMask MatchEventsAvx2(const FHfsmReadinessBatch& Batch) noexcept;
	[[nodiscard]] static bool DetectAvx2() noexcept;
};
}
