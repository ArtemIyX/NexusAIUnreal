#include "Grid/FoliageGridBuild.h"
#include "Cooked/FoliageCookRecords.h"
#include "Geometry/FoliageGeometry.h"
#include "Grid/FoliageDirectCells.h"
#include "Grid/FoliageGridReferences.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <algorithm>

namespace Nexus::Foliage
{
bool FFoliageGridBuild::IsConfig(
	const FFoliageGridConfig& Config, const std::optional<FFoliageGridLayout>& SourceLayout) noexcept
{
	return FFoliageGeometry::IsGridLayout({Config.CellSizeMetres, Config.TileSideCells})
		&& (!SourceLayout || (Config.CellSizeMetres == SourceLayout->CellSizeMetres
			&& Config.TileSideCells == SourceLayout->TileSideCells));
}

bool FFoliageGridBuild::IsMedium(const FFoliageMedium& V) noexcept
{
	return V.Key != 0 && FFoliageGeometry::IsPosition(V.MinMetres) && FFoliageGeometry::IsPosition(V.MaxMetres)
		&& V.MinMetres.X < V.MaxMetres.X && V.MinMetres.Y < V.MaxMetres.Y && V.MinMetres.Z < V.MaxMetres.Z
		&& FFoliageGeometry::IsDensity(V.Sigma);
}

bool FFoliageGridBuild::MediumLess(const FFoliageMedium& A, const FFoliageMedium& B) noexcept
{
	return A.Key < B.Key;
}

bool FFoliageGridBuild::IsEnvironment(const FFoliageEnvironment& E) noexcept
{
	return FFoliageGeometry::IsDensity(E.FogSigma) && FFoliageGeometry::IsDensity(E.FogFalloffPerMetre)
		&& FFoliageGeometry::IsPosition({0.0, 0.0, E.FogBaseHeightMetres})
		&& std::all_of(E.SmokeAndGas.begin(), E.SmokeAndGas.end(), IsMedium);
}

bool FFoliageGridBuild::Debit(const std::size_t Count, const std::size_t Unit, std::size_t& Remaining) noexcept
{
	if (Count > Remaining / Unit)
	{
		return false;
	}
	Remaining -= Count * Unit;
	return true;
}

bool FFoliageGridBuild::IsBelowInputCaps(const FFoliageSnapshotInput& I, const FFoliageGridConfig& C) noexcept
{
	return I.Profiles.size() <= C.MaxProfiles && I.Placements.size() <= C.MaxInstances && I.Tiles.size() <= C.MaxTiles
		&& I.Tiles.size() <= std::numeric_limits<std::uint32_t>::max() && I.Environment.SmokeAndGas.size() <= C.MaxMedia;
}

bool FFoliageGridBuild::HasBaselineBytes(
	const FFoliageSnapshotInput& I, const FFoliageGridConfig& C, const std::size_t BaseBytes) noexcept
{
	std::size_t Remaining = C.MaxSnapshotBytes;
	return Debit(1, BaseBytes, Remaining) && Debit(I.Profiles.size(), sizeof(FFoliageProfile), Remaining)
		&& Debit(I.Placements.size(), sizeof(FFoliagePlacement) + sizeof(FFoliagePreparedInstance), Remaining)
		&& Debit(I.Tiles.size(), sizeof(FFoliageTile) + sizeof(FFoliageTileCellRange), Remaining)
		&& Debit(I.Environment.SmokeAndGas.size(), sizeof(FFoliageMedium), Remaining);
}

bool FFoliageGridBuild::CopyInput(
	const FFoliageSnapshotInput& I, const FFoliageGridConfig& C, FFoliageSnapshotStorage& S)
{
	S.Revision = I.Revision;
	S.CellSize = C.CellSizeMetres;
	S.TileSide = static_cast<std::int32_t>(C.TileSideCells);
	S.bHasFarCellAverages = C.bHasFarCellAverages;
	S.DefaultRegionalSigma = I.DefaultRegionalSigma;
	S.FogSigma = I.Environment.FogSigma;
	S.FogBase = I.Environment.FogBaseHeightMetres;
	S.FogFalloff = I.Environment.FogFalloffPerMetre;
	S.Scene.Layout = {C.CellSizeMetres, C.TileSideCells};
	if (!S.Scene.Profiles.TryAssign(I.Profiles.begin(), I.Profiles.end())
		|| !S.Scene.Placements.TryAssign(I.Placements.begin(), I.Placements.end())
		|| !S.Scene.Tiles.TryAssign(I.Tiles.begin(), I.Tiles.end()) || !S.TileCellRanges.TryResize(I.Tiles.size())
		|| !S.Media.TryAssign(I.Environment.SmokeAndGas.begin(), I.Environment.SmokeAndGas.end())
		|| !S.PreparedInstances.TryResize(S.Scene.Placements.size()))
	{
		return false;
	}
	FFoliageCookRecords::Sort(S.Scene);
	std::sort(S.Media.begin(), S.Media.end(), MediumLess);
	return true;
}

bool FFoliageGridBuild::ValidateStorage(const FFoliageSnapshotStorage& S) noexcept
{
	if (!FFoliageCookRecords::Validate(S.Scene))
	{
		return false;
	}
	for (std::size_t Index = 1; Index < S.Media.size(); ++Index)
	{
		if (!MediumLess(S.Media[Index - 1], S.Media[Index]))
		{
			return false;
		}
	}
	return true;
}

bool FFoliageGridBuild::SetStats(
	const FFoliageGridConfig& C, FFoliageSnapshotStorage& S, const std::size_t BaseBytes) noexcept
{
	std::size_t Remaining = C.MaxSnapshotBytes;
	if (!Debit(1, BaseBytes, Remaining) || !Debit(S.Scene.Profiles.capacity(), sizeof(FFoliageProfile), Remaining)
		|| !Debit(S.Scene.Placements.capacity(), sizeof(FFoliagePlacement), Remaining)
		|| !Debit(S.PreparedInstances.capacity(), sizeof(FFoliagePreparedInstance), Remaining)
		|| !Debit(S.Scene.Tiles.capacity(), sizeof(FFoliageTile), Remaining)
		|| !Debit(S.TileCellRanges.capacity(), sizeof(FFoliageTileCellRange), Remaining)
		|| !Debit(S.Media.capacity(), sizeof(FFoliageMedium), Remaining)
		|| !Debit(S.References.capacity(), sizeof(FFoliageCellReference), Remaining)
		|| !Debit(S.Cells.capacity(), sizeof(FFoliageCell), Remaining)
		|| !Debit(S.DirectCells.capacity(), sizeof(std::uint32_t), Remaining))
	{
		return false;
	}
	S.Stats = {S.Scene.Tiles.size(), S.Cells.size(), S.Scene.Placements.size(), S.References.size(),
		C.MaxSnapshotBytes - Remaining, 0};
	return true;
}

EFoliageBuildStatus FFoliageGridBuild::Populate(const FFoliageSnapshotInput& I, const FFoliageGridConfig& C,
	FFoliageSnapshotStorage& S, const std::size_t BaseBytes)
{
	if (!IsBelowInputCaps(I, C) || !HasBaselineBytes(I, C, BaseBytes))
	{
		return EFoliageBuildStatus::Capacity;
	}
	if (!IsConfig(C, I.SourceLayout) || I.Revision == 0 || !IsEnvironment(I.Environment)
		|| (I.DefaultRegionalSigma && !FFoliageGeometry::IsDensity(*I.DefaultRegionalSigma)))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	if (!CopyInput(I, C, S))
	{
		return EFoliageBuildStatus::Capacity;
	}
	if (!ValidateStorage(S))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	if (!SetStats(C, S, BaseBytes))
	{
		return EFoliageBuildStatus::Capacity;
	}
	const EFoliageBuildStatus Status = FFoliageGridReferences::Build(C, S);
	if (Status != EFoliageBuildStatus::Ready)
	{
		return Status;
	}
	if (!SetStats(C, S, BaseBytes))
	{
		return EFoliageBuildStatus::Capacity;
	}
	FFoliageDirectCells::Build(S, C.MaxSnapshotBytes - S.Stats.ReservedBytes);
	return SetStats(C, S, BaseBytes) ? EFoliageBuildStatus::Ready : EFoliageBuildStatus::Capacity;
}
}
