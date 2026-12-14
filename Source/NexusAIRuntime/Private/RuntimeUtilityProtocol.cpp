#include "AIRuntime/RuntimeUtilityProtocol.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::size_t HeaderBytes = 19;
constexpr std::size_t FactBytes = 14;
constexpr std::size_t TargetHeaderBytes = 25;
struct FUtilityProtocolWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	void Put(std::uint64_t Value, std::size_t Count) noexcept
	{
		for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset++] = static_cast<std::byte>((Value >> (8 * Index)) & 255); }
	}
	void Fact(const Utility::FUtilityFactSample& Value) noexcept
	{
		Put(Value.Id, 4); Put(static_cast<std::uint8_t>(Value.Type), 1); Put(static_cast<std::uint8_t>(Value.Source), 1);
		Put(std::bit_cast<std::uint64_t>(Value.Value), 8);
	}
};
struct FUtilityProtocolReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	bool bValid = true;
	std::uint64_t Get(std::size_t Count) noexcept
	{
		if (!bValid || Count > Bytes.size() - Offset) { bValid = false; return 0; }
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < Count; ++Index) { Value |= static_cast<std::uint64_t>(Bytes[Offset++]) << (8 * Index); }
		return Value;
	}
	bool Done() const noexcept { return bValid && Offset == Bytes.size(); }
	bool Boolean() noexcept
	{
		const auto Value = Get(1);
		if (Value > 1) { bValid = false; }
		return Value != 0;
	}
	Utility::FUtilityFactSample Fact() noexcept
	{
		Utility::FUtilityFactSample Value;
		Value.Id = static_cast<std::uint32_t>(Get(4));
		Value.Type = static_cast<Utility::EUtilityFactType>(Get(1));
		Value.Source = static_cast<Utility::EUtilityFactSource>(Get(1));
		Value.Value = std::bit_cast<double>(Get(8));
		return Value;
	}
};
bool ValidFact(const Utility::FUtilityFactSample& Value) noexcept
{
	return Value.Id != 0 && Value.Type <= Utility::EUtilityFactType::Float32 && Value.Source <= Utility::EUtilityFactSource::Personality
		&& std::isfinite(Value.Value) && Utility::FUtilityProfileFact::FitsType(Value.Type, Value.Value);
}
bool Valid(const FUtilityCommandView& Command) noexcept
{
	if (Command.Kind > EUtilityCommand::ReleaseCapture || Command.LogicalId == 0
		|| (Command.Kind == EUtilityCommand::Register ? Command.Incarnation != 0 : Command.Incarnation == 0))
	{
		return false;
	}
	if (Command.Kind == EUtilityCommand::Register || Command.Kind == EUtilityCommand::SelectRevision)
	{
		const bool bClear = Command.Kind == EUtilityCommand::SelectRevision && Command.Revision.Profile == 0
			&& Command.Revision.Revision == 0 && Command.ProfileBytes.empty();
		if (!bClear && (Command.Revision.Profile == 0 || Command.Revision.Revision == 0 || Command.ProfileBytes.empty()
			|| Command.ProfileBytes.size() > UtilityProtocolMaxProfileBytes)) { return false; }
	}
	if (Command.Bindings.size() > UtilityProtocolMaxFacts || Command.Facts.size() > UtilityProtocolMaxFacts
		|| Command.Targets.size() > UtilityProtocolMaxTargets) { return false; }
	if (Command.Kind == EUtilityCommand::Register)
	{
		for (std::uint32_t Binding : Command.Bindings) { if (Binding == 0) { return false; } }
	}
	if (Command.Kind == EUtilityCommand::SetFacts)
	{
		for (const auto& Fact : Command.Facts) { if (!ValidFact(Fact)) { return false; } }
	}
	if (Command.Kind == EUtilityCommand::ReplaceTargets)
	{
		if (Command.TargetSequence == 0) { return false; }
		for (const auto& Target : Command.Targets)
		{
			if (Target.Key.Subject == 0 || Target.Key.Generation == 0 || !std::isfinite(Target.Priority)
				|| Target.Priority < 0 || Target.Priority > 1 || Target.Facts.size() > UtilityProtocolMaxFacts) { return false; }
			for (const auto& Fact : Target.Facts) { if (!ValidFact(Fact)) { return false; } }
		}
	}
	if (Command.Kind == EUtilityCommand::ReadCaptureChunk || Command.Kind == EUtilityCommand::ReleaseCapture)
	{
		if (Command.CaptureGeneration == 0) { return false; }
	}
	if (Command.Kind == EUtilityCommand::ReadCaptureChunk
		&& (Command.CaptureLength == 0 || Command.CaptureLength > MaxUtilityCaptureChunkBytes || Command.CaptureOffset > MaxUtilityCaptureBytes)) { return false; }
	return true;
}
bool IsCapture(EUtilityCommand Kind) noexcept { return Kind >= EUtilityCommand::ArmCapture && Kind <= EUtilityCommand::ReleaseCapture; }
bool ValidCapture(const FUtilityCaptureReply& Capture) noexcept
{
	return Capture.State <= EUtilityCaptureState::Ready && Capture.TotalBytes <= MaxUtilityCaptureBytes
		&& Capture.Chunk.size() <= MaxUtilityCaptureChunkBytes && Capture.Offset <= Capture.TotalBytes
		&& Capture.Chunk.size() <= Capture.TotalBytes - Capture.Offset
		&& (Capture.State == EUtilityCaptureState::Ready || (Capture.TotalBytes == 0 && Capture.Chunk.empty()));
}
bool ValidCaptureReply(const FUtilityCommandReply& Reply) noexcept
{
	const auto& Capture = Reply.Capture;
	if (!ValidCapture(Capture) || (Reply.Status == ERuntimeStatus::Ready && Capture.Generation == 0)) { return false; }
	if (Reply.Kind != EUtilityCommand::ReadCaptureChunk || Reply.Status != ERuntimeStatus::Ready)
	{
		return Capture.State == EUtilityCaptureState::Pending && Capture.TotalBytes == 0 && Capture.Offset == 0 && Capture.Chunk.empty();
	}
	return Capture.State != EUtilityCaptureState::Ready || (Capture.TotalBytes >= UtilityCaptureEnvelopeBytes
		&& (!Capture.Chunk.empty() || Capture.Offset == Capture.TotalBytes));
}
void ReadChoice(FUtilityProtocolReader& Reader, Utility::FUtilityAgentChoice& Value) noexcept
{
	Value.Identity.Option = static_cast<std::uint32_t>(Reader.Get(4));
	Value.Identity.Target.Subject = static_cast<std::uint32_t>(Reader.Get(4));
	const auto Generation = Reader.Get(8);
	if (Generation > std::numeric_limits<std::uint32_t>::max()) { Reader.bValid = false; }
	Value.Identity.Target.Generation = static_cast<std::uint32_t>(Generation);
	Value.HfsmBinding = static_cast<std::uint32_t>(Reader.Get(4));
	Value.Revision = Reader.Get(8); Value.Entered = Reader.Get(8);
}
}

