#include "VisionStorage.h"

#include "VisionMath.h"
#include "Vision/VisionRayPort.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace Nexus::Vision
{
bool FVisionStorage::IsValidProfile(const FVisionProfile& Settings) noexcept
{
	const FVisionLimits& Limits = Settings.Limits;
	if (Limits.MaxObservers == 0 || Limits.MaxTargets == 0 || Limits.MaxPairs == 0 || Limits.MaxCandidateVisits == 0 ||
		Limits.MaxRaysPerFrame == 0 || Limits.MaxOutstandingBatches == 0 || Limits.MaxBodyPoints == 0 ||
		Limits.MaxBodyPoints > VisionPointCount || Limits.EngagedReserve > Limits.MaxRaysPerFrame || Settings.NearCandidates == 0 ||
		Settings.FarCandidates == 0)
	{
		return false;
	}
	if (!FVisionMath::IsBounded(Settings.RangeMetres, FVisionMath::MaxRange) || Settings.RangeMetres == 0.0 ||
		!FVisionMath::IsBounded(Settings.RecognitionRangeMetres, FVisionMath::MaxRange) ||
		!FVisionMath::IsBounded(Settings.RecognitionVisibility, 1.0) ||
		!FVisionMath::IsBounded(Settings.EndpointToleranceMetres, Settings.RangeMetres) ||
		!FVisionMath::IsBounded(Settings.PeripheralMotionBoost, FVisionMath::MaxFactor))
	{
		return false;
	}
	double LastAngle = 0.0;
	for (std::size_t Index = 0; Index < Settings.HalfAnglesDegrees.size(); ++Index)
	{
		const double Angle = Settings.HalfAnglesDegrees[Index];
		if (!FVisionMath::IsBounded(Angle, 180.0) || Angle < LastAngle ||
			!FVisionMath::IsBounded(Settings.ZoneGain[Index], FVisionMath::MaxFactor))
		{
			return false;
		}
		LastAngle = Angle;
	}
	double Weight = 0.0;
	for (std::size_t Point = 0; Point < VisionPointCount; ++Point)
	{
		if (!FVisionMath::IsBounded(Settings.PointWeights[Point], 1.0) || Settings.EvidenceTtlUs[Point] == 0 ||
			Settings.EvidenceTtlUs[Point] > FVisionMath::MaxSimulationUs)
		{
			return false;
		}
		Weight += Settings.PointWeights[Point];
	}
	if (Weight <= 0.0 || Weight > 1.0 + FVisionMath::AngularTolerance || Settings.Thresholds[0] != 0.0 ||
		!FVisionMath::IsBounded(Settings.Hysteresis, Settings.Thresholds[1]) || Settings.MinimumHoldUs > FVisionMath::MaxSimulationUs)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Settings.Thresholds.size(); ++Index)
	{
		if (!FVisionMath::IsBounded(Settings.Thresholds[Index], 1.0) ||
			!FVisionMath::IsBounded(Settings.DecayPerSecond[Index], FVisionMath::MaxFactor) ||
			(Index != 0 && Settings.Thresholds[Index] <= Settings.Thresholds[Index - 1]))
		{
			return false;
		}
	}
	const std::array<FVisionTimeUs, 6> Intervals{Settings.EngagedRefreshUs, Settings.IdentifiedRefreshUs, Settings.NoticedRefreshUs,
												 Settings.UnseenRefreshUs,	Settings.FarRefreshUs,		  Settings.BatchTimeoutUs};
	for (const FVisionTimeUs Interval : Intervals)
	{
		if (Interval == 0 || Interval > FVisionMath::MaxSimulationUs)
		{
			return false;
		}
	}
	return Settings.MaxInitialRefreshDelayUs <= FVisionMath::MaxSimulationUs;
}

