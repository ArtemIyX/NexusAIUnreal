#pragma once

#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "Foliage/Data/Structs/FoliageMedium.h"
#include "Foliage/Data/Structs/FoliageSnapshotStats.h"
#include "Grid/FoliageCell.h"
#include "Grid/FoliageCellReference.h"
#include "Grid/FoliagePreparedInstance.h"
#include "Grid/FoliageTileCellRange.h"

namespace Nexus::Foliage
{
class FFoliageSnapshotStorage
{
public:
	FFoliageRevision Revision = 0;
	double CellSize = 2.0;
	std::int32_t TileSide = 32;
	bool bHasFarCellAverages = false;
	std::optional<double> DefaultRegionalSigma{};
	double FogSigma = 0.0;
	double FogBase = 0.0;
	double FogFalloff = 0.0;
	FFoliageCookedData Scene{};
	std::vector<FFoliageMedium> Media{};
	std::vector<FFoliagePreparedInstance> PreparedInstances{};
	std::vector<FFoliageCellReference> References{};
	std::vector<FFoliageCell> Cells{};
	std::vector<FFoliageTileCellRange> TileCellRanges{};
	std::vector<std::uint32_t> DirectCells{};
	FFoliageSnapshotStats Stats{};
};
}
