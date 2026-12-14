#include "Cooked/FoliageCookRecords.h"
#include "Cooked/FoliageByteReader.h"
#include "Cooked/FoliageByteWriter.h"
#include "Geometry/FoliageGeometry.h"
#include <algorithm>
#include <tuple>

namespace Nexus::Foliage
{
bool FFoliageCookRecords::ProfileLess(const FFoliageProfile& A, const FFoliageProfile& B) noexcept
{
	return A.Key < B.Key;
}

bool FFoliageCookRecords::InstanceLess(const FFoliagePlacement& A, const FFoliagePlacement& B) noexcept
{
	return A.Key < B.Key;
}

bool FFoliageCookRecords::TileLess(const FFoliageTile& A, const FFoliageTile& B) noexcept
{
	return std::tie(A.X, A.Y) < std::tie(B.X, B.Y);
}

bool FFoliageCookRecords::IsTile(const FFoliageTile& Tile) noexcept
{
	return !Tile.RegionalSigma || FFoliageGeometry::IsDensity(*Tile.RegionalSigma);
}

bool FFoliageCookRecords::HasProfile(const FFoliageCookedData& Data, const FFoliagePlacement& Placement) noexcept
{
	FFoliageProfile Key;
	Key.Key = Placement.ProfileKey;
	return std::binary_search(Data.Profiles.begin(), Data.Profiles.end(), Key, ProfileLess);
}

void FFoliageCookRecords::Sort(FFoliageCookedData& Data)
{
	std::sort(Data.Profiles.begin(), Data.Profiles.end(), ProfileLess);
	std::sort(Data.Placements.begin(), Data.Placements.end(), InstanceLess);
	std::sort(Data.Tiles.begin(), Data.Tiles.end(), TileLess);
}

bool FFoliageCookRecords::Validate(const FFoliageCookedData& Data) noexcept
{
	if (!FFoliageGeometry::IsGridLayout(Data.Layout))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Data.Profiles.size(); ++Index)
	{
		if (!FFoliageGeometry::IsProfile(Data.Profiles[Index])
			|| (Index != 0 && !ProfileLess(Data.Profiles[Index - 1], Data.Profiles[Index])))
		{
			return false;
		}
	}
	for (std::size_t Index = 0; Index < Data.Placements.size(); ++Index)
	{
		const FFoliagePlacement& Placement = Data.Placements[Index];
		if (!FFoliageGeometry::IsPlacement(Placement) || !HasProfile(Data, Placement)
			|| (Index != 0 && !InstanceLess(Data.Placements[Index - 1], Placement)))
		{
			return false;
		}
	}
	for (std::size_t Index = 0; Index < Data.Tiles.size(); ++Index)
	{
		if (!IsTile(Data.Tiles[Index]) || (Index != 0 && !TileLess(Data.Tiles[Index - 1], Data.Tiles[Index])))
		{
			return false;
		}
	}
	return true;
}

void FFoliageCookRecords::WriteProfile(const FFoliageProfile& Profile, FFoliageByteWriter& Writer)
{
	Writer.Write(Profile.Key);
	Writer.Write(Profile.SourceHash);
	Writer.Write(Profile.SamplingVersion);
	Writer.Write(std::uint32_t{0});
	Writer.WriteVector(Profile.RadiiMetres);
	Writer.WriteDouble(Profile.SigmaLow);
	Writer.WriteDouble(Profile.SigmaHigh);
	Writer.WriteDouble(Profile.SplitHeightMetres);
	Writer.Write(std::uint64_t{0});
}

void FFoliageCookRecords::WriteInstance(const FFoliagePlacement& Placement, FFoliageByteWriter& Writer)
{
	Writer.Write(Placement.Key);
	Writer.Write(Placement.ProfileKey);
	Writer.WriteVector(Placement.CentreMetres);
	Writer.WriteVector(Placement.Scale);
	Writer.WriteVector(Placement.Rotation.X);
	Writer.WriteVector(Placement.Rotation.Y);
	Writer.WriteVector(Placement.Rotation.Z);
	Writer.WriteDouble(Placement.DensityMultiplier);
}

