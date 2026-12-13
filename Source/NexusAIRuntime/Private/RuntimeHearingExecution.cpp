#include "RuntimeHearingData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "Hearing/HearingCategoryRef.h"
#include "Hearing/HearingLocalization.h"
#include "Hearing/Reception/HearingReception.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingLocalizationSample.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <tuple>

namespace Nexus::AIRuntime
{
namespace
{
bool HearingExecutionSourceValid(FAgentSourceKey Source) noexcept
{
	return Source.Id && Source.Generation && Source.Connection;
}
bool HearingExecutionRealEqual(double A, double B) noexcept
{
	return std::bit_cast<std::uint64_t>(A) == std::bit_cast<std::uint64_t>(B);
}
bool HearingExecutionOptionalEqual(std::optional<double> A, std::optional<double> B) noexcept
{
	return A.has_value() == B.has_value() && (!A || HearingExecutionRealEqual(*A, *B));
}
bool HearingExecutionSameSample(const FHearingListenerSample& A, const FHearingListenerSample& B) noexcept
{
	if (A.Tick != B.Tick || A.Revision != B.Revision || !HearingExecutionRealEqual(A.Position.X, B.Position.X) ||
		!HearingExecutionRealEqual(A.Position.Y, B.Position.Y) || !HearingExecutionRealEqual(A.Position.Z, B.Position.Z) ||
		A.Reception.SampleTimeUs != B.Reception.SampleTimeUs ||
		!HearingExecutionOptionalEqual(A.Reception.EnvironmentDb, B.Reception.EnvironmentDb) ||
		!HearingExecutionOptionalEqual(A.Reception.AmbientSourcesDb, B.Reception.AmbientSourcesDb) ||
		!HearingExecutionOptionalEqual(A.Reception.RecentSoundsDb, B.Reception.RecentSoundsDb) ||
		!HearingExecutionOptionalEqual(A.Reception.OwnActionsDb, B.Reception.OwnActionsDb) ||
		!HearingExecutionRealEqual(A.Reception.ThresholdDb, B.Reception.ThresholdDb))
	{
		return false;
	}
	for (std::size_t I = 0; I < A.Reception.BandModifierDb.size(); ++I)
	{
		if (!HearingExecutionRealEqual(A.Reception.BandModifierDb[I], B.Reception.BandModifierDb[I]))
		{
			return false;
		}
	}
	return true;
}
bool HearingExecutionValidSample(const FHearingListenerSample& S, const FRuntimeHearingData& D, std::uint64_t Tick) noexcept
{
	std::uint64_t Time = 0;
	if (!S.Revision || S.Tick > Tick || Tick - S.Tick > D.Config.MaxSampleAgeTicks ||
		SimulationTickToMicroseconds(S.Tick, D.Numerator, D.Denominator, Time) != ERuntimeStatus::Ready ||
		S.Reception.SampleTimeUs != Time || !std::isfinite(S.Position.X) || !std::isfinite(S.Position.Y) || !std::isfinite(S.Position.Z) ||
		std::abs(S.Position.X) > D.Config.Domain.MaxAbsCoordinateM || std::abs(S.Position.Y) > D.Config.Domain.MaxAbsCoordinateM ||
		std::abs(S.Position.Z) > D.Config.Domain.MaxAbsCoordinateM || !std::isfinite(S.Reception.ThresholdDb))
	{
		return false;
	}
	for (auto V : {S.Reception.EnvironmentDb, S.Reception.AmbientSourcesDb, S.Reception.RecentSoundsDb, S.Reception.OwnActionsDb})
	{
		if (V && !std::isfinite(*V))
		{
			return false;
		}
	}
	for (double V : S.Reception.BandModifierDb)
	{
		if (!std::isfinite(V))
		{
			return false;
		}
	}
	return true;
}
auto HearingExecutionSoundOrder(const FStimulusLogicalKey& S) noexcept
{
	return std::tuple{S.Source.Id, S.Source.Generation, S.Source.Connection, S.Emitter, S.Generation, S.Sequence};
}
auto HearingExecutionListenerOrder(const FHearingListenerKey& L) noexcept
{
	return std::tuple{L.Source.Id, L.Source.Generation, L.Source.Connection, L.Id, L.Incarnation};
}
void HearingExecutionIncrement(std::uint64_t& Counter) noexcept
{
	if (Counter != UINT64_MAX)
	{
		++Counter;
	}
}
} // namespace
void FRuntimeHearingData::BeginFrame() noexcept
{
	GroupCount = 0;
	NewResultCount = 0;
	OutputSourceCount = 0;
	CancelledFrameCount = 0;
}
std::size_t FRuntimeHearingData::FindListener(FHearingListenerKey Key) const noexcept
{
	for (std::size_t I = 0; I < Listeners.size(); ++I)
	{
		if (Listeners[I].bUsed && Listeners[I].Key == Key)
		{
			return I;
		}
	}
	return Listeners.size();
}
const FHearingListenerSample* FRuntimeHearingData::LatestSample(FHearingListenerKey Key) const noexcept
{
	const FHearingListenerSample* Latest = nullptr;
	for (const auto& H : History)
	{
		if (H.bUsed && H.Listener == Key && (!Latest || H.Value.Reception.SampleTimeUs > Latest->Reception.SampleTimeUs))
		{
			Latest = &H.Value;
		}
	}
	return Latest;
}
bool FRuntimeHearingData::AddSource(FAgentSourceKey Source) noexcept
{
	for (const auto& S : Sources)
	{
		if (S.bUsed && S.Key == Source)
		{
			return true;
		}
	}
	for (auto& S : Sources)
	{
		if (!S.bUsed)
		{
			S.Key = Source;
			S.bUsed = true;
			return true;
		}
	}
	return false;
}
void FRuntimeHearingData::AddOutputSource(FAgentSourceKey Source) noexcept
{
	for (std::size_t I = 0; I < OutputSourceCount; ++I)
	{
		if (OutputSources[I] == Source)
		{
			return;
		}
	}
	if (OutputSourceCount < OutputSources.size())
	{
		OutputSources[OutputSourceCount++] = Source;
	}
}
FHearingCommandReply FRuntimeHearingData::Command(FAgentSourceKey Source, const FHearingCommandView& C, std::uint64_t Tick,
												  std::span<const FStimulusFrameEvent> Events) noexcept
{
	FHearingCommandReply Reply;
	Reply.Kind = C.Kind;
	Reply.Tick = Tick;
	Reply.Counters = Counters;
	if (bClosed)
	{
		Reply.Disposition = EHearingDisposition::Closed;
		return Reply;
	}
	if (!HearingExecutionSourceValid(Source) || Tick < LastTick)
	{
		return Reply;
	}
	bPristine = false;
	FHearingListenerKey Key{Source, C.ListenerId, C.ListenerIncarnation};
	Reply.Listener = Key;
	auto Set = [&](EHearingDisposition Status)
	{
		Reply.Disposition = Status;
		Reply.Counters = Counters;
		return Reply;
	};
	if (C.Kind == EHearingCommand::ReadCounters)
	{
		return Set(EHearingDisposition::Ready);
	}
	if (C.Kind == EHearingCommand::ReadResult || C.Kind == EHearingCommand::ReleaseResult)
	{
		for (auto& R : Results)
		{
			if (R.bUsed && R.Value.Ordinal == C.ResultOrdinal && R.Value.Listener.Source == Source)
			{
				if (!R.bTerminal)
				{
					return Set(EHearingDisposition::Pending);
				}
				Reply.Result = R.Value;
				if (C.Kind == EHearingCommand::ReleaseResult)
				{
					R = {};
				}
				return Set(EHearingDisposition::Ready);
			}
		}
		return Set(EHearingDisposition::UnknownResult);
	}
	if (C.Kind == EHearingCommand::CancelSound)
	{
		bool Known = false, TerminalAlready = false;
		for (auto& W : Work)
		{
			if (W.bUsed && W.SoundKey == C.Sound && (!C.ListenerId || W.Listener == Key) &&
				(C.Sound.Source == Source || W.Listener.Source == Source))
			{
				const auto Index = static_cast<std::size_t>(&W - Work.data());
				Terminal(Index, EHearingDisposition::Cancelled, Tick);
				Known = true;
			}
		}
		for (const auto& R : Results)
		{
			if (R.bUsed && R.bTerminal && R.Value.Sound == C.Sound && (!C.ListenerId || R.Value.Listener == Key) &&
				(C.Sound.Source == Source || R.Value.Listener.Source == Source))
			{
				TerminalAlready = true;
			}
		}
		if ((!C.ListenerId && C.Sound.Source == Source) || (C.ListenerId && FindListener(Key) < Listeners.size()))
		{
			for (const auto& E : Events)
			{
				if (FStimulusLogicalKey{E.Source, E.Input.Emitter, E.Input.Generation, E.Input.Sequence} == C.Sound)
				{
					bool Existing = false;
					for (std::size_t I = 0; I < CancelledFrameCount; ++I)
					{
						Existing |= CancelledFrameSounds[I].Sound == C.Sound && CancelledFrameSounds[I].bAllListeners == !C.ListenerId &&
									(!C.ListenerId || CancelledFrameSounds[I].Listener == Key);
					}
					if (!Existing && CancelledFrameCount < CancelledFrameSounds.size())
					{
						CancelledFrameSounds[CancelledFrameCount++] = {C.Sound, Key, !C.ListenerId};
					}
					Known = true;
				}
			}
		}
		return Set(Known			 ? EHearingDisposition::Ready
				   : TerminalAlready ? EHearingDisposition::AlreadyTerminal
									 : EHearingDisposition::UnknownSound);
	}
	const std::size_t ListenerIndex = FindListener(Key);
	if (C.Kind == EHearingCommand::RegisterListener)
	{
		if (!C.ListenerId || C.ListenerIncarnation || !HearingExecutionValidSample(C.Sample, *this, Tick))
		{
			return Set(EHearingDisposition::Invalid);
		}
		std::size_t Owned = 0, Free = Listeners.size();
		bool HasSource = false, FreeSource = false;
		for (const auto& S : Sources)
		{
			HasSource |= S.bUsed && S.Key == Source;
			FreeSource |= !S.bUsed;
		}
		for (std::size_t I = 0; I < Listeners.size(); ++I)
		{
			if (Listeners[I].bUsed && Listeners[I].Key.Source == Source)
			{
				++Owned;
				if (Listeners[I].Key.Id == C.ListenerId)
				{
					return Set(EHearingDisposition::Conflict);
				}
			}
			else if (!Listeners[I].bUsed && Free == Listeners.size())
			{
				Free = I;
			}
		}
		std::size_t FreeHistory = History.size();
		for (std::size_t I = 0; I < History.size(); ++I)
		{
			if (!History[I].bUsed)
			{
				FreeHistory = I;
				break;
			}
		}
		if ((!HasSource && !FreeSource) || Free == Listeners.size() || FreeHistory == History.size() ||
			Owned >= Config.MaxListenersPerSource)
		{
			return Set(EHearingDisposition::Capacity);
		}
		if (Seeds.NextListener == UINT64_MAX)
		{
			return Set(EHearingDisposition::IdentityExhausted);
		}
		Key.Incarnation = Seeds.NextListener++;
		Listeners[Free] = {Key, true};
		History[FreeHistory] = {Key, C.Sample, true};
		(void)AddSource(Source);
		Reply.Listener = Key;
		return Set(EHearingDisposition::Ready);
	}
	if (ListenerIndex == Listeners.size())
	{
		return Set(EHearingDisposition::StaleListener);
	}
	if (C.Kind == EHearingCommand::UpdateListener)
	{
		if (!HearingExecutionValidSample(C.Sample, *this, Tick))
		{
			return Set(EHearingDisposition::Invalid);
		}
		const auto* Latest = LatestSample(Key);
		if (Latest && C.Sample.Reception.SampleTimeUs <= Latest->Reception.SampleTimeUs)
		{
			return Set(C.Sample.Reception.SampleTimeUs == Latest->Reception.SampleTimeUs && HearingExecutionSameSample(C.Sample, *Latest)
						   ? EHearingDisposition::Duplicate
						   : EHearingDisposition::Conflict);
		}
		if (Latest && C.Sample.Revision <= Latest->Revision)
		{
			return Set(EHearingDisposition::Conflict);
		}
		std::size_t Free = History.size(), OwnedHistory = 0;
		for (const auto& H : History)
		{
			if (H.bUsed && H.Listener == Key)
			{
				++OwnedHistory;
			}
		}
		if (OwnedHistory < Config.MaxSampleHistoryPerListener)
		{
			for (std::size_t I = 0; I < History.size(); ++I)
			{
				if (!History[I].bUsed)
				{
					Free = I;
					break;
				}
			}
		}
		if (Free == History.size())
		{
			// A sample remains eligible for both pending pairs and future age-valid emissions.
			for (std::size_t I = 0; I < History.size(); ++I)
			{
				const auto& H = History[I];
				if (!H.bUsed || H.Listener != Key)
				{
					continue;
				}
				bool Needed = H.Value.Tick >= Tick - (std::min<std::uint64_t>)(Tick, Config.MaxSampleAgeTicks);
				for (const auto& W : Work)
				{
					if (Needed)
					{
						break;
					}
					if (!W.bUsed || W.Listener != H.Listener)
					{
						continue;
					}
					if (!W.bEvaluated)
					{
						Needed = H.Value.Reception.SampleTimeUs >= W.Sound.EmissionUs;
						continue;
					}
					if (H.Value.Reception.SampleTimeUs < W.Propagation.ArrivalUs)
					{
						continue;
					}
					const auto Reception = Hearing::FHearingReception::Evaluate(W.Propagation, H.Value.Reception, Config.Reception);
					if (Reception.Status != Hearing::EHearingReceptionStatus::Heard &&
						Reception.Status != Hearing::EHearingReceptionStatus::Masked)
					{
						continue;
					}
					bool Earlier = false;
					for (const auto& Candidate : History)
					{
						if (!Candidate.bUsed || Candidate.Listener != W.Listener ||
							Candidate.Value.Reception.SampleTimeUs < W.Propagation.ArrivalUs ||
							Candidate.Value.Reception.SampleTimeUs >= H.Value.Reception.SampleTimeUs)
						{
							continue;
						}
						const auto Valid = Hearing::FHearingReception::Evaluate(W.Propagation, Candidate.Value.Reception, Config.Reception);
						if (Valid.Status == Hearing::EHearingReceptionStatus::Heard ||
							Valid.Status == Hearing::EHearingReceptionStatus::Masked)
						{
							Earlier = true;
							break;
						}
					}
					Needed = !Earlier;
				}
				if (!Needed)
				{
					Free = I;
					break;
				}
			}
		}
		if (Free == History.size())
		{
			return Set(EHearingDisposition::Capacity);
		}
		History[Free] = {Key, C.Sample, true};
		return Set(EHearingDisposition::Ready);
	}
	if (C.Kind == EHearingCommand::RemoveListener)
	{
		for (std::size_t I = 0; I < Work.size(); ++I)
		{
			if (Work[I].bUsed && Work[I].Listener == Key)
			{
				Terminal(I, EHearingDisposition::Cancelled, Tick);
			}
		}
		for (auto& H : History)
		{
			if (H.bUsed && H.Listener == Key)
			{
				H = {};
			}
		}
		for (auto& F : Facts)
		{
			if (F.bUsed && F.Listener == Key)
			{
				F = {};
			}
		}
		Listeners[ListenerIndex] = {};
		return Set(EHearingDisposition::Ready);
	}
	if (C.Kind == EHearingCommand::SetPathFacts)
	{
		if (!C.InitialSampleRevision || !std::isfinite(C.Path.GroundLossDb) || C.Path.GroundLossDb < 0 ||
			C.Path.GroundLossDb > Config.Domain.MaxPathLossDb || !std::isfinite(C.Path.VegetationLossDb) || C.Path.VegetationLossDb < 0 ||
			C.Path.VegetationLossDb > Config.Domain.MaxPathLossDb || !std::isfinite(C.Path.Terrain.HorizonElevationDeg) ||
			!std::isfinite(C.Path.Terrain.HiddenMarginDeg) || C.Path.Terrain.Quality > Hearing::EHearingTerrainQuality::CertifiedClear)
		{
			return Set(EHearingDisposition::Invalid);
		}
		std::size_t Owned = 0, Free = Facts.size();
		for (std::size_t I = 0; I < Facts.size(); ++I)
		{
			if (Facts[I].bUsed && Facts[I].Listener.Source == Source)
			{
				++Owned;
			}
			if (Facts[I].bUsed && Facts[I].Listener == Key && Facts[I].Sound == C.Sound &&
				Facts[I].InitialRevision == C.InitialSampleRevision)
			{
				Free = I;
				break;
			}
			if (!Facts[I].bUsed && Free == Facts.size())
			{
				Free = I;
			}
		}
		if (Free == Facts.size() || (!Facts[Free].bUsed && Owned >= Config.MaxPathFacts / Config.MaxSources))
		{
			return Set(EHearingDisposition::Capacity);
		}
		Facts[Free] = {Key, C.Sound, C.InitialSampleRevision, C.Path, true};
		for (auto& W : Work)
		{
			if (W.bUsed && W.Listener == Key && W.SoundKey == C.Sound && W.InitialRevision == C.InitialSampleRevision)
			{
				if (!W.bEvaluated)
				{
					W.Path = C.Path;
					W.bHasFacts = true;
				}
			}
		}
		return Set(EHearingDisposition::Ready);
	}
	return Reply;
}
void FRuntimeHearingData::Terminal(std::size_t Index, EHearingDisposition Disposition, std::uint64_t Tick,
								   const FHearingListenerSample* Sample) noexcept
{
	auto& W = Work[Index];
	if (!W.bUsed)
	{
		return;
	}
	auto& R = Results[W.ResultSlot];
	R.bTerminal = true;
	R.Value.Disposition = Disposition;
	R.Value.TerminalTick = Tick;
	R.Value.AcousticCategory = W.Sound.Category;
	R.Value.Propagation = W.Propagation;
	if (Sample)
	{
		R.Value.ReceptionSampleRevision = Sample->Revision;
		R.Value.ReceptionSampleUs = Sample->Reception.SampleTimeUs;
		R.Value.Reception = Hearing::FHearingReception::Evaluate(W.Propagation, Sample->Reception, Config.Reception);
		Hearing::FHearingLocalizationSample Input{W.InitialPosition, W.Sound.Source, W.InitialSampleTimeUs, W.Listener.Incarnation,
												  W.SoundKey.Sequence};
		R.Value.Localization =
			Hearing::FHearingLocalization::Estimate(Input, W.Propagation, R.Value.Reception, Sample->Reception.SampleTimeUs);
	}
	if (Disposition == EHearingDisposition::Heard)
	{
		HearingExecutionIncrement(Counters.Heard);
	}
	else if (Disposition == EHearingDisposition::Masked)
	{
		HearingExecutionIncrement(Counters.Masked);
	}
	else if (Disposition == EHearingDisposition::Cancelled)
	{
		HearingExecutionIncrement(Counters.Cancelled);
	}
	else if (Disposition == EHearingDisposition::Expired)
	{
		HearingExecutionIncrement(Counters.Expired);
	}
	if (Counters.Pending)
	{
		--Counters.Pending;
	}
	if (Disposition == EHearingDisposition::Heard || Disposition == EHearingDisposition::Masked)
	{
		NewResults[NewResultCount++] = R.Value;
		AddOutputSource(W.Listener.Source);
		AddOutputSource(W.SoundKey.Source);
	}
	for (auto& F : Facts)
	{
		if (F.bUsed && F.Listener == W.Listener && F.Sound == W.SoundKey && F.InitialRevision == W.InitialRevision)
		{
			F = {};
		}
	}
	W = {};
}
void FRuntimeHearingData::Intake(const FStimulusFrameView& Frame) noexcept
{
	for (const auto& Event : Frame.Events)
	{
		if (Event.Input.Kind != StimulusBus::EStimulusKind::Sound)
		{
			continue;
		}
		const FStimulusLogicalKey SoundKey{Event.Source, Event.Input.Emitter, Event.Input.Generation, Event.Input.Sequence};
		FHearingAcousticPayload Acoustic;
		const bool Valid = DecodeHearingAcousticPayload(Event.Input.Payload, Acoustic) == ERuntimeStatus::Ready &&
						   Event.Input.EmissionTick <= Frame.Tick && Frame.Tick - Event.Input.EmissionTick <= Config.MaxSampleAgeTicks &&
						   Event.Input.EmissionTick <= UINT64_MAX - Config.DefaultLifetimeTicks;
		EHearingDisposition Validation = Valid ? EHearingDisposition::Ready : EHearingDisposition::InvalidSound;
		if (Valid)
		{
			Hearing::FHearingCategoryRef Category;
			if (Evaluator.ResolveCategory(Acoustic.Category, Category) != Hearing::EHearingStatus::Ok)
			{
				Validation = EHearingDisposition::UnknownCategory;
			}
		}
		if (Validation != EHearingDisposition::Ready)
		{
			HearingExecutionIncrement(Counters.Invalid);
		}
		for (const auto& Owner : Sources)
		{
			if (!Owner.bUsed)
			{
				continue;
			}
			std::size_t Count = 0, Existing = 0, OwnedWork = 0, OwnedResults = 0, FreeWork = 0, FreeResults = 0;
			for (const auto& L : Listeners)
			{
				if (L.bUsed && L.Key.Source == Owner.Key)
				{
					++Count;
				}
			}
			if (!Count)
			{
				continue;
			}
			for (const auto& W : Work)
			{
				if (!W.bUsed)
				{
					++FreeWork;
				}
				else if (W.Listener.Source == Owner.Key)
				{
					++OwnedWork;
				}
			}
			for (const auto& R : Results)
			{
				if (!R.bUsed)
				{
					++FreeResults;
				}
				else if (R.Value.Listener.Source == Owner.Key)
				{
					++OwnedResults;
					if (R.Value.Sound == SoundKey)
					{
						++Existing;
					}
				}
			}
			EHearingDisposition Disposition = Validation;
			if (Existing)
			{
				Disposition = EHearingDisposition::Duplicate;
			}
			else if (Validation == EHearingDisposition::Ready &&
					 (FreeWork < Count || FreeResults < Count || OwnedWork + Count > Config.MaxPendingPairs / Config.MaxSources ||
					  OwnedResults + Count > Config.MaxResultsPerSource))
			{
				Disposition = EHearingDisposition::Capacity;
			}
			else if (Validation == EHearingDisposition::Ready && Seeds.NextResult > UINT64_MAX - Count)
			{
				Disposition = EHearingDisposition::IdentityExhausted;
			}
			Groups[GroupCount++] = {SoundKey, Owner.Key, Disposition};
			AddOutputSource(SoundKey.Source);
			AddOutputSource(Owner.Key);
			if (Disposition != EHearingDisposition::Ready)
			{
				if (Disposition == EHearingDisposition::Capacity)
				{
					HearingExecutionIncrement(Counters.Capacity);
				}
				continue;
			}
			for (const auto& L : Listeners)
			{
				if (!L.bUsed || L.Key.Source != Owner.Key)
				{
					continue;
				}
				std::size_t WI = 0, RI = 0;
				while (Work[WI].bUsed)
				{
					++WI;
				}
				while (Results[RI].bUsed)
				{
					++RI;
				}
				const auto* Initial = LatestSample(L.Key);
				auto& W = Work[WI];
				W.bUsed = true;
				W.Listener = L.Key;
				W.SoundKey = SoundKey;
				W.Sound = {Event.EmissionTimeUs,
						   Acoustic.Category,
						   {Event.Input.Position.X, Event.Input.Position.Y, Event.Input.Position.Z},
						   Acoustic.SourceDbAtReference};
				W.InitialPosition = Initial->Position;
				W.InitialRevision = Initial->Revision;
				W.InitialSampleTimeUs = Initial->Reception.SampleTimeUs;
				W.ExpiryTick = Event.Input.EmissionTick + Config.DefaultLifetimeTicks;
				W.ResultSlot = static_cast<std::uint32_t>(RI);
				W.bHasFacts = Config.PathPolicy == EHearingPathPolicy::Flat;
				if (W.bHasFacts)
				{
					W.Path.Terrain.Quality = Hearing::EHearingTerrainQuality::CertifiedClear;
				}
				for (const auto& F : Facts)
				{
					if (F.bUsed && F.Listener == L.Key && F.Sound == SoundKey && F.InitialRevision == W.InitialRevision)
					{
						W.Path = F.Path;
						W.bHasFacts = true;
					}
				}
				auto& R = Results[RI];
				R.bUsed = true;
				R.Value.Ordinal = Seeds.NextResult++;
				R.Value.Listener = L.Key;
				R.Value.Sound = SoundKey;
				R.Value.InitialSampleRevision = W.InitialRevision;
				HearingExecutionIncrement(Counters.Accepted);
				HearingExecutionIncrement(Counters.Pending);
				for (std::size_t I = 0; I < CancelledFrameCount; ++I)
				{
					if (CancelledFrameSounds[I].Sound == SoundKey &&
						(CancelledFrameSounds[I].bAllListeners || CancelledFrameSounds[I].Listener == L.Key))
					{
						Terminal(WI, EHearingDisposition::Cancelled, Frame.Tick);
						break;
					}
				}
			}
		}
	}
}
void FRuntimeHearingData::Process(std::uint64_t Tick) noexcept
{
	std::uint64_t Now = 0;
	if (SimulationTickToMicroseconds(Tick, Numerator, Denominator, Now) != ERuntimeStatus::Ready)
	{
		return;
	}
	// Expiry precedes reception eligibility even when propagation exhausts its budget.
	for (std::size_t Index = 0; Index < Work.size(); ++Index)
	{
		if (Work[Index].bUsed && Tick > Work[Index].ExpiryTick)
		{
			Terminal(Index, EHearingDisposition::Expired, Tick);
		}
	}
	std::size_t Evaluated = 0;
	for (std::size_t Scan = 0; Scan < Work.size() && Evaluated < Config.WorkPerTick; ++Scan)
	{
		const std::size_t I = (WorkCursor + Scan) % Work.size();
		auto& W = Work[I];
		if (!W.bUsed)
		{
			continue;
		}
		if (W.bEvaluated)
		{
			continue;
		}
		Hearing::FHearingCategoryRef Category;
		auto Status = Evaluator.ResolveCategory(W.Sound.Category, Category);
		if (Status != Hearing::EHearingStatus::Ok)
		{
			Terminal(I, EHearingDisposition::UnknownCategory, Tick);
			continue;
		}
		Status = Evaluator.CheckRange(Category, W.Sound, W.InitialPosition);
		if (Status == Hearing::EHearingStatus::OutOfRange)
		{
			W.Propagation.Status = Status;
			Terminal(I, EHearingDisposition::OutOfRange, Tick);
			continue;
		}
		if (Status != Hearing::EHearingStatus::Ok)
		{
			Terminal(I, EHearingDisposition::InvalidSound, Tick);
			continue;
		}
		if (!W.bHasFacts)
		{
			continue;
		}
		++Evaluated;
		W.Propagation = Evaluator.EvaluateResolvedPair(Category, {W.Sound, W.InitialPosition, W.Path});
		if (W.Propagation.Status == Hearing::EHearingStatus::MissingTerrain)
		{
			continue;
		}
		if (W.Propagation.Status != Hearing::EHearingStatus::Ok)
		{
			Terminal(I, EHearingDisposition::InvalidSound, Tick);
			continue;
		}
		W.bEvaluated = true;
	}
	if (!Work.empty())
	{
		WorkCursor = static_cast<std::uint32_t>((WorkCursor + 1) % Work.size());
	}
	std::size_t ReadyCount = 0;
	for (std::size_t I = 0; I < Work.size(); ++I)
	{
		const auto& W = Work[I];
		if (!W.bUsed || !W.bEvaluated || W.Propagation.ArrivalUs > Now)
		{
			continue;
		}
		std::size_t SampleIndex = History.size();
		for (std::size_t J = 0; J < History.size(); ++J)
		{
			const auto& H = History[J];
			if (!H.bUsed || H.Listener != W.Listener || H.Value.Reception.SampleTimeUs < W.Propagation.ArrivalUs ||
				(SampleIndex < History.size() && H.Value.Reception.SampleTimeUs >= History[SampleIndex].Value.Reception.SampleTimeUs))
			{
				continue;
			}
			const auto Reception = Hearing::FHearingReception::Evaluate(W.Propagation, H.Value.Reception, Config.Reception);
			if (Reception.Status == Hearing::EHearingReceptionStatus::Heard || Reception.Status == Hearing::EHearingReceptionStatus::Masked)
			{
				SampleIndex = J;
			}
		}
		if (SampleIndex < History.size())
		{
			Ready[ReadyCount++] = {I, SampleIndex};
		}
	}
	std::sort(Ready.begin(), Ready.begin() + ReadyCount,
			  [&](const FHearingReadyPair& A, const FHearingReadyPair& B) noexcept
			  {
				  const auto& Left = Work[A.Work];
				  const auto& Right = Work[B.Work];
				  return std::tuple{Left.Propagation.ArrivalUs, HearingExecutionSoundOrder(Left.SoundKey),
									HearingExecutionListenerOrder(Left.Listener)} <
						 std::tuple{Right.Propagation.ArrivalUs, HearingExecutionSoundOrder(Right.SoundKey),
									HearingExecutionListenerOrder(Right.Listener)};
			  });
	for (std::size_t I = 0; I < (std::min<std::size_t>)(ReadyCount, Config.ArrivalsPerTick); ++I)
	{
		const auto Candidate = Ready[I];
		const auto& Sample = History[Candidate.Sample].Value;
		const auto Reception = Hearing::FHearingReception::Evaluate(Work[Candidate.Work].Propagation, Sample.Reception, Config.Reception);
		Terminal(Candidate.Work,
				 Reception.Status == Hearing::EHearingReceptionStatus::Heard ? EHearingDisposition::Heard : EHearingDisposition::Masked,
				 Tick, &Sample);
	}
	LastTick = Tick;
}
void FRuntimeHearingData::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	for (std::size_t I = 0; I < Work.size(); ++I)
	{
		if (!Work[I].bUsed)
		{
			continue;
		}
		if (Work[I].Listener.Source == Source)
		{
			Results[Work[I].ResultSlot] = {};
			Work[I] = {};
			if (Counters.Pending)
			{
				--Counters.Pending;
			}
		}
		else if (Work[I].SoundKey.Source == Source)
		{
			Terminal(I, EHearingDisposition::Cancelled, Tick);
		}
	}
	for (auto& L : Listeners)
	{
		if (L.bUsed && L.Key.Source == Source)
		{
			L = {};
		}
	}
	for (auto& H : History)
	{
		if (H.bUsed && H.Listener.Source == Source)
		{
			H = {};
		}
	}
	for (auto& F : Facts)
	{
		if (F.bUsed && (F.Listener.Source == Source || F.Sound.Source == Source))
		{
			F = {};
		}
	}
	for (auto& R : Results)
	{
		if (R.bUsed && R.Value.Listener.Source == Source)
		{
			R = {};
		}
	}
	for (auto& S : Sources)
	{
		if (S.bUsed && S.Key == Source)
		{
			S = {};
		}
	}
	bPristine = false;
}
ERuntimeStatus FRuntimeHearingData::Publish(FStageContext& Context) noexcept
{
	FHearingFrameView Frame{Context.Tick(),
							Counters,
							{OutputSources.data(), OutputSourceCount},
							{Groups.data(), GroupCount},
							{NewResults.data(), NewResultCount}};
	std::size_t Written = 0;
	auto Status = EncodeHearingFrame(Frame, FrameBytes, Written);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	return Context.Publish({FrameBytes.data(), Written});
}
ERuntimeStatus FRuntimeHearingState::Execute(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	std::uint64_t Now = 0;
	const auto TimeStatus = SimulationTickToMicroseconds(Context.Tick(), D.Numerator, D.Denominator, Now);
	if (TimeStatus != ERuntimeStatus::Ready)
	{
		return TimeStatus;
	}
	D.BeginFrame();
	D.bPristine = false;
	struct FHearingBorrowCleanup
	{
		FRuntimeHearingData& Value;
		~FHearingBorrowCleanup() noexcept
		{
			for (auto& Event : Value.InputEvents)
			{
				Event.Input.Payload = {};
			}
		}
	} Cleanup{D};
	FStageReadView Read;
	FStimulusFrameView Frame;
	Frame.Tick = Context.Tick();
	const auto ReadStatus = Context.Read(StimulusStageId, Read);
	if (ReadStatus == ERuntimeStatus::Ready && !Read.Bytes.empty())
	{
		auto Status = DecodeStimulusFrame(Read.Bytes, {D.InputSources, D.InputEvents, D.InputAmbient}, Frame);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
		if (Frame.Tick != Context.Tick())
		{
			Frame.Events = {};
			Frame.Ambient = {};
		}
	}
	const auto Requests = Context.Requests();
	auto Complete = [&](const FRuntimeRequestView& Request, const FHearingCommandReply& Reply) noexcept
	{
		std::array<std::byte, HearingReplyBytes> Bytes{};
		std::size_t Size = 0;
		auto Status = EncodeHearingReply(Reply, Bytes, Size);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
		return Context.CompleteRequest(Request.Key, HearingReplySchema, {Bytes.data(), Size});
	};
	for (const auto& Request : Requests)
	{
		if (Request.Schema != HearingCommandSchema)
		{
			auto Status = Context.CompleteRequest(Request.Key, HearingReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			continue;
		}
		if (Request.ReplyCapacity < HearingReplyBytes)
		{
			auto Status = Context.CompleteRequest(Request.Key, HearingReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			continue;
		}
		FHearingCommandView Command;
		auto Status = DecodeHearingCommand(Request.Payload, Command);
		if (Status != ERuntimeStatus::Ready || Request.bHasSnapshot)
		{
			FHearingCommandReply Reply;
			Reply.Tick = Context.Tick();
			Status = Complete(Request, Reply);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			continue;
		}
		if (Command.Kind == EHearingCommand::ReadResult || Command.Kind == EHearingCommand::ReadCounters)
		{
			continue;
		}
		const auto Reply =
			D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, Command, Context.Tick(), Frame.Events);
		Status = Complete(Request, Reply);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	D.Intake(Frame);
	D.Process(Context.Tick());
	for (const auto& Request : Requests)
	{
		if (Request.Schema != HearingCommandSchema || Request.ReplyCapacity < HearingReplyBytes || Request.bHasSnapshot)
		{
			continue;
		}
		FHearingCommandView Command;
		if (DecodeHearingCommand(Request.Payload, Command) != ERuntimeStatus::Ready)
		{
			continue;
		}
		if (Command.Kind != EHearingCommand::ReadResult && Command.Kind != EHearingCommand::ReadCounters)
		{
			continue;
		}
		auto Status =
			Complete(Request, D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, Command, Context.Tick()));
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	return D.Publish(Context);
}
} // namespace Nexus::AIRuntime
