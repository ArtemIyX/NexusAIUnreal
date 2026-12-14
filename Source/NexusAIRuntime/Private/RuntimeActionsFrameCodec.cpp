#include "AIRuntime/RuntimeActionsProtocol.h"
#include "RuntimeActionsWire.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus MeasureActionsFrame(const FRuntimeActionsFrame& V, std::size_t& Out) noexcept
{
	if (RuntimeActionsWire::FrameAlias(RuntimeActionsWire::Bytes(Out), V)) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Check;
	Check.bMeasure = true;
	auto Copy = V;
	if (!RuntimeActionsWire::Frame(Check, Copy, {}, true)) { return ERuntimeStatus::InvalidConfiguration; }
	Out = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeActionsFrame(const FRuntimeActionsFrame& V, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (RuntimeActionsWire::FrameAlias(Bytes, V) || RuntimeActionsWire::FrameAlias(RuntimeActionsWire::Bytes(Out), V)
		|| RuntimeActionsWire::Overlap(Bytes, RuntimeActionsWire::Bytes(Out))) { return ERuntimeStatus::InvalidConfiguration; }
	std::size_t Count = 0;
	const auto Status = MeasureActionsFrame(V, Count);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (Bytes.size() < Count) { return ERuntimeStatus::CapacityExceeded; }
	RuntimeActionsWire::FArchive Write;
	Write.Destination = Bytes;
	auto Copy = V;
	RuntimeActionsWire::Frame(Write, Copy, {}, false);
	Out = Count;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeActionsFrame(std::span<const std::byte> Bytes, FRuntimeActionsFrameScratch Scratch, FRuntimeActionsFrame& Out) noexcept
{
	const auto A = std::as_bytes(Scratch.Machines), B = std::as_bytes(Scratch.Reservations), O = RuntimeActionsWire::Bytes(Out);
	if (Bytes.size() > ActionsMaxFrameBytes || RuntimeActionsWire::Overlap(Bytes, O) || RuntimeActionsWire::Overlap(Bytes, A)
		|| RuntimeActionsWire::Overlap(Bytes, B) || RuntimeActionsWire::Overlap(A, B)
		|| RuntimeActionsWire::Overlap(A, O) || RuntimeActionsWire::Overlap(B, O)) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Check;
	Check.Source = Bytes;
	Check.bRead = true;
	FRuntimeActionsFrame Candidate;
	if (!RuntimeActionsWire::Frame(Check, Candidate, Scratch, true) || Check.Position != Bytes.size()) { return ERuntimeStatus::InvalidConfiguration; }
	RuntimeActionsWire::FArchive Read;
	Read.Source = Bytes;
	Read.bRead = true;
	RuntimeActionsWire::Frame(Read, Candidate, Scratch, false);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
}
