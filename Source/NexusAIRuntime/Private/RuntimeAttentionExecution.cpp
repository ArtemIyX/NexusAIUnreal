#include "AIRuntime/RuntimeAttention.h"
#include "RuntimeCognitionData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeStage.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
namespace RuntimeAttentionExecution
{
void Increment(std::uint64_t& V) noexcept
{
	if (V != UINT64_MAX)
	{
		++V;
	}
}
Attention::FAttentionSnapshot Snapshot(const FRuntimeCognitionAudience& S, std::uint64_t Id, std::uint64_t Now,
									   std::uint64_t Profile) noexcept
{
	Attention::FAttentionSnapshot V;
	V.Binding = {{Id, S.KernelGeneration}, Profile};
	V.SampleUs = Now;
	V.Tier = S.Sample.Tier;
	V.Arousal = S.Sample.Arousal;
	V.FocusStrength = S.Sample.FocusStrength;
	V.CognitiveLoad = S.Sample.CognitiveLoad;
	V.ReflexDelayFactor = S.Sample.ReflexDelayFactor;
	V.CognitiveDelayFactor = S.Sample.CognitiveDelayFactor;
	V.FocusDirection = S.Sample.FocusDirection;
	V.Heading = S.Sample.Heading;
	return V;
}
Attention::FAttentionCue Cue(const FRuntimeCognitionCue& Q) noexcept
{
	Attention::FAttentionCue V;
	V.Key.Ordinal = Q.Value.Key.Ordinal;
	V.Category = Q.Value.AcousticCategory;
	V.ArrivalUs = Q.Value.ArrivalUs;
	V.SnrDb = Q.SnrDb;
	if (Q.Wedge)
	{
		V.Direction = Attention::FAttentionDirection{Q.Wedge->Direction.X, Q.Wedge->Direction.Y, Q.Wedge->Direction.Z};
		V.Distance = Attention::FAttentionDistance{Q.Wedge->MinRangeM, Q.Wedge->MaxRangeM};
	}
	return V;
}
} // namespace RuntimeAttentionExecution
void FRuntimeCognitionData::Prune() noexcept
{
	for (auto& P : Audiences)
	{
		for (auto& Q : P->Cues)
		{
			if (Q.bUsed && NowUs > Q.ExpiryUs)
			{
				Cancel(*P, Q);
				Q = {};
			}
		}
	}
}
void FRuntimeCognitionData::Capture(const FHearingFrameView& Frame) noexcept
{
	for (std::uint32_t I = 0; I < Audiences.size(); ++I)
	{
		auto& S = *Audiences[I];
		if (!S.bUsed || !S.HearingListener.Id)
		{
			continue;
		}
		for (const auto& H : Frame.Receptions)
		{
			if (H.Disposition != EHearingDisposition::Heard || H.Listener != S.HearingListener)
			{
				continue;
			}
			if (H.ReceptionSampleUs < H.Propagation.ArrivalUs || H.ReceptionSampleUs > NowUs ||
				(H.Localization && H.Localization->SampleUs > H.Propagation.ArrivalUs))
			{
				RuntimeAttentionExecution::Increment(Counters.Rejected);
				continue;
			}
			FRuntimeCognitionCue* Free = nullptr;
			bool Duplicate = false;
			for (auto& Q : S.Cues)
			{
				if (!Q.bUsed)
				{
					if (!Free)
					{
						Free = &Q;
					}
					continue;
				}
				if (Q.Value.Sound == H.Sound && Q.Value.HearingListener == H.Listener && Q.Value.HearingResult == H.Ordinal)
				{
					Duplicate = true;
					break;
				}
			}
			if (Duplicate)
			{
				continue;
			}
			if (!Free || Seeds.NextCue == UINT64_MAX)
			{
				RuntimeAttentionExecution::Increment(Counters.Capacity);
				continue;
			}
			FRuntimeCognitionCue Candidate;
			Candidate.bUsed = true;
			Candidate.Value.Key = {S.Key, Seeds.NextCue};
			Candidate.Value.Sound = H.Sound;
			Candidate.Value.HearingListener = H.Listener;
			Candidate.Value.HearingResult = H.Ordinal;
			Candidate.Value.AcousticCategory = H.AcousticCategory;
			Candidate.Value.ArrivalUs = H.Propagation.ArrivalUs;
			Candidate.SnrDb = H.Reception.SnrDb;
			Candidate.Value.ReceptionUs = H.ReceptionSampleUs;
			Candidate.Value.SampleUs = H.Localization ? H.Localization->SampleUs : 0;
			if (H.Localization)
			{
				const auto& W = *H.Localization;
				Candidate.Wedge = Beliefs::FBeliefWedge{{W.OriginM.X, W.OriginM.Y, W.OriginM.Z},
														{W.Direction.X, W.Direction.Y, W.Direction.Z},
														W.AngularSigmaRad,
														W.MinRangeM,
														W.MaxRangeM};
				Candidate.Confidence = W.Confidence;
			}
			const auto Delay = A.bEnabled ? (std::max)(CognitionProfileView(A.Profile).ReflexLatency.MaxUs,
													   CognitionProfileView(A.Profile).CognitiveLatency.MaxUs)
										  : 0;
			const auto Lateness = B.bEnabled ? B.Intake.MaxLatenessUs : 3'000'000ULL;
			if (Delay > UINT64_MAX - Lateness || NowUs > UINT64_MAX - Delay - Lateness)
			{
				RuntimeAttentionExecution::Increment(Counters.Rejected);
				continue;
			}
			Candidate.ExpiryUs = NowUs + Delay + Lateness;
			Candidate.IntakeKey = {I + 1, S.KernelGeneration, Seeds.NextCue, Candidate.Value.ArrivalUs};
			if (A.bEnabled && Evaluator
									  .Evaluate({RuntimeAttentionExecution::Snapshot(S, I + 1, NowUs, A.Profile.GetRevision()),
												 RuntimeAttentionExecution::Cue(Candidate)})
									  .Status != Attention::EAttentionStatus::Ok)
			{
				RuntimeAttentionExecution::Increment(Counters.Rejected);
				continue;
			}
			if (B.bEnabled && B.HearingPolicy != EBeliefHearingPolicy::Disabled)
			{
				const auto Result = S.Intake.CaptureHearing(
					{Candidate.IntakeKey, Candidate.Value.SampleUs, Candidate.Value.ReceptionUs, Candidate.Wedge, Candidate.Confidence});
				if (Result == Beliefs::EBeliefIntakeCaptureStatus::CapacityExceeded)
				{
					RuntimeAttentionExecution::Increment(Counters.Capacity);
					continue;
				}
				Candidate.bBeliefCaptured =
					Result == Beliefs::EBeliefIntakeCaptureStatus::Captured || Result == Beliefs::EBeliefIntakeCaptureStatus::Duplicate;
				if (!Candidate.bBeliefCaptured && !A.bEnabled)
				{
					RuntimeAttentionExecution::Increment(Counters.Rejected);
					continue;
				}
			}
			*Free = Candidate;
			++Seeds.NextCue;
			RuntimeAttentionExecution::Increment(Counters.Captured);
			if (A.bEnabled && AdmissionCount < Admissions.size())
			{
				Admissions[AdmissionCount++] = {Candidate.Value.Key, ECognitionDisposition::Pending};
			}
			if (!A.bEnabled)
			{
				Free->bSubmitted = true;
				Free->Value.bHasCognitive = true;
				Free->Value.Cognitive = {Free->Value.Key, Free->Value.ArrivalUs, NowUs, Attention::EAttentionBand::Notice, 1};
			}
		}
	}
}
ERuntimeStatus FRuntimeCognitionData::ReadHearing(FStageContext& Context) noexcept
{
	Prune();
	if (!A.bEnabled && (!B.bEnabled || B.HearingPolicy != EBeliefHearingPolicy::Immediate))
	{
		return ERuntimeStatus::Ready;
	}
	FStageReadView Read;
	if (Context.Read(HearingStageId, Read) != ERuntimeStatus::Ready || Read.Bytes.empty() ||
		Read.Publication.Revision == LastHearingRevision)
	{
		return ERuntimeStatus::Ready;
	}
	if (Read.Bytes.size() > A.MaxInputBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FHearingFrameView Frame;
	const auto Status = DecodeHearingFrame(Read.Bytes, {HearingSources, HearingGroups, HearingReceptions}, Frame);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Frame.Tick == LastTick)
	{
		Capture(Frame);
	}
	LastHearingRevision = Read.Publication.Revision;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeCognitionData::AttentionStep() noexcept
{
	Prune();
	for (std::uint32_t I = 0; I < Audiences.size(); ++I)
	{
		auto& S = *Audiences[I];
		if (!S.bUsed)
		{
			continue;
		}
		const auto Snapshot = RuntimeAttentionExecution::Snapshot(S, I + 1, NowUs, A.Profile.GetRevision());
		std::size_t Count = 0;
		for (const auto& Q : S.Cues)
		{
			if (Q.bUsed && !Q.bSubmitted && Q.Value.Disposition == ECognitionDisposition::Pending && Count < S.Submit.size())
			{
				S.Submit[Count++] = RuntimeAttentionExecution::Cue(Q);
			}
		}
		if (Count)
		{
			std::sort(S.Submit.begin(), S.Submit.begin() + Count,
					  [](const auto& X, const auto& Y) { return X.Key.Ordinal < Y.Key.Ordinal; });
			const auto Result = S.Listener.Submit({Snapshot, std::span{S.Submit}.first(Count)});
			if (Result.Status == Attention::EAttentionStatus::Ok)
			{
				for (auto& Q : S.Cues)
				{
					if (Q.bUsed)
					{
						for (std::size_t K = 0; K < Count; ++K)
						{
							if (Q.Value.Key.Ordinal == S.Submit[K].Key.Ordinal)
							{
								Q.bSubmitted = true;
							}
						}
					}
				}
			}
			else
			{
				RuntimeAttentionExecution::Increment(Counters.Failures);
			}
		}
		const auto Released = S.Listener.Release({Snapshot.Binding, NowUs, true, true, S.Reflex, S.Cognitive});
		if (Released.Status != Attention::EAttentionStatus::Ok)
		{
			RuntimeAttentionExecution::Increment(Counters.Failures);
			continue;
		}
		for (std::size_t K = 0; K < Released.Reflex.Released; ++K)
		{
			const auto& V = S.Reflex[K];
			for (auto& Q : S.Cues)
			{
				if (Q.bUsed && Q.Value.Key.Ordinal == V.Cue.Ordinal && Q.Value.Disposition != ECognitionDisposition::Cancelled)
				{
					Q.Value.Reflex = {Q.Value.Key, V.ArrivalUs, V.ReadyUs, V.Band, V.Quadrant, V.Salience, V.bMayInterrupt};
					Q.Value.bHasReflex = true;
					ReflexOutput[ReflexCount++] = Q.Value.Reflex;
					break;
				}
			}
		}
		for (std::size_t K = 0; K < Released.Cognitive.Released; ++K)
		{
			const auto& V = S.Cognitive[K];
			for (auto& Q : S.Cues)
			{
				if (Q.bUsed && Q.Value.Key.Ordinal == V.Cue.Ordinal && Q.Value.Disposition != ECognitionDisposition::Cancelled)
				{
					Q.Value.Cognitive = {Q.Value.Key, V.ArrivalUs, V.ReadyUs, V.Band, V.Salience};
					Q.Value.bHasCognitive = true;
					if (!B.bEnabled || B.HearingPolicy == EBeliefHearingPolicy::Disabled)
					{
						Q.Value.bCommitted = true;
						Q.Value.Disposition = ECognitionDisposition::Ready;
						RuntimeAttentionExecution::Increment(Counters.Delivered);
					}
					else if (!Q.bBeliefCaptured)
					{
						Q.Value.Disposition = ECognitionDisposition::Unsupported;
					}
					Q.Value.Cognitive.Disposition = Q.Value.Disposition;
					CognitiveOutput[CognitiveCount++] = Q.Value.Cognitive;
					break;
				}
			}
		}
	}
	Counters.Pending = 0;
	for (const auto& P : Audiences)
	{
		for (const auto& Q : P->Cues)
		{
			if (Q.bUsed && Q.Value.Disposition == ECognitionDisposition::Pending)
			{
				++Counters.Pending;
			}
		}
	}
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeCognitionData::PublishAttention(FStageContext& Context) noexcept
{
	const FRuntimeAttentionFrame Frame{LastTick, Counters, std::span{Admissions}.first(AdmissionCount),
									   std::span{ReflexOutput}.first(ReflexCount), std::span{CognitiveOutput}.first(CognitiveCount)};
	std::size_t Written = 0;
	const auto Status = EncodeAttentionFrame(Frame, AttentionBytes, Written);
	return Status == ERuntimeStatus::Ready ? Context.Publish(std::span{AttentionBytes}.first(Written)) : Status;
}
ERuntimeStatus FRuntimeCognitionState::ExecuteAttention(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed || !Data->A.bEnabled)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	const auto Time = SimulationTickToMicroseconds(Context.Tick(), D.Numerator, D.Denominator, D.NowUs);
	if (Time != ERuntimeStatus::Ready)
	{
		return Time;
	}
	D.LastTick = Context.Tick();
	D.bPristine = false;
	D.AdmissionCount = D.ReflexCount = D.CognitiveCount = 0;
	auto Status = D.ReadVision(Context);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	auto Complete = [&](const FRuntimeRequestView& Request, const FRuntimeAttentionReply& Reply)
	{
		std::array<std::byte, AttentionReplyBytes> Bytes{};
		std::size_t Written = 0;
		const auto Encoded = EncodeAttentionReply(Reply, Bytes, Written);
		return Encoded == ERuntimeStatus::Ready
				   ? Context.CompleteRequest(Request.Key, AttentionReplySchema, std::span{Bytes}.first(Written))
				   : Encoded;
	};
	for (const auto& Request : Context.Requests())
	{
		if (Request.Schema != AttentionCommandSchema || Request.bHasSnapshot || Request.ReplyCapacity < AttentionReplyBytes)
		{
			Status = Context.CompleteRequest(Request.Key, AttentionReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
		}
		else
		{
			FRuntimeAttentionCommand C;
			if (DecodeAttentionCommand(Request.Payload, C) != ERuntimeStatus::Ready)
			{
				Status = Complete(Request, {});
			}
			else if (C.Kind == ERuntimeAttentionCommand::ReadCue || C.Kind == ERuntimeAttentionCommand::ReadCounters)
			{
				continue;
			}
			else
			{
				Status = Complete(Request, D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, C));
			}
		}
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	Status = D.ReadHearing(Context);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	Status = D.AttentionStep();
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	for (const auto& Request : Context.Requests())
	{
		FRuntimeAttentionCommand C;
		if (Request.Schema == AttentionCommandSchema && !Request.bHasSnapshot && Request.ReplyCapacity >= AttentionReplyBytes &&
			DecodeAttentionCommand(Request.Payload, C) == ERuntimeStatus::Ready &&
			(C.Kind == ERuntimeAttentionCommand::ReadCue || C.Kind == ERuntimeAttentionCommand::ReadCounters))
		{
			Status = Complete(Request, D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, C));
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
		}
	}
	return D.PublishAttention(Context);
}
} // namespace Nexus::AIRuntime
