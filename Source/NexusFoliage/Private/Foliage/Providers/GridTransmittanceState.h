#pragma once

#include "Foliage/GridTransmittancePort.h"
#include "Providers/GridTransmittanceBatch.h"
#include <vector>

namespace Nexus::Foliage
{
class FGridTransmittanceState
{
public:
	[[nodiscard]] bool Resize(const FGridTransmittanceConfig& Settings);
	[[nodiscard]] std::size_t Find(FFoliageSequence Ticket) const noexcept;
	[[nodiscard]] bool CanRetain(const FFoliageSnapshot& NewSnapshot, std::size_t& Revisions) const noexcept;
	[[nodiscard]] bool AreQueriesValid(std::span<const FTransmittanceQuery> Queries) noexcept;
	void Execute(std::size_t Slot, std::span<const FTransmittanceQuery> Queries) noexcept;
	static void SaturatingAdd(std::uint64_t& Total, std::uint64_t Value) noexcept;

	FGridTransmittanceConfig Config{};
	FGridTransmittanceStats Stats{};
	std::shared_ptr<const FFoliageSnapshot> Current{};
	std::vector<FGridTransmittanceBatch> Batches{};
	std::vector<FTransmittanceResult> Results{};
	std::vector<FFoliageSequence> SequenceScratch{};

private:
	[[nodiscard]] bool HasPriorLease(std::size_t Index) const noexcept;
	[[nodiscard]] static FFoliageWork ClampBudget(const FFoliageWork& Query, const FFoliageWork& Remaining) noexcept;
	static void ConsumeBudget(FFoliageWork& Budget, const FFoliageWork& Completed) noexcept;
	void Record(const FTransmittanceResult& Result) noexcept;
};
}
