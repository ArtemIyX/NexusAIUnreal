#include "VisionStorage.h"

#include "VisionMath.h"

#include <algorithm>
#include <cmath>

#include "VisionTrace.h"

namespace Nexus::Vision
{
void FVisionStorage::Gather(const FVisionFrame& Frame) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_GatherCandidates);
	const FVisionTimer Timer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::GatherNs));
	Gathered.clear();
	for (std::size_t Index = 0; Index < Frame.Observers.size(); ++Index)
	{
		GatherObserver(Frame, Index, true);
	}
	for (std::size_t Index = 0; Index < Frame.Observers.size(); ++Index)
	{
		GatherObserver(Frame, Index, false);
	}
}

void FVisionStorage::GatherObserver(const FVisionFrame& Frame, const std::size_t Index, const bool bIsEngaged) noexcept
{
	const FVisionObserver& Observer = Frame.Observers[Index];
	const std::span<const FVisionCandidateRef> References = bIsEngaged ? Observer.Engaged : Observer.Nearby;
	const std::size_t Visits =
		std::min(References.size(), Profile.Limits.MaxCandidateVisits - Counters.CandidateVisits);
	Counters.CandidateVisits += Visits;
	Counters.CandidateDeferred = FVisionMath::SaturatingAdd(Counters.CandidateDeferred, References.size() - Visits);
	for (const FVisionCandidateRef& Ref : References.first(Visits))
	{
		FCandidate Candidate;
		Candidate.ObserverIndex = Index;
		Candidate.bIsEngaged = bIsEngaged;
		Visit(Frame, Ref, Candidate);
	}
}

void FVisionStorage::Visit(const FVisionFrame& Frame, const FVisionCandidateRef& Ref, FCandidate& Candidate) noexcept
{
	const FVisionObserver& Observer = Frame.Observers[Candidate.ObserverIndex];
	if (Ref.Prefilter == EVisionPrefilter::Occluded || Ref.TargetIndex >= Frame.Targets.size()
		|| Ref.Expected.Id == Observer.Entity.Id || Frame.Targets[Ref.TargetIndex].Entity != Ref.Expected)
	{
		++Counters.CandidateRejected;
		return;
	}
	const FVisionTarget& Target = Frame.Targets[Ref.TargetIndex];
	if (!EvaluateCandidate(Candidate, Observer, Target))
	{
		++Counters.CandidateRejected;
		return;
	}
	Candidate.Key = {Observer.Entity, Target.Entity, Observer.Audience};
	Candidate.TargetIndex = Ref.TargetIndex;
	Gathered.push_back(Candidate);
}

bool FVisionStorage::EvaluateCandidate(
	FCandidate& Candidate, const FVisionObserver& Observer, const FVisionTarget& Target) const noexcept
{
	if ((Target.PointMask & FVisionMath::PointBit(0)) == 0 || !FVisionMath::IsPosition(Target.Points[0])
		|| !FVisionMath::IsBounded(Target.Threat, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.AngularSize, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.Motion, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.Contrast, FVisionMath::MaxFactor))
	{
		return false;
	}
	const double Range = Profile.RangeMetres * Observer.ViewRangeScale;
	const double RangeSquared = Range * Range;
	const double MinSquared = Profile.EndpointToleranceMetres * Profile.EndpointToleranceMetres;
	const FVisionVector Delta = FVisionMath::Subtract(Target.Points[0], Observer.Eye);
	const double DistanceSquared = FVisionMath::Dot(Delta, Delta);
	if (DistanceSquared <= MinSquared || DistanceSquared > RangeSquared)
	{
		return false;
	}
	const double DirectionCosine = FVisionMath::Dot(Delta, Observer.Forward)
								 / std::sqrt(DistanceSquared * FVisionMath::Dot(Observer.Forward, Observer.Forward));
	std::size_t Zone = 0;
	while (Zone < Cosines.size() && DirectionCosine + FVisionMath::AngularTolerance < Cosines[Zone])
	{
		++Zone;
	}
	if (Zone == Cosines.size())
	{
		return false;
	}
	Candidate.Available = FVisionMath::PointBit(0);
	for (std::size_t Point = 1; Point < Profile.Limits.MaxBodyPoints; ++Point)
	{
		const FVisionPointMask Bit = FVisionMath::PointBit(Point);
		if ((Target.PointMask & Bit) == 0 || !FVisionMath::IsPosition(Target.Points[Point]))
		{
			continue;
		}
		const FVisionVector PointDelta = FVisionMath::Subtract(Target.Points[Point], Observer.Eye);
		const double LengthSquared = FVisionMath::Dot(PointDelta, PointDelta);
		if (LengthSquared > MinSquared && LengthSquared <= RangeSquared)
		{
			Candidate.Available |= Bit;
		}
	}
	const double MotionBoost = Zone == Cosines.size() - 1 ? Profile.PeripheralMotionBoost : 1.0;
	Candidate.DistanceSquared = DistanceSquared;
	Candidate.Threat = Target.Threat;
	Candidate.AngularSize = Target.AngularSize;
	Candidate.Motion = Target.Motion;
	Candidate.Zone = static_cast<std::uint8_t>(Zone);
	Candidate.Tier = Observer.Tier;
	Candidate.Gain = Target.AngularSize * Target.Contrast * (1.0 + Target.Motion * MotionBoost) * Profile.ZoneGain[Zone]
				   * Observer.AttentionGain;
	Candidate.bHasRecognitionCue = Target.bHasRecognitionCue;
	return true;
}

bool FVisionStorage::CandidateIsBetter(const FCandidate& Lhs, const FCandidate& Rhs) noexcept
{
	if (Lhs.bIsEngaged != Rhs.bIsEngaged)
	{
		return Lhs.bIsEngaged;
	}
	if (Lhs.Threat != Rhs.Threat)
	{
		return Lhs.Threat > Rhs.Threat;
	}
	if (Lhs.AngularSize != Rhs.AngularSize)
	{
		return Lhs.AngularSize > Rhs.AngularSize;
	}
	if (Lhs.Motion != Rhs.Motion)
	{
		return Lhs.Motion > Rhs.Motion;
	}
	if (Lhs.Zone != Rhs.Zone)
	{
		return Lhs.Zone < Rhs.Zone;
	}
	return Lhs.Key < Rhs.Key;
}

bool FVisionStorage::CandidateKeyLess(const FCandidate& Lhs, const FCandidate& Rhs) noexcept
{
	return Lhs.Key < Rhs.Key;
}
}
