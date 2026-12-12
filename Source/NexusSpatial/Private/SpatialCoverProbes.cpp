#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/SpatialCoverPeek.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
class FSpatialCoverProbes
{
public:
	static constexpr std::size_t ClearanceCount = 5;
	static constexpr std::size_t Low = ClearanceCount;
	static constexpr std::size_t Chest = Low + 1;
	static constexpr std::size_t Tall = Chest + 1;
	static constexpr std::size_t FirstCrouchedDirection = Tall + 1;
	static constexpr std::size_t FirstStandingDirection = FirstCrouchedDirection + FSpatialCoverLimits::Directions;
	static constexpr std::size_t Left = FirstStandingDirection + FSpatialCoverLimits::Directions;
	static constexpr std::size_t Right = Left + 1;
	static constexpr std::size_t Over = Right + 1;
	static constexpr std::size_t MoveLeft = Over + 1;
	static constexpr std::size_t MoveRight = MoveLeft + 1;
	static constexpr std::size_t LowMoveLeft = MoveRight + 1;
	static constexpr std::size_t LowMoveRight = LowMoveLeft + 1;
	static constexpr std::size_t Count = LowMoveRight + 1;

	static void Build(const FSpatialCoverSample& Sample, std::span<FSpatialRay> Out) noexcept;
	[[nodiscard]] static bool Classify(const FSpatialCoverSample& Sample, std::span<const FSpatialRayHit> Hits,
		FSpatialCoverPoint& Out) noexcept;
	[[nodiscard]] static bool HasValidHit(const FSpatialRayHit& Hit) noexcept;

private:
	[[nodiscard]] static FSpatialPoint Offset(const FSpatialPoint& Base, const FSpatialPoint& Direction, double Distance) noexcept;
	[[nodiscard]] static FSpatialRay Forward(const FSpatialPoint& Base, double Height, const FSpatialPoint& Direction) noexcept;
	static void BuildLateral(const FSpatialCoverSample& Sample, std::span<FSpatialRay> Out, double Height) noexcept;
	[[nodiscard]] static std::uint16_t ReadDirections(std::span<const FSpatialRayHit> Fan, std::uint64_t Obstacle) noexcept;
	[[nodiscard]] static std::uint64_t ReadMaterial(const FSpatialRayHit& Wall,
		std::span<const FSpatialRayHit> Hits, std::span<const FSpatialRayHit> Fan, bool bIsStanding) noexcept;
	[[nodiscard]] static std::uint8_t ReadPeeks(const FSpatialCoverSample& Sample,
		std::span<const FSpatialRayHit> Hits, bool bIsStanding) noexcept;
};

FSpatialPoint FSpatialCoverProbes::Offset(const FSpatialPoint& Base, const FSpatialPoint& Direction, double Distance) noexcept
{
	return {Base.X + Direction.X * Distance, Base.Y + Direction.Y * Distance, Base.Z + Direction.Z * Distance};
}

FSpatialRay FSpatialCoverProbes::Forward(const FSpatialPoint& Base, double Height, const FSpatialPoint& Direction) noexcept
{
	constexpr double BroadsideDistance = 1.5;
	const FSpatialPoint Start{Base.X, Base.Y, Base.Z + Height};
	return {Start, Offset(Start, Direction, BroadsideDistance)};
}

