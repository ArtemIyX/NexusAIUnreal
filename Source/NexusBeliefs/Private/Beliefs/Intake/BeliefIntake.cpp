#include "Beliefs/BeliefIntake.h"
#include "Beliefs/Beliefs.h"
#include "Beliefs/BeliefUpdate.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace Nexus::Beliefs
{
namespace BeliefIntakeDetail
{
void Increment(std::uint64_t& Value) noexcept { if (Value != UINT64_MAX) { ++Value; } }
bool Binding(FBeliefIntakeBinding B) noexcept { return B.Audience != 0 && B.ListenerId != 0 && B.ListenerGeneration != 0 ; }
bool Position(FBeliefVector V) noexcept { return std::abs(V.X) <= 1e9 && std::abs(V.Y) <= 1e9 && std::abs(V.Z) <= 1e9; }
bool Confidence(double V) noexcept { return std::isfinite(V) && V > 0 && V <= 1; }
bool Wedge(const FBeliefWedge& W) noexcept
{
	const auto Length = W.Direction.X * W.Direction.X + W.Direction.Y * W.Direction.Y + W.Direction.Z * W.Direction.Z;
	return Position(W.OriginM) && Position(W.Direction) && std::abs(Length - 1) <= 1e-6
		&& W.AngularSigmaRad > 0 && W.AngularSigmaRad <= 3.141592653589793
		&& W.MinRangeM > 0 && W.MaxRangeM > W.MinRangeM && W.MaxRangeM <= 1e9;
}
struct FHearing { FBeliefIntakeHearing Value; std::optional<FBeliefTimeUs> Released; bool Cancelled = false, Delivered = false; };
struct FVisual { FBeliefIntakeVisual Value; FBeliefEvidence Evidence; bool Delivered = false; };
bool SameVisualGeometry(const FBeliefIntakeVisual& A, const FBeliefIntakeVisual& B) noexcept
{
	return A.SampleUs == B.SampleUs && A.ExpiresUs == B.ExpiresUs && A.Position && B.Position && A.Position->MeanM == B.Position->MeanM;
}
bool VisualBefore(const FVisual& A, const FVisual& B) noexcept { return std::tie(A.Evidence.SampleUs, A.Evidence.Key) < std::tie(B.Evidence.SampleUs, B.Evidence.Key); }
}
class FBeliefIntakeStorage
{
public:
	FBeliefIntakeBinding Binding;
	FBeliefIntakeSettings Settings;
	FBeliefIntakeSeeds Seeds;
	FBeliefIntakeCounters Counters;
	RuntimeSupport::FBuffer<BeliefIntakeDetail::FHearing> Hearing, CandidateHearing;
	RuntimeSupport::FBuffer<BeliefIntakeDetail::FVisual> Visual, CandidateVisual;
	RuntimeSupport::FBuffer<FBeliefIntakeVisual> VisualInput;
	RuntimeSupport::FBuffer<FBeliefEvidence> Batch;
	FBeliefTimeUs NowUs = 0, SampleFloorUs = 0;
	bool HasUpdated = false, HasSampleFloor = false, Pristine = true;
	bool Expired(FBeliefTimeUs Sample, FBeliefTimeUs Now) const noexcept { return (HasSampleFloor && Sample <= SampleFloorUs) || (Sample <= Now && Now - Sample > Settings.MaxLatenessUs); }
};
FBeliefIntake::FBeliefIntake() noexcept = default;
FBeliefIntake::~FBeliefIntake() noexcept = default;
EBeliefStatus FBeliefIntake::MeasurePreparation(const FBeliefIntakeSettings& S, FBeliefIntakeCapacity& Out) noexcept
{
	if (S.MaxHearingCues == 0 || S.MaxHearingCues > 4096 || S.MaxVisionRoutes == 0 || S.MaxVisionRoutes > 4096
		|| S.MaxEvidencePerUpdate == 0 || S.MaxEvidencePerUpdate > 4096 || S.MaxProducerRowsPerUpdate == 0 || S.MaxProducerRowsPerUpdate > 32768
		|| S.MaxLatenessUs == 0) { return EBeliefStatus::InvalidSettings; }
	std::size_t Total = sizeof(FBeliefIntake) + sizeof(FBeliefIntakeStorage);
	auto Add = [&](std::size_t Count, std::size_t Width)
	{
		if (Total > S.MaxPreparedBytes || Count > (S.MaxPreparedBytes - Total) / Width) { return false; }
		Total += Count * Width; return true;
	};
	if (!Add(S.MaxHearingCues, 2 * sizeof(BeliefIntakeDetail::FHearing)) || !Add(S.MaxVisionRoutes, 2 * sizeof(BeliefIntakeDetail::FVisual))
		|| !Add(S.MaxVisionRoutes, sizeof(FBeliefIntakeVisual)) || !Add(S.MaxEvidencePerUpdate, sizeof(FBeliefEvidence))) { return EBeliefStatus::CapacityExceeded; }
	Out = {Total, 7}; return EBeliefStatus::Ok;
}
EBeliefStatus FBeliefIntake::Prepare(FBeliefIntakeBinding B, const FBeliefIntakeSettings& S) noexcept
{
	if (!BeliefIntakeDetail::Binding(B)) { return EBeliefStatus::InvalidSettings; }
	FBeliefIntakeCapacity C; const auto Status = MeasurePreparation(S, C); if (Status != EBeliefStatus::Ok) { return Status; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FBeliefIntakeStorage>();
	if (!Candidate || !Candidate->Hearing.TryReserve(S.MaxHearingCues) || !Candidate->CandidateHearing.TryReserve(S.MaxHearingCues)
		|| !Candidate->Visual.TryReserve(S.MaxVisionRoutes) || !Candidate->CandidateVisual.TryReserve(S.MaxVisionRoutes)
		|| !Candidate->VisualInput.TryReserve(S.MaxVisionRoutes) || !Candidate->Batch.TryReserve(S.MaxEvidencePerUpdate)) { return EBeliefStatus::AllocationFailure; }
	Candidate->Binding = B; Candidate->Settings = S; Candidate->Counters.PreparedBytes = C.ReservedBytes;
	if (Storage)
	{
		Candidate->Seeds = Storage->Seeds; Candidate->NowUs = Storage->NowUs; Candidate->HasUpdated = Storage->HasUpdated;
		Candidate->SampleFloorUs = Storage->HasUpdated ? Storage->NowUs : Storage->SampleFloorUs;
		Candidate->HasSampleFloor = Storage->HasUpdated || Storage->HasSampleFloor;
	}
	Storage = std::move(Candidate); return EBeliefStatus::Ok;
}
EBeliefStatus FBeliefIntake::ResetForAudience(FBeliefIntakeBinding B) noexcept
{
	if (!Storage) { return EBeliefStatus::NotPrepared; }
	if (!BeliefIntakeDetail::Binding(B)) { return EBeliefStatus::InvalidSettings; }
	auto& D = *Storage; D.Binding = B;
	if (D.HasUpdated) { D.SampleFloorUs = D.NowUs; D.HasSampleFloor = true; }
	D.Hearing.clear(); D.CandidateHearing.clear(); D.Visual.clear(); D.CandidateVisual.clear(); D.VisualInput.clear(); D.Batch.clear();
	const auto Bytes = D.Counters.PreparedBytes; D.Counters = {}; D.Counters.PreparedBytes = Bytes; D.Pristine = false;
	return EBeliefStatus::Ok;
}
EBeliefIntakeCaptureStatus FBeliefIntake::CaptureHearing(const FBeliefIntakeHearing& V) noexcept
{
	if (!Storage) { return EBeliefIntakeCaptureStatus::NotPrepared; }
	auto& D = *Storage;
	if (V.Key.ListenerId != D.Binding.ListenerId || V.Key.ListenerGeneration != D.Binding.ListenerGeneration || V.Key.Ordinal == 0
		|| V.SampleUs > V.Key.ArrivalUs || V.Key.ArrivalUs > V.ReceptionUs || D.Expired(V.SampleUs, D.NowUs)
		|| (V.Localization && (!BeliefIntakeDetail::Confidence(V.Confidence) || !BeliefIntakeDetail::Wedge(*V.Localization))))
	{ BeliefIntakeDetail::Increment(D.Counters.HearingRejected); return EBeliefIntakeCaptureStatus::Rejected; }
	for (const auto& Row : D.Hearing)
	{
		if (Row.Value.Key.Ordinal == V.Key.Ordinal)
		{
			return Row.Value == V ? EBeliefIntakeCaptureStatus::Duplicate : EBeliefIntakeCaptureStatus::Conflict;
		}
	}
	if (!V.Localization) { BeliefIntakeDetail::Increment(D.Counters.HearingUnknown); return EBeliefIntakeCaptureStatus::Unknown; }
	std::size_t Alive = 0;
	for (const auto& Row : D.Hearing) { Alive += !D.Expired(Row.Value.SampleUs, D.NowUs); }
	if (Alive == D.Settings.MaxHearingCues) { BeliefIntakeDetail::Increment(D.Counters.CapacityFailures); return EBeliefIntakeCaptureStatus::CapacityExceeded; }
	std::size_t Count = 0;
	for (const auto& Row : D.Hearing)
	{
		if (!D.Expired(Row.Value.SampleUs, D.NowUs)) { D.Hearing[Count++] = Row; }
		else if (!Row.Cancelled && !Row.Delivered) { BeliefIntakeDetail::Increment(D.Counters.HearingExpired); }
	}
	D.Hearing.resize(Count); D.Hearing.push_back({V, {}, false, false});
	std::sort(D.Hearing.begin(), D.Hearing.end(), [](const auto& A, const auto& B)
	{
		return std::tie(A.Value.SampleUs, A.Value.Key.Ordinal, A.Value.Key.ArrivalUs) < std::tie(B.Value.SampleUs, B.Value.Key.Ordinal, B.Value.Key.ArrivalUs);
	});
	BeliefIntakeDetail::Increment(D.Counters.HearingCaptured);
	D.Counters.PendingHearingHighWater = (std::max)(D.Counters.PendingHearingHighWater, std::uint64_t(D.Hearing.size()));
	D.Pristine = false; return EBeliefIntakeCaptureStatus::Captured;
}
EBeliefIntakeCaptureStatus FBeliefIntake::CancelHearing(FBeliefIntakeCueKey Key) noexcept
{
	if (!Storage) { return EBeliefIntakeCaptureStatus::NotPrepared; }
	for (auto& Row : Storage->Hearing)
	{
		if (Row.Value.Key != Key) { continue; }
		if (Row.Delivered) { return EBeliefIntakeCaptureStatus::AlreadyDelivered; }
		if (!Row.Cancelled) { Row.Cancelled = true; BeliefIntakeDetail::Increment(Storage->Counters.HearingCancelled); Storage->Pristine = false; }
		return EBeliefIntakeCaptureStatus::Cancelled;
	}
	return EBeliefIntakeCaptureStatus::NotFound;
}
EBeliefIntakeCaptureStatus FBeliefIntake::ReadHearingStatus(FBeliefIntakeCueKey Key) const noexcept
{
	if (!Storage) { return EBeliefIntakeCaptureStatus::NotPrepared; }
	for (const auto& Row : Storage->Hearing)
	{
		if (Row.Value.Key != Key) { continue; }
		if (Row.Delivered) { return EBeliefIntakeCaptureStatus::AlreadyDelivered; }
		return Row.Cancelled ? EBeliefIntakeCaptureStatus::Cancelled : EBeliefIntakeCaptureStatus::Captured;
	}
	return EBeliefIntakeCaptureStatus::NotFound;
}
EBeliefStatus FBeliefIntake::Update(const FBeliefIntakeFrame& F, FBeliefs& Kernel) noexcept
{
	if (!Storage) { return EBeliefStatus::NotPrepared; }
	auto& D = *Storage;
	if (F.NowUs < D.NowUs) { return EBeliefStatus::ClockRewind; }
	if (F.Observations.size() > D.Settings.MaxProducerRowsPerUpdate || F.Released.size() > D.Settings.MaxProducerRowsPerUpdate) { return EBeliefStatus::CapacityExceeded; }
	if ((!F.Observations.empty() && F.VisionEpoch == 0) || (F.VisionEpoch != 0 && F.VisionEpoch < D.Binding.VisionEpoch)) { return EBeliefStatus::InvalidEvidence; }
	struct FCleanup { FBeliefIntakeStorage& D; ~FCleanup() { D.Batch.clear(); D.VisualInput.clear(); } } Cleanup{D};
	if (!D.CandidateHearing.TryCopy(D.Hearing) || !D.CandidateVisual.TryCopy(D.Visual)) { return EBeliefStatus::CapacityExceeded; }
	auto Counters = D.Counters; auto Seeds = D.Seeds; auto Binding = D.Binding;
	std::size_t Count = 0;
	for (const auto& Row : D.CandidateHearing)
	{
		if (!D.Expired(Row.Value.SampleUs, F.NowUs)) { D.CandidateHearing[Count++] = Row; }
		else if (!Row.Delivered && !Row.Cancelled) { BeliefIntakeDetail::Increment(Counters.HearingExpired); }
	}
	D.CandidateHearing.resize(Count);
	for (const auto& Release : F.Released)
	{
		auto Row = std::find_if(D.CandidateHearing.begin(), D.CandidateHearing.end(), [&](const auto& V) { return V.Value.Key == Release.Key; });
		if (Row == D.CandidateHearing.end() || Release.ReadyUs < Release.Key.ArrivalUs || Release.ReadyUs > F.NowUs || Row->Value.ReceptionUs > F.NowUs)
		{ BeliefIntakeDetail::Increment(Counters.HearingUnmatched); continue; }
		if (!Row->Cancelled && !Row->Delivered && !Row->Released) { Row->Released = Release.ReadyUs; }
	}
	if (F.VisionEpoch != 0 && F.VisionEpoch != Binding.VisionEpoch) { D.CandidateVisual.clear(); Binding.VisionEpoch = F.VisionEpoch; }
	Count = 0;
	for (const auto& Row : D.CandidateVisual)
	{
		if (Row.Value.ExpiresUs > F.NowUs && !D.Expired(Row.Value.SampleUs, F.NowUs)) { D.CandidateVisual[Count++] = Row; }
		else { BeliefIntakeDetail::Increment(Counters.VisionExpired); }
	}
	D.CandidateVisual.resize(Count); D.VisualInput.clear();
	for (const auto& V : F.Observations)
	{
		if (V.Audience != Binding.Audience) { continue; }
		if (!V.Position || V.Sample.Observation == 0 || V.Sample.RaySequence == 0) { BeliefIntakeDetail::Increment(Counters.VisionIgnored); continue; }
		if (V.Kind > EBeliefEvidenceKind::Recognized || !BeliefIntakeDetail::Position(V.Position->MeanM)
			|| !(V.Position->SigmaM >= .001 && V.Position->SigmaM <= 1e9) || !BeliefIntakeDetail::Confidence(V.Confidence)) { return EBeliefStatus::InvalidEvidence; }
		for (const auto& Previous : D.VisualInput)
		{ if (Previous.Sample == V.Sample && !BeliefIntakeDetail::SameVisualGeometry(Previous, V)) { return EBeliefStatus::InvalidEvidence; } }
		for (const auto& Previous : D.CandidateVisual)
		{ if (Previous.Value.Sample == V.Sample && !BeliefIntakeDetail::SameVisualGeometry(Previous.Value, V)) { return EBeliefStatus::InvalidEvidence; } }
		if (D.VisualInput.size() == D.VisualInput.capacity()) { return EBeliefStatus::CapacityExceeded; }
		D.VisualInput.push_back(V);
	}
	std::sort(D.VisualInput.begin(), D.VisualInput.end(), [](const auto& A, const auto& B)
	{ return std::tie(A.Sample.Observation, A.Sample.RaySequence, A.Kind) < std::tie(B.Sample.Observation, B.Sample.RaySequence, B.Kind); });
	for (const auto& V : D.VisualInput)
	{
		if (!V.bHasFreshVisibility || V.SampleUs > F.NowUs || V.ExpiresUs <= F.NowUs || D.Expired(V.SampleUs, F.NowUs))
		{ BeliefIntakeDetail::Increment(Counters.VisionIgnored); continue; }
		auto Row = std::find_if(D.CandidateVisual.begin(), D.CandidateVisual.end(), [&](const auto& P) { return P.Value.Sample.Observation == V.Sample.Observation; });
		if (Row != D.CandidateVisual.end() && (V.Sample.RaySequence < Row->Value.Sample.RaySequence
			|| (V.Sample.RaySequence == Row->Value.Sample.RaySequence && !(Row->Value.Kind < EBeliefEvidenceKind::Identified && V.Kind >= EBeliefEvidenceKind::Identified)))) { continue; }
		if (Row == D.CandidateVisual.end() && D.CandidateVisual.size() == D.CandidateVisual.capacity()) { return EBeliefStatus::CapacityExceeded; }
		if (Seeds.NextVisionOrdinal == UINT64_MAX) { return EBeliefStatus::GenerationExhausted; }
		FBeliefEvidence E{Binding.Audience, {1, Binding.VisionEpoch, Seeds.NextVisionOrdinal++}, V.SampleUs, F.NowUs, V.Kind, *V.Position, V.Confidence};
		E.VisualSample = V.Sample;
		if (Row == D.CandidateVisual.end()) { D.CandidateVisual.push_back({V, E, false}); }
		else { *Row = {V, E, false}; }
		BeliefIntakeDetail::Increment(Counters.VisionCaptured);
	}
	std::sort(D.CandidateVisual.begin(), D.CandidateVisual.end(), BeliefIntakeDetail::VisualBefore);
	D.Batch.clear();
	for (auto& Row : D.CandidateHearing)
	{
		if (Row.Cancelled || Row.Delivered || !Row.Released || *Row.Released > F.NowUs || Row.Value.ReceptionUs > F.NowUs) { continue; }
		if (D.Batch.size() == D.Batch.capacity()) { BeliefIntakeDetail::Increment(Counters.DeferredEvidenceRows); continue; }
		FBeliefEvidence E{Binding.Audience, {2, Binding.ListenerGeneration, Row.Value.Key.Ordinal}, Row.Value.SampleUs, F.NowUs,
			EBeliefEvidenceKind::Hearing, *Row.Value.Localization, Row.Value.Confidence};
		D.Batch.push_back(E); Row.Delivered = true;
	}
	for (auto& Row : D.CandidateVisual)
	{
		if (Row.Delivered) { continue; }
		if (D.Batch.size() == D.Batch.capacity()) { BeliefIntakeDetail::Increment(Counters.DeferredEvidenceRows); continue; }
		Row.Evidence.DeliveryUs = F.NowUs; D.Batch.push_back(Row.Evidence); Row.Delivered = true;
	}
	FBeliefUpdate Update{F.NowUs, D.Batch, F.Navigation, F.Coverage, F.Timing};
	const auto Status = Kernel.Update(Update);
	if (Status != EBeliefStatus::Ok) { return Status; }
	D.Hearing.swap(D.CandidateHearing); D.Visual.swap(D.CandidateVisual);
	Counters.VisionRouteHighWater = (std::max)(Counters.VisionRouteHighWater, std::uint64_t(D.Visual.size()));
	D.Counters = Counters; D.Binding = Binding; D.Seeds = Seeds; D.NowUs = F.NowUs; D.HasUpdated = true; D.Pristine = false;
	return EBeliefStatus::Ok;
}
FBeliefIntakeCounters FBeliefIntake::GetCounters() const noexcept { return Storage ? Storage->Counters : FBeliefIntakeCounters{}; }
bool FBeliefIntake::HasPending() const noexcept
{
	if (!Storage) { return false; }
	for (const auto& R : Storage->Hearing) { if (!R.Cancelled && !R.Delivered) { return true; } }
	for (const auto& R : Storage->Visual) { if (!R.Delivered) { return true; } }
	return false;
}
FBeliefIntakeSeeds FBeliefIntake::GetSeeds() const noexcept { return Storage ? Storage->Seeds : FBeliefIntakeSeeds{}; }
EBeliefStatus FBeliefIntake::SetInitialSeeds(FBeliefIntakeSeeds S) noexcept
{
	if (!Storage) { return EBeliefStatus::NotPrepared; }
	if (!IsPristine() || S.NextVisionOrdinal == 0 || S.NextVisionOrdinal == UINT64_MAX) { return EBeliefStatus::InvalidSettings; }
	Storage->Seeds = S; return EBeliefStatus::Ok;
}
bool FBeliefIntake::IsPristine() const noexcept { return Storage && Storage->Pristine && !Storage->HasUpdated; }
}
