#include "Hearing/HearingLocalization.h"

#include "Hearing/Data/Structs/HearingLocalizationSample.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace Nexus::Hearing
{
std::optional<FHearingLocalizationWedge> FHearingLocalization::Estimate(const FHearingLocalizationSample& Sample,
	const FHearingPropagationResult& Propagation, const FHearingReceptionResult& Reception,
	const FHearingTimeUs ReceptionUs) noexcept
{
	if (!Sample.PerceivedEndpointM || Propagation.Status != EHearingStatus::Ok
		|| Reception.Status != EHearingReceptionStatus::Heard || !std::isfinite(Reception.SnrDb)
		|| Sample.SampleUs > Propagation.ArrivalUs || Propagation.ArrivalUs > ReceptionUs)
	{
		return std::nullopt;
	}

	const FHearingPosition& Origin = Sample.ListenerOriginM;
	const FHearingPosition& Endpoint = *Sample.PerceivedEndpointM;
	const double X = Endpoint.X - Origin.X;
	const double Y = Endpoint.Y - Origin.Y;
	const double Z = Endpoint.Z - Origin.Z;
	const double Horizontal = std::hypot(X, Y);
	const double Distance = std::hypot(Horizontal, Z);
	constexpr double MinDistanceM = 0.01;
	constexpr double MaxDistanceM = 1.0e8;
	if (!(Distance >= MinDistanceM && Distance <= MaxDistanceM))
	{
		return std::nullopt;
	}

	constexpr double ClearSnrDb = 24.0;
	constexpr double MinConfidence = 0.15;
	constexpr double MaxConfidence = 0.85;
	constexpr double MinimumAzimuthSigma = 0.20;
	constexpr double LowSnrSigma = 0.50;
	constexpr double RangeLogMinSigma = 0.35;
	constexpr double RangeLogLowSnrSigma = 0.30;
	const double Quality = std::clamp(Reception.SnrDb / ClearSnrDb, 0.0, 1.0);
	const double AngleSigma = MinimumAzimuthSigma + (1.0 - Quality) * LowSnrSigma;
	const double RangeSigma = RangeLogMinSigma + (1.0 - Quality) * RangeLogLowSnrSigma;
	const std::uint64_t Seed = std::rotl(Sample.ListenerSeed, 23) ^ Sample.CueOrdinal;

	// Jitter and bucket both estimands so even high SNR carries finite uncertainty.
	constexpr double HalfPi = std::numbers::pi_v<double> / 2.0;
	const double Azimuth = Quantize(std::atan2(Y, X), AngleSigma, Noise(Seed));
	const double Elevation = std::clamp(Quantize(std::atan2(Z, Horizontal), AngleSigma, Noise(Seed + 1)),
		-HalfPi, HalfPi);
	const double LogRange = Quantize(std::log(Distance), RangeSigma, Noise(Seed + 2));
	const double CosElevation = std::cos(Elevation);
	return FHearingLocalizationWedge{Origin,
		{std::cos(Azimuth) * CosElevation, std::sin(Azimuth) * CosElevation, std::sin(Elevation)}, AngleSigma,
		std::exp(LogRange - RangeSigma), std::exp(LogRange + RangeSigma),
		MinConfidence + Quality * (MaxConfidence - MinConfidence), Sample.SampleUs, Propagation.ArrivalUs};
}

double FHearingLocalization::Noise(std::uint64_t Key) noexcept
{
	// SplitMix64 finalizer. Use the high 53 bits for a reproducible uniform offset.
	Key = (Key ^ (Key >> 30)) * 0xbf58476d1ce4e5b9ULL;
	Key = (Key ^ (Key >> 27)) * 0x94d049bb133111ebULL;
	Key ^= Key >> 31;
	return static_cast<double>(Key >> 11) * 0x1p-53 - 0.5;
}

double FHearingLocalization::Quantize(const double Value, const double Step, const double Offset) noexcept
{
	return (std::floor(Value / Step + Offset) + 0.5) * Step;
}
}
