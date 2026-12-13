#include "AIRuntime/RuntimeBeliefs.h"
#include "RuntimeCognitionData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeStage.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
ERuntimeStatus FRuntimeCognitionData::ReadVision(FStageContext& Context) noexcept
{
	if (!B.bEnabled)
	{
		return ERuntimeStatus::Ready;
	}
	FStageReadView Read;
	if (Context.Read(VisionStageId, Read) != ERuntimeStatus::Ready || Read.Bytes.empty())
	{
		VisionFrame = {};
		return ERuntimeStatus::Ready;
	}
	if (Read.Bytes.size() > B.MaxInputBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FRuntimeVisionOutputView Candidate;
	const auto Status = DecodeVisionOutput(Read.Bytes, {VisionObservations, VisionTransitions}, Candidate);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	Candidate.SolidContextRevision = {};
	Candidate.MediaContextRevision = {};
	VisionFrame = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeCognitionData::BeliefsStep() noexcept
{
	for (std::uint32_t I = 0; I < Audiences.size(); ++I)
	{
		auto& S = *Audiences[I];
		if (!S.bUsed)
		{
			continue;
		}
		std::size_t Releases = 0, Visuals = 0;
		for (const auto& Q : S.Cues)
		{
			if (Q.bUsed && Q.bBeliefCaptured && Q.Value.bHasCognitive && !Q.Value.bCommitted &&
				Q.Value.Disposition == ECognitionDisposition::Pending)
			{
				S.Released[Releases++] = {Q.IntakeKey, Q.Value.Cognitive.ReadyUs};
			}
		}
		const bool Owner = VisionFrame.Owner == S.Key.Source;
		const bool BeyondFence = VisionFrame.DomainIncarnation > S.VisionFenceDomain ||
								 (VisionFrame.DomainIncarnation == S.VisionFenceDomain && VisionFrame.FrameSequence > S.VisionFenceFrame);
		if (Owner && BeyondFence)
		{
			for (const auto& O : VisionFrame.Observations)
			{
				if (O.Audience != S.Key.Id || !O.PositionEstimate || O.PositionEstimate->SampleUs <= S.RegistrationUs)
				{
					continue;
				}
				auto& V = S.Visual[Visuals++];
				V = {};
				V.Audience = S.Key.Incarnation;
				V.Sample = {O.Id, O.PositionEstimate->Sequence};
				V.SampleUs = O.PositionEstimate->SampleUs;
				V.ExpiresUs = O.PositionEstimate->ExpiresUs;
				V.bHasFreshVisibility = O.bHasFreshVisibility;
				constexpr std::array<double, 5> Sigma{0, 3.0, 1.5, .5, .35}, Confidence{0, .25, .45, .85, .95};
				const auto Stage = static_cast<std::size_t>(O.Stage);
				V.Kind = Stage ? static_cast<Beliefs::EBeliefEvidenceKind>(Stage - 1) : Beliefs::EBeliefEvidenceKind::Glimpse;
				V.Confidence = Confidence[Stage];
				const auto& P = O.PositionEstimate->PositionM;
				V.Position = Beliefs::FBeliefPosition{{P.X, P.Y, P.Z}, Sigma[Stage]};
				if (!Stage)
				{
					V.bHasFreshVisibility = false;
				}
			}
		}
		const auto VisionEpoch = Owner ? VisionFrame.DomainIncarnation : S.BoundVisionEpoch;
		S.LastStatus = S.Intake.Update({NowUs, VisionEpoch, std::span{S.Visual}.first(Visuals), std::span{S.Released}.first(Releases),
										S.Navigation.get(), std::span{S.Coverage}.first(S.CoverageCount), nullptr},
									   S.Kernel);
		if (S.LastStatus != Beliefs::EBeliefStatus::Ok)
		{
			if (Counters.Failures != UINT64_MAX)
			{
				++Counters.Failures;
			}
			continue;
		}
		S.BoundVisionEpoch = VisionEpoch;
		S.CoverageCount = 0;
		for (auto& Q : S.Cues)
		{
			if (!Q.bUsed || !Q.Value.bHasCognitive || Q.Value.bCommitted || Q.Value.Disposition != ECognitionDisposition::Pending)
			{
				continue;
			}
			const auto Status = S.Intake.ReadHearingStatus(Q.IntakeKey);
			if (Status == Beliefs::EBeliefIntakeCaptureStatus::AlreadyDelivered)
			{
				Q.Value.bCommitted = true;
				Q.Value.Disposition = ECognitionDisposition::Ready;
				Q.Value.Cognitive.Disposition = ECognitionDisposition::Ready;
				if (Counters.Delivered != UINT64_MAX)
				{
					++Counters.Delivered;
				}
			}
			else if (Status == Beliefs::EBeliefIntakeCaptureStatus::Cancelled || Status == Beliefs::EBeliefIntakeCaptureStatus::NotFound)
			{
				Cancel(S, Q);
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
ERuntimeStatus FRuntimeCognitionData::PublishBeliefs(FStageContext& Context) noexcept
{
	std::size_t AudienceCount = 0, TrackCount = 0, ModeCount = 0, ReappearanceCount = 0, TransitionCount = 0;
	for (const auto& P : Audiences)
	{
		const auto& S = *P;
		if (!S.bUsed)
		{
			continue;
		}
		BeliefAudiences[AudienceCount++] = {S.Key, S.Navigation ? S.Navigation->GetKey() : Beliefs::FBeliefNavigationKey{},
											S.Kernel.GetCounters(), S.LastStatus};
		for (const auto& T : S.Kernel.GetTracks())
		{
			const auto M = S.Kernel.GetModes(T.Handle);
			const auto R = S.Kernel.GetReappearance(T.Handle);
			Tracks[TrackCount++] = {S.Key,
									T,
									static_cast<std::uint32_t>(ModeCount),
									static_cast<std::uint32_t>(M.size()),
									static_cast<std::uint32_t>(ReappearanceCount),
									static_cast<std::uint32_t>(R.size())};
			if (!M.empty())
			{
				std::copy(M.begin(), M.end(), Modes.begin() + ModeCount);
			}
			ModeCount += M.size();
			if (!R.empty())
			{
				std::copy(R.begin(), R.end(), Reappearances.begin() + ReappearanceCount);
			}
			ReappearanceCount += R.size();
		}
		for (const auto& T : S.Kernel.GetTransitions())
		{
			Transitions[TransitionCount++] = {S.Key, T};
		}
	}
	const FRuntimeBeliefsFrame Frame{LastTick,
									 std::span{BeliefAudiences}.first(AudienceCount),
									 std::span{Tracks}.first(TrackCount),
									 std::span{Modes}.first(ModeCount),
									 std::span{Reappearances}.first(ReappearanceCount),
									 std::span{Transitions}.first(TransitionCount)};
	std::size_t Written = 0;
	const auto Status = EncodeBeliefsFrame(Frame, BeliefsBytes, Written);
	return Status == ERuntimeStatus::Ready ? Context.Publish(std::span{BeliefsBytes}.first(Written)) : Status;
}
ERuntimeStatus FRuntimeCognitionState::ExecuteBeliefs(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed || !Data->B.bEnabled)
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
	auto Status = D.ReadVision(Context);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	auto IsRead = [](const FRuntimeBeliefsCommand& C)
	{
		return C.Kind == ERuntimeBeliefsCommand::ReadAudience || C.Kind == ERuntimeBeliefsCommand::ReadTrack ||
			   C.Kind == ERuntimeBeliefsCommand::ReadCounters ||
			   (C.Kind == ERuntimeBeliefsCommand::Common &&
				(C.Common.Kind == ERuntimeAttentionCommand::ReadCue || C.Common.Kind == ERuntimeAttentionCommand::ReadCounters));
	};
	auto Complete = [&](const FRuntimeRequestView& Request, const FRuntimeBeliefsReply& Reply)
	{
		std::array<std::byte, BeliefsReplyBytes> Bytes{};
		std::size_t Written = 0;
		const auto Encoded = EncodeBeliefsReply(Reply, Bytes, Written);
		return Encoded == ERuntimeStatus::Ready ? Context.CompleteRequest(Request.Key, BeliefsReplySchema, std::span{Bytes}.first(Written))
												: Encoded;
	};
	for (const auto& Request : Context.Requests())
	{
		if (Request.Schema != BeliefsCommandSchema || Request.bHasSnapshot || Request.ReplyCapacity < BeliefsReplyBytes)
		{
			Status = Context.CompleteRequest(Request.Key, BeliefsReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
		}
		else
		{
			FRuntimeBeliefsCommand C;
			if (DecodeBeliefsCommand(Request.Payload, C) != ERuntimeStatus::Ready)
			{
				Status = Complete(Request, {});
			}
			else if (IsRead(C))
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
	if (!D.A.bEnabled)
	{
		Status = D.ReadHearing(Context);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	Status = D.BeliefsStep();
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	for (const auto& Request : Context.Requests())
	{
		FRuntimeBeliefsCommand C;
		if (Request.Schema == BeliefsCommandSchema && !Request.bHasSnapshot && Request.ReplyCapacity >= BeliefsReplyBytes &&
			DecodeBeliefsCommand(Request.Payload, C) == ERuntimeStatus::Ready && IsRead(C))
		{
			Status = Complete(Request, D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, C));
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
		}
	}
	return D.PublishBeliefs(Context);
}
} // namespace Nexus::AIRuntime
