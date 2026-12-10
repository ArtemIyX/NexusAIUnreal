#pragma once

#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/Data/Enums/HearingTerrainUse.h"
#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing
{
enum class EHearingTerrainPolicy : std::uint8_t;
struct FHearingCategory;
struct FHearingConfig;
struct FHearingPair;
struct FHearingPathFacts;
struct FHearingPosition;
struct FHearingPropagationResult;
struct FHearingSound;
struct FHearingTerrainSample;

class FHearingPropagation
{
public:
	[[nodiscard]] static EHearingStatus CheckRange(const FHearingConfig& Config, const FHearingCategory& Category,
		const FHearingSound& Sound, const FHearingPosition& Listener) noexcept;
	[[nodiscard]] static FHearingPropagationResult Evaluate(
		const FHearingConfig& Config, const FHearingCategory& Category, const FHearingPair& Pair) noexcept;

private:
	[[nodiscard]] static bool IsPositionValid(const FHearingPosition& Position, double MaxAbsCoordinateM) noexcept;
	[[nodiscard]] static bool IsPathValid(const FHearingPathFacts& Path, double MaxPathLossDb) noexcept;
	[[nodiscard]] static FHearingPosition Subtract(
		const FHearingPosition& Source, const FHearingPosition& Listener) noexcept;
	[[nodiscard]] static double LengthSquared(const FHearingPosition& Delta) noexcept;
	[[nodiscard]] static double Length(const FHearingPosition& Delta, double Squared) noexcept;
	[[nodiscard]] static EHearingTerrainUse ClassifyTerrain(
		EHearingTerrainPolicy Policy, const FHearingTerrainSample& Terrain, const FHearingPosition& Delta) noexcept;
	[[nodiscard]] static bool TryCalculateArrival(
		FHearingTimeUs Emission, double Distance, FHearingTimeUs& Arrival) noexcept;
};
}
