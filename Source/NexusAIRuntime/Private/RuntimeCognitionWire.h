#pragma once
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
namespace Nexus::AIRuntime::RuntimeCognitionWire
{
inline constexpr std::size_t MaxWireBytes = 16 * 1024 * 1024;
inline bool Overlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty())
	{
		return false;
	}
	const auto X = reinterpret_cast<std::uintptr_t>(A.data()), Y = reinterpret_cast<std::uintptr_t>(B.data());
	return X <= Y ? Y - X < A.size() : X - Y < B.size();
}
struct FArchive
{
	std::span<std::byte> Destination;
	std::span<const std::byte> Source;
	std::size_t Position = 0;
	bool bRead = false, bGood = true, bMeasure = false;
	FArchive(std::span<std::byte> InDestination = {}, std::span<const std::byte> InSource = {}, std::size_t InPosition = 0,
			 bool InRead = false) noexcept
		: Destination(InDestination), Source(InSource), Position(InPosition), bRead(InRead)
	{
	}
	template <class T> void UInt(T& Value) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		if (Position > MaxWireBytes - sizeof(T))
		{
			bGood = false;
			return;
		}
		if (bRead)
		{
			if (Position > Source.size() || sizeof(T) > Source.size() - Position)
			{
				bGood = false;
				return;
			}
			Value = 0;
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Value |= T(std::to_integer<unsigned char>(Source[Position + I])) << (I * 8);
			}
		}
		else if (!bMeasure)
		{
			if (Position > Destination.size() || sizeof(T) > Destination.size() - Position)
			{
				bGood = false;
				return;
			}
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Destination[Position + I] = std::byte((Value >> (I * 8)) & 255);
			}
		}
		Position += sizeof(T);
	}
	void Size(std::size_t& Value) noexcept
	{
		std::uint64_t Count = Value;
		UInt(Count);
		if (Count > static_cast<std::uint64_t>(SIZE_MAX))
		{
			bGood = false;
		}
		else if (bRead)
		{
			Value = static_cast<std::size_t>(Count);
		}
	}
	void Real(double& Value) noexcept
	{
		auto Bits = std::bit_cast<std::uint64_t>(Value);
		UInt(Bits);
		if (bRead)
		{
			Value = std::bit_cast<double>(Bits);
		}
		if (!std::isfinite(Value))
		{
			bGood = false;
		}
	}
	void Bool(bool& Value) noexcept
	{
		std::uint8_t Bits = Value ? 1 : 0;
		UInt(Bits);
		if (Bits > 1)
		{
			bGood = false;
		}
		if (bRead)
		{
			Value = Bits != 0;
		}
	}
	template <class E> void Enum(E& Value, E Last) noexcept
	{
		auto Bits = static_cast<std::underlying_type_t<E>>(Value);
		UInt(Bits);
		if (Bits > static_cast<decltype(Bits)>(Last))
		{
			bGood = false;
		}
		if (bRead)
		{
			Value = static_cast<E>(Bits);
		}
	}
	template <class V> void Vector(V& Value) noexcept
	{
		Real(Value.X);
		Real(Value.Y);
		Real(Value.Z);
	}
	void SourceKey(FAgentSourceKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Generation);
		UInt(V.Connection);
	}
	void Audience(FRuntimeAudienceKey& V) noexcept
	{
		SourceKey(V.Source);
		UInt(V.Id);
		UInt(V.Incarnation);
	}
	void CueKey(FRuntimeCueKey& V) noexcept
	{
		Audience(V.Audience);
		UInt(V.Ordinal);
	}
	void Sound(FStimulusLogicalKey& V) noexcept
	{
		SourceKey(V.Source);
		UInt(V.Emitter);
		UInt(V.Generation);
		UInt(V.Sequence);
	}
	void Listener(FHearingListenerKey& V) noexcept
	{
		SourceKey(V.Source);
		UInt(V.Id);
		UInt(V.Incarnation);
	}
	void Nav(Beliefs::FBeliefNavigationKey& V) noexcept
	{
		UInt(V.Id);
		UInt(V.Revision);
	}
	void Evidence(Beliefs::FBeliefEvidenceKey& V) noexcept
	{
		UInt(V.Stream);
		UInt(V.Epoch);
		UInt(V.Sequence);
	}
	void Handle(Beliefs::FBeliefTrackHandle& V) noexcept
	{
		UInt(V.Slot);
		UInt(V.Generation);
	}
	void Sample(FRuntimeAttentionSample& V) noexcept
	{
		UInt(V.Tick);
		Enum(V.Tier, Attention::EAttentionTier::Far);
		Real(V.Arousal);
		Real(V.FocusStrength);
		Real(V.CognitiveLoad);
		Real(V.ReflexDelayFactor);
		Real(V.CognitiveDelayFactor);
		auto Direction = [this](auto& Optional)
		{
			bool Present = Optional.has_value();
			Bool(Present);
			auto D = Optional.value_or(Attention::FAttentionDirection{});
			Vector(D);
			if (!Present && (std::bit_cast<std::uint64_t>(D.X) != 0 || std::bit_cast<std::uint64_t>(D.Y) != 0 ||
							 std::bit_cast<std::uint64_t>(D.Z) != 0))
			{
				bGood = false;
			}
			if (bRead)
			{
				if (Present)
				{
					Optional = D;
				}
				else
				{
					Optional.reset();
				}
			}
		};
		Direction(V.FocusDirection);
		Direction(V.Heading);
		if (V.Arousal < 0 || V.Arousal > 1 || V.FocusStrength < 0 || V.FocusStrength > 1 || V.CognitiveLoad < 0 || V.CognitiveLoad > 1 ||
			V.ReflexDelayFactor < 0 || V.ReflexDelayFactor > 1 || V.CognitiveDelayFactor < 0 || V.CognitiveDelayFactor > 1)
		{
			bGood = false;
		}
	}
	void Common(FRuntimeAttentionCommand& V) noexcept
	{
		Enum(V.Kind, ERuntimeAttentionCommand::ReadCounters);
		Audience(V.Audience);
		Listener(V.HearingListener);
		Sample(V.Sample);
		CueKey(V.Cue);
		Sound(V.Sound);
		Enum(V.AbsenceAuthority, EBeliefAbsenceAuthority::ConfirmedSearch);
	}
	void Counters(FRuntimeCognitionCounters& V) noexcept
	{
		UInt(V.Captured);
		UInt(V.Rejected);
		UInt(V.Capacity);
		UInt(V.Cancelled);
		UInt(V.Delivered);
		UInt(V.Pending);
		UInt(V.Failures);
	}
	void Reflex(FRuntimeAttentionReflex& V) noexcept
	{
		CueKey(V.Cue);
		UInt(V.ArrivalUs);
		UInt(V.ReadyUs);
		Enum(V.Band, Attention::EAttentionBand::Startle);
		Enum(V.Quadrant, Attention::EAttentionQuadrant::Unknown);
		Real(V.Salience);
		Bool(V.bMayInterrupt);
	}
	void Cognitive(FRuntimeAttentionCognitive& V) noexcept
	{
		CueKey(V.Cue);
		UInt(V.ArrivalUs);
		UInt(V.ReadyUs);
		Enum(V.Band, Attention::EAttentionBand::Startle);
		Real(V.Salience);
		Enum(V.Disposition, ECognitionDisposition::IdentityExhausted);
	}
	void Cue(FRuntimeCueRecord& V) noexcept
	{
		CueKey(V.Key);
		Sound(V.Sound);
		Listener(V.HearingListener);
		UInt(V.HearingResult);
		UInt(V.SampleUs);
		UInt(V.ArrivalUs);
		UInt(V.ReceptionUs);
		UInt(V.AcousticCategory);
		Enum(V.Disposition, ECognitionDisposition::IdentityExhausted);
		Bool(V.bHasReflex);
		Bool(V.bHasCognitive);
		Bool(V.bCommitted);
		Reflex(V.Reflex);
		Cognitive(V.Cognitive);
	}
	void AttentionReply(FRuntimeAttentionReply& V) noexcept
	{
		Enum(V.Kind, ERuntimeAttentionCommand::ReadCounters);
		Enum(V.Disposition, ECognitionDisposition::IdentityExhausted);
		UInt(V.Tick);
		Audience(V.Audience);
		Cue(V.Cue);
		Counters(V.Counters);
	}
	void Fact(FRuntimeBeliefCoverageFact& V) noexcept
	{
		Audience(V.Audience);
		Evidence(V.Evidence);
		Nav(V.Navigation);
		UInt(V.Node);
		UInt(V.Region);
		UInt(V.SampleUs);
		Vector(V.CentreM);
		Real(V.RadiusM);
		Enum(V.Solid, EBeliefSolidFact::Clear);
		Enum(V.ActualMediaStatus, Foliage::ETransmittanceStatus::Cancelled);
		UInt(V.ActualMediaRevision);
		UInt(V.ActualMediaSequence);
		Real(V.Transmittance);
		UInt(V.ExpectedMediaRevision);
		Enum(V.AbsenceClaim, EBeliefAbsenceClaim::ConfirmedSearch);
		if (V.RadiusM < 0)
		{
			bGood = false;
		}
	}
	void BeliefsCommand(FRuntimeBeliefsCommand& V) noexcept
	{
		Enum(V.Kind, ERuntimeBeliefsCommand::Common);
		Audience(V.Audience);
		Nav(V.Navigation);
		Fact(V.Coverage);
		Handle(V.Track);
		Common(V.Common);
	}
	void KernelCounters(Beliefs::FBeliefCounters& V) noexcept
	{
		Size(V.PreparedBytes);
		Size(V.EvidenceRows);
		Size(V.DuplicateRows);
		Size(V.ExpiredRows);
		Size(V.TrackDrops);
		Size(V.TransitionDrops);
		Size(V.TrackHighWater);
		Size(V.DedupHighWater);
		Size(V.AssociationCandidates);
		Size(V.AssociatedRows);
		Size(V.AmbiguousRows);
		Size(V.NavQueries);
		Size(V.NavFallbacks);
		Size(V.ParticleWork);
		Size(V.NormalizationVisits);
		Size(V.ModeGroupingVisits);
		Size(V.ParticlePoolFallbacks);
		Size(V.ParticleTracks);
		Size(V.ResampledTracks);
		Size(V.CoverageApplied);
		Size(V.CoverageDuplicates);
		Size(V.CoverageChecks);
		Size(V.Reinjections);
		Size(V.Exhaustions);
	}
	void BeliefAudience(FRuntimeBeliefAudience& V) noexcept
	{
		Audience(V.Key);
		Nav(V.Navigation);
		KernelCounters(V.Counters);
		Enum(V.LastStatus, Beliefs::EBeliefStatus::GenerationExhausted);
	}
	void Track(Beliefs::FBeliefTrack& V) noexcept
	{
		Handle(V.Handle);
		Enum(V.State, Beliefs::EBeliefTrackState::Stale);
		Vector(V.Position.MeanM);
		Real(V.Position.SigmaM);
		Real(V.Confidence);
		UInt(V.LatestSampleUs);
		Evidence(V.LatestSource);
		UInt(V.Identity);
		UInt(V.Descriptor);
		Vector(V.VelocityMps);
		Enum(V.Provenance, static_cast<Beliefs::EBeliefProvenance>(7));
	}
	void Mode(Beliefs::FBeliefMode& V) noexcept
	{
		Vector(V.PositionM);
		Real(V.SigmaM);
		Real(V.Weight);
		UInt(V.Node);
		UInt(V.Region);
	}
	void Reappearance(Beliefs::FBeliefReappearance& V) noexcept
	{
		Vector(V.PositionM);
		Real(V.Weight);
		UInt(V.Node);
	}
	void TrackRecord(FRuntimeBeliefTrackRecord& V) noexcept
	{
		Audience(V.Audience);
		Track(V.Track);
		UInt(V.ModeOffset);
		UInt(V.ModeCount);
		UInt(V.ReappearanceOffset);
		UInt(V.ReappearanceCount);
	}
	void Transition(FRuntimeBeliefTransition& V) noexcept
	{
		Audience(V.Audience);
		Handle(V.Transition.Handle);
		Enum(V.Transition.Previous, Beliefs::EBeliefTrackState::Stale);
		Enum(V.Transition.Current, Beliefs::EBeliefTrackState::Stale);
		Enum(V.Transition.Reason, Beliefs::EBeliefTransitionReason::SearchExhausted);
		UInt(V.Transition.AtUs);
	}
	void BeliefsReply(FRuntimeBeliefsReply& V) noexcept
	{
		Enum(V.Kind, ERuntimeBeliefsCommand::Common);
		Enum(V.Disposition, ECognitionDisposition::IdentityExhausted);
		UInt(V.Tick);
		Audience(V.Audience);
		AttentionReply(V.Common);
		BeliefAudience(V.State);
		Track(V.Track);
		UInt(V.ModeCount);
		UInt(V.ReappearanceCount);
		if (V.ModeCount > V.Modes.size() || V.ReappearanceCount > V.Reappearances.size())
		{
			bGood = false;
			return;
		}
		for (auto& M : V.Modes)
		{
			Mode(M);
		}
		for (auto& R : V.Reappearances)
		{
			Reappearance(R);
		}
	}
	void Header(std::uint32_t Expected) noexcept
	{
		auto PacketMagic = Expected;
		std::uint16_t PacketVersion = 1, Reserved = 0;
		UInt(PacketMagic);
		UInt(PacketVersion);
		UInt(Reserved);
		if (PacketMagic != Expected || PacketVersion != 1 || Reserved)
		{
			bGood = false;
		}
	}
	void Pad(std::size_t End) noexcept
	{
		if (Position > End)
		{
			bGood = false;
			return;
		}
		while (Position < End && bGood)
		{
			std::uint8_t Zero = 0;
			UInt(Zero);
			if (Zero)
			{
				bGood = false;
			}
		}
	}
};
template <class T, class F>
ERuntimeStatus EncodeFixed(const T& Value, std::span<std::byte> Bytes, std::size_t& Out, std::size_t Size, std::uint32_t Magic,
						   F Operation) noexcept
{
	if (Bytes.size() < Size)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (Overlap(Bytes, std::as_bytes(std::span{&Value, 1})) || Overlap(Bytes, std::as_bytes(std::span{&Out, 1})) ||
		Overlap(std::as_bytes(std::span{&Value, 1}), std::as_bytes(std::span{&Out, 1})))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Copy = Value;
	FArchive Check;
	Check.bMeasure = true;
	Check.Header(Magic);
	Operation(Check, Copy);
	Check.Pad(Size);
	if (!Check.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FArchive Write{Bytes.first(Size)};
	Copy = Value;
	Write.Header(Magic);
	Operation(Write, Copy);
	Write.Pad(Size);
	Out = Size;
	return ERuntimeStatus::Ready;
}
template <class T, class F>
ERuntimeStatus DecodeFixed(std::span<const std::byte> Bytes, T& Out, std::size_t Size, std::uint32_t Magic, F Operation) noexcept
{
	if (Bytes.size() != Size)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Overlap(Bytes, std::as_bytes(std::span{&Out, 1})))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	T Candidate;
	FArchive Read{{}, Bytes, 0, true};
	Read.Header(Magic);
	Operation(Read, Candidate);
	Read.Pad(Size);
	if (!Read.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime::RuntimeCognitionWire
