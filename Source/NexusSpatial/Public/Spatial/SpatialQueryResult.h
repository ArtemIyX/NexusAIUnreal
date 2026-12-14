#pragma once

#include "Spatial/SpatialQueryDiagnostics.h"
#include "Spatial/SpatialQueryLimits.h"
#include "Spatial/SpatialQueryRow.h"
#include "Spatial/SpatialQueryStats.h"
#include "Spatial/SpatialRevision.h"
#include <array>
#include <span>

namespace Nexus::Spatial
{
struct FSpatialQueryResult
{
	FSpatialRevision Revision;
	std::uint64_t DefinitionId = 0;
	FSpatialQueryStats Stats;
	FSpatialQueryDiagnosticsLease Diagnostics;
	std::array<FSpatialQueryRow, FSpatialQueryLimits::MaxResults> Rows;
	std::size_t Count = 0;
	FSpatialRevision TerrainRevision;
	FSpatialRevision ExposureRevision;

	[[nodiscard]] std::span<const FSpatialQueryRow> GetRows() const noexcept { return std::span{Rows}.first(Count); }
};
}