void FFoliageCookRecords::WriteTile(const FFoliageTile& Tile, FFoliageByteWriter& Writer)
{
	Writer.Write(std::bit_cast<std::uint32_t>(Tile.X));
	Writer.Write(std::bit_cast<std::uint32_t>(Tile.Y));
	const std::uint32_t Flags = (Tile.bIsLoaded ? LoadedFlag : 0u) | (Tile.RegionalSigma ? RegionalFlag : 0u);
	Writer.Write(Flags);
	Writer.Write(std::uint32_t{0});
	Writer.WriteDouble(Tile.RegionalSigma.value_or(0.0));
	Writer.Write(std::uint64_t{0});
}

void FFoliageCookRecords::Write(const FFoliageCookedData& Data, FFoliageByteWriter& Writer)
{
	for (const FFoliageProfile& Profile : Data.Profiles)
	{
		WriteProfile(Profile, Writer);
	}
	for (const FFoliagePlacement& Placement : Data.Placements)
	{
		WriteInstance(Placement, Writer);
	}
	for (const FFoliageTile& Tile : Data.Tiles)
	{
		WriteTile(Tile, Writer);
	}
}

bool FFoliageCookRecords::ReadProfiles(FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliageProfile>& Profiles)
{
	for (FFoliageProfile& Profile : Profiles)
	{
		Profile.Key = Reader.Read<FFoliageKey>();
		Profile.SourceHash = Reader.Read<std::uint64_t>();
		Profile.SamplingVersion = Reader.Read<std::uint32_t>();
		if (Reader.Read<std::uint32_t>() != 0)
		{
			return false;
		}
		Profile.RadiiMetres = Reader.ReadVector();
		Profile.SigmaLow = Reader.ReadDouble();
		Profile.SigmaHigh = Reader.ReadDouble();
		Profile.SplitHeightMetres = Reader.ReadDouble();
		if (Reader.Read<std::uint64_t>() != 0)
		{
			return false;
		}
	}
	return true;
}

bool FFoliageCookRecords::ReadInstances(
	FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliagePlacement>& Instances)
{
	for (FFoliagePlacement& Placement : Instances)
	{
		Placement.Key = Reader.Read<FFoliageKey>();
		Placement.ProfileKey = Reader.Read<FFoliageKey>();
		Placement.CentreMetres = Reader.ReadVector();
		Placement.Scale = Reader.ReadVector();
		Placement.Rotation.X = Reader.ReadVector();
		Placement.Rotation.Y = Reader.ReadVector();
		Placement.Rotation.Z = Reader.ReadVector();
		Placement.DensityMultiplier = Reader.ReadDouble();
	}
	return true;
}

bool FFoliageCookRecords::ReadTiles(FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliageTile>& Tiles)
{
	for (FFoliageTile& Tile : Tiles)
	{
		Tile.X = std::bit_cast<std::int32_t>(Reader.Read<std::uint32_t>());
		Tile.Y = std::bit_cast<std::int32_t>(Reader.Read<std::uint32_t>());
		const std::uint32_t Flags = Reader.Read<std::uint32_t>();
		if ((Flags & ~(LoadedFlag | RegionalFlag)) != 0 || Reader.Read<std::uint32_t>() != 0)
		{
			return false;
		}
		Tile.bIsLoaded = (Flags & LoadedFlag) != 0;
		const double Sigma = Reader.ReadDouble();
		if (Reader.Read<std::uint64_t>() != 0 || ((Flags & RegionalFlag) == 0 && Sigma != 0.0))
		{
			return false;
		}
		if ((Flags & RegionalFlag) != 0)
		{
			Tile.RegionalSigma = Sigma;
		}
	}
	return true;
}
}
