#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "RuntimeBlackboardWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeBlackboardProtocol
{
template <class T, class F>
ERuntimeStatus Encode(const T& V, std::span<std::byte> Bytes, std::size_t& Out, std::size_t Fixed, std::span<const std::byte> A,
					  std::span<const std::byte> B, F Visit) noexcept
{
	using namespace RuntimeBlackboardWire;
	if (Overlap(Bytes, RuntimeBlackboardWire::Bytes(V)) || Overlap(Bytes, RuntimeBlackboardWire::Bytes(Out)) || Overlap(Bytes, A) ||
		Overlap(Bytes, B) || Overlap(RuntimeBlackboardWire::Bytes(Out), RuntimeBlackboardWire::Bytes(V)) ||
		Overlap(RuntimeBlackboardWire::Bytes(Out), A) || Overlap(RuntimeBlackboardWire::Bytes(Out), B))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FArchive W;
	W.bMeasure = true;
	auto Copy = V;
	if (!Visit(W, Copy, true) || W.Position != Fixed)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < Fixed)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	W = {};
	W.Destination = Bytes;
	Copy = V;
	Visit(W, Copy, false);
	Out = Fixed;
	return ERuntimeStatus::Ready;
}
template <class T, class F>
ERuntimeStatus Decode(std::span<const std::byte> Bytes, T& Out, std::size_t Fixed, std::span<std::byte> A, std::span<std::byte> B,
					  F Visit) noexcept
{
	using namespace RuntimeBlackboardWire;
	if (Bytes.size() != Fixed || Overlap(Bytes, RuntimeBlackboardWire::Bytes(Out)) || Overlap(Bytes, A) || Overlap(Bytes, B) ||
		Overlap(A, B) || Overlap(A, RuntimeBlackboardWire::Bytes(Out)) || Overlap(B, RuntimeBlackboardWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FArchive W;
	W.Source = Bytes;
	W.bRead = true;
	T Candidate;
	if (!Visit(W, Candidate, true) || W.Position != Fixed)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	W = {};
	W.Source = Bytes;
	W.bRead = true;
	Candidate = {};
	Visit(W, Candidate, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace RuntimeBlackboardProtocol
ERuntimeStatus EncodeBlackboardCommand(const FRuntimeBlackboardCommand& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeBlackboardProtocol::Encode(V, Bytes, Out, BlackboardCommandBytes, std::as_bytes(V.Writers), std::as_bytes(V.Writes),
											 [](auto& W, auto& X, bool Validate)
											 { return RuntimeBlackboardWire::Command(W, X, {}, Validate); });
}
ERuntimeStatus DecodeBlackboardCommand(std::span<const std::byte> Bytes, FRuntimeBlackboardCommandScratch Scratch,
									   FRuntimeBlackboardCommand& Out) noexcept
{
	return RuntimeBlackboardProtocol::Decode(Bytes, Out, BlackboardCommandBytes, std::as_writable_bytes(Scratch.Writers),
											 std::as_writable_bytes(Scratch.Writes), [Scratch](auto& W, auto& X, bool Validate)
											 { return RuntimeBlackboardWire::Command(W, X, Scratch, Validate); });
}
ERuntimeStatus EncodeBlackboardReply(const FRuntimeBlackboardReply& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	return RuntimeBlackboardProtocol::Encode(V, Bytes, Out, BlackboardReplyBytes, std::as_bytes(V.Values), {},
											 [](auto& W, auto& X, bool Validate)
											 { return RuntimeBlackboardWire::Reply(W, X, {}, Validate); });
}
ERuntimeStatus DecodeBlackboardReply(std::span<const std::byte> Bytes, std::span<FRuntimeBoardFieldValue> Scratch,
									 FRuntimeBlackboardReply& Out) noexcept
{
	return RuntimeBlackboardProtocol::Decode(Bytes, Out, BlackboardReplyBytes, std::as_writable_bytes(Scratch), {},
											 [Scratch](auto& W, auto& X, bool Validate)
											 { return RuntimeBlackboardWire::Reply(W, X, Scratch, Validate); });
}
} // namespace Nexus::AIRuntime
