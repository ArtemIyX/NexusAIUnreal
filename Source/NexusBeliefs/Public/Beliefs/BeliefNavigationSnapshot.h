#pragma once
#include "Beliefs/BeliefNavigation.h"
#include "Beliefs/BeliefStatus.h"
#include "Beliefs/BeliefsApi.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <array>

namespace Nexus::Beliefs
{
struct FBeliefNavigationKey
{
	std::uint64_t Id = 0, Revision = 0;
	bool operator==(const FBeliefNavigationKey&) const = default;
};
enum class EBeliefNavigationCellState : std::uint8_t { Unknown, Blocked, Walkable };
struct FBeliefNavigationCell
{
	FBeliefVector PositionM;
	// Publication-local cell indices, sorted and symmetric; never native polygon references.
	std::array<std::uint32_t, 4> Neighbours{};
	std::uint8_t Count = 0;
	EBeliefNavigationCellState State = EBeliefNavigationCellState::Unknown;
};
struct FBeliefNavigationInput
{
	FBeliefNavigationKey Key;
	std::uint32_t Width = 0, Height = 0;
	double OriginXM = 0, OriginYM = 0, SpacingM = 1.5;
	std::span<const FBeliefNavigationCell> Cells;
};
struct FBeliefNavigationLimits
{
	std::size_t MaxCells = 1024, MaxPreparedBytes = 256 * 1024, MaxCanonicalBytes = 64 * 1024;
	std::size_t MaxOptionalCacheBytes = 192 * 1024, MaxColdPeakBytes = 320 * 1024;
	bool operator==(const FBeliefNavigationLimits&) const = default;
};
// Prepare allocation count includes optional cache; Decode also allocates its input-cell scratch.
struct FBeliefNavigationCapacity
{
	std::size_t RequiredBytes = 0, OptionalCacheBytes = 0, ReservedBytes = 0, ColdPeakBytes = 0, AllocationCount = 0;
};
struct FBeliefNavigationStats
{
	std::uint32_t CellCount = 0, WalkableCells = 0, DirectedEdges = 0;
	// Conservative Decode scratch includes input cells and region parents; Prepare can use less.
	std::size_t ReservedBytes = 0, CanonicalBytes = 0, OptionalCacheBytes = 0, ColdScratchBytes = 0;
};
class FBeliefNavigationSnapshot;
using FBeliefNavigationLease = RuntimeSupport::TShared<const FBeliefNavigationSnapshot>;
inline constexpr std::uint16_t BeliefNavigationFormatVersion = 1;
class FBeliefNavigationSnapshot final : public IBeliefNavigation
{
	struct FConstructionToken { private: friend class FBeliefNavigationSnapshot; FConstructionToken() noexcept = default; };
public:
	explicit FBeliefNavigationSnapshot(FConstructionToken) noexcept {}
	NEXUSBELIEFS_API ~FBeliefNavigationSnapshot() override;
	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus Measure(const FBeliefNavigationInput&, const FBeliefNavigationLimits&, FBeliefNavigationCapacity&) noexcept;
	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus Prepare(const FBeliefNavigationInput&, const FBeliefNavigationLimits&, FBeliefNavigationLease&) noexcept;
	// Nonallocating header/count envelope; Decode also verifies every cell and canonical graph. Failure preserves output.
	// Capacity includes Decode's input-cell allocation in addition to the preparation allocation sites.
	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus MeasureCanonical(std::span<const std::byte>, const FBeliefNavigationLimits&, FBeliefNavigationCapacity&) noexcept;
	[[nodiscard]] static NEXUSBELIEFS_API EBeliefStatus Decode(std::span<const std::byte>, const FBeliefNavigationLimits&, FBeliefNavigationLease&) noexcept;
	[[nodiscard]] FBeliefNavigationKey GetKey() const noexcept { return Key; }
	[[nodiscard]] FBeliefNavigationStats GetStats() const noexcept { return Stats; }
	[[nodiscard]] std::size_t GetCellCount() const noexcept { return Cells.size(); }
	[[nodiscard]] std::size_t GetRetainedBytes() const noexcept { return Stats.ReservedBytes; }
	[[nodiscard]] std::span<const std::byte> GetCanonicalBytes() const noexcept { return Canonical; }
	[[nodiscard]] std::uint64_t Revision() const noexcept override { return Key.Revision; }
	[[nodiscard]] NEXUSBELIEFS_API EBeliefNavigationStatus Project(const FBeliefVector&, double, FBeliefNavLocation&) const noexcept override;
	[[nodiscard]] NEXUSBELIEFS_API FBeliefNavNeighbours Neighbours(const FBeliefNavLocation&, std::span<FBeliefNavLocation>) const noexcept override;
	[[nodiscard]] NEXUSBELIEFS_API bool TryGetOrderedNeighbours(const FBeliefNavLocation&, std::span<const FBeliefNavLocation>&) const noexcept override;
	[[nodiscard]] NEXUSBELIEFS_API EBeliefNavigationStatus Step(const FBeliefNavLocation&, const FBeliefNavLocation&, double, FBeliefNavLocation&) const noexcept override;
private:
	struct FCell { FBeliefNavigationCell Value; std::uint32_t Region = 0; };
	[[nodiscard]] static EBeliefStatus MeasureCounts(std::size_t, const FBeliefNavigationLimits&, FBeliefNavigationCapacity&) noexcept;
	[[nodiscard]] const FCell* FindNode(std::uint64_t Node) const noexcept;
	[[nodiscard]] FBeliefNavLocation Location(std::size_t Index) const noexcept;
	FBeliefNavigationKey Key;
	std::uint32_t Width = 0, Height = 0;
	double OriginXM = 0, OriginYM = 0, SpacingM = 1.5;
	RuntimeSupport::FBuffer<FCell> Cells;
	RuntimeSupport::FBuffer<FBeliefNavLocation> Ordered;
	RuntimeSupport::FBuffer<std::byte> Canonical;
	FBeliefNavigationStats Stats;
};
}
