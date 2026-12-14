#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "RuntimeStimulusWire.h"
#include <algorithm>
#include <tuple>

namespace Nexus::AIRuntime
{
bool FRuntimeStimulusConfig::operator==(const FRuntimeStimulusConfig& O) const noexcept
{
	if (CategoryCount > Categories.size() || O.CategoryCount > O.Categories.size()) { return false; }
	if (std::tie(bEnabled, MaxSources, MaxEmittersPerSource, MaxEventsPerSource, MaxPayloadBytesPerSource,
		MaxAmbientKeysPerSource, MaxAmbientControlsPerSource, MaxFrameEvents, MaxFramePayloadBytes, MaxFrameAmbientControls,
		MaxOutputEvents, RecentInputs, RecentPayloadBytes, MaxInputAgeTicks, MaxFramePins, MaxPinsPerSource, PinLifetimeTicks,
		MaxFrameBytes, MaxReservedBytes, CategoryCount)
		!= std::tie(O.bEnabled, O.MaxSources, O.MaxEmittersPerSource, O.MaxEventsPerSource, O.MaxPayloadBytesPerSource,
		O.MaxAmbientKeysPerSource, O.MaxAmbientControlsPerSource, O.MaxFrameEvents, O.MaxFramePayloadBytes, O.MaxFrameAmbientControls,
		O.MaxOutputEvents, O.RecentInputs, O.RecentPayloadBytes, O.MaxInputAgeTicks, O.MaxFramePins, O.MaxPinsPerSource, O.PinLifetimeTicks,
		O.MaxFrameBytes, O.MaxReservedBytes, O.CategoryCount)) { return false; }
	for (std::size_t Index = 0; Index < CategoryCount; ++Index)
	{
		const auto& A = Categories[Index]; const auto& B = O.Categories[Index];
		if (std::tie(A.Id, A.Kind, A.AllowedFlags, A.RequiredFlags, A.Priority)
			!= std::tie(B.Id, B.Kind, B.AllowedFlags, B.RequiredFlags, B.Priority)) { return false; }
	}
	return true;
}
namespace StimulusProtocolDetail
{
FRuntimeStimulusAmbient StopValue(FRuntimeStimulusAmbient Value) noexcept
{
	Value.Position = {}; Value.Strength = 0; Value.Radius = 0; Value.RoomId = 0; return Value;
}
bool ValidCommand(const FStimulusCommandView& V) noexcept
{
	if (V.Kind > EStimulusCommand::ReadCounters) { return false; }
	switch (V.Kind)
	{
	case EStimulusCommand::Emit: return StimulusWire::ValidInput(V.Event);
	case EStimulusCommand::StartAmbient: return StimulusWire::ValidAmbient(V.Ambient);
	case EStimulusCommand::StopAmbient: return StimulusWire::ValidAmbient(StopValue(V.Ambient));
	case EStimulusCommand::ReplaceAmbient: return StimulusWire::ValidAmbient(StopValue(V.Ambient)) && StimulusWire::ValidAmbient(V.Replacement)
		&& V.Ambient.Id == V.Replacement.Id && V.Ambient.Generation <= V.Replacement.Generation
		&& V.Ambient.EmissionTick <= V.Replacement.EmissionTick;
	case EStimulusCommand::ReconcileAmbientSnapshot:
		if (V.SnapshotSequence == 0 || V.Desired.size() > 256) { return false; }
		for (std::size_t Index = 0; Index < V.Desired.size(); ++Index)
		{
			if (!StimulusWire::ValidAmbient(V.Desired[Index]) || (Index != 0 && V.Desired[Index - 1].Id >= V.Desired[Index].Id)) { return false; }
		}
		return true;
	case EStimulusCommand::ReadFrameChunk: return V.Pin.Ordinal != 0 && V.Length != 0 && V.Length <= StimulusFrameChunkBytes;
	case EStimulusCommand::ReleaseFrame: return V.Pin.Ordinal != 0;
	default: return true;
	}
}
std::size_t CommandBytes(EStimulusCommand Kind) noexcept
{
	switch (Kind)
	{
	case EStimulusCommand::Emit: return 7 + StimulusWire::EventBytes;
	case EStimulusCommand::StartAmbient:
	case EStimulusCommand::StopAmbient: return 7 + StimulusWire::AmbientBytes;
	case EStimulusCommand::ReplaceAmbient: return 7 + 2 * StimulusWire::AmbientBytes;
	case EStimulusCommand::ReconcileAmbientSnapshot: return 19;
	case EStimulusCommand::PinFrame: return 15;
	case EStimulusCommand::ReadFrameChunk: return 29;
	case EStimulusCommand::ReleaseFrame: return 23;
	default: return 7;
	}
}
}
ERuntimeStatus EncodeStimulusCommand(const FStimulusCommandView& V, std::span<std::byte> Payload,
	std::span<std::byte> Snapshot, std::size_t& OutPayload, std::size_t& OutSnapshot) noexcept
{
	if (!StimulusProtocolDetail::ValidCommand(V)) { return ERuntimeStatus::InvalidConfiguration; }
	const auto P = StimulusProtocolDetail::CommandBytes(V.Kind);
	const auto S = V.Kind == EStimulusCommand::Emit ? V.Event.Payload.size()
		: V.Kind == EStimulusCommand::ReconcileAmbientSnapshot ? V.Desired.size() * StimulusWire::AmbientBytes : 0;
	if (Payload.size() < P || Snapshot.size() < S) { return ERuntimeStatus::CapacityExceeded; }
	if (StimulusWire::Overlap(Payload.first(P), Snapshot.first(S)) || StimulusWire::Overlap(Payload.first(P), V.Event.Payload)
		|| StimulusWire::Overlap(Payload.first(P), std::as_bytes(V.Desired)) || StimulusWire::Overlap(Snapshot.first(S), V.Event.Payload) || StimulusWire::Overlap(Snapshot.first(S), std::as_bytes(V.Desired))) { return ERuntimeStatus::InvalidConfiguration; }
	StimulusWire::FWriter W{Payload}; W.Put(StimulusWire::CommandMagic, 4); W.Put(StimulusProtocolVersion, 2); W.Put(static_cast<std::uint8_t>(V.Kind), 1);
	switch (V.Kind)
	{
	case EStimulusCommand::Emit: StimulusWire::WriteInput(W, V.Event); { StimulusWire::FWriter SWriter{Snapshot}; SWriter.Raw(V.Event.Payload); } break;
	case EStimulusCommand::StartAmbient: StimulusWire::WriteAmbient(W, V.Ambient); break;
	case EStimulusCommand::StopAmbient: StimulusWire::WriteAmbient(W, StimulusProtocolDetail::StopValue(V.Ambient)); break;
	case EStimulusCommand::ReplaceAmbient: StimulusWire::WriteAmbient(W, StimulusProtocolDetail::StopValue(V.Ambient)); StimulusWire::WriteAmbient(W, V.Replacement); break;
	case EStimulusCommand::ReconcileAmbientSnapshot:
		W.Put(V.SnapshotSequence, 8); W.Put(V.Desired.size(), 4);
		{ StimulusWire::FWriter SW{Snapshot}; for (const auto& Value : V.Desired) { StimulusWire::WriteAmbient(SW, Value); } } break;
	case EStimulusCommand::PinFrame: W.Put(V.FrameTick, 8); break;
	case EStimulusCommand::ReadFrameChunk:
		W.Put(V.Pin.Ordinal, 8); W.Put(V.Pin.FrameTick, 8); W.Put(V.Offset, 4); W.Put(V.Length, 2); break;
	case EStimulusCommand::ReleaseFrame: W.Put(V.Pin.Ordinal, 8); W.Put(V.Pin.FrameTick, 8); break;
	default: break;
	}
	OutPayload = P; OutSnapshot = S; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeStimulusCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot,
	FStimulusCommandScratch Scratch, FStimulusCommandView& Out) noexcept
{
	StimulusWire::FReader R{Payload};
	if (R.Get(4) != StimulusWire::CommandMagic || R.Get(2) != StimulusProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FStimulusCommandView V; V.Kind = static_cast<EStimulusCommand>(R.Get(1));
	std::size_t Count = 0, PayloadCount = 0;
	switch (V.Kind)
	{
	case EStimulusCommand::Emit:
		V.Event = StimulusWire::ReadInput(R, PayloadCount);
		if (PayloadCount != Snapshot.size()) { return ERuntimeStatus::InvalidConfiguration; }
		V.Event.Payload = Snapshot; break;
	case EStimulusCommand::StartAmbient:
	case EStimulusCommand::StopAmbient: V.Ambient = StimulusWire::ReadAmbient(R); break;
	case EStimulusCommand::ReplaceAmbient: V.Ambient = StimulusWire::ReadAmbient(R); V.Replacement = StimulusWire::ReadAmbient(R); break;
	case EStimulusCommand::ReconcileAmbientSnapshot:
		V.SnapshotSequence = R.Get(8); Count = static_cast<std::size_t>(R.Get(4));
		if (Count > 256 || Snapshot.size() != Count * StimulusWire::AmbientBytes) { return ERuntimeStatus::InvalidConfiguration; } break;
	case EStimulusCommand::PinFrame: V.FrameTick = R.Get(8); break;
	case EStimulusCommand::ReadFrameChunk:
		V.Pin.Ordinal = R.Get(8); V.Pin.FrameTick = R.Get(8); V.Offset = static_cast<std::uint32_t>(R.Get(4)); V.Length = static_cast<std::uint16_t>(R.Get(2)); break;
	case EStimulusCommand::ReleaseFrame: V.Pin.Ordinal = R.Get(8); V.Pin.FrameTick = R.Get(8); break;
	case EStimulusCommand::ReadCounters: break;
	default: return ERuntimeStatus::InvalidConfiguration;
	}
	if (!R.Done() || (V.Kind != EStimulusCommand::Emit && V.Kind != EStimulusCommand::ReconcileAmbientSnapshot && !Snapshot.empty())) { return ERuntimeStatus::InvalidConfiguration; }
	if (V.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
	{
		StimulusWire::FReader SR{Snapshot}; std::uint64_t Previous = 0;
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			const auto Value = StimulusWire::ReadAmbient(SR);
			if (!StimulusWire::ValidAmbient(Value) || Value.Id <= Previous) { return ERuntimeStatus::InvalidConfiguration; }
			Previous = Value.Id;
		}
		if (!SR.Done() || V.SnapshotSequence == 0) { return ERuntimeStatus::InvalidConfiguration; }
		if (Scratch.Desired.size() < Count) { return ERuntimeStatus::CapacityExceeded; }
		if (StimulusWire::Overlap(Snapshot, std::as_bytes(Scratch.Desired.first(Count))) || StimulusWire::Overlap(Payload, std::as_bytes(Scratch.Desired.first(Count)))) { return ERuntimeStatus::InvalidConfiguration; }
	}
	else if (!StimulusProtocolDetail::ValidCommand(V)) { return ERuntimeStatus::InvalidConfiguration; }
	if (V.Kind == EStimulusCommand::StopAmbient || V.Kind == EStimulusCommand::ReplaceAmbient)
	{
		std::array<std::byte, StimulusWire::AmbientBytes> Canonical;
		StimulusWire::FWriter W{Canonical}; StimulusWire::WriteAmbient(W, StimulusProtocolDetail::StopValue(V.Ambient));
		if (!std::equal(Canonical.begin(), Canonical.end(), Payload.begin() + 7)) { return ERuntimeStatus::InvalidConfiguration; }
	}
	if (Count != 0)
	{
		StimulusWire::FReader SR{Snapshot};
		for (std::size_t Index = 0; Index < Count; ++Index) { Scratch.Desired[Index] = StimulusWire::ReadAmbient(SR); }
		V.Desired = Scratch.Desired.first(Count);
	}
	Out = V; return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeStimulusReply(const FStimulusCommandReply& V, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (V.Kind > EStimulusCommand::ReadCounters || V.Disposition > EStimulusDisposition::IdentityExhausted
		|| V.Chunk.size() > StimulusFrameChunkBytes || V.Offset > V.TotalBytes
		|| V.Chunk.size() > V.TotalBytes - V.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Need = StimulusWire::ReplyHeaderBytes + V.Chunk.size();
	if (Bytes.size() < Need) { return ERuntimeStatus::CapacityExceeded; }
	if (StimulusWire::Overlap(Bytes.first(Need), V.Chunk)) { return ERuntimeStatus::InvalidConfiguration; }
	StimulusWire::FWriter W{Bytes};
	W.Put(StimulusWire::ReplyMagic, 4); W.Put(StimulusProtocolVersion, 2); W.Put(static_cast<std::uint8_t>(V.Kind), 1); W.Put(static_cast<std::uint8_t>(V.Disposition), 1);
	W.Put(V.Tick, 8); W.Put(V.Pin.Ordinal, 8); W.Put(V.Pin.FrameTick, 8); StimulusWire::WriteCounters(W, V.Counters);
	W.Put(V.TotalBytes, 4); W.Put(V.Offset, 4); W.Put(V.Chunk.size(), 2); W.Put(V.bDesiredVisible ? 1 : 0, 1); W.Raw(V.Chunk);
	OutWritten = Need; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeStimulusReply(std::span<const std::byte> Bytes, FStimulusCommandReply& Out) noexcept
{
	StimulusWire::FReader R{Bytes};
	if (R.Get(4) != StimulusWire::ReplyMagic || R.Get(2) != StimulusProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FStimulusCommandReply V;
	V.Kind = static_cast<EStimulusCommand>(R.Get(1)); V.Disposition = static_cast<EStimulusDisposition>(R.Get(1)); V.Tick = R.Get(8);
	V.Pin.Ordinal = R.Get(8); V.Pin.FrameTick = R.Get(8); V.Counters = StimulusWire::ReadCounters(R);
	V.TotalBytes = static_cast<std::uint32_t>(R.Get(4)); V.Offset = static_cast<std::uint32_t>(R.Get(4));
	const auto Count = R.Get(2); const auto Visible = R.Get(1); V.bDesiredVisible = Visible != 0;
	V.Chunk = R.Raw(static_cast<std::size_t>(Count));
	if (!R.Done() || V.Kind > EStimulusCommand::ReadCounters || V.Disposition > EStimulusDisposition::IdentityExhausted
		|| Visible > 1 || Count > StimulusFrameChunkBytes || V.Offset > V.TotalBytes || Count > V.TotalBytes - V.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	Out = V; return ERuntimeStatus::Ready;
}
}