void FSpatialCoverProbes::Build(const FSpatialCoverSample& Sample, std::span<FSpatialRay> Out) noexcept
{
	constexpr double BodyRadius = 0.25;
	constexpr double FootClearance = 0.05;
	constexpr double Head = 1.75;
	constexpr double Knee = 0.55;
	constexpr double ChestHeight = 1.15;
	constexpr double StandingHeight = 1.55;
	constexpr double CrouchedHeight = 0.65;
	constexpr double OverHeight = 1.25;
	constexpr double FanDistance = 5.0;
	constexpr double Sin22 = 0.3826834323650898;
	constexpr double Cos22 = 0.9238795325112867;
	constexpr double Diagonal = 0.7071067811865476;
	constexpr FSpatialPoint Directions[]
	{
		{1, 0, 0}, {Cos22, Sin22, 0}, {Diagonal, Diagonal, 0}, {Sin22, Cos22, 0},
		{0, 1, 0}, {-Sin22, Cos22, 0}, {-Diagonal, Diagonal, 0}, {-Cos22, Sin22, 0},
		{-1, 0, 0}, {-Cos22, -Sin22, 0}, {-Diagonal, -Diagonal, 0}, {-Sin22, -Cos22, 0},
		{0, -1, 0}, {Sin22, -Cos22, 0}, {Diagonal, -Diagonal, 0}, {Cos22, -Sin22, 0},
	};

	const FSpatialPoint Position = Sample.Location.Position;
	const FSpatialPoint IntoWall{-Sample.Normal.X, -Sample.Normal.Y, 0.0};
	const FSpatialPoint AlongWall{Sample.Normal.Y, -Sample.Normal.X, 0.0};
	const FSpatialPoint ClearanceOrigins[]
	{
		Position, Offset(Position, IntoWall, BodyRadius), Offset(Position, IntoWall, -BodyRadius),
		Offset(Position, AlongWall, BodyRadius), Offset(Position, AlongWall, -BodyRadius),
	};
	for (std::size_t Index = 0; Index < ClearanceCount; ++Index)
	{
		const FSpatialPoint& Base = ClearanceOrigins[Index];
		Out[Index] = {{Base.X, Base.Y, Base.Z + FootClearance}, {Base.X, Base.Y, Base.Z + Head}};
	}
	Out[Low] = Forward(Position, Knee, IntoWall);
	Out[Chest] = Forward(Position, ChestHeight, IntoWall);
	Out[Tall] = Forward(Position, StandingHeight, IntoWall);
	const FSpatialPoint CrouchedOrigin{Position.X, Position.Y, Position.Z + CrouchedHeight};
	const FSpatialPoint StandingOrigin{Position.X, Position.Y, Position.Z + ChestHeight};
	for (std::size_t Index = 0; Index < FSpatialCoverLimits::Directions; ++Index)
	{
		Out[FirstCrouchedDirection + Index] = {CrouchedOrigin, Offset(CrouchedOrigin, Directions[Index], FanDistance)};
		Out[FirstStandingDirection + Index] = {StandingOrigin, Offset(StandingOrigin, Directions[Index], FanDistance)};
	}
	Out[Over] = Forward(Position, OverHeight, IntoWall);
	BuildLateral(Sample, Out, CrouchedHeight);
}

void FSpatialCoverProbes::BuildLateral(const FSpatialCoverSample& Sample, std::span<FSpatialRay> Out, double Height) noexcept
{
	const FSpatialPoint& Base = Sample.Location.Position;
	constexpr double LowMovementHeight = 0.25;
	const FSpatialPoint Start{Base.X, Base.Y, Base.Z + Height};
	const FSpatialPoint LowStart{Base.X, Base.Y, Base.Z + LowMovementHeight};
	const FSpatialPoint IntoWall{-Sample.Normal.X, -Sample.Normal.Y, 0.0};
	for (std::size_t Index = 0; Index < Sample.Lateral.size(); ++Index)
	{
		const std::uint8_t Side = static_cast<std::uint8_t>(1U << Index);
		if ((Sample.LateralMask & Side) == 0)
		{
			// A fixed-size packet keeps direction/peek lanes independent of projection outcomes.
			Out[Left + Index] = Out[Low];
			Out[MoveLeft + Index] = Out[Low];
			Out[LowMoveLeft + Index] = Out[Low];
			continue;
		}
		const FSpatialPoint& Destination = Sample.Lateral[Index].Position;
		const FSpatialRay Sight = Forward(Destination, Height, IntoWall);
		Out[Left + Index] = Sight;
		Out[MoveLeft + Index] = {Start, Sight.Start};
		Out[LowMoveLeft + Index] = {LowStart, {Destination.X, Destination.Y, Destination.Z + LowMovementHeight}};
	}
}

bool FSpatialCoverProbes::HasValidHit(const FSpatialRayHit& Hit) noexcept
{
	return !Hit.bIsBlocking || (Hit.Position.IsFinite() && Hit.Normal.IsFinite()
		&& std::isfinite(Hit.Distance) && Hit.Distance >= 0.0);
}

std::uint16_t FSpatialCoverProbes::ReadDirections(std::span<const FSpatialRayHit> Fan, std::uint64_t Obstacle) noexcept
{
	std::uint16_t Mask = 0;
	for (std::size_t Index = 0; Index < Fan.size(); ++Index)
	{
		if (Fan[Index].bIsBlocking && Fan[Index].Obstacle == Obstacle)
		{
			Mask |= static_cast<std::uint16_t>(1U << Index);
		}
	}
	return Mask;
}

