#include "VisionStorage.h"

#include "VisionMath.h"

#include <algorithm>
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <cmath>

#include "VisionTrace.h"

namespace Nexus::Vision
{
void FVisionStorage::Advance(const FVisionFrame& Frame, FVisionObservationId& NextObservation) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_AdvanceDetection);
	const FVisionTimer Timer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::DetectionNs));
	for (const std::size_t Slot : Active)
	{
		AdvancePair(Pairs[Slot], static_cast<double>(LastTime), static_cast<double>(Frame.NowUs), NextObservation);
	}
}

void FVisionStorage::Publish(const FVisionFrame& Frame, FVisionObservationId& NextObservation) noexcept
{
	NEXUS_VISION_SCOPE(NexusVision_PublishDetection);
	const FVisionTimer Timer(FVisionTimer::Field(Frame.Timing, &FVisionTiming::DetectionNs));
	Observations.clear();
	const double Now = static_cast<double>(Frame.NowUs);
	for (const std::size_t Slot : Active)
	{
		FVisPair& Pair = Pairs[Slot];
		// New evidence affects slope from consumption onward, while freshness uses the sample clock.
		AdvancePair(Pair, Now, Now, NextObservation);
		if (Pair.Stage != EVisionStage::None)
		{
			Observations.push_back(MakeObservation(Pair, Now));
		}
	}
}

double FVisionStorage::ComputeVisibility(const FVisPair& Pair, const double AtUs, double& NextExpiry) const noexcept
{
	double Visibility = 0.0;
	for (std::size_t Point = 0; Point < Profile.Limits.MaxBodyPoints; ++Point)
	{
		const FPointEvidence& Evidence = Pair.Points[Point];
		const double Expiry = static_cast<double>(Evidence.Sample.ExpiresUs);
		if (Evidence.Transmittance > 0.0 && AtUs < Expiry && Profile.PointWeights[Point] != 0.0)
		{
			Visibility += Profile.PointWeights[Point] * Evidence.Transmittance;
			NextExpiry = std::min(NextExpiry, Expiry);
		}
	}
	return std::min(1.0, Visibility);
}

bool FVisionStorage::CanPromote(const FVisPair& Pair, const double Visibility) const noexcept
{
	if (Visibility <= 0.0 || Pair.Stage == EVisionStage::Recognized)
	{
		return false;
	}
	return Pair.Stage != EVisionStage::Identified
		|| (Pair.Candidate.bHasRecognitionCue && Visibility >= Profile.RecognitionVisibility
			&& Pair.Candidate.DistanceSquared <= Profile.RecognitionRangeMetres * Profile.RecognitionRangeMetres);
}

FVisionObservation FVisionStorage::MakeObservation(const FVisPair& Pair, const double AtUs) const noexcept
{
	double Expiry = AtUs;
	const bool bHasFreshVisibility = ComputeVisibility(Pair, AtUs, Expiry) > 0.0;
	FVisionObservation Observation{Pair.ObservationId, Pair.Candidate.Key.Audience, Pair.Stage, Pair.LastVisibleUs,
		bHasFreshVisibility};
	if (!bHasFreshVisibility || Pair.Stage == EVisionStage::None)
	{
		return Observation;
	}

	double BestContribution = 0.0;
	for (std::size_t Point = 0; Point < Profile.Limits.MaxBodyPoints; ++Point)
	{
		const FPointEvidence& Evidence = Pair.Points[Point];
		const FVisionPositionEstimate& Sample = Evidence.Sample;
		const double Contribution = Profile.PointWeights[Point] * Evidence.Transmittance;
		if (Contribution <= 0.0 || AtUs >= static_cast<double>(Sample.ExpiresUs))
		{
			continue;
		}
		if (!Observation.PositionEstimate || Sample.SampleUs > Observation.PositionEstimate->SampleUs
			|| (Sample.SampleUs == Observation.PositionEstimate->SampleUs && Contribution > BestContribution))
		{
			Observation.PositionEstimate = Sample;
			BestContribution = Contribution;
		}
	}
	return Observation;
}