EVisionStatus FVisionStorage::MeasurePreparation(const FVisionProfile& Settings, FVisionPreparation& Out) noexcept
{
	if (!IsValidProfile(Settings))
	{
		return EVisionStatus::InvalidInput;
	}
	const FVisionLimits& Limits = Settings.Limits;
	// Each row retains at most K and cannot retain more entries than the visit budget.
	const std::size_t CandidateStride = std::min(std::max(Settings.NearCandidates, Settings.FarCandidates), Limits.MaxCandidateVisits);
	const std::size_t Max = Limits.MaxReservedBytes;
	constexpr std::size_t BufferByteLimit = RuntimeSupport::FBuffer<std::byte>::max_size();
	if (Max < sizeof(FVisionStorage) || Limits.MaxObservers > Max / CandidateStride || Limits.MaxPairs > Max / MaxTransitionsPerPair ||
		Limits.MaxOutstandingBatches > Max / Limits.MaxRaysPerFrame)
	{
		return EVisionStatus::CapacityExceeded;
	}
	const std::size_t Rows = Limits.MaxObservers * CandidateStride;
	const std::size_t Events = Limits.MaxPairs * MaxTransitionsPerPair;
	const std::size_t RayStorage = Limits.MaxOutstandingBatches * Limits.MaxRaysPerFrame;
	std::array<std::size_t, 14> Counts{Limits.MaxCandidateVisits,
									   Rows,
									   Limits.MaxObservers,
									   Rows,
									   Limits.MaxPairs,
									   Limits.MaxPairs,
									   Limits.MaxPairs,
									   Limits.MaxPairs,
									   Limits.MaxOutstandingBatches,
									   Limits.MaxOutstandingBatches,
									   Limits.MaxOutstandingBatches,
									   RayStorage,
									   Limits.MaxRaysPerFrame,
									   Events};
	const std::array<std::size_t, 14> Sizes{
		sizeof(FCandidate),	 sizeof(FCandidate),		sizeof(std::size_t),	  sizeof(FCandidate),		sizeof(FVisPair),
		sizeof(std::size_t), sizeof(std::size_t),		sizeof(FRayDue),		  sizeof(std::size_t),		sizeof(std::size_t),
		sizeof(FBatchSlot),	 sizeof(FVisionRayRequest), sizeof(FVisionRayResult), sizeof(FVisionTransition)};
	std::size_t Available = Max - sizeof(FVisionStorage);
	if (Limits.MaxPairs > Available / sizeof(FVisionObservation) ||
		Limits.MaxPairs > RuntimeSupport::FBuffer<FVisionObservation>::max_size())
	{
		return EVisionStatus::CapacityExceeded;
	}
	Available -= Limits.MaxPairs * sizeof(FVisionObservation);
	for (std::size_t Index = 0; Index < Sizes.size(); ++Index)
	{
		if (Counts[Index] > std::min(Available, BufferByteLimit) / Sizes[Index])
		{
			return EVisionStatus::CapacityExceeded;
		}
		Available -= Counts[Index] * Sizes[Index];
	}
	FVisionPreparation Candidate;
	Candidate.ReservedBytes = Max - Available;
	constexpr std::size_t PreparedAllocationCount = 16;
	Candidate.AllocationCount = PreparedAllocationCount;
	Candidate.MaxObservations = Limits.MaxPairs;
	Candidate.MaxTransitions = Events;
	Out = Candidate;
	return EVisionStatus::Ok;
}
EVisionStatus FVisionStorage::ResizeStorage() noexcept
{
	FVisionPreparation Preparation;
	const auto Status = MeasurePreparation(Profile, Preparation);
	if (Status != EVisionStatus::Ok)
	{
		return Status;
	}
	const auto& Limits = Profile.Limits;
	CandidateStride = std::min(std::max(Profile.NearCandidates, Profile.FarCandidates), Limits.MaxCandidateVisits);
	const std::size_t Rows = Limits.MaxObservers * CandidateStride;
	const std::size_t RayStorage = Limits.MaxOutstandingBatches * Limits.MaxRaysPerFrame;
	if (!AllocateStorage(Rows, Preparation.MaxTransitions, RayStorage))
	{
		return EVisionStatus::AllocationFailure;
	}
	for (std::size_t Count = Limits.MaxOutstandingBatches; Count > 0; --Count)
	{
		FreeBatches.push_back(Count - 1);
	}
	for (std::size_t Count = Limits.MaxPairs; Count > 0; --Count)
	{
		Free.push_back(Count - 1);
	}
	ReservedBytes = Preparation.ReservedBytes;
	return EVisionStatus::Ok;
}
void FVisionStorage::ResetAfterDrain() noexcept
{
	Gathered.clear();
	Selected.clear();
	Active.clear();
	Free.clear();
	Due.clear();
	BatchOrder.clear();
	FreeBatches.clear();
	Observations.clear();
	Transitions.clear();
	for (auto& Pair : Pairs)
	{
		const auto Generation = Pair.Generation;
		Pair = {};
		Pair.Generation = Generation;
	}
	for (auto& Value : Top)
	{
		Value = {};
	}
	for (auto& Value : TopCounts)
	{
		Value = 0;
	}
	for (auto& Value : Batches)
	{
		Value = {};
	}
	for (auto& Value : Requests)
	{
		Value = {};
	}
	for (auto& Value : ResultScratch)
	{
		Value = {};
	}
	for (std::size_t Count = Profile.Limits.MaxOutstandingBatches; Count > 0; --Count)
	{
		FreeBatches.push_back(Count - 1);
	}
	for (std::size_t Count = Profile.Limits.MaxPairs; Count > 0; --Count)
	{
		Free.push_back(Count - 1);
	}
	Counters = {};
	InFlightHighWater = 0;
	bIsShuttingDown = false;
}

