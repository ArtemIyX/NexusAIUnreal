#include "BeliefStorage.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Beliefs
{
void FBeliefStorage::ApplyMeasurement(
	FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence, const FBeliefTimeUs NowUs) const noexcept
{
	FBeliefTrack& Track = Record.Filtered;
	const FBeliefPosition Measurement = SeedPosition(Evidence);
	const FBeliefTimeUs UpdateUs = (std::max)(Record.FilterUs, Evidence.SampleUs);
	const FBeliefPosition Prediction = PredictPosition(Record, UpdateUs);
	const double PredictedConfidence = AgeConfidence(Record, UpdateUs);
	const double Weight = WeightEvidence(Evidence, NowUs);
	constexpr double MinMeasurementWeight = 0.01;
	const double AgeSigma = Settings.Filter.SigmaGrowthMps * Seconds(UpdateUs - Evidence.SampleUs);
	const double EffectiveSigma = std::clamp(Measurement.SigmaM + AgeSigma, MinSigmaM, MaxSigmaM);
	const double ObservationVariance = EffectiveSigma * EffectiveSigma / (std::max)(Weight, MinMeasurementWeight);
	const double PriorVariance = Prediction.SigmaM * Prediction.SigmaM;
	const double Gain = PriorVariance / (PriorVariance + ObservationVariance);

	const FBeliefVector& Prior = Prediction.MeanM;
	const FBeliefVector& Sample = Measurement.MeanM;
	Track.VelocityMps = EstimateVelocity(Record, Evidence, Measurement);
	Track.Position = {CanonicalizeZero({std::lerp(Prior.X, Sample.X, Gain), std::lerp(Prior.Y, Sample.Y, Gain),
						  std::lerp(Prior.Z, Sample.Z, Gain)}),
		(std::max)(MinSigmaM, std::sqrt((1.0 - Gain) * PriorVariance))};
	Track.Confidence = 1.0 - (1.0 - PredictedConfidence) * (1.0 - Weight);
	Track.Provenance = Combine(Track.Provenance, GetProvenance(Evidence.Kind));
	Record.FilterUs = UpdateUs;
	Record.NavMissRevision = 0;
	if (Evidence.SampleUs >= Track.LatestSampleUs)
	{
		if (Evidence.SampleUs > Track.LatestSampleUs)
		{
			Record.ReinjectionCount = 0;
		}
		Track.LatestSampleUs = Evidence.SampleUs;
		Track.LatestSource = Evidence.Key;
		if (Evidence.Descriptor != 0)
		{
			Track.Descriptor = Evidence.Descriptor;
		}
	}
}

FBeliefVector FBeliefStorage::EstimateVelocity(const FBeliefTrackRecord& Record, const FBeliefEvidence& Evidence,
	const FBeliefPosition& Measurement) const noexcept
{
	const FBeliefTrack& Track = Record.Filtered;
	if (!IsStrongVisual(Evidence.Kind) || !Record.StrongVisualUs || Evidence.SampleUs <= Record.FilterUs)
	{
		return Track.VelocityMps;
	}
	const double DeltaSeconds = Seconds(Evidence.SampleUs - Record.FilterUs);
	const FBeliefVector& Prev = Track.Position.MeanM;
	const FBeliefVector& Next = Measurement.MeanM;
	const FBeliefVector Delta{Next.X - Prev.X, Next.Y - Prev.Y, Next.Z - Prev.Z};
	const double Length = std::hypot(Delta.X, Delta.Y, Delta.Z);
	if (Length == 0.0)
	{
		return {};
	}
	const double Scale = (std::min)(1.0 / DeltaSeconds, Settings.Filter.MaxSpeedMps / Length);
	constexpr double VelocitySmoothing = 0.5;
	const FBeliefVector& Old = Track.VelocityMps;
	return CanonicalizeZero({std::lerp(Old.X, Delta.X * Scale, VelocitySmoothing),
		std::lerp(Old.Y, Delta.Y * Scale, VelocitySmoothing), std::lerp(Old.Z, Delta.Z * Scale, VelocitySmoothing)});
}

FBeliefPosition FBeliefStorage::PredictPosition(
	const FBeliefTrackRecord& Record, const FBeliefTimeUs AtUs) const noexcept
{
	const FBeliefTrack& Track = Record.Filtered;
	const double Elapsed = Seconds(AtUs - Record.FilterUs);
	const FBeliefVector& Mean = Track.Position.MeanM;
	const FBeliefVector& Velocity = Track.VelocityMps;
	return {CanonicalizeZero({std::clamp(Mean.X + Velocity.X * Elapsed, -MaxPositionM, MaxPositionM),
				std::clamp(Mean.Y + Velocity.Y * Elapsed, -MaxPositionM, MaxPositionM),
				std::clamp(Mean.Z + Velocity.Z * Elapsed, -MaxPositionM, MaxPositionM)}),
		(std::min)(MaxSigmaM, Track.Position.SigmaM + Settings.Filter.SigmaGrowthMps * Elapsed)};
}

FBeliefTrack FBeliefStorage::Predict(const FBeliefTrackRecord& Record, const FBeliefTimeUs AtUs) const noexcept
{
	FBeliefTrack Output = Record.Filtered;
	Output.Position = PredictPosition(Record, AtUs);
	Output.Confidence = AgeConfidence(Record, AtUs);
	return Output;
}

double FBeliefStorage::AgeConfidence(const FBeliefTrackRecord& Record, const FBeliefTimeUs AtUs) const noexcept
{
	return Record.Filtered.Confidence
		 * std::exp(-Seconds(AtUs - Record.FilterUs) / Settings.Filter.ConfidenceDecaySeconds);
}

double FBeliefStorage::WeightEvidence(const FBeliefEvidence& Evidence, const FBeliefTimeUs NowUs) const noexcept
{
	const double AgeFraction =
		static_cast<double>(NowUs - Evidence.SampleUs) / static_cast<double>(Settings.MaxLatenessUs);
	return Evidence.Confidence * std::exp(-AgeFraction);
}

double FBeliefStorage::Seconds(const FBeliefTimeUs Elapsed) noexcept
{
	constexpr double SecondsPerMicrosecond = 1.0e-6;
	return static_cast<double>(Elapsed) * SecondsPerMicrosecond;
}

double FBeliefStorage::DistanceSquared(const FBeliefVector& A, const FBeliefVector& B) noexcept
{
	const double X = A.X - B.X;
	const double Y = A.Y - B.Y;
	const double Z = A.Z - B.Z;
	return X * X + Y * Y + Z * Z;
}
}
