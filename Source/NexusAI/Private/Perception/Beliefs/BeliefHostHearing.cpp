#include "BeliefHostStorage.h"

#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Hearing/Data/Structs/HearingLocalizationSample.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"
#include "Hearing/HearingLocalization.h"
#include "Perception/Beliefs/BeliefAcousticSample.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace Nexus::Perception
{
using Beliefs::FBeliefEvidence;
using Beliefs::FBeliefTimeUs;

EBeliefCaptureStatus FBeliefHostStorage::CaptureHearing(const FBeliefAcousticSample& Sample) noexcept
{
	const FBeliefAcousticKey& Key = Sample.Key;
	if (Key.Listener != Settings.Listener || Key.Cue.Modality != Attention::EAttentionModality::Hearing
		|| Sample.SampleUs > Key.ArrivalUs || Key.ArrivalUs > Sample.ReceptionUs
		|| Expired(Sample.SampleUs, LastAttemptUs))
	{
		++Counters.HearingRejected;
		return EBeliefCaptureStatus::Rejected;
	}
	PruneHearing(LastAttemptUs);
	for (const FBeliefPendingHearing& Existing : HearingCues)
	{
		if (Existing.Key.Cue == Key.Cue)
		{
			return Existing.Key == Key ? EBeliefCaptureStatus::Duplicate : EBeliefCaptureStatus::Rejected;
		}
	}
	FBeliefPendingHearing Pending;
	Pending.Key = Key;
	if (!Localize(Sample, Pending.Evidence))
	{
		++Counters.HearingUnknown;
		return EBeliefCaptureStatus::Unknown;
	}
	if (HearingCues.size() == HearingCues.capacity())
	{
		++Counters.CapacityFailures;
		return EBeliefCaptureStatus::CapacityExceeded;
	}

	constexpr std::uint64_t HearingStream = 2;
	Pending.Evidence.Audience = Settings.Audience;
	Pending.Evidence.Key = {HearingStream, Key.Listener.Generation, Key.Cue.Ordinal};
	HearingCues.push_back(Pending);
	std::sort(HearingCues.begin(), HearingCues.end(), LessHearing);
	++Counters.HearingCaptured;
	Counters.PendingHearingHighWater = (std::max)(Counters.PendingHearingHighWater, HearingCues.size());
	return EBeliefCaptureStatus::Captured;
}

bool FBeliefHostStorage::Localize(const FBeliefAcousticSample& Sample, FBeliefEvidence& Out) noexcept
{
	constexpr double MetresPerCentimetre = 0.01;
	const FVector& Listener = Sample.SampledListenerCm;
	Hearing::FHearingLocalizationSample Localization;
	Localization.ListenerOriginM = {
		Listener.X * MetresPerCentimetre, Listener.Y * MetresPerCentimetre, Listener.Z * MetresPerCentimetre};
	if (Sample.PerceivedEndpointCm)
	{
		const FVector& Endpoint = *Sample.PerceivedEndpointCm;
		Localization.PerceivedEndpointM.emplace(Hearing::FHearingPosition{
			Endpoint.X * MetresPerCentimetre, Endpoint.Y * MetresPerCentimetre, Endpoint.Z * MetresPerCentimetre});
	}
	constexpr double MaxCoordinateM = 1.0e9;
	const Hearing::FHearingPosition& Origin = Localization.ListenerOriginM;
	if (!(std::abs(Origin.X) <= MaxCoordinateM && std::abs(Origin.Y) <= MaxCoordinateM
			&& std::abs(Origin.Z) <= MaxCoordinateM))
	{
		return false;
	}
	Localization.SampleUs = Sample.SampleUs;
	Localization.ListenerSeed = Sample.Key.Listener.Id;
	Localization.CueOrdinal = Sample.Key.Cue.Ordinal;

	const Hearing::FHearingPropagationResult Propagation{
		Hearing::EHearingStatus::Ok, Hearing::EHearingTerrainUse::NotEvaluated, Sample.Key.ArrivalUs};
	const Hearing::FHearingReceptionResult Reception{Hearing::EHearingReceptionStatus::Heard, 0.0, Sample.SnrDb};
	const std::optional<Hearing::FHearingLocalizationWedge> Wedge =
		Hearing::FHearingLocalization::Estimate(Localization, Propagation, Reception, Sample.ReceptionUs);
	if (!Wedge)
	{
		return false;
	}
	Out.Kind = Beliefs::EBeliefEvidenceKind::Hearing;
	Out.SampleUs = Wedge->SampleUs;
	Out.DeliveryUs = Sample.ReceptionUs;
	Out.Estimate = Beliefs::FBeliefWedge{{Wedge->OriginM.X, Wedge->OriginM.Y, Wedge->OriginM.Z},
		{Wedge->Direction.X, Wedge->Direction.Y, Wedge->Direction.Z}, Wedge->AngularSigmaRad, Wedge->MinRangeM,
		Wedge->MaxRangeM};
	Out.Confidence = Wedge->Confidence;
	return true;
}

bool FBeliefHostStorage::CancelHearing(const FBeliefAcousticKey& Key) noexcept
{
	FBeliefPendingHearing* const Pending = FindHearing(Key);
	if (Pending == nullptr || Pending->bIsClosed)
	{
		return false;
	}
	Pending->bIsClosed = true;
	++Counters.HearingCancelled;
	return true;
}

FBeliefPendingHearing* FBeliefHostStorage::FindHearing(const FBeliefAcousticKey& Key) noexcept
{
	for (FBeliefPendingHearing& Pending : HearingCues)
	{
		if (Pending.Key == Key)
		{
			return &Pending;
		}
	}
	return nullptr;
}

void FBeliefHostStorage::PruneHearing(const FBeliefTimeUs NowUs) noexcept
{
	std::size_t Retained = 0;
	for (const FBeliefPendingHearing& Pending : HearingCues)
	{
		if (Expired(Pending.Evidence.SampleUs, NowUs))
		{
			Counters.HearingExpired += Pending.bIsClosed ? 0 : 1;
			continue;
		}
		HearingCues[Retained++] = Pending;
	}
	HearingCues.resize(Retained);
}

void FBeliefHostStorage::MarkReleased(const Attention::FAttentionCognitive& Release, const FBeliefTimeUs NowUs) noexcept
{
	FBeliefPendingHearing* const Pending = FindHearing({Release.Listener, Release.Cue, Release.ArrivalUs});
	if (Pending == nullptr || Release.ReadyUs < Release.ArrivalUs || Release.ReadyUs > NowUs
		|| Pending->Evidence.DeliveryUs > NowUs)
	{
		++Counters.HearingUnmatched;
		return;
	}
	if (!Pending->bIsClosed && !Pending->ReleasedUs)
	{
		Pending->ReleasedUs = Release.ReadyUs;
	}
}

void FBeliefHostStorage::AppendReadyHearing(const FBeliefTimeUs NowUs) noexcept
{
	for (const FBeliefPendingHearing& Pending : HearingCues)
	{
		if (Pending.bIsClosed || !Pending.ReleasedUs || *Pending.ReleasedUs > NowUs)
		{
			continue;
		}
		if (Batch.size() == Batch.capacity())
		{
			++Counters.DeferredEvidenceRows;
			continue;
		}
		FBeliefEvidence Evidence = Pending.Evidence;
		Evidence.DeliveryUs = NowUs;
		Batch.push_back(Evidence);
	}
}

bool FBeliefHostStorage::LessHearing(const FBeliefPendingHearing& A, const FBeliefPendingHearing& B) noexcept
{
	return std::tie(A.Evidence.SampleUs, A.Key.Cue, A.Key.ArrivalUs)
		 < std::tie(B.Evidence.SampleUs, B.Key.Cue, B.Key.ArrivalUs);
}
}
