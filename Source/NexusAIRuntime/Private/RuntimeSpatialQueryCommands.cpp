#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeInstanceState.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
void FRuntimeSpatialState::ReleasePin(FRuntimeSpatialPin& Pin, std::uint64_t Tick) noexcept
{
	if (Queries && Pin.Query != NoSpatialSlot && Pin.Query < Queries->Slots.size())
	{
		auto& Slot = Queries->Slots[Pin.Query];
		if (Slot.Pins != 0) { --Slot.Pins; }
		if (Slot.bReleased && Slot.Pins == 0) { Slot = {}; }
	}
	Pin = {};
	static_cast<void>(Tick);
}
void FRuntimeSpatialState::ProcessQueryCommand(FInstanceState& State, FStageContext& Context, std::size_t Index) noexcept
{
	if (!Queries) { return; }
	const auto& Request = Context.Requests()[Index];
	auto& Storage = Queries->Replies[Index]; Storage = {};
	auto& Reply = Storage.Value; Reply.Tick = Context.Tick();
	if (Request.ReplyCapacity < SpatialQueryReplyHeaderBytes) { return; }
	FSpatialQueryCommandView Command;
	if (DecodeSpatialQueryCommand(Request.Payload, Request.SnapshotBytes, Queries->Scratch, Command) != ERuntimeStatus::Ready
		|| (Command.Kind == ESpatialQueryCommand::Submit && (!Request.bHasSnapshot || Request.SnapshotSchema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::Input)))
		|| (Command.Kind == ESpatialQueryCommand::ProviderResult && !Command.Result.empty()
			&& (!Request.bHasSnapshot || Request.SnapshotSchema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult))))
	{
		Reply.Result.Status = ERuntimeStatus::InvalidConfiguration; return;
	}
	Reply.Kind = Command.Kind;
	const FProviderPeerKey Source{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
	if (Command.Kind == ESpatialQueryCommand::ProviderResult || Command.Kind == ESpatialQueryCommand::ProviderAck)
	{
		Reply.Result = AdmitQuery(Source, Command, Context.Tick(), Command.Kind == ESpatialQueryCommand::ProviderAck); return;
	}
	if (Command.Kind == ESpatialQueryCommand::ReadChunk || Command.Kind == ESpatialQueryCommand::ReleasePin)
	{
		auto* Pin = FindPin(Source, Command.Pin);
		if (!Pin || Pin->Query == NoSpatialSlot) { Reply.Result.Status = ERuntimeStatus::StaleSpatialPin; return; }
		if (Command.Kind == ESpatialQueryCommand::ReleasePin) { ReleasePin(*Pin, Context.Tick()); return; }
		const auto& Slot = Queries->Slots[Pin->Query];
		const auto Bytes = std::span{Slot.Artifact}.first(Slot.ArtifactBytes);
		if (Command.Offset > Bytes.size()) { Reply.Result.Status = ERuntimeStatus::InvalidConfiguration; return; }
		const auto Count = (std::min)({std::size_t(Command.Length), Bytes.size() - Command.Offset, std::size_t(Request.ReplyCapacity) - SpatialQueryReplyHeaderBytes});
		std::copy_n(Bytes.begin() + Command.Offset, Count, Storage.Chunk.begin());
		Reply.Pin = {Source, Pin->Ordinal}; Reply.TotalBytes = Slot.ArtifactBytes; Reply.Offset = Command.Offset; Reply.Chunk = std::span{Storage.Chunk}.first(Count); return;
	}
	if (Command.Kind == ESpatialQueryCommand::Submit)
	{
		FSpatialQueryHandle Handle;
		Reply.Result = Queries->Submit(*this, State, Source, Command.Query, Context.Tick(), Handle);
		if (Reply.Result.Status == ERuntimeStatus::Ready) { Reply.Query = Queries->Slots[Handle.Slot].Observation; }
		return;
	}
	const auto Slot = Queries->Find(Command.Incarnation, Source);
	if (Slot == NoSpatialSlot) { Reply.Result.Status = ERuntimeStatus::StaleSpatialQuery; return; }
	Reply.Query = Queries->Slots[Slot].Observation;
	if (Command.Kind == ESpatialQueryCommand::Cancel) { Queries->Cancel(Slot, Context.Tick()); }
	else if (Command.Kind == ESpatialQueryCommand::Release) { Queries->Release(Slot, Context.Tick()); }
}
ERuntimeStatus FRuntimeSpatialState::CompleteQueryCommands(FInstanceState& State, FStageContext& Context) noexcept
{
	static_cast<void>(State);
	for (std::size_t Index = 0; Index < Context.Requests().size(); ++Index)
	{
		const auto& Request = Context.Requests()[Index];
		if (Request.Schema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command)) { continue; }
		if (!Queries || Request.ReplyCapacity < SpatialQueryReplyHeaderBytes)
		{
			const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply), {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready) { return Status; } continue;
		}
		auto& Reply = Queries->Replies[Index].Value;
		if (Reply.Result.Status == ERuntimeStatus::Ready && (Reply.Kind == ESpatialQueryCommand::Read || Reply.Kind == ESpatialQueryCommand::PinResult))
		{
			FSpatialQueryCommandView Command;
			if (DecodeSpatialQueryCommand(Request.Payload, Request.SnapshotBytes, Queries->Scratch, Command) == ERuntimeStatus::Ready)
			{
				const FProviderPeerKey Source{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
				const auto IndexQuery = Queries->Find(Command.Incarnation, Source);
				if (IndexQuery == NoSpatialSlot) { Reply.Result.Status = ERuntimeStatus::StaleSpatialQuery; }
				else
				{
					auto& Slot = Queries->Slots[IndexQuery]; Reply.Query = Slot.Observation;
					if (Reply.Kind == ESpatialQueryCommand::PinResult)
					{
						if (Slot.ArtifactBytes == 0) { Reply.Result = {ERuntimeStatus::SpatialFailure, Slot.Observation.Status}; }
						else
						{
							FRuntimeSpatialPin* Free = nullptr;
							for (auto& Pin : Pins) { if (Pin.Ordinal == 0) { Free = &Pin; break; } }
							if (!Free) { Reply.Result = {ERuntimeStatus::CapacityExceeded, Spatial::ESpatialStatus::Capacity}; }
							else if (NextPin == UINT64_MAX) { Reply.Result.Status = ERuntimeStatus::GenerationExhausted; }
							else { Free->Source = Source; Free->Ordinal = NextPin++; Free->Query = IndexQuery; ++Slot.Pins; Reply.Pin = {Source, Free->Ordinal}; Reply.TotalBytes = Slot.ArtifactBytes; }
						}
					}
				}
			}
		}
		std::size_t Written = 0;
		const auto Encoded = EncodeSpatialQueryReply(Reply, WireBytes, Written);
		if (Encoded != ERuntimeStatus::Ready) { return Encoded; }
		const auto Completed = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply), std::span{WireBytes}.first(Written));
		if (Completed != ERuntimeStatus::Ready) { return Completed; }
	}
	return ERuntimeStatus::Ready;
}
}
