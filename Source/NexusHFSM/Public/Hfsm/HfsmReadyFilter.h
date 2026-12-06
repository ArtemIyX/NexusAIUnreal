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
	[[nodiscard]] static NEXUSHFSM_API std::optional<FHfsmReadyMask> GetReadyMask(
		const FHfsmReadinessBatch& Batch) noexcept;

private:
	[[nodiscard]] static FHfsmReadyMask MatchEvents(const FHfsmReadinessBatch& Batch) noexcept;
};
}