std::uint64_t FSpatialCoverProbes::ReadMaterial(const FSpatialRayHit& Wall, std::span<const FSpatialRayHit> Hits,
	std::span<const FSpatialRayHit> Fan, bool bIsStanding) noexcept
{
	if (bIsStanding && (Hits[Chest].Material != Wall.Material || Hits[Tall].Material != Wall.Material))
	{
		return 0;
	}
	for (const FSpatialRayHit& Hit : Fan)
	{
		if (Hit.bIsBlocking && Hit.Obstacle == Wall.Obstacle && Hit.Material != Wall.Material)
		{
			// A single obstacle index has one protection grade, so mixed surfaces use the unknown grade.
			return 0;
		}
	}
	return Wall.Material;
}

std::uint8_t FSpatialCoverProbes::ReadPeeks(const FSpatialCoverSample& Sample,
	std::span<const FSpatialRayHit> Hits, bool bIsStanding) noexcept
{
	std::uint8_t Flags = 0;
	for (std::size_t Index = 0; Index < Sample.Lateral.size(); ++Index)
	{
		const std::uint8_t Side = static_cast<std::uint8_t>(1U << Index);
		if ((Sample.LateralMask & Side) != 0 && !Hits[LowMoveLeft + Index].bIsBlocking
			&& !Hits[MoveLeft + Index].bIsBlocking && !Hits[Left + Index].bIsBlocking)
		{
			Flags |= Side;
		}
	}
	if (!bIsStanding && !Hits[Over].bIsBlocking)
	{
		Flags |= static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	}
	return Flags;
}

bool FSpatialCoverProbes::Classify(const FSpatialCoverSample& Sample, std::span<const FSpatialRayHit> Hits,
	FSpatialCoverPoint& Out) noexcept
{
	for (const FSpatialRayHit& Clearance : Hits.first(ClearanceCount))
	{
		if (Clearance.bIsBlocking)
		{
			return false;
		}
	}
	const FSpatialRayHit& Wall = Hits[Low];
	if (!Wall.bIsBlocking || Wall.Obstacle == 0)
	{
		return false;
	}
	const bool bIsStanding = Hits[Chest].bIsBlocking && Hits[Chest].Obstacle == Wall.Obstacle
		&& Hits[Tall].bIsBlocking && Hits[Tall].Obstacle == Wall.Obstacle;
	const std::size_t First = bIsStanding ? FirstStandingDirection : FirstCrouchedDirection;
	const std::span<const FSpatialRayHit> Fan = Hits.subspan(First, FSpatialCoverLimits::Directions);
	const std::uint16_t Directions = ReadDirections(Fan, Wall.Obstacle);
	if (Directions == 0)
	{
		return false;
	}
	const std::uint64_t Material = ReadMaterial(Wall, Hits, Fan, bIsStanding);
	Out = {Sample.Key, Sample.Location, Sample.Normal, Wall.Obstacle, Material, Directions,
		ReadPeeks(Sample, Hits, bIsStanding), 0, bIsStanding ? ESpatialCoverHeight::Standing : ESpatialCoverHeight::Crouched};
	return true;
}

void FSpatialCoverGenerator::BuildBatch() noexcept
{
	static_assert(RaysPerSample == FSpatialCoverProbes::Count);
	BatchSamples = std::min(SamplesPerBatch, SampleCount - Processed);
	for (std::size_t Index = 0; Index < BatchSamples; ++Index)
	{
		FSpatialCoverProbes::Build(Samples[Processed + Index], std::span{Rays}.subspan(Index * RaysPerSample, RaysPerSample));
	}
}

bool FSpatialCoverGenerator::ConsumeBatch() noexcept
{
	const std::span<const FSpatialRayHit> Completed = std::span{Hits}.first(BatchSamples * RaysPerSample);
	if (!std::all_of(Completed.begin(), Completed.end(), &FSpatialCoverProbes::HasValidHit))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < BatchSamples; ++Index)
	{
		FSpatialCoverPoint Point;
		if (FSpatialCoverProbes::Classify(Samples[Processed + Index], Completed.subspan(Index * RaysPerSample, RaysPerSample), Point))
		{
			Point.Protection = ReadProtection(Point.Material);
			Candidate->Points[Candidate->PointCount++] = Point;
		}
	}
	return true;
}

std::uint8_t FSpatialCoverGenerator::ReadProtection(std::uint64_t Material) const noexcept
{
	for (const FSpatialCoverMaterial& Entry : Config.Materials)
	{
		if (Entry.Material == Material)
		{
			return Entry.Protection;
		}
	}
	return 0;
}
}
