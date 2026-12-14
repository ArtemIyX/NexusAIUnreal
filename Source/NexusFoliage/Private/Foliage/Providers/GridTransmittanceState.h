#pragma once

#include "Foliage/GridTransmittancePort.h"
#include "Providers/GridTransmittanceBatch.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>

namespace Nexus::Foliage
{
class FGridTransmittanceState
{
public:
	[[nodiscard]] static bool Measure(const FGridTransmittanceConfig& Settings, FGridTransmittanceCapacity& Out) noexcept;
	[[nodiscard]] bool Resize(const FGridTransmittanceConfig& Settings) noexcept;
	[[nodiscard]] std::size_t Find(FFoliageSequence Ticket) const noexcept;
	[[nodiscard]] bool CanRetain(const FFoliageSnapshot& NewSnapshot, std::size_t& Revisions) const noexcept;
	[[nodiscard]] bool AreQueriesValid(std::span<const FTransmittanceQuery> Queries) noexcept;
	void Execute(std::size_t Slot, std::span<const FTransmittanceQuery> Queries) noexcept;
	static void SaturatingAdd(std::uint64_t& Total, std::uint64_t Value) noexcept;

	FGridTransmittanceConfig Config{};
	FGridTransmittanceStats Stats{};
	FFoliageSnapshotHandle Current{};
	RuntimeSupport::FBuffer<FGridTransmittanceBatch> Batches{};
	RuntimeSupport::FBuffer<FTransmittanceResult> Results{};
	RuntimeSupport::FBuffer<FFoliageSequence> SequenceScratch{};

private:
	[[nodiscard]] bool HasPriorLease(std::size_t Index) const noexcept;
	[[nodiscard]] static FFoliageWork ClampBudget(const FFoliageWork& Query, const FFoliageWork& Remaining) noexcept;
	static void ConsumeBudget(FFoliageWork& Budget, const FFoliageWork& Completed) noexcept;
	void Record(const FTransmittanceResult& Result) noexcept;
	[[nodiscard]] static std::size_t GetReuseSlot(const FTransmittanceQuery& Query) noexcept;
	[[nodiscard]] static bool MatchesQuery(const FTransmittanceQuery& A, const FTransmittanceQuery& B) noexcept;
	[[nodiscard]] static bool FitsBudget(const FFoliageWork& Work, const FFoliageWork& Budget) noexcept;
	static constexpr std::size_t ReuseSlots = 512;
	std::array<std::size_t, ReuseSlots> ReuseIndices;
};
}
