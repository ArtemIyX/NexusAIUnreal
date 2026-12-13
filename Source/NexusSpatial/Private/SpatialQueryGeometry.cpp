#include "SpatialQueryJobData.h"
#include "Spatial/SpatialCoverPeek.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
class FSpatialQueryGeometry
{
public:
	static constexpr double CrouchedEye = 0.65;
	static constexpr double OverEye = 1.25;
	static constexpr double UprightEye = 1.55;
	static constexpr double LowMovement = 0.25;
	static constexpr double PeekOffset = 0.6;
	static constexpr double PeekProjection = 0.35;
	static constexpr double BodyRadius = 0.25;
	static constexpr double Foot = 0.05;
	static constexpr double Head = 1.75;
	static constexpr double LateralQuality = 1.0;
	static constexpr double OverQuality = 0.75;
	static constexpr double UprightQuality = 0.5;

	[[nodiscard]] static FSpatialPoint Eye(const FSpatialPoint& Base, double Height) noexcept
	{
		return {Base.X, Base.Y, Base.Z + Height};
	}

	static void Add(FSpatialQueryRayBlock& Block, const FSpatialPoint& Start, const FSpatialPoint& End) noexcept
	{
		Block.Rays[Block.Count++] = {Start, End};
	}

	static void AddClearance(const FSpatialPoint& Base, FSpatialQueryRayBlock& Block) noexcept;
};

void FSpatialQueryGeometry::AddClearance(const FSpatialPoint& Base, FSpatialQueryRayBlock& Block) noexcept
{
	constexpr std::array<FSpatialPoint, 5> Offsets{{{}, {BodyRadius, 0, 0}, {-BodyRadius, 0, 0},
		{0, BodyRadius, 0}, {0, -BodyRadius, 0}}};
	for (const FSpatialPoint& Offset : Offsets)
	{
		const FSpatialPoint Position{Base.X + Offset.X, Base.Y + Offset.Y, Base.Z};
		Add(Block, Eye(Position, Foot), Eye(Position, Head));
	}
	Block.Clearance = Block.Count;
}

