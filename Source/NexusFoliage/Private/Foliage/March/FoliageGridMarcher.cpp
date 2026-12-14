#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "Geometry/FoliageGeometry.h"
#include "Grid/FoliageSnapshotStorage.h"
#include "March/FoliageCellMarch.h"
#include "March/FoliageFieldMarch.h"
#include "Profiling/FoliageInsights.h"
#include <cmath>

namespace Nexus::Foliage
{
FTransmittanceResult FFoliageGridMarcher::March(
	const FFoliageSnapshot& Snapshot, const FTransmittanceQuery& Query, const FFoliageMarchConfig& Config) noexcept
{
	NEXUS_FOLIAGE_SCOPE_IF(NexusFoliage_QueryNear, Query.Tier == ETransmittanceTier::Near);
	NEXUS_FOLIAGE_SCOPE_IF(NexusFoliage_QueryFar, Query.Tier == ETransmittanceTier::Far);
	NEXUS_FOLIAGE_SCOPE_IF(NexusFoliage_QueryRegional, Query.Tier == ETransmittanceTier::Regional);
	FTransmittanceResult Result{Query.Sequence, Query.Revision};
	if (!FFoliageGeometry::IsPosition(Query.From) || !FFoliageGeometry::IsPosition(Query.To) || Query.Sequence == 0
		|| (Query.Tier != ETransmittanceTier::Near && Query.Tier != ETransmittanceTier::Far
			&& Query.Tier != ETransmittanceTier::Regional)
		|| (Query.Purpose != ETransmittancePurpose::Body && Query.Purpose != ETransmittancePurpose::BrightSource)
		|| !std::isfinite(Config.FogStepMetres) || Config.FogStepMetres <= 0.0)
	{
		Result.Status = ETransmittanceStatus::InvalidInput;
		return Result;
	}
	if (Query.Revision != Snapshot.GetRevision())
	{
		return Result;
	}
	const FFoliageVector Delta = FFoliageGeometry::Subtract(Query.To, Query.From);
	const FFoliageSegment Segment{Query.From, Delta, FFoliageGeometry::Length(Delta)};
	if (Segment.Length <= 0.0)
	{
		Result.Status = ETransmittanceStatus::InvalidInput;
		return Result;
	}

	Result.Status = ETransmittanceStatus::Exact;
	FFoliageCellMarch Cells(*Snapshot.Storage, Segment, Config, Result);
	FFoliageFieldMarch Fields(*Snapshot.Storage, Segment, Config, Result);
	if (!Cells.Run(Query.Tier) || !Fields.Run())
	{
		Result.OpticalDepth = 0.0;
		return Result;
	}
	if (Query.Purpose == ETransmittancePurpose::BrightSource)
	{
		constexpr double BrightSourceDensityMultiplier = 0.3;
		Result.OpticalDepth *= BrightSourceDensityMultiplier;
	}
	Result.Transmittance = std::exp(-Result.OpticalDepth);
	return Result;
}
}
