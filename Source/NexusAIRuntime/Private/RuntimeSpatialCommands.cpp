#include "AIRuntime/RuntimeSpatial.h"
#include "RuntimeSpatialState.h"
#include "RuntimeInstanceState.h"
#include "RuntimeSpatialWire.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
FRuntimeSpatialPin* FRuntimeSpatialState::FindPin(FProviderPeerKey Source, std::uint64_t Ordinal) noexcept
{
	for (auto& Pin : Pins) { if (Pin.Ordinal == Ordinal && Ordinal != 0 && Pin.Source == Source) { return &Pin; } }
	return nullptr;
}
FSpatialServiceResult FRuntimeSpatialState::Pin(std::uint32_t Index, const FSpatialCommandView& Command,
	FProviderPeerKey Source, FSpatialPublicationPin& Out) noexcept
{
	const auto& Tile = Tiles[Index];
	if (Command.Revision != Tile.Observation.Requested) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision}; }
	const bool Cover = Command.Publication == ESpatialPublication::Cover;
	if (Cover ? (!Tile.Cover || Tile.Cover->GetRevision() != Command.Revision) : (!Tile.Terrain || Tile.Terrain->GetSource() != Command.Revision))
	{
		return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::Unavailable};
	}
	FRuntimeSpatialPin* Free = nullptr;
	for (auto& Pin : Pins) { if (Pin.Ordinal == 0) { Free = &Pin; break; } }
	if (!Free) { return {ERuntimeStatus::CapacityExceeded, Spatial::ESpatialStatus::Capacity}; }
	if (NextPin == UINT64_MAX) { return {ERuntimeStatus::GenerationExhausted}; }
	Free->Source = Source; Free->Tile = Tile.Observation.Key; Free->Incarnation = Tile.Observation.Incarnation; Free->Ordinal = NextPin++;
	if (Cover) { Free->Cover = Tile.Cover; } else { Free->Terrain = Tile.Terrain; }
	Out = {Source, Free->Ordinal};
	return {};
}
ERuntimeStatus FRuntimeSpatialState::Execute(FInstanceState& State, FStageContext& Context) noexcept
{
	Frame = {};
	Frame.Tick = Context.Tick();
	Diagnostics = {};
	const auto Requests = Context.Requests();
	for (std::size_t Index = 0; Index < Requests.size(); ++Index)
	{
		const auto& Request = Requests[Index];
		if (Request.Schema == static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command)) { ProcessQueryCommand(State, Context, Index); continue; }
		auto& Storage = Replies[Index];
		Storage = {};
		auto& Reply = Storage.Value;
		Reply.Tick = Context.Tick();
		if (Request.ReplyCapacity < SpatialWire::ReplyHeaderBytes) { continue; }
		FSpatialCommandView Command;
		if (Request.Schema != static_cast<std::uint32_t>(ESpatialWireSchema::Command)
			|| DecodeSpatialCommand(Request.Payload, Request.SnapshotBytes, Scratch, Command) != ERuntimeStatus::Ready
			|| (Command.Kind == ESpatialCommand::QueueTerrain && (!Request.bHasSnapshot || Request.SnapshotSchema != static_cast<std::uint32_t>(ESpatialWireSchema::Terrain))))
		{
			Reply.Result.Status = ERuntimeStatus::InvalidConfiguration;
			continue;
		}
		Reply.Kind = Command.Kind;
		const FProviderPeerKey Source{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
		if (Command.Kind == ESpatialCommand::ProviderResult || Command.Kind == ESpatialCommand::ProviderAck)
		{
			Reply.Result = Admit(Source, Command, Context.Tick(), Command.Kind == ESpatialCommand::ProviderAck);
			continue;
		}
		if (Command.Kind == ESpatialCommand::ActivateProvider)
		{
			const auto Link = FindProvider(Command.Provider);
			if (Link == NoSpatialSlot || Links[Link].Descriptor.Peer != Source) { Reply.Result.Status = ERuntimeStatus::StaleSpatialProvider; }
			else { Reply.Result = Activate(Link, Command.bActivate, Command.bReplace, Context.Tick()); }
			continue;
		}
		if (Command.Kind == ESpatialCommand::ReadChunk || Command.Kind == ESpatialCommand::Release)
		{
			auto* Pin = FindPin(Source, Command.Pin);
			if (!Pin) { Reply.Result.Status = ERuntimeStatus::StaleSpatialPin; continue; }
			if (Command.Kind == ESpatialCommand::Release) { ReleasePin(*Pin, Context.Tick()); continue; }
			const auto Bytes = Pin->Query != NoSpatialSlot && Queries ? std::span<const std::byte>{Queries->Slots[Pin->Query].Artifact}.first(Queries->Slots[Pin->Query].ArtifactBytes) : Pin->Bytes();
			if (Command.Offset > Bytes.size()) { Reply.Result.Status = ERuntimeStatus::InvalidConfiguration; continue; }
			const auto Count = (std::min)({std::size_t(Command.Length), Bytes.size() - Command.Offset,
				std::size_t(Request.ReplyCapacity) - SpatialWire::ReplyHeaderBytes});
			std::copy_n(Bytes.begin() + Command.Offset, Count, Storage.Chunk.begin());
			Reply.Pin = {Source, Pin->Ordinal}; Reply.TotalBytes = static_cast<std::uint32_t>(Bytes.size()); Reply.Offset = Command.Offset;
			Reply.Chunk = std::span{Storage.Chunk}.first(Count);
			continue;
		}
		if (Command.Kind == ESpatialCommand::Register)
		{
			FSpatialTileHandle Handle;
			Reply.Result = Register(State, {Command.Revision, Command.Providers}, Source, Handle);
			if (Reply.Result.Status == ERuntimeStatus::Ready) { Reply.Tile = Tiles[Handle.Slot].Observation; }
			continue;
		}
		const auto Tile = Find(Command.Tile, Command.Incarnation, Source);
		if (Tile == NoSpatialSlot) { Reply.Result.Status = ERuntimeStatus::StaleSpatialTile; continue; }
		Reply.Tile = Tiles[Tile].Observation;
		switch (Command.Kind)
		{
			case ESpatialCommand::RequestRevision: Reply.Result = this->Request(Tile, Command.Revision, Command.Providers, Context.Tick()); break;
			case ESpatialCommand::QueueTerrain: Reply.Result = QueueTerrain(Tile, Command.Revision, Command.Grid, Command.Samples); break;
			case ESpatialCommand::Retire: Retire(Tile, Context.Tick()); break;
			case ESpatialCommand::Pin:
			case ESpatialCommand::ReadTile: Storage.Pin = Command.Incarnation; break;
			default: break;
		}
	}
	Consume(Context.Tick());
	Advance(Context.Tick());
	AdmitCovers(Context.Tick());
	if (Queries)
	{
		const auto& Budget = Queries->Config;
		if (Queries->Work.PlanTick(Context.Tick(), {Budget.AdmissionsPerStep, Budget.NavigationSearchesPerStep, Budget.RaysPerStep, Budget.ProjectionsPerStep}) != Spatial::ESpatialStatus::Ready) { return ERuntimeStatus::SpatialFailure; }
		Queries->Collect(Context.Tick());
	}
	DispatchWork(Context.Tick());
	CountFrame(Context.Tick());
	for (std::size_t Index = 0; Index < Requests.size(); ++Index)
	{
		const auto& Request = Requests[Index];
		if (Request.Schema == static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command)) { continue; }
		auto& Reply = Replies[Index].Value;
		if (Request.ReplyCapacity < SpatialWire::ReplyHeaderBytes)
		{
			const auto Status = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(ESpatialWireSchema::Reply), {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready) { return Status; }
			continue;
		}
		if (Reply.Result.Status == ERuntimeStatus::Ready && (Reply.Kind == ESpatialCommand::ReadTile || Reply.Kind == ESpatialCommand::Pin))
		{
			FSpatialCommandView Command;
			if (DecodeSpatialCommand(Request.Payload, Request.SnapshotBytes, Scratch, Command) == ERuntimeStatus::Ready)
			{
				const FProviderPeerKey Source{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
				const auto Tile = Find(Command.Tile, Command.Incarnation, Source);
				if (Tile == NoSpatialSlot) { Reply.Result.Status = ERuntimeStatus::StaleSpatialTile; }
				else
				{
					Reply.Tile = Tiles[Tile].Observation;
					if (Reply.Kind == ESpatialCommand::Pin) { Reply.Result = Pin(Tile, Command, Source, Reply.Pin); }
				}
			}
		}
		std::size_t Written = 0;
		const auto Encoded = EncodeSpatialReply(Reply, WireBytes, Written);
		if (Encoded != ERuntimeStatus::Ready) { return Encoded; }
		const auto Completed = Context.CompleteRequest(Request.Key, static_cast<std::uint32_t>(ESpatialWireSchema::Reply), std::span{WireBytes}.first(Written));
		if (Completed != ERuntimeStatus::Ready) { return Completed; }
	}
	const auto QueriesCompleted = CompleteQueryCommands(State, Context);
	if (QueriesCompleted != ERuntimeStatus::Ready) { return QueriesCompleted; }
	std::size_t Written = 0;
	if (EncodeSpatialFrame(Frame, WireBytes, Written) != ERuntimeStatus::Ready) { return ERuntimeStatus::CapacityExceeded; }
	if (bDispatchMismatch) { return ERuntimeStatus::SpatialFailure; }
	return Context.Publish(std::span{WireBytes}.first(Written));
}
ERuntimeStatus FSpatialAdapterStage::Execute(FStageContext& Context) noexcept
{
	auto& SpatialState = *Context.State.Spatial;
	const auto Status = SpatialState.Execute(Context.State, Context);
	SpatialState.Diagnostics.Tick = Context.Tick();
	SpatialState.Diagnostics.Frame = SpatialState.Frame;
	if (SpatialState.Queries) { SpatialState.Diagnostics.Queries = SpatialState.Queries->Work.GetTickStats(); }
	return Status;
}
}
