#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "RuntimeCognitionWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeBeliefsCodec
{
inline constexpr std::uint32_t CommandMagic = 0x31424c43, ReplyMagic = 0x31424c52, FrameMagic = 0x31424c46;
bool Frame(RuntimeCognitionWire::FArchive& W, FRuntimeBeliefsFrame& V, FRuntimeBeliefsFrameScratch S, bool Validate) noexcept
{
	W.Header(FrameMagic);
	W.UInt(V.Tick);
	if (V.Audiences.size() > 64 || V.Tracks.size() > 4096 || V.Modes.size() > 131072 || V.Reappearances.size() > 131072 ||
		V.Transitions.size() > 16384)
	{
		return false;
	}
	std::uint32_t A = static_cast<std::uint32_t>(V.Audiences.size()), T = static_cast<std::uint32_t>(V.Tracks.size()),
				  M = static_cast<std::uint32_t>(V.Modes.size()), R = static_cast<std::uint32_t>(V.Reappearances.size()),
				  X = static_cast<std::uint32_t>(V.Transitions.size());
	W.UInt(A);
	W.UInt(T);
	W.UInt(M);
	W.UInt(R);
	W.UInt(X);
	if (A > 64 || T > 4096 || M > 131072 || R > 131072 || X > 16384)
	{
		return false;
	}
	if (W.bRead &&
		(A > S.Audiences.size() || T > S.Tracks.size() || M > S.Modes.size() || R > S.Reappearances.size() || X > S.Transitions.size()))
	{
		return false;
	}
	for (std::size_t I = 0; I < A; ++I)
	{
		auto Row = W.bRead ? FRuntimeBeliefAudience{} : V.Audiences[I];
		W.BeliefAudience(Row);
		if (W.bRead && !Validate)
		{
			S.Audiences[I] = Row;
		}
	}
	for (std::size_t I = 0; I < T; ++I)
	{
		auto Row = W.bRead ? FRuntimeBeliefTrackRecord{} : V.Tracks[I];
		W.TrackRecord(Row);
		if (Row.ModeOffset > M || Row.ModeCount > M - Row.ModeOffset || Row.ReappearanceOffset > R ||
			Row.ReappearanceCount > R - Row.ReappearanceOffset)
		{
			return false;
		}
		if (W.bRead && !Validate)
		{
			S.Tracks[I] = Row;
		}
	}
	for (std::size_t I = 0; I < M; ++I)
	{
		auto Row = W.bRead ? Beliefs::FBeliefMode{} : V.Modes[I];
		W.Mode(Row);
		if (W.bRead && !Validate)
		{
			S.Modes[I] = Row;
		}
	}
	for (std::size_t I = 0; I < R; ++I)
	{
		auto Row = W.bRead ? Beliefs::FBeliefReappearance{} : V.Reappearances[I];
		W.Reappearance(Row);
		if (W.bRead && !Validate)
		{
			S.Reappearances[I] = Row;
		}
	}
	for (std::size_t I = 0; I < X; ++I)
	{
		auto Row = W.bRead ? FRuntimeBeliefTransition{} : V.Transitions[I];
		W.Transition(Row);
		if (W.bRead && !Validate)
		{
			S.Transitions[I] = Row;
		}
	}
	if (W.bRead)
	{
		V.Audiences = S.Audiences.first(A);
		V.Tracks = S.Tracks.first(T);
		V.Modes = S.Modes.first(M);
		V.Reappearances = S.Reappearances.first(R);
		V.Transitions = S.Transitions.first(X);
	}
	return W.bGood;
}
} // namespace RuntimeBeliefsCodec
ERuntimeStatus EncodeBeliefsCommand(const FRuntimeBeliefsCommand& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeCognitionWire::EncodeFixed(V, Bytes, Out, BeliefsCommandBytes, RuntimeBeliefsCodec::CommandMagic,
											 [](auto& W, auto& X) { W.BeliefsCommand(X); });
}
ERuntimeStatus DecodeBeliefsCommand(std::span<const std::byte> Bytes, FRuntimeBeliefsCommand& Out) noexcept
{
	return RuntimeCognitionWire::DecodeFixed(Bytes, Out, BeliefsCommandBytes, RuntimeBeliefsCodec::CommandMagic,
											 [](auto& W, auto& X) { W.BeliefsCommand(X); });
}
ERuntimeStatus EncodeBeliefsReply(const FRuntimeBeliefsReply& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeCognitionWire::EncodeFixed(V, Bytes, Out, BeliefsReplyBytes, RuntimeBeliefsCodec::ReplyMagic,
											 [](auto& W, auto& X) { W.BeliefsReply(X); });
}
ERuntimeStatus DecodeBeliefsReply(std::span<const std::byte> Bytes, FRuntimeBeliefsReply& Out) noexcept
{
	return RuntimeCognitionWire::DecodeFixed(Bytes, Out, BeliefsReplyBytes, RuntimeBeliefsCodec::ReplyMagic,
											 [](auto& W, auto& X) { W.BeliefsReply(X); });
}
ERuntimeStatus MeasureBeliefsFrame(const FRuntimeBeliefsFrame& V, std::size_t& Out) noexcept
{
	const auto Output = std::as_bytes(std::span{&Out, 1});
	if (RuntimeCognitionWire::Overlap(Output, std::as_bytes(std::span{&V, 1})) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Audiences)) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Tracks)) || RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Modes)) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Reappearances)) ||
		RuntimeCognitionWire::Overlap(Output, std::as_bytes(V.Transitions)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive W;
	W.bMeasure = true;
	auto Copy = V;
	if (!RuntimeBeliefsCodec::Frame(W, Copy, {}, true))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = W.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeBeliefsFrame(const FRuntimeBeliefsFrame& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	std::size_t Size = 0;
	const auto Status = MeasureBeliefsFrame(V, Size);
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
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Audiences)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Tracks)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Modes)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Reappearances)) ||
		RuntimeCognitionWire::Overlap(CountOutput, std::as_bytes(V.Transitions)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(std::span{&Out, 1})) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(std::span{&V, 1})) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Audiences)) || RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Tracks)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Modes)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Reappearances)) ||
		RuntimeCognitionWire::Overlap(Bytes, std::as_bytes(V.Transitions)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive W{Bytes.first(Size)};
	auto Copy = V;
	if (!RuntimeBeliefsCodec::Frame(W, Copy, {}, false))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Size;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeBeliefsFrame(std::span<const std::byte> Bytes, FRuntimeBeliefsFrameScratch Scratch, FRuntimeBeliefsFrame& Out) noexcept
{
	std::array Regions{std::as_bytes(Scratch.Audiences),	 std::as_bytes(Scratch.Tracks),		 std::as_bytes(Scratch.Modes),
					   std::as_bytes(Scratch.Reappearances), std::as_bytes(Scratch.Transitions), std::as_bytes(std::span{&Out, 1})};
	for (std::size_t I = 0; I < Regions.size(); ++I)
	{
		if (RuntimeCognitionWire::Overlap(Bytes, Regions[I]))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (RuntimeCognitionWire::Overlap(Regions[I], Regions[J]))
			{
				return ERuntimeStatus::InvalidConfiguration;
			}
		}
	}
	FRuntimeBeliefsFrame Candidate;
	RuntimeCognitionWire::FArchive Check{{}, Bytes, 0, true};
	if (!RuntimeBeliefsCodec::Frame(Check, Candidate, Scratch, true) || Check.Position != Bytes.size())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeCognitionWire::FArchive Read{{}, Bytes, 0, true};
	RuntimeBeliefsCodec::Frame(Read, Candidate, Scratch, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
