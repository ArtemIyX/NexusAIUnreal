#include "SpatialQueryJobData.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
FSpatialReachabilityRequest FSpatialQueryJobData::BuildNavigationRequest() noexcept
{
	const FSpatialQueryDefinition& Definition = Request.Definition;
	for (std::size_t Index = 0; Index < CandidateCount; ++Index)
	{
		Destinations[Index] = Candidates[Index].Row.Location;
	}
	return {Request.Origin, std::span{Destinations}.first(CandidateCount), Definition.MaxPathCost, Definition.SearchNodeLimit, Request.Path};
}

ESpatialStatus FSpatialQueryJobData::SearchNavigation() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QuerySingleNavigation);
	const FSpatialReachabilityRequest Query = BuildNavigationRequest();
	const std::span<FSpatialPathResult> Results = std::span{Paths}.first(CandidateCount);
	const ESpatialStatus Status = Navigation->TestReachability(Request.Revision, Query, Results);
	return AcceptNavigation(Status, Results);
}

ESpatialStatus FSpatialQueryJobData::AcceptNavigation(ESpatialStatus Status, std::span<const FSpatialPathResult> Results, bool bCountSearch) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryNavScoring);
	if (bCountSearch) { ++Stats.NavSearches; }
	if (Status != ESpatialStatus::Ready)
	{
		return Status == ESpatialStatus::Pending || Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Status;
	}
	if (Results.size() != CandidateCount)
	{
		return ESpatialStatus::Failed;
	}
	const FSpatialQueryDefinition& Definition = Request.Definition;
	std::size_t Accepted = 0;
	for (std::size_t Index = 0; Index < CandidateCount; ++Index)
	{
		const FSpatialPathResult& Path = Results[Index];
		FSpatialQueryCandidate& Candidate = Candidates[Index];
		if (!Path.bIsReachable)
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::Unreachable);
			continue;
		}
		if (!std::isfinite(Path.Cost) || !std::isfinite(Path.Distance) || Path.Distance < 0.0
			|| Path.Cost < Path.Distance * Request.Path.Profile.MinFactor || !std::isfinite(Path.IntegratedExposure)
			|| Path.IntegratedExposure < 0.0 || Path.IntegratedExposure > Path.Distance
			|| Path.ExposureCoverage > ESpatialExposureCoverage::Incomplete)
		{
			return ESpatialStatus::Failed;
		}
		if (Path.Cost > Definition.MaxPathCost)
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::PathLimit);
			continue;
		}
		Candidate.Row.PathCost = Path.Cost;
		Candidate.Row.PathDistance = Path.Distance;
		Candidate.Row.PathExposure = Path.IntegratedExposure;
		Candidate.Row.PathExposureCoverage = Path.ExposureCoverage;
		if (Request.Overwatch)
		{
			Candidate.Upper = 1.0;
		}
		else
		{
			ScoreNavigation(Candidate);
		}
		RecordNavigation(Candidate);
		Candidates[Accepted++] = Candidate;
	}
	CandidateCount = Accepted;
	Stats.NavQualified = Accepted;
	if (Accepted == 0)
	{
		return ESpatialStatus::Empty;
	}
	if (!Request.Overwatch)
	{
		std::ranges::sort(std::span{Candidates}.first(CandidateCount), &OrderCandidates);
	}
	Stage = ESpatialQueryStage::Rays;
	return ESpatialStatus::Pending;
}

void FSpatialQueryJobData::ScoreNavigation(FSpatialQueryCandidate& Candidate) const noexcept
{
	const FSpatialQueryDefinition& Definition = Request.Definition;
	const FSpatialQueryWeights& Weights = Definition.Weights;
	const double PathScore = Definition.MaxPathCost == 0.0 ? 1.0 : 1.0 - Candidate.Row.PathCost / Definition.MaxPathCost;
	Candidate.Known = Weights.Coverage * Candidate.Coverage + Weights.Protection * Candidate.Protection
		+ Weights.Proximity * Candidate.Proximity + Weights.Path * PathScore;
	const bool bIsFiring = Definition.Kind == ESpatialQueryKind::FindFiringPosition;
	const bool bCanGainCoverage = Candidate.Row.Key.Source == ESpatialQuerySource::NavRing;
	const double Additional = (bCanGainCoverage ? Weights.Coverage : 0.0) + (bIsFiring ? Weights.FiringPose : 0.0);
	Candidate.Upper = std::clamp((Candidate.Known + Additional) / WeightTotal, 0.0, 1.0);
}
}
