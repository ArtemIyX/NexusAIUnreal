#include "SpatialQueryJobData.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialQueryJobData::SearchNavigation() noexcept
{
	const FSpatialQueryDefinition& Definition = Request.Definition;
	for (std::size_t Index = 0; Index < CandidateCount; ++Index)
	{
		Destinations[Index] = Candidates[Index].Row.Location;
	}
	const FSpatialReachabilityRequest Query{Request.Origin, std::span{Destinations}.first(CandidateCount),
		Definition.MaxPathCost, Definition.SearchNodeLimit};
	++Stats.NavSearches;
	const ESpatialStatus Status = Navigation->TestReachability(Request.Revision, Query, std::span{Paths}.first(CandidateCount));
	if (Status != ESpatialStatus::Ready)
	{
		return Status == ESpatialStatus::Pending || Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Status;
	}
	std::size_t Accepted = 0;
	for (std::size_t Index = 0; Index < CandidateCount; ++Index)
	{
		const FSpatialPathResult& Path = Paths[Index];
		if (!Path.bIsReachable)
		{
			continue;
		}
		if (!std::isfinite(Path.Cost) || Path.Cost < 0.0)
		{
			return ESpatialStatus::Failed;
		}
		if (Path.Cost > Definition.MaxPathCost)
		{
			continue;
		}
		const FSpatialQueryWeights& Weights = Definition.Weights;
		const double PathScore = Definition.MaxPathCost == 0.0 ? 1.0 : 1.0 - Path.Cost / Definition.MaxPathCost;
		FSpatialQueryCandidate& Candidate = Candidates[Index];
		Candidate.Row.PathCost = Path.Cost;
		Candidate.Known = Weights.Coverage * Candidate.Coverage + Weights.Protection * Candidate.Protection
			+ Weights.Proximity * Candidate.Proximity + Weights.Path * PathScore;
		const bool bIsFiring = Definition.Kind == ESpatialQueryKind::FindFiringPosition;
		const bool bCanGainCoverage = Candidate.Row.Key.Source == ESpatialQuerySource::NavRing;
		const double Additional = (bCanGainCoverage ? Weights.Coverage : 0.0) + (bIsFiring ? Weights.FiringPose : 0.0);
		Candidate.Upper = std::clamp((Candidate.Known + Additional) / WeightTotal, 0.0, 1.0);
		Candidates[Accepted++] = Candidate;
	}
	CandidateCount = Accepted;
	Stats.NavQualified = Accepted;
	if (Accepted == 0)
	{
		return ESpatialStatus::Empty;
	}
	std::ranges::sort(std::span{Candidates}.first(CandidateCount), &OrderCandidates);
	Stage = ESpatialQueryStage::Rays;
	return ESpatialStatus::Pending;
}
}
