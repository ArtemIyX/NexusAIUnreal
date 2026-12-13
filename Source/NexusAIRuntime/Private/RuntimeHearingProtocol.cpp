#include "AIRuntime/RuntimeHearingProtocol.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint32_t HearingAcousticMagic = 0x48414331, HearingCommandMagic = 0x48434d31;
constexpr std::uint32_t HearingReplyMagic = 0x48525031, HearingFrameMagic = 0x48465231;

struct FHearingWire
{
	std::span<std::byte> WriteBytes;
	std::span<const std::byte> ReadBytes;
	std::size_t Position = 0;
	bool bGood = true, bRead = false;
	template <class T> void UInt(T& Value) noexcept
	{
		static_assert(std::is_unsigned_v<T>);
		if (bRead)
		{
			if (ReadBytes.size() - (std::min)(Position, ReadBytes.size()) < sizeof(T))
			{
				bGood = false;
				return;
			}
			Value = 0;
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				Value |= static_cast<T>(std::to_integer<unsigned char>(ReadBytes[Position++])) << (8 * I);
			}
		}
		else
		{
			if (WriteBytes.size() - (std::min)(Position, WriteBytes.size()) < sizeof(T))
			{
				bGood = false;
				return;
			}
			for (std::size_t I = 0; I < sizeof(T); ++I)
			{
				WriteBytes[Position++] = std::byte((Value >> (8 * I)) & 255);
			}
		}
	}
	template <class E> void Enum(E& Value, E Maximum) noexcept
	{
		std::uint8_t Raw = static_cast<std::uint8_t>(Value);
		UInt(Raw);
		if (Raw > static_cast<std::uint8_t>(Maximum))
		{
			bGood = false;
		}
		if (bRead)
		{
			Value = static_cast<E>(Raw);
		}
	}
	void Bool(bool& Value) noexcept
	{
		std::uint8_t Raw = Value ? 1 : 0;
		UInt(Raw);
		if (Raw > 1)
		{
			bGood = false;
		}
		if (bRead)
		{
			Value = Raw != 0;
		}
	}
	void Real(double& Value) noexcept
	{
		std::uint64_t Raw = std::bit_cast<std::uint64_t>(Value);
		UInt(Raw);
		if (bRead)
		{
			Value = std::bit_cast<double>(Raw);
		}
		if (!std::isfinite(Value))
		{
			bGood = false;
		}
	}
	void Optional(std::optional<double>& Value) noexcept
	{
		bool Present = Value.has_value();
		Bool(Present);
		double Number = Value.value_or(0);
		Real(Number);
		if (bRead)
		{
			if (Present)
			{
				Value = Number;
			}
			else
			{
				Value.reset();
				if (Number != 0)
				{
					bGood = false;
				}
			}
		}
	}
	void Source(FAgentSourceKey& Value) noexcept
	{
		UInt(Value.Id);
		UInt(Value.Generation);
		UInt(Value.Connection);
	}
	void Sound(FStimulusLogicalKey& Value) noexcept
	{
		Source(Value.Source);
		UInt(Value.Emitter);
		UInt(Value.Generation);
		UInt(Value.Sequence);
	}
	void Listener(FHearingListenerKey& Value) noexcept
	{
		Source(Value.Source);
		UInt(Value.Id);
		UInt(Value.Incarnation);
	}
	void Point(Hearing::FHearingPosition& Value) noexcept
	{
		Real(Value.X);
		Real(Value.Y);
		Real(Value.Z);
	}
	void Sample(FHearingListenerSample& Value) noexcept
	{
		UInt(Value.Tick);
		UInt(Value.Revision);
		Point(Value.Position);
		UInt(Value.Reception.SampleTimeUs);
		Optional(Value.Reception.EnvironmentDb);
		Optional(Value.Reception.AmbientSourcesDb);
		Optional(Value.Reception.RecentSoundsDb);
		Optional(Value.Reception.OwnActionsDb);
		for (double& Band : Value.Reception.BandModifierDb)
		{
			Real(Band);
		}
		Real(Value.Reception.ThresholdDb);
	}
	void Path(Hearing::FHearingPathFacts& Value) noexcept
	{
		Enum(Value.Terrain.Quality, Hearing::EHearingTerrainQuality::CertifiedClear);
		Real(Value.Terrain.HorizonElevationDeg);
		Real(Value.Terrain.HiddenMarginDeg);
		Real(Value.GroundLossDb);
		Real(Value.VegetationLossDb);
	}
	void Result(FHearingTerminalResult& Value) noexcept
	{
		const std::size_t Start = Position;
		UInt(Value.Ordinal);
		UInt(Value.TerminalTick);
		UInt(Value.InitialSampleRevision);
		UInt(Value.ReceptionSampleRevision);
		UInt(Value.ReceptionSampleUs);
		Sound(Value.Sound);
		Listener(Value.Listener);
		UInt(Value.AcousticCategory);
		Enum(Value.Disposition, EHearingDisposition::UnknownCategory);
		Enum(Value.Propagation.Status, Hearing::EHearingStatus::OverlappingOutput);
		Enum(Value.Propagation.TerrainUse, Hearing::EHearingTerrainUse::ProvisionalFallback);
		UInt(Value.Propagation.ArrivalUs);
		Real(Value.Propagation.ReceivedDb);
		Enum(Value.Propagation.Band, Hearing::EHearingBand::High);
		Enum(Value.Reception.Status, Hearing::EHearingReceptionStatus::Heard);
		Real(Value.Reception.EffectiveFloorDb);
		Real(Value.Reception.SnrDb);
		Bool(Value.Reception.bUsedEnvironmentFallback);
		bool Present = Value.Localization.has_value();
		Bool(Present);
		Hearing::FHearingLocalizationWedge Wedge = Value.Localization.value_or(Hearing::FHearingLocalizationWedge{});
		Point(Wedge.OriginM);
		Point(Wedge.Direction);
		Real(Wedge.AngularSigmaRad);
		Real(Wedge.MinRangeM);
		Real(Wedge.MaxRangeM);
		Real(Wedge.Confidence);
		UInt(Wedge.SampleUs);
		UInt(Wedge.ArrivalUs);
		if (bRead)
		{
			if (Present)
			{
				Value.Localization = Wedge;
			}
			else
			{
				Value.Localization.reset();
			}
		}
		Pad(Start + HearingResultWireBytes);
	}
	void Counters(FHearingCounters& Value) noexcept
	{
		UInt(Value.Accepted);
		UInt(Value.Heard);
		UInt(Value.Masked);
		UInt(Value.Cancelled);
		UInt(Value.Expired);
		UInt(Value.Invalid);
		UInt(Value.Capacity);
		UInt(Value.Pending);
	}
	void Header(std::uint32_t Expected) noexcept
	{
		std::uint32_t Magic = Expected;
		UInt(Magic);
		std::uint16_t Version = HearingProtocolVersion, Reserved = 0;
		UInt(Version);
		UInt(Reserved);
		if (Magic != Expected || Version != HearingProtocolVersion || Reserved != 0)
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
			if (Zero != 0)
			{
				bGood = false;
			}
		}
	}
};
bool HearingProtocolOverlap(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	if (A.empty() || B.empty())
	{
		return false;
	}
	const auto Left = reinterpret_cast<std::uintptr_t>(A.data()), Right = reinterpret_cast<std::uintptr_t>(B.data());
	return Left <= Right ? Right - Left < A.size() : Left - Right < B.size();
}
bool HearingValidSource(FAgentSourceKey Source) noexcept
{
	return Source.Id && Source.Generation && Source.Connection;
}
bool HearingValidSound(const FStimulusLogicalKey& Sound) noexcept
{
	return HearingValidSource(Sound.Source) && Sound.Emitter && Sound.Generation && Sound.Sequence;
}
void HearingCommandFields(FHearingWire& Wire, FHearingCommandView& Value) noexcept
{
	Wire.Header(HearingCommandMagic);
	Wire.Enum(Value.Kind, EHearingCommand::ReadCounters);
	Wire.UInt(Value.ListenerId);
	Wire.UInt(Value.ListenerIncarnation);
	Wire.UInt(Value.ResultOrdinal);
	Wire.UInt(Value.InitialSampleRevision);
	Wire.Sample(Value.Sample);
	Wire.Sound(Value.Sound);
	Wire.Path(Value.Path);
	Wire.Pad(HearingCommandBytes);
	if (Value.Kind <= EHearingCommand::RemoveListener && !Value.ListenerId)
	{
		Wire.bGood = false;
	}
	if (Value.Kind == EHearingCommand::RegisterListener || Value.Kind == EHearingCommand::UpdateListener)
	{
		if (!Value.Sample.Revision)
		{
			Wire.bGood = false;
		}
	}
	if (Value.Kind == EHearingCommand::SetPathFacts || Value.Kind == EHearingCommand::CancelSound)
	{
		if (!HearingValidSound(Value.Sound))
		{
			Wire.bGood = false;
		}
	}
}
void HearingReplyFields(FHearingWire& Wire, FHearingCommandReply& Value) noexcept
{
	Wire.Header(HearingReplyMagic);
	Wire.Enum(Value.Kind, EHearingCommand::ReadCounters);
	Wire.Enum(Value.Disposition, EHearingDisposition::UnknownCategory);
	Wire.UInt(Value.Tick);
	Wire.Listener(Value.Listener);
	Wire.Result(Value.Result);
	Wire.Counters(Value.Counters);
	Wire.Pad(HearingReplyBytes);
}
ERuntimeStatus HearingFrameWalk(FHearingWire& Wire, FHearingFrameView& Value, FHearingFrameScratch Scratch, bool ValidateOnly) noexcept
{
	Wire.Header(HearingFrameMagic);
	Wire.UInt(Value.Tick);
	Wire.Counters(Value.Counters);
	std::uint32_t Sources = static_cast<std::uint32_t>(Value.Sources.size()), Groups = static_cast<std::uint32_t>(Value.Groups.size());
	std::uint32_t Results = static_cast<std::uint32_t>(Value.Receptions.size());
	Wire.UInt(Sources);
	Wire.UInt(Groups);
	Wire.UInt(Results);
	Wire.Pad(HearingFrameWireHeaderBytes);
	if (Sources > 65535 ||
		(Wire.bRead && (Sources > Scratch.Sources.size() || Groups > Scratch.Groups.size() || Results > Scratch.Receptions.size())))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::array<FAgentSourceKey, 256> SourceTable{};
	if (Sources > SourceTable.size())
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t I = 0; I < Sources; ++I)
	{
		FAgentSourceKey Source = Wire.bRead ? FAgentSourceKey{} : Value.Sources[I];
		Wire.Source(Source);
		if (!HearingValidSource(Source))
		{
			Wire.bGood = false;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (SourceTable[J] == Source)
			{
				Wire.bGood = false;
			}
		}
		SourceTable[I] = Source;
		if (Wire.bRead && !ValidateOnly)
		{
			Scratch.Sources[I] = Source;
		}
	}
	for (std::size_t I = 0; I < Groups; ++I)
	{
		FHearingGroupDisposition Group = Wire.bRead ? FHearingGroupDisposition{} : Value.Groups[I];
		std::uint16_t SoundSource = 0, Owner = 0;
		if (!Wire.bRead)
		{
			auto Find = [&](FAgentSourceKey Source)
			{
				for (std::uint16_t J = 0; J < Sources; ++J)
				{
					if (SourceTable[J] == Source)
					{
						return J;
					}
				}
				return static_cast<std::uint16_t>(Sources);
			};
			SoundSource = Find(Group.Sound.Source);
			Owner = Find(Group.ListenerOwner);
		}
		Wire.UInt(SoundSource);
		Wire.UInt(Group.Sound.Emitter);
		Wire.UInt(Group.Sound.Generation);
		Wire.UInt(Group.Sound.Sequence);
		Wire.UInt(Owner);
		Wire.Enum(Group.Disposition, EHearingDisposition::UnknownCategory);
		if (SoundSource >= Sources || Owner >= Sources)
		{
			Wire.bGood = false;
		}
		else
		{
			Group.Sound.Source = SourceTable[SoundSource];
			Group.ListenerOwner = SourceTable[Owner];
		}
		if (!HearingValidSound(Group.Sound))
		{
			Wire.bGood = false;
		}
		if (Wire.bRead && !ValidateOnly)
		{
			Scratch.Groups[I] = Group;
		}
	}
	for (std::size_t I = 0; I < Results; ++I)
	{
		FHearingTerminalResult Result = Wire.bRead ? FHearingTerminalResult{} : Value.Receptions[I];
		Wire.Result(Result);
		if ((Result.Disposition != EHearingDisposition::Heard && Result.Disposition != EHearingDisposition::Masked) || !Result.Ordinal ||
			Result.TerminalTick != Value.Tick || !Result.InitialSampleRevision || !Result.ReceptionSampleRevision ||
			!HearingValidSound(Result.Sound) || !HearingValidSource(Result.Listener.Source) || !Result.Listener.Id ||
			!Result.Listener.Incarnation || Result.Propagation.Status != Hearing::EHearingStatus::Ok ||
			Result.Reception.Status != (Result.Disposition == EHearingDisposition::Heard ? Hearing::EHearingReceptionStatus::Heard
																						 : Hearing::EHearingReceptionStatus::Masked))
		{
			Wire.bGood = false;
		}
		if (Wire.bRead && !ValidateOnly)
		{
			Scratch.Receptions[I] = Result;
		}
	}
	if (!Wire.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Wire.bRead)
	{
		if (Wire.Position != Wire.ReadBytes.size())
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		Value.Sources = Scratch.Sources.first(Sources);
		Value.Groups = Scratch.Groups.first(Groups);
		Value.Receptions = Scratch.Receptions.first(Results);
	}
	return ERuntimeStatus::Ready;
}
} // namespace
ERuntimeStatus EncodeHearingAcousticPayload(const FHearingAcousticPayload& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (!Value.Category || !std::isfinite(Value.SourceDbAtReference))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < HearingAcousticPayloadBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::array<std::byte, HearingAcousticPayloadBytes> Candidate{};
	FHearingWire Wire{Candidate};
	std::uint32_t Magic = HearingAcousticMagic;
	std::uint16_t Version = HearingProtocolVersion, Category = Value.Category;
	double Level = Value.SourceDbAtReference;
	Wire.UInt(Magic);
	Wire.UInt(Version);
	Wire.UInt(Category);
	Wire.Real(Level);
	std::memcpy(Bytes.data(), Candidate.data(), Candidate.size());
	Out = Candidate.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeHearingAcousticPayload(std::span<const std::byte> Bytes, FHearingAcousticPayload& Out) noexcept
{
	if (Bytes.size() != HearingAcousticPayloadBytes)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FHearingWire Wire{{}, Bytes, 0, true, true};
	std::uint32_t Magic = 0;
	std::uint16_t Version = 0;
	FHearingAcousticPayload Candidate;
	Wire.UInt(Magic);
	Wire.UInt(Version);
	Wire.UInt(Candidate.Category);
	Wire.Real(Candidate.SourceDbAtReference);
	if (!Wire.bGood || Magic != HearingAcousticMagic || Version != HearingProtocolVersion || !Candidate.Category)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeHearingCommand(const FHearingCommandView& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	std::array<std::byte, HearingCommandBytes> Candidate{};
	FHearingWire Wire{Candidate};
	auto Copy = Value;
	HearingCommandFields(Wire, Copy);
	if (!Wire.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < Candidate.size())
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::memcpy(Bytes.data(), Candidate.data(), Candidate.size());
	Out = Candidate.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeHearingCommand(std::span<const std::byte> Bytes, FHearingCommandView& Out) noexcept
{
	if (Bytes.size() != HearingCommandBytes)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FHearingCommandView Candidate;
	FHearingWire Wire{{}, Bytes, 0, true, true};
	HearingCommandFields(Wire, Candidate);
	if (!Wire.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeHearingReply(const FHearingCommandReply& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	std::array<std::byte, HearingReplyBytes> Candidate{};
	FHearingWire Wire{Candidate};
	auto Copy = Value;
	HearingReplyFields(Wire, Copy);
	if (!Wire.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < Candidate.size())
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::memcpy(Bytes.data(), Candidate.data(), Candidate.size());
	Out = Candidate.size();
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeHearingReply(std::span<const std::byte> Bytes, FHearingCommandReply& Out) noexcept
{
	if (Bytes.size() != HearingReplyBytes)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FHearingCommandReply Candidate;
	FHearingWire Wire{{}, Bytes, 0, true, true};
	HearingReplyFields(Wire, Candidate);
	if (!Wire.bGood)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus MeasureHearingFrame(const FHearingFrameView& Value, std::size_t& Out) noexcept
{
	if (Value.Sources.size() > 256 || Value.Groups.size() > UINT32_MAX || Value.Receptions.size() > UINT32_MAX)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::size_t Total = HearingFrameWireHeaderBytes;
	for (auto Pair : {std::pair{Value.Sources.size(), HearingSourceWireBytes}, std::pair{Value.Groups.size(), HearingGroupWireBytes},
					  std::pair{Value.Receptions.size(), HearingResultWireBytes}})
	{
		if (Pair.first > (SIZE_MAX - Total) / Pair.second)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		Total += Pair.first * Pair.second;
	}
	Out = Total;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeHearingFrame(const FHearingFrameView& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (HearingProtocolOverlap(Bytes, std::as_bytes(Value.Sources)) || HearingProtocolOverlap(Bytes, std::as_bytes(Value.Groups)) ||
		HearingProtocolOverlap(Bytes, std::as_bytes(Value.Receptions)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	std::size_t Size = 0;
	auto Status = MeasureHearingFrame(Value, Size);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Size)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	// Validation pass uses an owned small result/command-sized sink, never caller output.
	std::array<std::byte, HearingResultWireBytes> Sink{};
	for (const auto& Result : Value.Receptions)
	{
		if ((Result.Disposition != EHearingDisposition::Heard && Result.Disposition != EHearingDisposition::Masked) || !Result.Ordinal ||
			Result.TerminalTick != Value.Tick || !Result.InitialSampleRevision || !Result.ReceptionSampleRevision ||
			!HearingValidSound(Result.Sound) || !HearingValidSource(Result.Listener.Source) || !Result.Listener.Id ||
			!Result.Listener.Incarnation || Result.Propagation.Status != Hearing::EHearingStatus::Ok ||
			Result.Reception.Status != (Result.Disposition == EHearingDisposition::Heard ? Hearing::EHearingReceptionStatus::Heard
																						 : Hearing::EHearingReceptionStatus::Masked))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		auto Copy = Result;
		FHearingWire Check{Sink};
		Check.Result(Copy);
		if (!Check.bGood)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
	}
	for (std::size_t I = 0; I < Value.Sources.size(); ++I)
	{
		if (!HearingValidSource(Value.Sources[I]))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (Value.Sources[I] == Value.Sources[J])
			{
				return ERuntimeStatus::InvalidConfiguration;
			}
		}
	}
	for (const auto& Group : Value.Groups)
	{
		if (!HearingValidSound(Group.Sound) || Group.Disposition > EHearingDisposition::UnknownCategory ||
			std::find(Value.Sources.begin(), Value.Sources.end(), Group.Sound.Source) == Value.Sources.end() ||
			std::find(Value.Sources.begin(), Value.Sources.end(), Group.ListenerOwner) == Value.Sources.end())
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
	}
	auto Copy = Value;
	FHearingWire Wire{Bytes.first(Size)};
	Status = HearingFrameWalk(Wire, Copy, {}, false);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Size;
	}
	return Status;
}
ERuntimeStatus DecodeHearingFrame(std::span<const std::byte> Bytes, FHearingFrameScratch Scratch, FHearingFrameView& Out) noexcept
{
	const auto Sources = std::as_bytes(Scratch.Sources), Groups = std::as_bytes(Scratch.Groups),
			   Receptions = std::as_bytes(Scratch.Receptions);
	if (HearingProtocolOverlap(Bytes, Sources) || HearingProtocolOverlap(Bytes, Groups) || HearingProtocolOverlap(Bytes, Receptions) ||
		HearingProtocolOverlap(Bytes, std::as_bytes(std::span{&Out, std::size_t{1}})) || HearingProtocolOverlap(Sources, Groups) ||
		HearingProtocolOverlap(Sources, Receptions) || HearingProtocolOverlap(Groups, Receptions))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FHearingFrameView Candidate;
	FHearingWire Check{{}, Bytes, 0, true, true};
	auto Status = HearingFrameWalk(Check, Candidate, Scratch, true);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	FHearingWire Wire{{}, Bytes, 0, true, true};
	Status = HearingFrameWalk(Wire, Candidate, Scratch, false);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Candidate;
	}
	return Status;
}
} // namespace Nexus::AIRuntime
