#include "AIRuntime/RuntimeActionsProtocol.h"
#include "RuntimeActionsWire.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus EncodeActionsCommand(const FRuntimeActionCommand& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(V))
		|| RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(Out))
		|| RuntimeActionsWire::Overlap(RuntimeActionsWire::Bytes(V), RuntimeActionsWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeActionsWire::FArchive Check;
	Check.bMeasure = true;
	auto Copy = V;
	Check.Command(Copy);
	if (!Check.bGood) { return ERuntimeStatus::InvalidConfiguration; }
	if (Bytes.size() < ActionsCommandBytes) { return ERuntimeStatus::CapacityExceeded; }
	RuntimeActionsWire::FArchive Write;
	Write.Destination = Bytes;
	Write.Command(Copy);
	Out = ActionsCommandBytes;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeActionsCommand(std::span<const std::byte> Bytes, FRuntimeActionCommand& Out) noexcept
{
	if (Bytes.size() != ActionsCommandBytes || RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(Out)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	RuntimeActionsWire::FArchive Read;
	Read.Source = Bytes;
	Read.bRead = true;
	FRuntimeActionCommand Candidate;
	Read.Command(Candidate);
	if (!Read.bGood) { return ERuntimeStatus::InvalidConfiguration; }
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeActionsReply(const FRuntimeActionReply& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (RuntimeActionsWire::ReplyAlias(Bytes, V) || RuntimeActionsWire::ReplyAlias(RuntimeActionsWire::Bytes(Out), V)
		|| RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(Out))) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Check;
	Check.bMeasure = true;
	auto Copy = V;
	if (!RuntimeActionsWire::Reply(Check, Copy, {}, true))
	{
		return Check.bCapacity ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < ActionsReplyBytes) { return ERuntimeStatus::CapacityExceeded; }
	RuntimeActionsWire::FArchive Write;
	Write.Destination = Bytes;
	RuntimeActionsWire::Reply(Write, Copy, {}, false);
	Out = ActionsReplyBytes;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeActionsReply(std::span<const std::byte> Bytes, FRuntimeActionReplyScratch Scratch, FRuntimeActionReply& Out) noexcept
{
	const auto A = std::as_bytes(Scratch.Intentions), B = std::as_bytes(Scratch.Reservations), O = RuntimeActionsWire::Bytes(Out);
	if (Bytes.size() != ActionsReplyBytes || RuntimeActionsWire::Overlap(Bytes, O) || RuntimeActionsWire::Overlap(Bytes, A)
		|| RuntimeActionsWire::Overlap(Bytes, B) || RuntimeActionsWire::Overlap(A, B)
		|| RuntimeActionsWire::Overlap(A, O) || RuntimeActionsWire::Overlap(B, O)) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Check;
	Check.Source = Bytes;
	Check.bRead = true;
	FRuntimeActionReply Candidate;
	if (!RuntimeActionsWire::Reply(Check, Candidate, Scratch, true)) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Read;
	Read.Source = Bytes;
	Read.bRead = true;
	RuntimeActionsWire::Reply(Read, Candidate, Scratch, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
