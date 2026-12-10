#include "HearingBenchmarkHistory.h"

#include "HearingFixtureCategories.h"

#include <cmath>

namespace Nexus::Hearing::Tests
{
FHearingBenchmarkHistory::FHearingBenchmarkHistory(const std::string_view InName)
	: Name(InName)
{
	constexpr FHearingCount RegularCount = 128;
	constexpr FHearingCount CrowdCount = 1'024;
	const FHearingCount Count = Name == Crowd ? CrowdCount : RegularCount;
	Listeners.reserve(Count);
	Sounds.reserve(MaxSounds);
	for (FHearingCount Index = 0; Index < Count; ++Index)
	{
		Listeners.push_back({{Index, 1}, MakeListenerPosition(Index)});
	}
}

double FHearingBenchmarkHistory::SampleAxis(const double RadiusM)
{
	constexpr unsigned Steps = 1'001;
	constexpr double StepSpan = 500.0;
	return (static_cast<double>(Random() % Steps) / StepSpan - 1.0) * RadiusM;
}

FHearingPosition FHearingBenchmarkHistory::MakeListenerPosition(const FHearingCount Index)
{
	if (Name != Crowd)
	{
		return {SampleAxis(190.0), SampleAxis(190.0), 1.0};
	}
	constexpr FHearingCount NearMembers = 256;
	if (Index < NearMembers)
	{
		return {SampleAxis(32.0), SampleAxis(32.0), 1.0};
	}
	const double X = SampleAxis(250.0);
	const double Side = Index % 2 == 0 ? 1.0 : -1.0;
	return {X + Side * 750.0, SampleAxis(450.0), 1.0};
}

FHearingPosition FHearingBenchmarkHistory::MakeSoundPosition()
{
	const double Radius = Name == Crowd ? 20.0 : 185.0;
	return {SampleAxis(Radius), SampleAxis(Radius), 2.0};
}

void FHearingBenchmarkHistory::FillSounds(const FHearingCount Frame)
{
	constexpr FHearingCount BurstPeriod = 8;
	constexpr FHearingCount UsualSounds = 6;
	const FHearingCount Count = Frame % BurstPeriod == 0 ? MaxSounds : UsualSounds;
	Sounds.clear();
	for (FHearingCount Index = 0; Index < Count; ++Index)
	{
		const FHearingCategory& Category =
			FHearingFixtureCategories::Mixed[Index % FHearingFixtureCategories::Mixed.size()];
		const FHearingPosition Position = MakeSoundPosition();
		const double Level = 61.0 + static_cast<double>(Random() % 35U);
		Sounds.push_back({{Frame, Index}, {Frame * FrameSpacingUs + Index, Category.Id, Position, Level}});
	}
}

FHearingTimeUs FHearingBenchmarkHistory::GetDispatchAvailableUs(const FHearingCount Frame) noexcept
{
	return Frame * FrameSpacingUs + DispatchLagUs;
}

FHearingTerrainConfig FHearingBenchmarkHistory::MakeTerrainConfig(const double CellSizeM) const noexcept
{
	const FHearingCount Side = static_cast<FHearingCount>(2.0 * HalfExtentM / CellSizeM);
	return {{-HalfExtentM, -HalfExtentM, 0.0}, CellSizeM, CellSizeM, Side, Side, 1, Name != Ridges};
}

FHearingTerrainProfile FHearingBenchmarkHistory::MakeRidgeProfile(
	const double CentreX, const double CentreY) const noexcept
{
	FHearingTerrainProfile Profile;
	constexpr double ProvisionalBoundaryM = 140.0;
	constexpr double MissingBoundaryM = 168.0;
	constexpr std::int16_t NearRidgeCentiDeg = 3'000;
	constexpr std::int16_t FarRidgeCentiDeg = 250;
	constexpr double NearRidgeM = 65.0;
	if (CentreY > ProvisionalBoundaryM)
	{
		Profile.Quality = EHearingTerrainQuality::Provisional;
		return Profile;
	}
	if (CentreX < -MissingBoundaryM)
	{
		Profile.Quality = EHearingTerrainQuality::Missing;
		return Profile;
	}
	const std::int16_t Ridge = std::abs(CentreX) < NearRidgeM ? NearRidgeCentiDeg : FarRidgeCentiDeg;
	constexpr std::size_t HalfCircle = FHearingTerrainProfile::Sectors / 2;
	const std::size_t StartSector = CentreX < 0.0 ? 0U : HalfCircle;
	for (std::size_t Sector = StartSector; Sector < StartSector + HalfCircle; ++Sector)
	{
		Profile.HorizonCentiDeg[Sector] = Ridge;
	}
	Profile.HiddenMarginCentiDeg = 100;
	Profile.GroundLossCentiDb = 125;
	Profile.VegetationLossCentiDb = CentreY < 0.0 ? 600 : 150;
	return Profile;
}

std::vector<FHearingTerrainProfile> FHearingBenchmarkHistory::MakeProfiles(const FHearingTerrainConfig& Config) const
{
	std::vector<FHearingTerrainProfile> Cells;
	Cells.reserve(std::size_t{Config.CountX} * Config.CountY);
	for (FHearingCount Y = 0; Y < Config.CountY; ++Y)
	{
		for (FHearingCount X = 0; X < Config.CountX; ++X)
		{
			if (Name != Ridges)
			{
				Cells.emplace_back();
				continue;
			}
			const double CentreX = Config.Origin.X + (X + 0.5) * Config.CellWidthM;
			const double CentreY = Config.Origin.Y + (Y + 0.5) * Config.CellDepthM;
			Cells.push_back(MakeRidgeProfile(CentreX, CentreY));
		}
	}
	return Cells;
}
} // namespace Nexus::Hearing::Tests
