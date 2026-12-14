#include "RuntimeCognitionData.h"
#include "RuntimeBeliefNavigationCatalogState.h"
#include <algorithm>
#include <cmath>
namespace Nexus::AIRuntime
{
namespace RuntimeCognitionCommands
{
bool ValidSource(FAgentSourceKey S) noexcept
{
	return S.Id && S.Generation && S.Connection;
}
bool ValidBinding(FHearingListenerKey K, FAgentSourceKey Owner) noexcept
{
	return (!K.Id && !K.Incarnation && K.Source == FAgentSourceKey{}) || (K.Id && K.Incarnation && K.Source == Owner);
}
Attention::FAttentionSnapshot Snapshot(const FRuntimeCognitionAudience& S, std::uint64_t Slot, std::uint64_t Now,
									   std::uint64_t Profile) noexcept
{
	Attention::FAttentionSnapshot V;
	V.Binding = {{Slot + 1, S.KernelGeneration}, Profile};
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
} // namespace RuntimeCognitionCommands
std::uint32_t FRuntimeCognitionData::Find(FRuntimeAudienceKey Key) const noexcept
{
	for (std::uint32_t I = 0; I < Audiences.size(); ++I)
	{
		if (Audiences[I]->bUsed && Audiences[I]->Key == Key)
		{
			return I;
		}
	}
	return UINT32_MAX;
}
FRuntimeAttentionReply FRuntimeCognitionData::Command(FAgentSourceKey Source, const FRuntimeAttentionCommand& C) noexcept
{
	FRuntimeAttentionReply R;
	R.Kind = C.Kind;
	R.Tick = LastTick;
	R.Audience = C.Audience;
	R.Counters = Counters;
	if (!RuntimeCognitionCommands::ValidSource(Source) || bClosed)
	{
		return R;
	}
	auto Key = C.Kind == ERuntimeAttentionCommand::CancelCue || C.Kind == ERuntimeAttentionCommand::ReleaseCue ||
					   C.Kind == ERuntimeAttentionCommand::ReadCue
				   ? C.Cue.Audience
				   : C.Audience;
	if (Key.Source != FAgentSourceKey{} && Key.Source != Source)
	{
		R.Disposition = ECognitionDisposition::Forbidden;
		return R;
	}
	Key.Source = Source;
	if (C.Kind == ERuntimeAttentionCommand::RegisterAudience)
	{
		if (!Key.Id || Key.Incarnation || !RuntimeCognitionCommands::ValidBinding(C.HearingListener, Source) ||
			C.AbsenceAuthority > EBeliefAbsenceAuthority::ConfirmedSearch || C.Sample.Tick > LastTick)
		{
			return R;
		}
		const auto MaxSources = A.bEnabled ? A.MaxSources : B.MaxSources,
				   PerSource = A.bEnabled ? A.MaxAudiencesPerSource : B.MaxAudiencesPerSource;
		std::uint32_t Free = UINT32_MAX, Owned = 0, SourceCount = 0;
		bool bExhaustedSlot = false;
		for (std::uint32_t I = 0; I < Audiences.size(); ++I)
		{
			const auto& S = *Audiences[I];
			if (!S.bUsed)
			{
				if (S.KernelGeneration == UINT32_MAX)
				{
					bExhaustedSlot = true;
				}
				else if (Free == UINT32_MAX)
				{
					Free = I;
				}
				continue;
			}
			if (S.Key.Source == Source)
			{
				++Owned;
				if (S.Key.Id == Key.Id)
				{
					R.Disposition = ECognitionDisposition::Duplicate;
					R.Audience = S.Key;
					return R;
				}
			}
			bool First = true;
			for (std::uint32_t J = 0; J < I; ++J)
			{
				if (Audiences[J]->bUsed && Audiences[J]->Key.Source == S.Key.Source)
				{
					First = false;
					break;
				}
			}
			SourceCount += First ? 1 : 0;
		}
		if (Owned >= PerSource || (!Owned && SourceCount >= MaxSources))
		{
			R.Disposition = ECognitionDisposition::Capacity;
			return R;
		}
		if (Free == UINT32_MAX)
		{
			R.Disposition = bExhaustedSlot ? ECognitionDisposition::IdentityExhausted : ECognitionDisposition::Capacity;
			return R;
		}
		if (Seeds.NextAudience == UINT64_MAX)
		{
			R.Disposition = ECognitionDisposition::IdentityExhausted;
			return R;
		}
		auto& S = *Audiences[Free];
		if (A.bEnabled)
		{
			auto Candidate = RuntimeCognitionCommands::Snapshot(S, Free, NowUs, A.Profile.GetRevision());
			Candidate.Tier = C.Sample.Tier;
			Candidate.Arousal = C.Sample.Arousal;
			Candidate.FocusStrength = C.Sample.FocusStrength;
			Candidate.CognitiveLoad = C.Sample.CognitiveLoad;
			Candidate.ReflexDelayFactor = C.Sample.ReflexDelayFactor;
			Candidate.CognitiveDelayFactor = C.Sample.CognitiveDelayFactor;
			Candidate.FocusDirection = C.Sample.FocusDirection;
			Candidate.Heading = C.Sample.Heading;
			Attention::FAttentionCue Probe;
			Probe.Key.Ordinal = 1;
			Probe.Category = CognitionProfileView(A.Profile).Categories[0].Id;
			if (Evaluator.Evaluate({Candidate, Probe}).Status != Attention::EAttentionStatus::Ok)
			{
				return R;
			}
		}
		const auto Next = S.KernelGeneration + 1;
		if (A.bEnabled && S.Listener.ResetBinding({Free + 1, Next}).Status != Attention::EAttentionStatus::Ok)
		{
			return R;
		}
		if (B.bEnabled)
		{
			if (S.Kernel.ResetForAudience(Seeds.NextAudience) != Beliefs::EBeliefStatus::Ok ||
				S.Intake.ResetForAudience({Seeds.NextAudience, Free + 1, Next,
										   VisionFrame.Owner == Source ? VisionFrame.DomainIncarnation : 0}) != Beliefs::EBeliefStatus::Ok)
			{
				return R;
			}
		}
		S.KernelGeneration = Next;
		S.Key = {Source, Key.Id, Seeds.NextAudience++};
		S.HearingListener = C.HearingListener;
		S.Sample = C.Sample;
		S.AbsenceAuthority = C.AbsenceAuthority;
		S.RegistrationUs = NowUs;
		S.VisionFenceDomain = VisionFrame.DomainIncarnation;
		S.VisionFenceFrame = VisionFrame.FrameSequence;
		S.BoundVisionEpoch = VisionFrame.Owner == Source ? VisionFrame.DomainIncarnation : 0;
		S.bUsed = true;
		R.Audience = S.Key;
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeAttentionCommand::CancelSound)
	{
		if (Key.Id && Find(Key) == UINT32_MAX)
		{
			R.Disposition = ECognitionDisposition::StaleAudience;
			return R;
		}
		bool Cancelled = false, Delivered = false;
		for (auto& P : Audiences)
		{
			auto& S = *P;
			if (!S.bUsed || S.Key.Source != Source || (Key.Id && S.Key != Key))
			{
				continue;
			}
			for (auto& Q : S.Cues)
			{
				if (Q.bUsed && Q.Value.Sound == C.Sound)
				{
					if (Q.Value.bCommitted)
					{
						Delivered = true;
					}
					else
					{
						Cancel(S, Q);
						Cancelled = true;
					}
				}
			}
		}
		R.Disposition = Cancelled	? ECognitionDisposition::Cancelled
						: Delivered ? ECognitionDisposition::AlreadyDelivered
									: ECognitionDisposition::NotFound;
		return R;
	}
	if (C.Kind == ERuntimeAttentionCommand::ReadCounters)
	{
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	const auto Index = Find(Key);
	if (Index == UINT32_MAX)
	{
		R.Disposition = ECognitionDisposition::StaleAudience;
		return R;
	}
	auto& S = *Audiences[Index];
	R.Audience = S.Key;
	if (C.Kind == ERuntimeAttentionCommand::RemoveAudience)
	{
		Retire(Index);
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeAttentionCommand::UpdateAttention)
	{
		if (C.Sample.Tick > LastTick || C.Sample.Tick < S.Sample.Tick)
		{
			return R;
		}
		if (A.bEnabled)
		{
			auto Snapshot = RuntimeCognitionCommands::Snapshot(S, Index, NowUs, A.Profile.GetRevision());
			Snapshot.Tier = C.Sample.Tier;
			Snapshot.Arousal = C.Sample.Arousal;
			Snapshot.FocusStrength = C.Sample.FocusStrength;
			Snapshot.CognitiveLoad = C.Sample.CognitiveLoad;
			Snapshot.ReflexDelayFactor = C.Sample.ReflexDelayFactor;
			Snapshot.CognitiveDelayFactor = C.Sample.CognitiveDelayFactor;
			Snapshot.FocusDirection = C.Sample.FocusDirection;
			Snapshot.Heading = C.Sample.Heading;
			Attention::FAttentionCue Probe;
			Probe.Key.Ordinal = 1;
			Probe.Category = CognitionProfileView(A.Profile).Categories[0].Id;
			if (Evaluator.Evaluate({Snapshot, Probe}).Status != Attention::EAttentionStatus::Ok)
			{
				return R;
			}
		}
		S.Sample = C.Sample;
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeAttentionCommand::BindHearing)
	{
		if (!RuntimeCognitionCommands::ValidBinding(C.HearingListener, Source))
		{
			return R;
		}
		for (auto& Q : S.Cues)
		{
			if (Q.bUsed && !Q.Value.bCommitted)
			{
				Cancel(S, Q);
			}
		}
		S.HearingListener = C.HearingListener;
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	for (auto& Q : S.Cues)
	{
		if (!Q.bUsed || Q.Value.Key.Ordinal != C.Cue.Ordinal)
		{
			continue;
		}
		R.Cue = Q.Value;
		if (C.Kind == ERuntimeAttentionCommand::ReadCue)
		{
			R.Disposition = Q.Value.Disposition;
			return R;
		}
		if (C.Kind == ERuntimeAttentionCommand::CancelCue)
		{
			if (Q.Value.bCommitted)
			{
				R.Disposition = ECognitionDisposition::AlreadyDelivered;
				return R;
			}
			Cancel(S, Q);
			R.Cue = Q.Value;
			R.Disposition = ECognitionDisposition::Cancelled;
			return R;
		}
		if (C.Kind == ERuntimeAttentionCommand::ReleaseCue)
		{
			if (!Q.Value.bCommitted)
			{
				Cancel(S, Q);
			}
			Q = {};
			R.Disposition = ECognitionDisposition::Ready;
			return R;
		}
	}
	R.Disposition = ECognitionDisposition::NotFound;
	return R;
}
FRuntimeBeliefsReply FRuntimeCognitionData::Command(FAgentSourceKey Source, const FRuntimeBeliefsCommand& C) noexcept
{
	FRuntimeBeliefsReply R;
	R.Kind = C.Kind;
	R.Tick = LastTick;
	R.Audience = C.Audience;
	if (C.Kind == ERuntimeBeliefsCommand::Common)
	{
		if (A.bEnabled)
		{
			R.Disposition = ECognitionDisposition::Unsupported;
			return R;
		}
		R.Common = Command(Source, C.Common);
		R.Disposition = R.Common.Disposition;
		R.Audience = R.Common.Audience;
		return R;
	}
	if (C.Audience.Source != Source)
	{
		R.Disposition = ECognitionDisposition::Forbidden;
		return R;
	}
	const auto Index = Find(C.Audience);
	if (Index == UINT32_MAX)
	{
		R.Disposition = ECognitionDisposition::StaleAudience;
		return R;
	}
	auto& S = *Audiences[Index];
	R.State = {S.Key, S.Navigation ? S.Navigation->GetKey() : Beliefs::FBeliefNavigationKey{}, S.Kernel.GetCounters(), S.LastStatus};
	if (C.Kind == ERuntimeBeliefsCommand::SelectNavigation)
	{
		if (!C.Navigation.Id && !C.Navigation.Revision)
		{
			S.Navigation.reset();
			R.Disposition = ECognitionDisposition::Ready;
			return R;
		}
		Beliefs::FBeliefNavigationLease Candidate;
		if (!Catalog || Catalog->Find(C.Navigation, NavigationPrefix, Candidate) != EBeliefNavigationPublicationStatus::Ready)
		{
			R.Disposition = ECognitionDisposition::NotFound;
			return R;
		}
		S.Navigation = std::move(Candidate);
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeBeliefsCommand::SubmitCoverage)
	{
		const auto& F = C.Coverage;
		if (F.Audience != S.Key || !F.Node || !F.Region || !std::isfinite(F.CentreM.X) || !std::isfinite(F.CentreM.Y) ||
			!std::isfinite(F.CentreM.Z) || F.ActualMediaStatus > Foliage::ETransmittanceStatus::Cancelled || !F.Evidence.Stream ||
			!F.Evidence.Epoch || !F.Evidence.Sequence || !std::isfinite(F.RadiusM) || F.RadiusM < 0 || !std::isfinite(F.Transmittance) ||
			F.Solid > EBeliefSolidFact::Clear || F.AbsenceClaim > EBeliefAbsenceClaim::ConfirmedSearch)
		{
			return R;
		}
		if (F.SampleUs != NowUs || !S.Navigation || F.Navigation != S.Navigation->GetKey())
		{
			R.Disposition = ECognitionDisposition::Ready;
			return R;
		}
		Beliefs::FBeliefCoverageSample V;
		V.Audience = S.Key.Incarnation;
		V.Key = F.Evidence;
		V.NavigationRevision = F.Navigation.Revision;
		V.NavNode = F.Node;
		V.NavRegion = F.Region;
		V.SampleUs = F.SampleUs;
		V.CentreM = F.CentreM;
		V.RadiusM = F.RadiusM;
		if (F.Solid == EBeliefSolidFact::Blocked)
		{
			V.Kind = Beliefs::EBeliefCoverageKind::Occluded;
		}
		else if (F.Solid == EBeliefSolidFact::Clear && F.ActualMediaStatus == Foliage::ETransmittanceStatus::Exact &&
				 F.ActualMediaRevision && F.ActualMediaRevision == F.ExpectedMediaRevision &&
				 F.ActualMediaSequence == F.Evidence.Sequence && F.Transmittance >= .35 && F.Transmittance <= 1)
		{
			V.Kind =
				F.AbsenceClaim == EBeliefAbsenceClaim::ConfirmedSearch && S.AbsenceAuthority == EBeliefAbsenceAuthority::ConfirmedSearch
					? Beliefs::EBeliefCoverageKind::ConfirmedEmpty
					: Beliefs::EBeliefCoverageKind::Observed;
			V.Strength = F.Transmittance;
		}
		for (std::size_t I = 0; I < S.CoverageCount; ++I)
		{
			if (S.Coverage[I].Key == V.Key)
			{
				R.Disposition = S.Coverage[I] == V ? ECognitionDisposition::Duplicate : ECognitionDisposition::Invalid;
				return R;
			}
		}
		if (S.CoverageCount == S.Coverage.size())
		{
			R.Disposition = ECognitionDisposition::Capacity;
			return R;
		}
		S.Coverage[S.CoverageCount++] = V;
		R.Disposition = ECognitionDisposition::Ready;
		return R;
	}
	if (C.Kind == ERuntimeBeliefsCommand::ReadTrack)
	{
		const auto* Track = S.Kernel.FindTrack(C.Track);
		if (!Track)
		{
			R.Disposition = ECognitionDisposition::NotFound;
			return R;
		}
		const auto TrackModes = S.Kernel.GetModes(C.Track);
		const auto TrackReappearances = S.Kernel.GetReappearance(C.Track);
		if (TrackModes.size() > R.Modes.size() || TrackReappearances.size() > R.Reappearances.size())
		{
			R.Disposition = ECognitionDisposition::Capacity;
			return R;
		}
		R.Track = *Track;
		R.ModeCount = static_cast<std::uint32_t>(TrackModes.size());
		R.ReappearanceCount = static_cast<std::uint32_t>(TrackReappearances.size());
		std::copy(TrackModes.begin(), TrackModes.end(), R.Modes.begin());
		std::copy(TrackReappearances.begin(), TrackReappearances.end(), R.Reappearances.begin());
	}
	R.Disposition = ECognitionDisposition::Ready;
	return R;
}
} // namespace Nexus::AIRuntime