bool FVisionStorage::AllocateStorage(const std::size_t Rows, const std::size_t Events, const std::size_t RayStorage) noexcept
{
	const FVisionLimits& Limits = Profile.Limits;
	return Gathered.TryReserve(Limits.MaxCandidateVisits) && Top.TryResize(Rows) && TopCounts.TryResize(Limits.MaxObservers) &&
		   Selected.TryReserve(Rows) && Pairs.TryResize(Limits.MaxPairs) && Active.TryReserve(Limits.MaxPairs) &&
		   Free.TryReserve(Limits.MaxPairs) && Due.TryReserve(Limits.MaxPairs) && BatchOrder.TryReserve(Limits.MaxOutstandingBatches) &&
		   FreeBatches.TryReserve(Limits.MaxOutstandingBatches) && Batches.TryResize(Limits.MaxOutstandingBatches) &&
		   Requests.TryResize(RayStorage) && ResultScratch.TryResize(Limits.MaxRaysPerFrame) && Transitions.TryReserve(Events) &&
		   Observations.TryReserve(Limits.MaxPairs);
}

EVisionStatus FVisionStorage::Prepare(const FVisionProfile& Settings) noexcept
{
	if (!IsValidProfile(Settings))
	{
		return EVisionStatus::InvalidInput;
	}
	Profile = Settings;
	const EVisionStatus StorageStatus = ResizeStorage();
	if (StorageStatus != EVisionStatus::Ok)
	{
		return StorageStatus;
	}
	constexpr double DegreesToRadians = std::numbers::pi_v<double> / 180.0;
	for (std::size_t Index = 0; Index < Cosines.size(); ++Index)
	{
		Cosines[Index] = std::cos(Profile.HalfAnglesDegrees[Index] * DegreesToRadians);
	}
	return EVisionStatus::Ok;
}

EVisionStatus FVisionStorage::ValidateFrame(const FVisionFrame& Frame, const IVisionRayPort& Port) const noexcept
{
	if (bIsShuttingDown || Frame.Id <= LastFrame || Frame.NowUs < LastTime || Frame.NowUs > FVisionMath::MaxSimulationUs ||
		(BoundPort != nullptr && BoundPort != &Port))
	{
		return EVisionStatus::InvalidInput;
	}
	if (Frame.Observers.size() > Profile.Limits.MaxObservers || Frame.Targets.size() > Profile.Limits.MaxTargets)
	{
		return EVisionStatus::CapacityExceeded;
	}
	FVisionEntity Previous{};
	for (const FVisionObserver& Observer : Frame.Observers)
	{
		if (!IsValidObserver(Observer) || Observer.Entity.Id <= Previous.Id)
		{
			return EVisionStatus::InvalidInput;
		}
		Previous = Observer.Entity;
	}
	Previous = {};
	for (const FVisionTarget& Target : Frame.Targets)
	{
		if (!Target.Entity.IsValid() || Target.Entity.Id <= Previous.Id)
		{
			return EVisionStatus::InvalidInput;
		}
		Previous = Target.Entity;
	}
	return EVisionStatus::Ok;
}

bool FVisionStorage::IsValidObserver(const FVisionObserver& Observer) noexcept
{
	const double ForwardSquared = FVisionMath::Dot(Observer.Forward, Observer.Forward);
	return Observer.Entity.IsValid() && Observer.Audience != 0 && FVisionMath::IsPosition(Observer.Eye) &&
		   (Observer.Tier == EVisionTier::Near || Observer.Tier == EVisionTier::Far) &&
		   std::abs(ForwardSquared - 1.0) <= FVisionMath::ForwardTolerance &&
		   FVisionMath::IsBounded(Observer.ViewRangeScale, FVisionMath::MaxFactor) &&
		   FVisionMath::IsBounded(Observer.AttentionGain, FVisionMath::MaxFactor);
}
} // namespace Nexus::Vision
