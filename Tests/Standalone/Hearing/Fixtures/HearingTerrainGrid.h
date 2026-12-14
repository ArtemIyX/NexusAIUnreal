#pragma once

#include "HearingTerrainCell.h"
#include "HearingTerrainConfig.h"
#include "HearingTerrainProfile.h"
#include "Hearing/Data/Structs/HearingPathFacts.h"

#include <span>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingTerrainGrid
{
public:
	FHearingTerrainGrid() = default;
	FHearingTerrainGrid(const FHearingTerrainGrid&) = delete;
	FHearingTerrainGrid& operator=(const FHearingTerrainGrid&) = delete;

	[[nodiscard]] bool Prepare(
		const FHearingTerrainConfig& Description, std::span<const FHearingTerrainProfile> Cells, bool bIsCompressed);
	// Handles refer to this live grid and a single preparation. A cell used
	// with Sample must come from Lookup of the matching listener position.
	[[nodiscard]] FHearingTerrainCell Lookup(const FHearingPosition& Position) const noexcept;
	[[nodiscard]] FHearingPathFacts Sample(const FHearingTerrainCell& Cell, const FHearingPosition& Source,
		const FHearingPosition& Listener, bool bUseCertificate) const noexcept;
	[[nodiscard]] static std::size_t SelectSector(double Dx, double Dy) noexcept;
	[[nodiscard]] FHearingGeneration GetRevision() const noexcept { return Revision; }
	[[nodiscard]] std::size_t GetStoredProfileCount() const noexcept { return Profiles.size(); }
	[[nodiscard]] std::size_t GetStoredBytes() const noexcept;

private:
	[[nodiscard]] static double Edge(double Origin, double Step, FHearingCount Index) noexcept;
	[[nodiscard]] static bool HasOrderedEdges(double Origin, double Step, FHearingCount Count) noexcept;
	[[nodiscard]] static FHearingCount LocateIndex(
		double Position, double Origin, double Step, FHearingCount Count) noexcept;
	[[nodiscard]] static bool IsValidProfile(const FHearingTerrainProfile& Profile) noexcept;
	[[nodiscard]] static bool HasFlatProfile(const FHearingTerrainProfile& Profile) noexcept;
	[[nodiscard]] const FHearingTerrainProfile& GetProfile(FHearingCount Cell) const noexcept;
	[[nodiscard]] bool Contains(const FHearingPosition& Position) const noexcept;
	[[nodiscard]] bool CanCertify(const FHearingPosition& Source, const FHearingPosition& Listener) const noexcept;

	FHearingTerrainConfig Config;
	std::vector<FHearingTerrainProfile> Profiles;
	std::vector<FHearingCount> ProfileIndices;
	FHearingGeneration Revision = 0;
	double RightM = 0.0;
	double TopM = 0.0;
	bool bHasCompleteFlatRegion = false;
};
}
