#include "HearingTerrainGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>

namespace Nexus::Hearing::Tests
{
bool FHearingTerrainGrid::IsValidProfile(const FHearingTerrainProfile& Profile) noexcept
{
	constexpr int RightAngleCentiDeg = 9'000;
	if (Profile.Quality > EHearingTerrainQuality::CompleteHorizon || Profile.HiddenMarginCentiDeg > RightAngleCentiDeg)
	{
		return false;
	}
	for (const std::int16_t Horizon : Profile.HorizonCentiDeg)
	{
		if (std::abs(Horizon) > RightAngleCentiDeg)
		{
			return false;
		}
	}
	return true;
}

bool FHearingTerrainGrid::HasFlatProfile(const FHearingTerrainProfile& Profile) noexcept
{
	if (Profile.Quality != EHearingTerrainQuality::CompleteHorizon)
	{
		return false;
	}
	for (const std::int16_t Horizon : Profile.HorizonCentiDeg)
	{
		if (Horizon != 0)
		{
			return false;
		}
	}
	return true;
}

bool FHearingTerrainGrid::Prepare(const FHearingTerrainConfig& Description,
	const std::span<const FHearingTerrainProfile> Cells, const bool bIsCompressed)
{
	const std::uint64_t Count = std::uint64_t{Description.CountX} * Description.CountY;
	const double Right = Edge(Description.Origin.X, Description.CellWidthM, Description.CountX);
	const double Top = Edge(Description.Origin.Y, Description.CellDepthM, Description.CountY);
	if (Count == 0 || Count >= FHearingTerrainCell::None || Count != Cells.size() || Description.Generation == 0
		|| !(Description.CellWidthM > 0.0) || !(Description.CellDepthM > 0.0) || !std::isfinite(Description.Origin.X)
		|| !std::isfinite(Description.Origin.Y) || !std::isfinite(Description.Origin.Z) || !std::isfinite(Right)
		|| !std::isfinite(Top) || Right <= Description.Origin.X || Top <= Description.Origin.Y
		|| Revision == (std::numeric_limits<FHearingGeneration>::max)()
		|| !HasOrderedEdges(Description.Origin.X, Description.CellWidthM, Description.CountX)
		|| !HasOrderedEdges(Description.Origin.Y, Description.CellDepthM, Description.CountY)
		|| !std::all_of(Cells.begin(), Cells.end(), IsValidProfile))
	{
		return false;
	}
	FHearingTerrainGrid Candidate;
	Candidate.Config = Description;
	Candidate.RightM = Right;
	Candidate.TopM = Top;
	Candidate.bHasCompleteFlatRegion =
		Description.bIsAuthoritativelyFlat && std::all_of(Cells.begin(), Cells.end(), HasFlatProfile);
	if (!bIsCompressed)
	{
		Candidate.Profiles.assign(Cells.begin(), Cells.end());
	}
	else
	{
		std::map<FHearingTerrainProfile, FHearingCount> FirstOccurrence;
		Candidate.ProfileIndices.reserve(Cells.size());
		for (const FHearingTerrainProfile& Cell : Cells)
		{
			const std::pair<std::map<FHearingTerrainProfile, FHearingCount>::iterator, bool> Entry =
				FirstOccurrence.try_emplace(Cell, static_cast<FHearingCount>(Candidate.Profiles.size()));
			if (Entry.second)
			{
				Candidate.Profiles.push_back(Cell);
			}
			Candidate.ProfileIndices.push_back(Entry.first->second);
		}
		if (Candidate.Profiles.size() == 1)
		{
			// A uniform tile has an implicit profile index of zero.
			std::vector<FHearingCount>().swap(Candidate.ProfileIndices);
		}
	}
	Config = Candidate.Config;
	RightM = Candidate.RightM;
	TopM = Candidate.TopM;
	bHasCompleteFlatRegion = Candidate.bHasCompleteFlatRegion;
	Profiles.swap(Candidate.Profiles);
	ProfileIndices.swap(Candidate.ProfileIndices);
	++Revision;
	return true;
}

bool FHearingTerrainGrid::Contains(const FHearingPosition& Position) const noexcept
{
	return Position.X >= Config.Origin.X && Position.X < RightM && Position.Y >= Config.Origin.Y && Position.Y < TopM;
}

double FHearingTerrainGrid::Edge(const double Origin, const double Step, const FHearingCount Index) noexcept
{
	return Origin + Step * Index;
}

bool FHearingTerrainGrid::HasOrderedEdges(const double Origin, const double Step, const FHearingCount Count) noexcept
{
	double Previous = Origin;
	for (FHearingCount Index = 1; Index <= Count; ++Index)
	{
		const double Next = Edge(Origin, Step, Index);
		if (!(Next > Previous))
		{
			return false;
		}
		Previous = Next;
	}
	return true;
}

FHearingCount FHearingTerrainGrid::LocateIndex(
	const double Position, const double Origin, const double Step, const FHearingCount Count) noexcept
{
	// A cell starts at the represented value of Origin + Step * Index.
	// Use division to estimate it, then use those shared edges for exact
	// half-open classification even when subtraction rounded differently.
	const double Estimate = (Position - Origin) / Step;
	const FHearingCount Index = static_cast<FHearingCount>((std::min)(Estimate, static_cast<double>(Count - 1U)));
	if (Position >= Edge(Origin, Step, Index) && Position < Edge(Origin, Step, Index + 1U))
	{
		return Index;
	}

	FHearingCount Lower = 0;
	FHearingCount Upper = Count;
	while (Upper - Lower > 1)
	{
		const FHearingCount Middle = Lower + (Upper - Lower) / 2;
		if (Position < Edge(Origin, Step, Middle))
		{
			Upper = Middle;
		}
		else
		{
			Lower = Middle;
		}
	}
	return Lower;
}

FHearingTerrainCell FHearingTerrainGrid::Lookup(const FHearingPosition& Position) const noexcept
{
	if (!Contains(Position))
	{
		return {Config.Generation, FHearingTerrainCell::None, this, Revision};
	}
	const FHearingCount IX = LocateIndex(Position.X, Config.Origin.X, Config.CellWidthM, Config.CountX);
	const FHearingCount IY = LocateIndex(Position.Y, Config.Origin.Y, Config.CellDepthM, Config.CountY);
	return {Config.Generation, IY * Config.CountX + IX, this, Revision};
}

std::size_t FHearingTerrainGrid::SelectSector(const double Dx, const double Dy) noexcept
{
	// Counterclockwise half-open wedges from +X, viewed from +Z.
	if (!std::isfinite(Dx) || !std::isfinite(Dy))
	{
		return 0;
	}
	constexpr std::size_t Count = FHearingTerrainProfile::Sectors;
	constexpr double SectorsPerRadian = static_cast<double>(Count) / (2.0 * std::numbers::pi_v<double>);
	const double Radians = std::atan2(Dy, Dx);
	const double Sector = std::floor(Radians * SectorsPerRadian);
	const int Index = static_cast<int>(Sector);
	return static_cast<std::size_t>(Index < 0 ? Index + static_cast<int>(Count) : Index);
}

const FHearingTerrainProfile& FHearingTerrainGrid::GetProfile(const FHearingCount Cell) const noexcept
{
	if (Profiles.size() == 1)
	{
		return Profiles.front();
	}
	return Profiles[ProfileIndices.empty() ? Cell : ProfileIndices[Cell]];
}

bool FHearingTerrainGrid::CanCertify(const FHearingPosition& Source, const FHearingPosition& Listener) const noexcept
{
	// The entire rectangle is a verified flat region. Convexity keeps the
	// segment inside it and endpoint height bounds keep it above the plane.
	// All selected horizons are <= 0 after subtracting their margins.
	return bHasCompleteFlatRegion && Contains(Source) && Contains(Listener) && Listener.Z >= Config.Origin.Z
		&& Source.Z >= Listener.Z && (Source.X != Listener.X || Source.Y != Listener.Y);
}

FHearingPathFacts FHearingTerrainGrid::Sample(const FHearingTerrainCell& Cell, const FHearingPosition& Source,
	const FHearingPosition& Listener, const bool bUseCertificate) const noexcept
{
	if (Cell.Owner != this || Cell.Revision != Revision || Cell.Generation != Config.Generation
		|| Cell.Index >= std::uint64_t{Config.CountX} * Config.CountY)
	{
		return {};
	}
	const FHearingTerrainProfile& Profile = GetProfile(Cell.Index);
	if (Profile.Quality != EHearingTerrainQuality::CompleteHorizon)
	{
		return {{Profile.Quality, 0.0, 0.0}};
	}
	constexpr double CentiScale = 0.01;
	const double Ground = Profile.GroundLossCentiDb * CentiScale;
	const double Vegetation = Profile.VegetationLossCentiDb * CentiScale;
	if (bUseCertificate && CanCertify(Source, Listener))
	{
		return {{EHearingTerrainQuality::CertifiedClear}, Ground, Vegetation};
	}
	const std::size_t Sector = SelectSector(Source.X - Listener.X, Source.Y - Listener.Y);
	return {{Profile.Quality, Profile.HorizonCentiDeg[Sector] * CentiScale, Profile.HiddenMarginCentiDeg * CentiScale},
		Ground, Vegetation};
}

std::size_t FHearingTerrainGrid::GetStoredBytes() const noexcept
{
	return sizeof(FHearingTerrainGrid) + Profiles.capacity() * sizeof(FHearingTerrainProfile)
		 + ProfileIndices.capacity() * sizeof(FHearingCount);
}
} // namespace Nexus::Hearing::Tests
