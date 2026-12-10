#include "HearingPropagation.h"

#include "Hearing/Data/Structs/HearingCategory.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Hearing
{
bool FHearingPropagation::IsPositionValid(const FHearingPosition& Position, const double MaxAbsCoordinateM) noexcept
{
	return std::abs(Position.X) <= MaxAbsCoordinateM && std::abs(Position.Y) <= MaxAbsCoordinateM
		&& std::abs(Position.Z) <= MaxAbsCoordinateM;
}

FHearingPosition FHearingPropagation::Subtract(
	const FHearingPosition& Source, const FHearingPosition& Listener) noexcept
{
	return {Source.X - Listener.X, Source.Y - Listener.Y, Source.Z - Listener.Z};
}

double FHearingPropagation::LengthSquared(const FHearingPosition& Delta) noexcept
{
	return Delta.X * Delta.X + Delta.Y * Delta.Y + Delta.Z * Delta.Z;
}

double FHearingPropagation::Length(const FHearingPosition& Delta, const double Squared) noexcept
{
	if (Squared < (std::numeric_limits<double>::min)())
	{
		// Avoid collapsing a nonzero subnormal separation to a zero travel time.
		return std::hypot(Delta.X, Delta.Y, Delta.Z);
	}
	return std::sqrt(Squared);
}

bool FHearingPropagation::IsSourceValid(const FHearingConfig& Config, const FHearingSound& Sound) noexcept
{
	return IsPositionValid(Sound.Source, Config.MaxAbsCoordinateM)
		&& std::abs(Sound.SourceDbAtReference) <= Config.MaxAbsSourceDb;
}

EHearingStatus FHearingPropagation::CheckListenerRange(const FHearingConfig& Config, const FHearingPosition& Source,
	const FHearingPosition& Listener, const double MaxRangeSquared) noexcept
{
	if (!IsPositionValid(Listener, Config.MaxAbsCoordinateM))
	{
		return EHearingStatus::InvalidInput;
	}
	return LengthSquared(Subtract(Source, Listener)) > MaxRangeSquared ? EHearingStatus::OutOfRange
																	   : EHearingStatus::Ok;
}

EHearingStatus FHearingPropagation::CheckRange(const FHearingConfig& Config, const FHearingCategory& Category,
	const FHearingSound& Sound, const FHearingPosition& Listener) noexcept
{
	if (!IsSourceValid(Config, Sound))
	{
		return EHearingStatus::InvalidInput;
	}
	return CheckListenerRange(Config, Sound.Source, Listener, Category.MaxRangeM * Category.MaxRangeM);
}

bool FHearingPropagation::TryCalculateArrival(
	const FHearingTimeUs Emission, const double Distance, FHearingTimeUs& Arrival) noexcept
{
	constexpr double MicrosecondsPerSecond = 1'000'000.0;
	constexpr double SpeedOfSoundMPerSecond = 343.0;
	constexpr double FirstInvalidTravelUs = 0x1p64;
	const double Rounded = std::ceil(Distance * MicrosecondsPerSecond / SpeedOfSoundMPerSecond);
	if (Rounded >= FirstInvalidTravelUs)
	{
		return false;
	}
	const FHearingTimeUs Travel = static_cast<FHearingTimeUs>(Rounded);
	if (Travel > (std::numeric_limits<FHearingTimeUs>::max)() - Emission)
	{
		return false;
	}
	Arrival = Emission + Travel;
	return true;
}

FHearingPropagationResult FHearingPropagation::Evaluate(
	const FHearingConfig& Config, const FHearingCategory& Category, const FHearingPair& Pair) noexcept
{
	if (!IsPathValid(Pair.Path, Config.MaxPathLossDb))
	{
		return {EHearingStatus::InvalidInput};
	}
	const EHearingStatus Range = CheckRange(Config, Category, Pair.Sound, Pair.Listener);
	if (Range != EHearingStatus::Ok)
	{
		return {Range};
	}
	const FHearingPosition Delta = Subtract(Pair.Sound.Source, Pair.Listener);
	const EHearingTerrainUse TerrainUse = ClassifyTerrain(Config.TerrainPolicy, Pair.Path.Terrain, Delta);
	if (TerrainUse == EHearingTerrainUse::Missing || TerrainUse == EHearingTerrainUse::Provisional)
	{
		return {EHearingStatus::MissingTerrain, TerrainUse};
	}
	const double Distance = Length(Delta, LengthSquared(Delta));
	FHearingTimeUs Arrival = 0;
	if (!TryCalculateArrival(Pair.Sound.EmissionUs, Distance, Arrival))
	{
		return {EHearingStatus::TimeOverflow, TerrainUse};
	}

	constexpr double SpreadingGain = 20.0;
	const double Reference = Config.ReferenceDistanceM;
	const double SpreadDb = SpreadingGain * std::log10((std::max)(Distance, Reference) / Reference);
	const double DiffractionDb = TerrainUse == EHearingTerrainUse::HorizonBlocked ? Category.DiffractionLossDb : 0.0;
	const double ReceivedDb = Pair.Sound.SourceDbAtReference - SpreadDb - Category.AbsorptionDbPerM * Distance
							- Pair.Path.GroundLossDb - Pair.Path.VegetationLossDb - DiffractionDb;
	return {EHearingStatus::Ok, TerrainUse, Arrival, ReceivedDb, Category.Band};
}
} // namespace Nexus::Hearing
