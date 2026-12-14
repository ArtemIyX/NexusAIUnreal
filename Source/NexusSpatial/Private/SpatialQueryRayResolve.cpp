#include "SpatialQueryJobData.h"
#include <algorithm>

namespace Nexus::Spatial
{
class FSpatialQueryClearance
{
public:
	[[nodiscard]] static bool IsBlocked(const FSpatialRayHit& Hit) noexcept { return Hit.bIsBlocking; }
};

ESpatialQueryDisposition FSpatialQueryJobData::ResolveBlock(const FSpatialQueryRayBlock& Block, std::span<const FSpatialRayHit> Results,
	FSpatialQueryRow& Out) const noexcept
{
	if (Request.Overwatch)
	{
		return ResolveOverwatchBlock(Block, Results, Out);
	}
	if (std::ranges::any_of(Results.first(Block.Clearance), &FSpatialQueryClearance::IsBlocked))
	{
		return ESpatialQueryDisposition::ClearanceBlocked;
	}
	const FSpatialQueryCandidate& Candidate = Candidates[Block.Candidate];
	FSpatialQueryRow Row = Candidate.Row;
	double Additional = 0.0;
	if (Block.bChecksShelter)
	{
		constexpr double TargetClearance = 0.05;
		const FSpatialRayHit& Hit = Results[Block.Clearance];
		const FSpatialPoint& ShelterEye = Block.Rays[Block.Clearance].Start;
		const bool bIsSheltered = Hit.bIsBlocking && Hit.Obstacle != 0 && Hit.Obstacle != Request.TargetObstacle
			&& (Candidate.Obstacle == 0 || Hit.Obstacle == Candidate.Obstacle)
			&& Hit.Distance + TargetClearance < Distance(ShelterEye, Request.Target);
		if (!bIsSheltered && Block.bNeedsShelter)
		{
			return ESpatialQueryDisposition::ShelterFailed;
		}
		Row.Eye = ShelterEye;
		if (bIsSheltered && Candidate.Row.Key.Source == ESpatialQuerySource::NavRing)
		{
			Additional = Request.Definition.Weights.Coverage;
		}
	}
	if (Request.Definition.Kind == ESpatialQueryKind::FindFiringPosition)
	{
		bool bHasPose = false;
		for (const FSpatialQueryPoseTest& Pose : std::span{Block.Poses}.first(Block.PoseCount))
		{
			const std::span<const FSpatialRayHit> Movement = Results.subspan(Pose.FirstRay, Pose.RayCount - 1);
			const FSpatialRayHit& Sight = Results[Pose.FirstRay + Pose.RayCount - 1];
			if (std::ranges::any_of(Movement, &FSpatialQueryClearance::IsBlocked)
				|| (Sight.bIsBlocking && (Request.TargetObstacle == 0 || Sight.Obstacle != Request.TargetObstacle)))
			{
				continue;
			}
			Row.Pose = Pose.Pose;
			Row.Eye = Pose.Eye;
			Additional += Request.Definition.Weights.FiringPose * Pose.Quality;
			bHasPose = true;
			break;
		}
		if (!bHasPose)
		{
			return ESpatialQueryDisposition::FiringPoseBlocked;
		}
	}
	Row.Score = std::clamp((Candidate.Known + Additional) / WeightTotal, 0.0, 1.0);
	Out = Row;
	return ESpatialQueryDisposition::Ranked;
}

ESpatialQueryDisposition FSpatialQueryJobData::ResolveOverwatchBlock(const FSpatialQueryRayBlock& Block,
	std::span<const FSpatialRayHit> Results, FSpatialQueryRow& Out) const noexcept
{
	const FSpatialOverwatchRequest& Overwatch = *Request.Overwatch;
	double VisibleWeight = 0.0;
	std::size_t RayIndex = 0;
	for (std::size_t Index = 0; Index < Overwatch.Samples.size(); ++Index)
	{
		const bool bIsAtEye = (Block.CoincidentSampleMask & (1U << Index)) != 0;
		const bool bIsVisible = bIsAtEye || !Results[RayIndex].bIsBlocking;
		RayIndex += !bIsAtEye;
		if (bIsVisible)
		{
			VisibleWeight += Overwatch.Samples[Index].Weight;
		}
	}
	Out = Candidates[Block.Candidate].Row;
	Out.Eye = Block.ObservationEye;
	Out.Pose = ESpatialQueryPose::Upright;
	Out.VisibleFraction = std::clamp(VisibleWeight / WeightTotal, 0.0, 1.0);
	Out.Score = Out.VisibleFraction;
	return Out.VisibleFraction >= Overwatch.Definition.MinVisibleFraction
		? ESpatialQueryDisposition::Ranked : ESpatialQueryDisposition::BelowVisibility;
}
}
