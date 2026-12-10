#include "HearingPropagation.h"

#include "Hearing/Data/Enums/HearingTerrainPolicy.h"
#include "Hearing/Data/Structs/HearingPathFacts.h"
#include "Hearing/Data/Structs/HearingPosition.h"

#include <cmath>
#include <numbers>

namespace Nexus::Hearing
{
bool FHearingPropagation::IsPathValid(const FHearingPathFacts& Path, const double MaxPathLossDb) noexcept
{
	constexpr double RightAngleDeg = 90.0;
	return Path.Terrain.Quality <= EHearingTerrainQuality::CertifiedClear && Path.GroundLossDb >= 0.0
		&& Path.GroundLossDb <= MaxPathLossDb && Path.VegetationLossDb >= 0.0 && Path.VegetationLossDb <= MaxPathLossDb
		&& std::abs(Path.Terrain.HorizonElevationDeg) <= RightAngleDeg && Path.Terrain.HiddenMarginDeg >= 0.0
		&& Path.Terrain.HiddenMarginDeg <= RightAngleDeg;
}

EHearingTerrainUse FHearingPropagation::ClassifyTerrain(
	const EHearingTerrainPolicy Policy, const FHearingTerrainSample& Terrain, const FHearingPosition& Delta) noexcept
{
	if (Policy == EHearingTerrainPolicy::Flat)
	{
		return EHearingTerrainUse::Flat;
	}
	if (Delta.X == 0.0 && Delta.Y == 0.0)
	{
		return EHearingTerrainUse::Vertical;
	}
	if (Terrain.Quality == EHearingTerrainQuality::CertifiedClear)
	{
		return EHearingTerrainUse::CertifiedClear;
	}
	if (Terrain.Quality == EHearingTerrainQuality::Missing)
	{
		return Policy == EHearingTerrainPolicy::FallbackToDistance ? EHearingTerrainUse::MissingFallback
																   : EHearingTerrainUse::Missing;
	}
	if (Terrain.Quality == EHearingTerrainQuality::Provisional)
	{
		return Policy == EHearingTerrainPolicy::FallbackToDistance ? EHearingTerrainUse::ProvisionalFallback
																   : EHearingTerrainUse::Provisional;
	}

	constexpr double DegreesPerRadian = 180.0 / std::numbers::pi_v<double>;
	const double Elevation = std::atan2(Delta.Z, std::hypot(Delta.X, Delta.Y)) * DegreesPerRadian;
	return Elevation < Terrain.HorizonElevationDeg - Terrain.HiddenMarginDeg ? EHearingTerrainUse::HorizonBlocked
																			 : EHearingTerrainUse::HorizonClear;
}
} // namespace Nexus::Hearing
