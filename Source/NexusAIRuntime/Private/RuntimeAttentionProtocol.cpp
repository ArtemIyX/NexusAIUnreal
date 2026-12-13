#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "RuntimeCognitionWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeAttentionCodec
{
inline constexpr std::uint32_t CommandMagic = 0x31415443, ReplyMagic = 0x31415452, FrameMagic = 0x31415446;
template <class T> bool Aliases(std::span<const std::byte> Bytes, std::span<T> Values) noexcept
{
	return RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(Values));
}
bool Frame(RuntimeCognitionWire::FArchive& Wire, FRuntimeAttentionFrame& V, FRuntimeAttentionFrameScratch Scratch, bool Validate) noexcept
{
	Wire.Header(FrameMagic);
	Wire.UInt(V.Tick);
	Wire.Counters(V.Counters);
	if (V.Admissions.size() > 4096 || V.Reflex.size() > 4096 || V.Cognitive.size() > 4096)
	{
		return false;
	}
	std::uint32_t A = static_cast<std::uint32_t>(V.Admissions.size()), R = static_cast<std::uint32_t>(V.Reflex.size()),
				  C = static_cast<std::uint32_t>(V.Cognitive.size());
	Wire.UInt(A);
	Wire.UInt(R);
	Wire.UInt(C);
	if (A > 4096 || R > 4096 || C > 4096)
	{
		return false;
	}
	if (Wire.bRead && (A > Scratch.Admissions.size() || R > Scratch.Reflex.size() || C > Scratch.Cognitive.size()))
	{
		return false;
	}
	for (std::size_t I = 0; I < A; ++I)
	{
		auto Row = Wire.bRead ? FRuntimeCueAdmission{} : V.Admissions[I];
		Wire.CueKey(Row.Cue);
		Wire.Enum(Row.Disposition, ECognitionDisposition::IdentityExhausted);
		if (Wire.bRead && !Validate)
		{
			Scratch.Admissions[I] = Row;
		}
	}
	for (std::size_t I = 0; I < R; ++I)
	{
		auto Row = Wire.bRead ? FRuntimeAttentionReflex{} : V.Reflex[I];
		Wire.Reflex(Row);
		if (Wire.bRead && !Validate)
		{
			Scratch.Reflex[I] = Row;
		}
	}
	for (std::size_t I = 0; I < C; ++I)
	{
		auto Row = Wire.bRead ? FRuntimeAttentionCognitive{} : V.Cognitive[I];
		Wire.Cognitive(Row);
		if (Wire.bRead && !Validate)
		{
			Scratch.Cognitive[I] = Row;
		}
	}
	if (Wire.bRead)
	{
		V.Admissions = Scratch.Admissions.first(A);
		V.Reflex = Scratch.Reflex.first(R);
		V.Cognitive = Scratch.Cognitive.first(C);
	}
	return Wire.bGood;
}
} // namespace RuntimeAttentionCodec
ERuntimeStatus EncodeAttentionCommand(const FRuntimeAttentionCommand& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeCognitionWire::EncodeFixed(V, Bytes, Out, AttentionCommandBytes, RuntimeAttentionCodec::CommandMagic,
											 [](auto& W, auto& X) { W.Common(X); });
}
ERuntimeStatus DecodeAttentionCommand(std::span<const std::byte> Bytes, FRuntimeAttentionCommand& Out) noexcept
{
	return RuntimeCognitionWire::DecodeFixed(Bytes, Out, AttentionCommandBytes, RuntimeAttentionCodec::CommandMagic,
											 [](auto& W, auto& X) { W.Common(X); });
}
ERuntimeStatus EncodeAttentionReply(const FRuntimeAttentionReply& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeCognitionWire::EncodeFixed(V, Bytes, Out, AttentionReplyBytes, RuntimeAttentionCodec::ReplyMagic,
											 [](auto& W, auto& X) { W.AttentionReply(X); });
}
ERuntimeStatus DecodeAttentionReply(std::span<const std::byte> Bytes, FRuntimeAttentionReply& Out) noexcept
{
	return RuntimeCognitionWire::DecodeFixed(Bytes, Out, AttentionReplyBytes, RuntimeAttentionCodec::ReplyMagic,
											 [](auto& W, auto& X) { W.AttentionReply(X); });
}
ERuntimeStatus MeasureAttentionFrame(const FRuntimeAttentionFrame& V, std::size_t& Out) noexcept
{
	const auto Output = std::as_bytes(std::span{&Out, 1});
	if (RuntimeCognitionWire::Overlap(Output, std::as_bytes(std::span{&V, 1})) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Admissions)) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Reflex)) || RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Cognitive)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive W;
	W.bMeasure = true;
	auto Copy = V;
	if (!RuntimeAttentionCodec::Frame(W, Copy, {}, true))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = W.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeAttentionFrame(const FRuntimeAttentionFrame& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	std::size_t Size = 0;
	const auto Status = MeasureAttentionFrame(V, Size);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Size)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	const auto CountOutput = std::as_bytes(std::span{&Out, 1});
	if (RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(std::span{&V, 1})) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Admissions)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Reflex)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Cognitive)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(std::span{&Out, 1})) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(std::span{&V, 1})) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Admissions)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Reflex)) || RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Cognitive)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive W{Bytes.first(Size)};
	auto Copy = V;
	if (!RuntimeAttentionCodec::Frame(W, Copy, {}, false))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Size;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeAttentionFrame(std::span<const std::byte> Bytes, FRuntimeAttentionFrameScratch Scratch,
									FRuntimeAttentionFrame& Out) noexcept
{
	if (RuntimeAttentionCodec::Aliases(Bytes, Scratch.Admissions) || RuntimeAttentionCodec::Aliases(Bytes, Scratch.Reflex) ||
		RuntimeAttentionCodec::Aliases(Bytes, Scratch.Cognitive) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(std::span{&Out, 1})) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Admissions), std::as_bytes(Scratch.Reflex)) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Admissions), std::as_bytes(Scratch.Cognitive)) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Reflex), std::as_bytes(Scratch.Cognitive)) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Admissions), std::as_bytes(std::span{&Out, 1})) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Reflex), std::as_bytes(std::span{&Out, 1})) ||
		RuntimeCognitionWire::Overlap(std::as_bytes(Scratch.Cognitive), std::as_bytes(std::span{&Out, 1})))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FRuntimeAttentionFrame Candidate;
	RuntimeCognitionWire::FArchive Check{{}, Bytes, 0, true};
	if (!RuntimeAttentionCodec::Frame(Check, Candidate, Scratch, true) || Check.Position != Bytes.size())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive Read{{}, Bytes, 0, true};
	RuntimeAttentionCodec::Frame(Read, Candidate, Scratch, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