ESpatialStatus FSpatialQueryJobData::AddPeek(const FSpatialQueryCandidate& Candidate,
	ESpatialQueryPose Pose, FSpatialQueryRayBlock& Block) noexcept
{
	using FGeometry = FSpatialQueryGeometry;
	const FSpatialPoint& Base = Candidate.Row.Location.Position;
	const std::size_t FirstRay = Block.Count;
	double Quality = FGeometry::OverQuality;
	FSpatialPoint Eye = FGeometry::Eye(Base, FGeometry::OverEye);
	if (Pose != ESpatialQueryPose::PeekOver)
	{
		const double Offset = Pose == ESpatialQueryPose::PeekLeft ? FGeometry::PeekOffset : -FGeometry::PeekOffset;
		const FSpatialPoint Desired{Base.X + Candidate.Normal.Y * Offset,
			Base.Y - Candidate.Normal.X * Offset, Base.Z};
		FSpatialNavLocation Destination;
		ESpatialStatus Status;
		if (Navigation)
		{
			++Stats.Projections;
			Status = Navigation->Project(Request.Revision, {Desired, FGeometry::PeekProjection}, Destination);
		}
		else
		{
			const std::size_t Side = Pose == ESpatialQueryPose::PeekLeft ? 0 : 1;
			const auto& Cached = PeekResults[BuildingCandidate][Side];
			if (!Cached.bKnown)
			{
				PeekCandidate = BuildingCandidate;
				PeekSide = Side;
				PeekProjection = {Desired, FGeometry::PeekProjection};
				bNeedsPeek = true;
				return ESpatialStatus::Pending;
			}
			Destination = Cached.Location;
			Status = Cached.Status;
		}
		if (Status != ESpatialStatus::Ready)
		{
			return Status == ESpatialStatus::Pending ? ESpatialStatus::Failed : Status;
		}
		if (Destination.Polygon == 0 || !IsPositionValid(Destination.Position))
		{
			return ESpatialStatus::Failed;
		}
		if (Destination.Polygon != Candidate.Row.Location.Polygon || Destination.Position == Base
			|| Distance(Desired, Destination.Position) > FGeometry::PeekProjection)
		{
			return ESpatialStatus::Empty;
		}
		Eye = FGeometry::Eye(Destination.Position, FGeometry::CrouchedEye);
		if (Eye == Request.Target)
		{
			return ESpatialStatus::Empty;
		}
		Quality = FGeometry::LateralQuality;
		FGeometry::Add(Block, FGeometry::Eye(Base, FGeometry::LowMovement),
			FGeometry::Eye(Destination.Position, FGeometry::LowMovement));
		FGeometry::Add(Block, FGeometry::Eye(Base, FGeometry::CrouchedEye), Eye);
	}
	else
	{
		if (Eye == Request.Target)
		{
			return ESpatialStatus::Empty;
		}
		FGeometry::Add(Block, FGeometry::Eye(Base, FGeometry::CrouchedEye), Eye);
	}
	FGeometry::Add(Block, Eye, Request.Target);
	Block.Poses[Block.PoseCount++] = {Eye, Pose, FirstRay, Block.Count - FirstRay, Quality};
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryJobData::BuildBlock(std::size_t CandidateIndex, FSpatialQueryRayBlock& Block) noexcept
{
	using FGeometry = FSpatialQueryGeometry;
	BuildingCandidate = CandidateIndex;
	const FSpatialQueryCandidate& Candidate = Candidates[CandidateIndex];
	const FSpatialPoint& Base = Candidate.Row.Location.Position;
	const bool bIsFiring = Request.Definition.Kind == ESpatialQueryKind::FindFiringPosition;
	const bool bIsFallback = Candidate.Row.Key.Source == ESpatialQuerySource::NavRing;
	Block = {};
	Block.Candidate = CandidateIndex;
	if (Request.Overwatch)
	{
		return BuildOverwatchBlock(Block);
	}
	Block.bNeedsShelter = !bIsFiring || !bIsFallback || Request.Definition.MinCoverage > 0.0;
	Block.bChecksShelter = Block.bNeedsShelter || Request.Definition.Weights.Coverage > 0.0;
	if (bIsFallback)
	{
		FGeometry::AddClearance(Base, Block);
	}
	if (Block.bChecksShelter)
	{
		const FSpatialPoint Eye = FGeometry::Eye(Base, FGeometry::CrouchedEye);
		if (Eye != Request.Target)
		{
			FGeometry::Add(Block, Eye, Request.Target);
		}
		else if (Block.bNeedsShelter)
		{
			return ESpatialStatus::Empty;
		}
		else
		{
			Block.bChecksShelter = false;
		}
	}
	if (!bIsFiring)
	{
		return ESpatialStatus::Ready;
	}
	if (bIsFallback)
	{
		const FSpatialPoint Eye = FGeometry::Eye(Base, FGeometry::UprightEye);
		if (Eye == Request.Target)
		{
			return ESpatialStatus::Empty;
		}
		Block.Poses[Block.PoseCount++] = {Eye, ESpatialQueryPose::Upright, Block.Count, 1, FGeometry::UprightQuality};
		FGeometry::Add(Block, Eye, Request.Target);
		return ESpatialStatus::Ready;
	}

	constexpr std::array<ESpatialCoverPeek, 3> Flags{ESpatialCoverPeek::Left, ESpatialCoverPeek::Right, ESpatialCoverPeek::Over};
	constexpr std::array<ESpatialQueryPose, Flags.size()> Poses{
		ESpatialQueryPose::PeekLeft, ESpatialQueryPose::PeekRight, ESpatialQueryPose::PeekOver};
	for (std::size_t Index = 0; Index < Flags.size(); ++Index)
	{
		if ((Candidate.Peeks & static_cast<std::uint8_t>(Flags[Index])) == 0)
		{
			continue;
		}
		const ESpatialStatus Status = AddPeek(Candidate, Poses[Index], Block);
		if (Status != ESpatialStatus::Ready && Status != ESpatialStatus::Empty)
		{
			return Status;
		}
	}
	return Block.PoseCount != 0 ? ESpatialStatus::Ready : ESpatialStatus::Empty;
}

ESpatialStatus FSpatialQueryJobData::BuildOverwatchBlock(FSpatialQueryRayBlock& Block) const noexcept
{
	static_assert(FSpatialOverwatchDefinition::MaxSamples <= FSpatialQueryLimits::MaxRaysPerCandidate);
	static_assert(FSpatialOverwatchDefinition::MaxSamples <= std::numeric_limits<std::uint8_t>::digits);
	const FSpatialOverwatchRequest& Overwatch = *Request.Overwatch;
	Block.ObservationEye = FSpatialQueryGeometry::Eye(Candidates[Block.Candidate].Row.Location.Position,
		Overwatch.Definition.EyeHeight);
	if (!IsPositionValid(Block.ObservationEye))
	{
		return ESpatialStatus::Empty;
	}
	for (std::size_t Index = 0; Index < Overwatch.Samples.size(); ++Index)
	{
		const FSpatialPoint& Aim = Overwatch.Samples[Index].Aim;
		if (Block.ObservationEye == Aim)
		{
			Block.CoincidentSampleMask |= static_cast<std::uint8_t>(1U << Index);
		}
		else
		{
			FSpatialQueryGeometry::Add(Block, Block.ObservationEye, Aim);
		}
	}
	return ESpatialStatus::Ready;
}
}