ERuntimeStatus EncodeUtilityCommand(const FUtilityCommandView& Command, std::span<std::byte> Payload,
	std::span<std::byte> Snapshot, FUtilityCommandSizes& Out) noexcept
{
	if (!Valid(Command)) { return ERuntimeStatus::InvalidConfiguration; }
	FUtilityCommandSizes Size{HeaderBytes, 0};
	switch (Command.Kind)
	{
		case EUtilityCommand::Register: Size.PayloadBytes += 14 + 4 * Command.Bindings.size(); Size.SnapshotBytes = Command.ProfileBytes.size(); break;
		case EUtilityCommand::SelectRevision: Size.PayloadBytes += 12; Size.SnapshotBytes = Command.ProfileBytes.size(); break;
		case EUtilityCommand::SetFacts: Size.PayloadBytes += 2 + FactBytes * Command.Facts.size(); break;
		case EUtilityCommand::SetFar: ++Size.PayloadBytes; break;
		case EUtilityCommand::ReadCaptureChunk: Size.PayloadBytes += 14; break;
		case EUtilityCommand::ReleaseCapture: Size.PayloadBytes += 8; break;
		case EUtilityCommand::ReplaceTargets:
			Size.PayloadBytes += 8; Size.SnapshotBytes = 1;
			for (const auto& Target : Command.Targets) { Size.SnapshotBytes += TargetHeaderBytes + FactBytes * Target.Facts.size(); }
			break;
		default: break;
	}
	if (Payload.size() < Size.PayloadBytes || Snapshot.size() < Size.SnapshotBytes) { return ERuntimeStatus::CapacityExceeded; }
	FUtilityProtocolWriter Writer{Payload};
	Writer.Put(UtilityProtocolVersion, 2); Writer.Put(static_cast<std::uint8_t>(Command.Kind), 1);
	Writer.Put(Command.LogicalId, 8); Writer.Put(Command.Incarnation, 8);
	if (Command.Kind == EUtilityCommand::Register) { Writer.Put(Command.bFar ? 1 : 0, 1); }
	if (Command.Kind == EUtilityCommand::Register || Command.Kind == EUtilityCommand::SelectRevision)
	{
		Writer.Put(Command.Revision.Profile, 4); Writer.Put(Command.Revision.Revision, 8);
		if (!Command.ProfileBytes.empty()) { std::copy(Command.ProfileBytes.begin(), Command.ProfileBytes.end(), Snapshot.begin()); }
	}
	if (Command.Kind == EUtilityCommand::Register)
	{
		Writer.Put(Command.Bindings.size(), 1);
		for (const auto Binding : Command.Bindings) { Writer.Put(Binding, 4); }
	}
	if (Command.Kind == EUtilityCommand::SetFacts)
	{
		Writer.Put(Command.bWake ? 1 : 0, 1); Writer.Put(Command.Facts.size(), 1);
		for (const auto& Fact : Command.Facts) { Writer.Fact(Fact); }
	}
	if (Command.Kind == EUtilityCommand::SetFar) { Writer.Put(Command.bFar ? 1 : 0, 1); }
	if (Command.Kind == EUtilityCommand::ReplaceTargets)
	{
		Writer.Put(Command.TargetSequence, 8);
		FUtilityProtocolWriter Targets{Snapshot};
		Targets.Put(Command.Targets.size(), 1);
		for (const auto& Target : Command.Targets)
		{
			Targets.Put(Target.Key.Subject, 4); Targets.Put(Target.Key.Generation, 8); Targets.Put(Target.ValidThrough, 8);
			Targets.Put(std::bit_cast<std::uint32_t>(Target.Priority), 4); Targets.Put(Target.Facts.size(), 1);
			for (const auto& Fact : Target.Facts) { Targets.Fact(Fact); }
		}
	}
	if (Command.Kind == EUtilityCommand::ReadCaptureChunk || Command.Kind == EUtilityCommand::ReleaseCapture)
	{
		Writer.Put(Command.CaptureGeneration, 8);
	}
	if (Command.Kind == EUtilityCommand::ReadCaptureChunk)
	{
		Writer.Put(Command.CaptureOffset, 4); Writer.Put(Command.CaptureLength, 2);
	}
	Out = Size;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus DecodeUtilityCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot,
	FUtilityCommandScratch& Scratch, FUtilityCommandView& Out) noexcept
{
	FUtilityCommandScratch Candidate{};
	FUtilityCommandView Value;
	FUtilityProtocolReader Reader{Payload};
	if (Reader.Get(2) != UtilityProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	Value.Kind = static_cast<EUtilityCommand>(Reader.Get(1));
	Value.LogicalId = Reader.Get(8); Value.Incarnation = Reader.Get(8);
	if (Value.Kind == EUtilityCommand::Register) { Value.bFar = Reader.Boolean(); }
	if (Value.Kind == EUtilityCommand::Register || Value.Kind == EUtilityCommand::SelectRevision)
	{
		Value.Revision = {static_cast<std::uint32_t>(Reader.Get(4)), Reader.Get(8)};
		Value.ProfileBytes = Snapshot;
	}
	else if (Value.Kind != EUtilityCommand::ReplaceTargets && !Snapshot.empty()) { return ERuntimeStatus::InvalidConfiguration; }
	if (Value.Kind == EUtilityCommand::Register)
	{
		const auto Count = Reader.Get(1);
		if (Count > Candidate.Bindings.size()) { return ERuntimeStatus::InvalidConfiguration; }
		for (std::size_t Index = 0; Index < Count; ++Index) { Candidate.Bindings[Index] = static_cast<std::uint32_t>(Reader.Get(4)); }
		Value.Bindings = std::span{Candidate.Bindings}.first(static_cast<std::size_t>(Count));
	}
	if (Value.Kind == EUtilityCommand::SetFacts)
	{
		Value.bWake = Reader.Boolean();
		const auto Count = Reader.Get(1);
		if (Count > Candidate.Facts.size()) { return ERuntimeStatus::InvalidConfiguration; }
		for (std::size_t Index = 0; Index < Count; ++Index) { Candidate.Facts[Index] = Reader.Fact(); }
		Value.Facts = std::span{Candidate.Facts}.first(static_cast<std::size_t>(Count));
	}
	if (Value.Kind == EUtilityCommand::SetFar) { Value.bFar = Reader.Boolean(); }
	if (Value.Kind == EUtilityCommand::ReplaceTargets)
	{
		Value.TargetSequence = Reader.Get(8);
		FUtilityProtocolReader Targets{Snapshot};
		const auto Count = Targets.Get(1);
		if (Count > Candidate.Targets.size()) { return ERuntimeStatus::InvalidConfiguration; }
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			auto& Target = Candidate.Targets[Index];
			Target.Key.Subject = static_cast<std::uint32_t>(Targets.Get(4));
			const auto Generation = Targets.Get(8);
			if (Generation > std::numeric_limits<std::uint32_t>::max()) { Targets.bValid = false; }
			Target.Key.Generation = static_cast<std::uint32_t>(Generation);
			Target.ValidThrough = Targets.Get(8);
			Target.Priority = std::bit_cast<float>(static_cast<std::uint32_t>(Targets.Get(4)));
			const auto Facts = Targets.Get(1);
			if (Facts > Candidate.TargetFacts[Index].size()) { return ERuntimeStatus::InvalidConfiguration; }
			for (std::size_t Fact = 0; Fact < Facts; ++Fact) { Candidate.TargetFacts[Index][Fact] = Targets.Fact(); }
			Target.Facts = std::span{Candidate.TargetFacts[Index]}.first(static_cast<std::size_t>(Facts));
		}
		Value.Targets = std::span{Candidate.Targets}.first(static_cast<std::size_t>(Count));
		if (!Targets.Done()) { return ERuntimeStatus::InvalidConfiguration; }
	}
	if (Value.Kind == EUtilityCommand::ReadCaptureChunk || Value.Kind == EUtilityCommand::ReleaseCapture) { Value.CaptureGeneration = Reader.Get(8); }
	if (Value.Kind == EUtilityCommand::ReadCaptureChunk)
	{
		Value.CaptureOffset = static_cast<std::uint32_t>(Reader.Get(4)); Value.CaptureLength = static_cast<std::uint16_t>(Reader.Get(2));
	}
	if (!Reader.Done() || !Valid(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	Scratch = Candidate;
	Value.Bindings = std::span{Scratch.Bindings}.first(Value.Bindings.size());
	Value.Facts = std::span{Scratch.Facts}.first(Value.Facts.size());
	for (std::size_t Index = 0; Index < Value.Targets.size(); ++Index)
	{
		Scratch.Targets[Index].Facts = std::span{Scratch.TargetFacts[Index]}.first(Candidate.Targets[Index].Facts.size());
	}
	Value.Targets = std::span{Scratch.Targets}.first(Value.Targets.size());
	Out = Value;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus EncodeUtilityReply(const FUtilityCommandReply& Reply, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Reply.Kind > EUtilityCommand::ReleaseCapture || Reply.Status > ERuntimeStatus::StaleCapture
		|| Reply.Detail.Status > Utility::EUtilityProfileStatus::AllocationFailure
		|| Reply.Decision.Result > Utility::EUtilityResultStatus::InvalidRequest || !std::isfinite(Reply.Decision.AdjustedScore))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (IsCapture(Reply.Kind) && !ValidCaptureReply(Reply)) { return ERuntimeStatus::InvalidConfiguration; }
	const std::size_t Required = IsCapture(Reply.Kind) ? UtilityCaptureReplyHeaderBytes + Reply.Capture.Chunk.size() : UtilityProtocolReplyBytes;
	if (Bytes.size() < Required) { return ERuntimeStatus::CapacityExceeded; }
	FUtilityProtocolWriter Writer{Bytes};
	Writer.Put(UtilityProtocolVersion, 2); Writer.Put(static_cast<std::uint8_t>(Reply.Kind), 1);
	Writer.Put(static_cast<std::uint8_t>(Reply.Status), 1); Writer.Put(static_cast<std::uint8_t>(Reply.Detail.Status), 1);
	Writer.Put(Reply.Detail.Id, 4); Writer.Put(Reply.Tick, 8);
	std::size_t Written = 0;
	const auto Status = EncodeUtilityDecision(Reply.Decision, Bytes.subspan(Writer.Offset), Written);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Writer.Offset += Written;
	if (IsCapture(Reply.Kind))
	{
		Writer.Put(Reply.Capture.Generation, 8); Writer.Put(static_cast<std::uint8_t>(Reply.Capture.State), 1);
		Writer.Put(Reply.Capture.TotalBytes, 4); Writer.Put(Reply.Capture.Offset, 4); Writer.Put(Reply.Capture.Chunk.size(), 2);
		std::copy(Reply.Capture.Chunk.begin(), Reply.Capture.Chunk.end(), Bytes.begin() + Writer.Offset);
		Writer.Offset += Reply.Capture.Chunk.size();
	}
	OutWritten = Writer.Offset;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus DecodeUtilityDecision(std::span<const std::byte> Bytes, FUtilityDecisionRecord& Out) noexcept
{
	if (Bytes.size() != UtilityDecisionBytes) { return ERuntimeStatus::InvalidConfiguration; }
	FUtilityProtocolReader Reader{Bytes};
	FUtilityDecisionRecord Value;
	auto& Key = Value.Key;
	Key.Source.Id = Reader.Get(8); Key.Source.Generation = Reader.Get(8); Key.Source.Connection = Reader.Get(8);
	Key.Id = Reader.Get(8); Key.Incarnation = Reader.Get(8);
	auto& Observation = Value.Observation;
	ReadChoice(Reader, Observation.Choice); ReadChoice(Reader, Observation.LastEnter); ReadChoice(Reader, Observation.LastExit);
	Observation.EnterCount = Reader.Get(8); Observation.ExitCount = Reader.Get(8); Observation.EvaluationCount = Reader.Get(8);
	Observation.LastEvaluation = Reader.Get(8); Observation.FirstEligible = Reader.Get(8); Observation.LastWakeDelay = Reader.Get(8);
	Observation.bLastEvaluationWoke = Reader.Boolean();
	Value.Result = static_cast<Utility::EUtilityResultStatus>(Reader.Get(1));
	Value.AdjustedScore = std::bit_cast<double>(Reader.Get(8));
	if (!Reader.Done() || Value.Result > Utility::EUtilityResultStatus::InvalidRequest || !std::isfinite(Value.AdjustedScore))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Value;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus DecodeUtilityReply(std::span<const std::byte> Bytes, FUtilityCommandReply& Out) noexcept
{
	if (Bytes.size() < UtilityProtocolReplyBytes) { return ERuntimeStatus::InvalidConfiguration; }
	FUtilityProtocolReader Reader{Bytes};
	if (Reader.Get(2) != UtilityProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FUtilityCommandReply Value;
	Value.Kind = static_cast<EUtilityCommand>(Reader.Get(1));
	Value.Status = static_cast<ERuntimeStatus>(Reader.Get(1));
	Value.Detail.Status = static_cast<Utility::EUtilityProfileStatus>(Reader.Get(1));
	Value.Detail.Id = static_cast<std::uint32_t>(Reader.Get(4)); Value.Tick = Reader.Get(8);
	auto& Key = Value.Decision.Key;
	Key.Source.Id = Reader.Get(8); Key.Source.Generation = Reader.Get(8); Key.Source.Connection = Reader.Get(8);
	Key.Id = Reader.Get(8); Key.Incarnation = Reader.Get(8);
	auto& Observation = Value.Decision.Observation;
	ReadChoice(Reader, Observation.Choice); ReadChoice(Reader, Observation.LastEnter); ReadChoice(Reader, Observation.LastExit);
	Observation.EnterCount = Reader.Get(8); Observation.ExitCount = Reader.Get(8); Observation.EvaluationCount = Reader.Get(8);
	Observation.LastEvaluation = Reader.Get(8); Observation.FirstEligible = Reader.Get(8); Observation.LastWakeDelay = Reader.Get(8);
	Observation.bLastEvaluationWoke = Reader.Boolean();
	Value.Decision.Result = static_cast<Utility::EUtilityResultStatus>(Reader.Get(1));
	Value.Decision.AdjustedScore = std::bit_cast<double>(Reader.Get(8));
	if (IsCapture(Value.Kind))
	{
		Value.Capture.Generation = Reader.Get(8); Value.Capture.State = static_cast<EUtilityCaptureState>(Reader.Get(1));
		Value.Capture.TotalBytes = static_cast<std::uint32_t>(Reader.Get(4)); Value.Capture.Offset = static_cast<std::uint32_t>(Reader.Get(4));
		const auto Count = Reader.Get(2);
		if (!Reader.bValid || Count > Bytes.size() - Reader.Offset) { return ERuntimeStatus::InvalidConfiguration; }
		Value.Capture.Chunk = Bytes.subspan(Reader.Offset, static_cast<std::size_t>(Count));
		Reader.Offset += static_cast<std::size_t>(Count);
		if (!ValidCaptureReply(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	}
	if (!Reader.Done() || Value.Kind > EUtilityCommand::ReleaseCapture || Value.Status > ERuntimeStatus::StaleCapture
		|| Value.Detail.Status > Utility::EUtilityProfileStatus::AllocationFailure
		|| Value.Decision.Result > Utility::EUtilityResultStatus::InvalidRequest || !std::isfinite(Value.Decision.AdjustedScore))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Value;
	return ERuntimeStatus::Ready;
}
}