void FVisionStorage::SetStage(
	FVisPair& Pair, const EVisionStage Stage, const double AtUs, FVisionObservationId& NextObservation) noexcept
{
	const EVisionStage Previous = Pair.Stage;
	const FVisionTimeUs OldRefresh = GetRefresh(Pair);
	Pair.Stage = Stage;
	Pair.StageSinceUs = AtUs;
	if (Pair.ObservationId == 0)
	{
		Pair.ObservationId = NextObservation++;
	}
	const FVisionTimeUs Refresh = GetRefresh(Pair);
	if (Pair.bHasCompletedRefresh && Refresh < OldRefresh)
	{
		const FVisionTimeUs PromotionUs = static_cast<FVisionTimeUs>(std::ceil(AtUs));
		const FVisionTimeUs Earlier = std::max(Pair.LastRefreshUs + Refresh, PromotionUs);
		if (Earlier < Pair.NextDueUs)
		{
			Pair.NextDueUs = Earlier;
			Pair.DeadlinePeriodUs = Refresh;
			Pair.MissedPeriods = 0;
		}
	}
	NEXUS_CHECKF(Transitions.size() < Transitions.capacity(),
		"The prepared transition buffer must fit this frame's pair transitions.");
	Transitions.push_back({MakeObservation(Pair, AtUs), Previous, static_cast<FVisionTimeUs>(std::llround(AtUs))});
}

bool FVisionStorage::TryStageChange(
	FVisPair& Pair, const double AtUs, const double Visibility, FVisionObservationId& NextObservation) noexcept
{
	const std::size_t Stage = static_cast<std::size_t>(Pair.Stage);
	if (CanPromote(Pair, Visibility) && Pair.Accumulated >= Profile.Thresholds[Stage + 1])
	{
		SetStage(Pair, static_cast<EVisionStage>(Stage + 1), AtUs, NextObservation);
		return true;
	}
	if (Stage == 0 || AtUs < Pair.StageSinceUs + static_cast<double>(Profile.MinimumHoldUs))
	{
		return false;
	}
	const bool bHasLostRecognition =
		Pair.Stage == EVisionStage::Recognized
		&& (!Pair.Candidate.bHasRecognitionCue || Visibility < Profile.RecognitionVisibility
			|| Pair.Candidate.DistanceSquared > Profile.RecognitionRangeMetres * Profile.RecognitionRangeMetres);
	if (bHasLostRecognition
		|| (Visibility == 0.0 && Pair.Accumulated <= Profile.Thresholds[Stage] - Profile.Hysteresis))
	{
		SetStage(Pair, static_cast<EVisionStage>(Stage - 1), AtUs, NextObservation);
		return true;
	}
	return false;
}

void FVisionStorage::AdvancePair(
	FVisPair& Pair, const double BeginUs, const double EndUs, FVisionObservationId& NextObservation) noexcept
{
	double Time = BeginUs;
	while (true)
	{
		double Boundary = EndUs;
		const double Visibility = ComputeVisibility(Pair, Time, Boundary);
		if (TryStageChange(Pair, Time, Visibility, NextObservation))
		{
			continue;
		}
		if (Time >= EndUs)
		{
			return;
		}
		Time = Integrate(Pair, Time, Boundary, Visibility, NextObservation);
	}
}

double FVisionStorage::Integrate(FVisPair& Pair, const double BeginUs, double Boundary, const double Visibility,
	FVisionObservationId& NextObservation) noexcept
{
	const std::size_t Stage = static_cast<std::size_t>(Pair.Stage);
	const double HoldUntil = Pair.StageSinceUs + static_cast<double>(Profile.MinimumHoldUs);
	if (HoldUntil > BeginUs && Stage != 0)
	{
		Boundary = std::min(Boundary, HoldUntil);
	}
	const double Rate = Visibility > 0.0 ? Pair.Candidate.Gain * Visibility : -Profile.DecayPerSecond[Stage];
	if (Rate > 0.0 && CanPromote(Pair, Visibility))
	{
		const double Target = Profile.Thresholds[Stage + 1];
		const double Crossing = (Target - Pair.Accumulated) * FVisionMath::UsPerSecond / Rate;
		if (Crossing <= Boundary - BeginUs)
		{
			Pair.Accumulated = Target;
			// Check visibility again at the boundary, where an evidence lifetime may end.
			return BeginUs + Crossing;
		}
	}
	if (Rate < 0.0 && Stage != 0 && HoldUntil <= BeginUs)
	{
		const double Target = Profile.Thresholds[Stage] - Profile.Hysteresis;
		const double Crossing = (Target - Pair.Accumulated) * FVisionMath::UsPerSecond / Rate;
		if (Crossing <= Boundary - BeginUs)
		{
			Pair.Accumulated = Target;
			SetStage(Pair, static_cast<EVisionStage>(Stage - 1), BeginUs + Crossing, NextObservation);
			return BeginUs + Crossing;
		}
	}
	Pair.Accumulated =
		std::clamp(Pair.Accumulated + Rate * ((Boundary - BeginUs) / FVisionMath::UsPerSecond), 0.0, 1.0);
	return Boundary;
}
}
