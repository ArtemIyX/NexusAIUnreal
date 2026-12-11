#include "VisionStorage.h"

#include "Selection/CandidateView.h"
#include "VisionMath.h"
#include "VisionTrace.h"

#include <algorithm>
#include <bit>
#include <cmath>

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
	if (Visits == 0)
	{
		return;
	}

	const double Range = Profile.RangeMetres * Observer.ViewRangeScale;
	const double Tolerance = Profile.EndpointToleranceMetres;
	const FCandidateView View{
		Observer, Range * Range, Tolerance * Tolerance, FVisionMath::Dot(Observer.Forward, Observer.Forward)};
	for (const FVisionCandidateRef& Ref : References.first(Visits))
	{
		if (Ref.Prefilter == EVisionPrefilter::Occluded || Ref.TargetIndex >= Frame.Targets.size()
			|| Ref.Expected.Id == Observer.Entity.Id || Frame.Targets[Ref.TargetIndex].Entity != Ref.Expected)
		{
			++Counters.CandidateRejected;
			continue;
		}

		const FVisionTarget& Target = Frame.Targets[Ref.TargetIndex];
		FCandidate Candidate;
		if (!EvaluateCandidate(Candidate, View, Target))
		{
			++Counters.CandidateRejected;
			continue;
		}
		Candidate.Key = {Observer.Entity, Target.Entity, Observer.Audience};
		Candidate.ObserverIndex = Index;
		Candidate.TargetIndex = Ref.TargetIndex;
		Candidate.bIsEngaged = bIsEngaged;
		Gathered.push_back(Candidate);
	}
}

bool FVisionStorage::EvaluateCandidate(
	FCandidate& Candidate, const FCandidateView& View, const FVisionTarget& Target) const noexcept
{
	const FVisionObserver& Observer = View.Observer;
	if ((Target.PointMask & FVisionMath::PointBit(0)) == 0 || !FVisionMath::IsPosition(Target.Points[0])
		|| !FVisionMath::IsBounded(Target.Threat, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.AngularSize, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.Motion, FVisionMath::MaxFactor)
		|| !FVisionMath::IsBounded(Target.Contrast, FVisionMath::MaxFactor))
	{
		return false;
	}
	const FVisionVector Delta = FVisionMath::Subtract(Target.Points[0], Observer.Eye);
	const double DistanceSquared = FVisionMath::Dot(Delta, Delta);
	if (DistanceSquared <= View.MinimumDistanceSquared || DistanceSquared > View.RangeSquared)
	{
		return false;
	}
	const double DirectionCosine =
		FVisionMath::Dot(Delta, Observer.Forward) / std::sqrt(DistanceSquared * View.ForwardLengthSquared);
	std::size_t Zone = 0;
	while (Zone < Cosines.size() && DirectionCosine + FVisionMath::AngularTolerance < Cosines[Zone])
	{
		++Zone;
	}
	if (Zone == Cosines.size())
	{
		return false;
	}
	Candidate.Available = FindAvailablePoints(View, Target);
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

FVisionPointMask FVisionStorage::FindAvailablePoints(
	const FCandidateView& View, const FVisionTarget& Target) const noexcept
{
	constexpr FVisionPointMask ChestBit = FVisionMath::PointBit(0);
	const std::uint32_t ConfiguredPoints = (1U << Profile.Limits.MaxBodyPoints) - 1U;
	std::uint32_t Remaining =
		(static_cast<std::uint32_t>(Target.PointMask) & ConfiguredPoints) & ~std::uint32_t{ChestBit};
	FVisionPointMask Available = ChestBit;
	while (Remaining != 0)
	{
		const std::size_t Point = static_cast<std::size_t>(std::countr_zero(Remaining));
		Remaining &= Remaining - 1U;
		const FVisionVector& Position = Target.Points[Point];
		if (!FVisionMath::IsPosition(Position))
		{
			continue;
		}
		const FVisionVector Delta = FVisionMath::Subtract(Position, View.Observer.Eye);
		const double LengthSquared = FVisionMath::Dot(Delta, Delta);
		if (LengthSquared > View.MinimumDistanceSquared && LengthSquared <= View.RangeSquared)
		{
			Available |= FVisionMath::PointBit(Point);
		}
	}
	return Available;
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
