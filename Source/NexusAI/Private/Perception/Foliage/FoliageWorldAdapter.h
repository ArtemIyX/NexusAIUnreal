#pragma once

#include "Foliage/FoliageSnapshot.h"
#include "Foliage/GridTransmittancePort.h"
#include "FoliageWorldPublication.h"
#include "Containers/Array.h"

namespace Nexus::Foliage
{
class FFoliageWorldAdapter
{
public:
	// Drive from the game thread. Publish at the beginning of each host evaluation phase.
	// Drain all Vision tickets before resetting this adapter or tearing down the world.
	[[nodiscard]] EFoliageBuildStatus Prepare(const FGridTransmittanceConfig& Provider, const FFoliageGridConfig& Grid);
	[[nodiscard]] EFoliageBuildStatus Publish(const FFoliageWorldPublication& World);
	[[nodiscard]] FFoliageRevision GetRevision() const noexcept { return Revision; }
	[[nodiscard]] FGridTransmittancePort& GetPort() noexcept { return Port; }

private:
	[[nodiscard]] static FFoliageVector ToMetres(const FVector& Position) noexcept;
	[[nodiscard]] static FFoliageVector ToVector(const FVector& Value) noexcept;
	[[nodiscard]] static bool ExtractPlacements(
		const FFoliageWorldPublication& World, TArray<FFoliagePlacement>& Placements);
	[[nodiscard]] static bool ExtractMedia(const FFoliageWorldPublication& World, TArray<FFoliageMedium>& Media);
	[[nodiscard]] static FFoliageSnapshotInput MakeInput(const FFoliageWorldPublication& World,
		const TArray<FFoliagePlacement>& Placements, const TArray<FFoliageMedium>& Media);

	static constexpr double MetresPerCentimetre = 0.01;
	FGridTransmittancePort Port{};
	FFoliageGridConfig Config{};
	FFoliageRevision Revision = 0;
	bool bIsPrepared = false;
};
}
