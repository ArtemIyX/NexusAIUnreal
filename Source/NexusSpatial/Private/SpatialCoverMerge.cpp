#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace Nexus::Spatial
{
class FSpatialCoverOrder
{
public:
	[[nodiscard]] static bool KeyBefore(const FSpatialCoverPoint& A, const FSpatialCoverPoint& B) noexcept
	{
		return A.Key.Edge != B.Key.Edge ? A.Key.Edge < B.Key.Edge : A.Key.Sample < B.Key.Sample;
	}

	[[nodiscard]] static bool QualityBefore(const FSpatialCoverPoint& A, const FSpatialCoverPoint& B) noexcept
	{
		const int CountA = std::popcount(A.CoveredDirections);
		const int CountB = std::popcount(B.CoveredDirections);
		return CountA != CountB ? CountA > CountB : KeyBefore(A, B);
	}
};

void FSpatialCoverGenerator::MergeDuplicates() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverMerge);
	const std::size_t Count = Candidate->PointCount;
	std::array<FSpatialCoverPoint, FSpatialCoverLimits::MaxSamples>& Points = Candidate->Points;
	std::sort(Points.begin(), Points.begin() + Count, &FSpatialCoverOrder::QualityBefore);
	Candidate->PointCount = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		if (!IsDuplicate(Points[Index]))
		{
			Points[Candidate->PointCount++] = Points[Index];
		}
	}
	std::sort(Points.begin(), Points.begin() + Candidate->PointCount, &FSpatialCoverOrder::KeyBefore);
}

bool FSpatialCoverGenerator::IsDuplicate(const FSpatialCoverPoint& Point) const noexcept
{
	constexpr double SimilarNormal = 0.95;
	for (const FSpatialCoverPoint& Earlier : Candidate->GetPoints())
	{
		const double Alignment = Point.WalkableNormal.X * Earlier.WalkableNormal.X + Point.WalkableNormal.Y * Earlier.WalkableNormal.Y;
		if (Alignment < SimilarNormal)
		{
			continue;
		}
		const FSpatialPoint& A = Point.Location.Position;
		const FSpatialPoint& B = Earlier.Location.Position;
		if (std::hypot(A.X - B.X, A.Y - B.Y, A.Z - B.Z) <= Config.MergeDistance)
		{
			return true;
		}
	}
	return false;
}
}
