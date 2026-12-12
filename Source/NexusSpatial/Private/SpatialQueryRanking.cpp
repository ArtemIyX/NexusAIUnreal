#include "SpatialQueryJobData.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <tuple>

namespace Nexus::Spatial
{
class FSpatialQueryRanking
{
public:
	[[nodiscard]] static bool Precedes(double A, const FSpatialQueryKey& KeyA, double B, const FSpatialQueryKey& KeyB) noexcept
	{
		if (A != B)
		{
			return A > B;
		}
		return std::tie(KeyA.Source, KeyA.Point.Edge, KeyA.Point.Sample)
			< std::tie(KeyB.Source, KeyB.Point.Edge, KeyB.Point.Sample);
	}
};

bool FSpatialQueryJobData::OrderCandidates(const FSpatialQueryCandidate& A, const FSpatialQueryCandidate& B) noexcept
{
	return FSpatialQueryRanking::Precedes(A.Upper, A.Row.Key, B.Upper, B.Row.Key);
}

bool FSpatialQueryJobData::Precedes(const FSpatialQueryRow& A, const FSpatialQueryRow& B) noexcept
{
	return FSpatialQueryRanking::Precedes(A.Score, A.Key, B.Score, B.Key);
}

bool FSpatialQueryJobData::PrecedesOverwatch(const FSpatialQueryRow& A, const FSpatialQueryRow& B) noexcept
{
	if (A.VisibleFraction == B.VisibleFraction && A.PathCost != B.PathCost)
	{
		return A.PathCost < B.PathCost;
	}
	return Precedes(A, B);
}

bool FSpatialQueryJobData::CouldRank(const FSpatialQueryCandidate& Candidate) const noexcept
{
	if (Request.Overwatch || Result.Count < Request.Definition.ResultLimit)
	{
		return true;
	}
	const FSpatialQueryRow& Worst = Result.Rows[Result.Count - 1];
	return FSpatialQueryRanking::Precedes(Candidate.Upper, Candidate.Row.Key, Worst.Score, Worst.Key);
}

void FSpatialQueryJobData::Rank(const FSpatialQueryRow& Row) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryRank);
	const std::size_t Limit = Request.Definition.ResultLimit;
	const std::span<FSpatialQueryRow> Occupied = std::span{Result.Rows}.first(Result.Count);
	const std::size_t Index = static_cast<std::size_t>(
		std::ranges::lower_bound(Occupied, Row, Request.Overwatch ? &PrecedesOverwatch : &Precedes) - Occupied.begin());
	if (Index == Limit)
	{
		return;
	}
	const std::size_t Retained = std::min(Result.Count, Limit - 1);
	std::move_backward(Result.Rows.begin() + Index, Result.Rows.begin() + Retained, Result.Rows.begin() + Retained + 1);
	Result.Rows[Index] = Row;
	Result.Count = std::min(Result.Count + 1, Limit);
}
}
