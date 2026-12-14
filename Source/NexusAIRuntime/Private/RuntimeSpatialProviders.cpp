#include "AIRuntime/RuntimeSpatial.h"
#include "RuntimeSpatialState.h"
#include "RuntimeSpatialWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialProviderRevision.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
namespace
{
constexpr auto ProjectionCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection);
constexpr auto RayCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays);
Spatial::ESpatialStatus Domain(EProviderStatus Status) noexcept
{
	switch (Status)
	{
		case EProviderStatus::Ready: return Spatial::ESpatialStatus::Ready;
		case EProviderStatus::Empty: return Spatial::ESpatialStatus::Empty;
		case EProviderStatus::Unavailable:
		case EProviderStatus::Unsupported: return Spatial::ESpatialStatus::Unavailable;
		case EProviderStatus::StaleRevision: return Spatial::ESpatialStatus::StaleRevision;
		case EProviderStatus::Cancelled:
		case EProviderStatus::Replaced:
		case EProviderStatus::Stopped: return Spatial::ESpatialStatus::Cancelled;
		default: return Spatial::ESpatialStatus::Failed;
	}
}
bool Outcome(EProviderStatus Status) noexcept
{
	return Status == EProviderStatus::Ready || Status == EProviderStatus::Empty || Status == EProviderStatus::Failed
		|| Status == EProviderStatus::Unavailable || Status == EProviderStatus::Unsupported || Status == EProviderStatus::StaleRevision;
}
bool ReadResult(const FRuntimeSpatialCredit& Credit, std::span<const std::byte> Bytes,
	Spatial::FSpatialNavLocation& Location, std::span<Spatial::FSpatialRayHit> Hits) noexcept
{
	SpatialWire::FReader R{Bytes};
	if (Credit.Capability == ProjectionCapability)
	{
		Location.Position = R.Point(); Location.Polygon = R.Get(8);
		return R.Done() && Location.Polygon != 0;
	}
	const auto Count = R.Get(2);
	if (Count != Credit.Elements || Count > Hits.size()) { return false; }
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		auto& Hit = Hits[Index];
		Hit.Position = R.Point(); Hit.Normal = R.Point(); Hit.Distance = R.Real();
		Hit.Obstacle = R.Get(8); Hit.Material = R.Get(8); Hit.bIsBlocking = R.Boolean();
		if (Hit.Distance < 0) { return false; }
	}
	return R.Done();
}
}
void FRuntimeSpatialState::CancelTile(std::uint32_t Index, std::uint64_t Tick) noexcept
{
	auto& Tile = Tiles[Index];
	for (auto& Credit : Credits)
	{
		if (!Credit.bUsed || Credit.Tile != Index || Credit.TileIncarnation != Tile.Observation.Incarnation) { continue; }
		if (Credit.bTicket)
		{
			static_cast<void>(Ledger.RequestCancel(Credit.Ticket, Tick));
			FProviderResult Result;
			static_cast<void>(Ledger.Poll(Credit.Ticket, ResultBytes, Result));
			Credit.bTicket = false;
		}
		if (Credit.bHeld) { Credit.bTombstone = true; }
		else { Credit = {}; }
	}
	Tile.Work.Cancel(); Tile.WorkSource = {}; Tile.bInFlight = false; Tile.Observation.bCoverBusy = false;
}
FSpatialServiceResult FRuntimeSpatialState::Activate(std::uint32_t Index, bool bActive, bool bReplace, std::uint64_t Tick) noexcept
{
	auto& Link = Links[Index];
	if (Link.bClosed) { return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::Unavailable, EProviderStatus::Unavailable}; }
	if (Link.bActive && bActive && !bReplace) { return {}; }
	FProviderBinding Candidate;
	const auto Status = bActive ? (Link.bActive ? Ledger.Replace(Link.Binding, Link.Descriptor, {}, Candidate)
		: Ledger.Bind(Link.Descriptor, {}, Candidate)) : Link.bActive ? Ledger.RemoveBinding(Link.Binding) : EProviderStatus::Ready;
	if (Status != EProviderStatus::Ready) { return {ERuntimeStatus::SpatialFailure, Domain(Status), Status}; }
	if (Queries)
	{
		for (std::uint32_t QueryIndex = 0; QueryIndex < Queries->Slots.size(); ++QueryIndex)
		{
			auto& Slot = Queries->Slots[QueryIndex];
			if (Slot.bUsed && Slot.Observation.Status == Spatial::ESpatialStatus::Pending && (Slot.Providers.Projection == Link.Descriptor.Id
				|| Slot.Providers.Navigation == Link.Descriptor.Id || Slot.Providers.Rays == Link.Descriptor.Id))
			{
				Queries->Cancel(QueryIndex, Tick); Slot.Observation.Status = bReplace ? Spatial::ESpatialStatus::StaleRevision : Spatial::ESpatialStatus::Unavailable;
			}
		}
	}
	Link.bActive = bActive;
	if (bActive) { Link.Binding = Candidate; }
	for (std::uint32_t Tile = 0; Tile < Tiles.size(); ++Tile)
	{
		if (Tiles[Tile].bUsed && (Tiles[Tile].Observation.Providers.ProjectionProvider == Link.Descriptor.Id
			|| Tiles[Tile].Observation.Providers.SolidRayProvider == Link.Descriptor.Id))
		{
			CancelTile(Tile, Tick);
			Tiles[Tile].Observation.CoverStatus = Spatial::ESpatialStatus::Unavailable;
			Tiles[Tile].Observation.bCoverQueued = false;
		}
	}
	return {};
}
void FRuntimeSpatialState::ClosePeer(FProviderPeerKey Peer, std::uint64_t Tick) noexcept
{
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index)
	{
		if (Tiles[Index].bUsed && Tiles[Index].Owner == Peer) { Retire(Index, Tick); }
	}
	if (Queries) { Queries->ClosePeer(Peer, Tick); }
	for (auto& Pin : Pins) { if (Pin.Ordinal != 0 && Pin.Source == Peer) { ReleasePin(Pin, Tick); } }
	for (std::uint32_t Index = 0; Index < Links.size(); ++Index)
	{
		auto& Link = Links[Index];
		if (!Link.bUsed || Link.Descriptor.Peer != Peer || Link.bClosed) { continue; }
		static_cast<void>(Activate(Index, false, false, Tick));
		Link.bClosed = true; Link.Outbound = {}; Link.LargeOutbound = {};
		for (auto& Credit : Credits)
		{
			if (!Credit.bUsed || Credit.Link != Index) { continue; }
			if (Credit.bTicket)
			{
				FProviderResult Result;
				static_cast<void>(Ledger.Poll(Credit.Ticket, ResultBytes, Result));
			}
			Credit = {};
		}
	}
}
FSpatialServiceResult FRuntimeSpatialState::Admit(FProviderPeerKey Peer, const FSpatialCommandView& Command, std::uint64_t Tick, bool bAck) noexcept
{
	FRuntimeSpatialCredit* Credit = nullptr;
	for (auto& Item : Credits) { if (Item.bUsed && Item.Key == Command.ProviderKey) { Credit = &Item; break; } }
	if (!Credit) { ++Frame.StaleResults; return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision, EProviderStatus::StaleTicket}; }
	const auto& Link = Links[Credit->Link];
	if (Credit->Peer != Peer || Credit->Capability != Command.Capability || Command.ProviderSchema != Link.Descriptor.ResultSchema
		|| Credit->Revision != Command.Revision || (bAck && (!Credit->bHeld || !Command.Result.empty())))
	{
		++Frame.StaleResults;
		return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision, EProviderStatus::Invalid};
	}
	Spatial::FSpatialNavLocation Location;
	if (!bAck && (!Outcome(Command.Outcome) || (Command.Outcome == EProviderStatus::Ready
		? !ReadResult(*Credit, Command.Result, Location, HitScratch) : !Command.Result.empty())))
	{
		return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::InvalidInput, EProviderStatus::Invalid};
	}
	if (bAck)
	{
		Credit->bHeld = false;
		if (Credit->bTombstone || !Credit->bTicket) { *Credit = {}; }
		return {};
	}
	if (Credit->bTombstone || !Credit->bTicket)
	{
		*Credit = {};
		return {};
	}
	std::array<std::byte, 40> Revision;
	static_cast<void>(Spatial::FSpatialProviderRevisionCodec::Encode(Command.Revision, Revision));
	const auto Status = Ledger.AdmitResult(Tick, Peer, Command.ProviderKey, Command.Capability, Command.ProviderSchema, Revision, Command.Outcome, Command.Result);
	if (Status != EProviderStatus::Ready && Status != EProviderStatus::Expired)
	{
		return {ERuntimeStatus::SpatialFailure, Domain(Status), Status};
	}
	Credit->bHeld = false;
	return {};
}
void FRuntimeSpatialState::Consume(std::uint64_t Tick) noexcept
{
	if (Queries)
	{
		for (auto& Credit : Credits)
		{
			if (Credit.bUsed && Credit.bQuery && Credit.bTicket && !Queries->Work.IsDispatchPending(Credit.QueryToken)) { static_cast<void>(Ledger.RequestCancel(Credit.Ticket, Tick)); }
		}
	}
	static_cast<void>(Ledger.Tick(Tick));
	for (auto& Credit : Credits)
	{
		if (!Credit.bUsed || !Credit.bTicket) { continue; }
		FProviderResult Result;
		const auto Polled = Ledger.Poll(Credit.Ticket, ResultBytes, Result);
		if (Polled == EProviderStatus::Pending) { continue; }
		if (Polled != EProviderStatus::Ready) { ++Frame.StaleResults; continue; }
		Credit.bTicket = false;
		if (Credit.bQuery)
		{
			ConsumeQuery(Credit, Result, Tick);
			if (Credit.bHeld) { Credit.bTombstone = true; } else { Credit = {}; }
			continue;
		}
		const bool Current = Credit.Tile < Tiles.size() && Tiles[Credit.Tile].bUsed
			&& Tiles[Credit.Tile].Observation.Incarnation == Credit.TileIncarnation
			&& Tiles[Credit.Tile].Observation.Requested == Credit.Revision;
		if (Current)
		{
			auto& Tile = Tiles[Credit.Tile];
			Tile.bInFlight = false;
			Tile.Observation.LastProviderStatus = Result.Outcome;
			Spatial::FSpatialNavLocation Location;
			const auto Bytes = std::span{ResultBytes}.first(Result.ResultBytes);
			if (Result.Outcome == EProviderStatus::Ready && !ReadResult(Credit, Bytes, Location, HitScratch))
			{
				Tile.Work.Cancel(); Tile.WorkSource = {}; Tile.Observation.CoverStatus = Spatial::ESpatialStatus::Failed;
				Tile.Observation.bCoverBusy = false;
			}
			else if (Credit.Capability == ProjectionCapability)
			{
				static_cast<void>(Tile.Work.AcceptProjectionResult(Credit.WorkToken, Credit.Revision, Domain(Result.Outcome), Location));
			}
			else
			{
				if (Result.Outcome == EProviderStatus::Empty)
				{
					std::fill_n(HitScratch.begin(), Credit.Elements, Spatial::FSpatialRayHit{});
				}
				static_cast<void>(Tile.Work.AcceptRayResults(Credit.WorkToken, Credit.Revision,
					Result.Outcome == EProviderStatus::Empty ? Spatial::ESpatialStatus::Ready : Domain(Result.Outcome),
					Result.Outcome == EProviderStatus::Ready || Result.Outcome == EProviderStatus::Empty
						? std::span{HitScratch}.first(Credit.Elements) : std::span<const Spatial::FSpatialRayHit>{}));
			}
		}
		if (Credit.bHeld) { Credit.bTombstone = true; }
		else { Credit = {}; }
	}
}
bool FRuntimeSpatialState::Dispatch(std::uint32_t TileIndex, std::uint32_t LinkIndex, std::uint64_t Capability,
	std::uint32_t Budget, std::uint64_t Tick, std::uint32_t& OutElements) noexcept
{
	auto& Tile = Tiles[TileIndex]; auto& Link = Links[LinkIndex];
	if (!Link.bActive || Link.bClosed || Tile.bInFlight || !Tile.WorkSource) { return false; }
	if (Mode != EMode::Manual && DispatchCount >= Dispatches.size()) { ++Frame.DispatchFailures; return false; }
	FRuntimeSpatialCredit* Credit = nullptr;
	std::uint32_t Held = 0;
	for (std::uint32_t Offset = 0; Offset < Config.LogicalCreditsPerLink; ++Offset)
	{
		auto& Item = Credits[LinkIndex * Config.LogicalCreditsPerLink + Offset];
		if (Item.bUsed && Item.bHeld) { ++Held; }
		if (!Item.bUsed && !Credit) { Credit = &Item; }
	}
	if (!Credit || Held >= Config.LogicalCreditsPerLink) { return false; }
	Spatial::FSpatialCoverProjectionWork Projection;
	Spatial::FSpatialCoverRayWork Rays;
	std::uint32_t Elements = 1;
	if (Capability == ProjectionCapability)
	{
		if (Tile.Work.GetNextProjection(Projection) != Spatial::ESpatialStatus::Ready) { return false; }
	}
	else
	{
		if (Tile.Work.GetNextRayBatch((std::min)(Budget, Config.RaysPerDispatch), Rays) != Spatial::ESpatialStatus::Ready) { return false; }
		Elements = static_cast<std::uint32_t>(Rays.Rays.size());
	}
	if (Link.bLarge)
	{
		FSpatialLargeProviderRequest Body;
		Body.Kind = Capability == ProjectionCapability ? ESpatialProviderWork::CoverProjection : ESpatialProviderWork::CoverRays;
		Body.Capability = Capability; Body.Revision = Tile.Observation.Requested; Body.ExpiryTick = UINT64_MAX;
		Body.Origin.Position = Projection.Projection.Position; Body.ProjectionDistance = Projection.Projection.MaxDistance;
		if (Capability != ProjectionCapability) { Body.Rays = Rays.Rays; Body.ProjectionDistance = 1; }
		if (!PublishLarge(LinkIndex, Body, Tile.WorkSource, *Credit, Tick)) { return false; }
		Credit->WorkToken = Capability == ProjectionCapability ? Projection.Token : Rays.Token;
		Credit->Tile = TileIndex; Credit->TileIncarnation = Tile.Observation.Incarnation; Tile.bInFlight = true;
		OutElements = Elements; return true;
	}
	std::array<std::byte, 1536> Input;
	SpatialWire::FWriter W{Input};
	if (Capability == ProjectionCapability) { W.Point(Projection.Projection.Position); W.Real(Projection.Projection.MaxDistance); }
	else { for (const auto& Ray : Rays.Rays) { W.Point(Ray.Start); W.Point(Ray.End); } }
	FProviderReservation Reservation; FProviderDispatchView View;
	const auto Reserved = Ledger.Reserve(Link.Binding, Tick, {Capability, Link.Descriptor.RequestSchema, 0,
		std::span{Input}.first(W.Offset), Tile.WorkSource.GetContext()}, Reservation, View);
	if (Reserved != EProviderStatus::Ready) { return false; }
	FSpatialProviderRequest Message;
	Message.Key = View.Key; Message.Capability = Capability; Message.Schema = View.Schema; Message.ExpiryTick = View.ExpiryTick;
	Message.Revision = Tile.Observation.Requested; Message.Projection = Projection.Projection; Message.Rays = Rays.Rays;
	std::size_t Written = 0;
	if (!View.Data.empty() || EncodeSpatialProviderRequest(Message, WireBytes, Written) != ERuntimeStatus::Ready)
	{
		static_cast<void>(Ledger.Abort(Reservation)); ++Frame.DispatchFailures; return false;
	}
	if (Mode != EMode::Manual && Written > DispatchBytes.size() - DispatchBytesUsed) { static_cast<void>(Ledger.Abort(Reservation)); ++Frame.DispatchFailures; return false; }
	const FSpatialDispatchRecord Record{Tick, View.Key, Capability, static_cast<std::uint32_t>(Written), Elements};
	if (Mode == EMode::Replay)
	{
		if (DispatchCount >= ExpectedCount || ExpectedDispatches[DispatchCount] != Record
			|| !std::equal(WireBytes.begin(), WireBytes.begin() + Written, ExpectedBytes.begin() + ExpectedOffsets[DispatchCount]))
		{
			static_cast<void>(Ledger.Abort(Reservation)); bDispatchMismatch = true; ++Frame.DispatchFailures; return false;
		}
	}
	else if (Link.Outbound.TrySend(static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest), std::span{WireBytes}.first(Written)) != AITransport::ETransportStatus::Success)
	{
		static_cast<void>(Ledger.Abort(Reservation)); ++Frame.DispatchFailures; bDispatchMismatch = true; return false;
	}
	FProviderTicket Ticket;
	if (Ledger.Commit(Reservation, Ticket) != EProviderStatus::Ready) { ++Frame.DispatchFailures; bDispatchMismatch = true; return false; }
	Credit->Key = View.Key; Credit->Peer = Link.Descriptor.Peer; Credit->Revision = Tile.Observation.Requested;
	Credit->WorkToken = Capability == ProjectionCapability ? Projection.Token : Rays.Token;
	Credit->Ticket = Ticket; Credit->Context = Tile.WorkSource.GetContext(); Credit->Capability = Capability;
	Credit->TileIncarnation = Tile.Observation.Incarnation; Credit->Link = LinkIndex; Credit->Tile = TileIndex;
	Credit->Elements = Elements; Credit->bUsed = true; Credit->bHeld = true; Credit->bTicket = true;
	Tile.bInFlight = true;
	if (Mode != EMode::Manual)
	{
		Dispatches[DispatchCount] = Record;
		DispatchOffsets[DispatchCount] = DispatchBytesUsed;
		std::copy_n(WireBytes.begin(), Written, DispatchBytes.begin() + DispatchBytesUsed);
		DispatchBytesUsed += static_cast<std::uint32_t>(Written);
		++DispatchCount;
	}
	OutElements = Elements;
	return true;
}
void FRuntimeSpatialState::DispatchWork(std::uint64_t Tick) noexcept
{
	const auto Try = [&](std::uint32_t LinkIndex, bool Projection, std::uint32_t Budget, std::uint32_t& Cursor, std::uint32_t& Elements) -> bool
	{
		for (std::uint32_t Attempt = 0; Attempt < Tiles.size(); ++Attempt)
		{
			const auto Index = (Cursor + Attempt) % static_cast<std::uint32_t>(Tiles.size());
			auto& Tile = Tiles[Index];
			if (!Tile.bUsed || !Tile.Work.IsBusy() || Tile.bInFlight) { continue; }
			const auto Phase = Tile.Work.ReadPhase();
			if (Projection ? (Phase != Spatial::ESpatialCoverWorkPhase::ProjectBase && Phase != Spatial::ESpatialCoverWorkPhase::ProjectLeft
				&& Phase != Spatial::ESpatialCoverWorkPhase::ProjectRight) : Phase != Spatial::ESpatialCoverWorkPhase::RayBatch) { continue; }
			const auto Link = FindProvider(Projection ? Tile.Observation.Providers.ProjectionProvider : Tile.Observation.Providers.SolidRayProvider);
			if (Link != NoSpatialSlot && Link != LinkIndex) { continue; }
			if (Link == NoSpatialSlot || !Links[Link].bActive)
			{
				CancelTile(Index, Tick);
				Tile.Observation.CoverStatus = Spatial::ESpatialStatus::Unavailable;
				Tile.Observation.bCoverQueued = false;
				continue;
			}
			if (Dispatch(Index, Link, Projection ? ProjectionCapability : RayCapability, Budget, Tick, Elements))
			{
				Cursor = (Index + 1) % static_cast<std::uint32_t>(Tiles.size());
				return true;
			}
		}
		return false;
	};
	const auto Ready = [&](std::uint32_t Link, std::uint8_t Lane) -> bool
	{
		if (Lane >= 2)
		{
			if (!Queries || !Links[Link].bLarge) { return false; }
			const auto Tag = Links[Link].Descriptor.Id;
			if (Lane == 2) { return Queries->Work.HasReadyWork(Tag, Spatial::ESpatialQueryWorkKind::OriginProjection)
				|| Queries->Work.HasReadyWork(Tag, Spatial::ESpatialQueryWorkKind::CandidateProjection); }
			return Queries->Work.HasReadyWork(Tag, Lane == 3 ? Spatial::ESpatialQueryWorkKind::Reachability : Spatial::ESpatialQueryWorkKind::Rays);
		}
		for (const auto& Tile : Tiles)
		{
			if (!Tile.bUsed || !Tile.Work.IsBusy() || Tile.bInFlight) { continue; }
			const auto Phase = Tile.Work.ReadPhase();
			const bool Matches = Lane == 0 ? (Phase == Spatial::ESpatialCoverWorkPhase::ProjectBase || Phase == Spatial::ESpatialCoverWorkPhase::ProjectLeft
				|| Phase == Spatial::ESpatialCoverWorkPhase::ProjectRight) : Phase == Spatial::ESpatialCoverWorkPhase::RayBatch;
			const auto Tag = Lane == 0 ? Tile.Observation.Providers.ProjectionProvider : Tile.Observation.Providers.SolidRayProvider;
			if (Matches && (Tag == Links[Link].Descriptor.Id || (Link == 0 && FindProvider(Tag) == NoSpatialSlot))) { return true; }
		}
		return false;
	};
	std::uint32_t Projections = Config.ProjectionDispatchesPerStep, Rays = Config.RaySegmentsPerStep;
	while (true)
	{
		bool Progress = false;
		for (std::uint32_t Attempt = 0; Attempt < Links.size(); ++Attempt)
		{
			const auto Link = (DispatchLinkCursor + Attempt) % static_cast<std::uint32_t>(Links.size());
			const auto Lanes = Queries && Links[Link].bLarge ? 5u : 2u;
			for (unsigned Offset = 0; Offset < Lanes; ++Offset)
			{
				const auto Lane = static_cast<std::uint8_t>((NextLane[Link] + Offset) % Lanes);
				const auto Configured = Lane == 0 ? Config.ProjectionDispatchesPerStep : Lane == 1 ? Config.RaySegmentsPerStep
					: Lane == 2 ? Queries->Config.ProjectionsPerStep : Lane == 3 ? Queries->Config.NavigationSearchesPerStep : Queries->Config.RaysPerStep;
				if (Configured == 0 || !Ready(Link, Lane)) { continue; }
				if (Lane < 2)
				{
					if ((Lane == 0 ? Projections : Rays) == 0) { break; }
					std::uint32_t Elements = 0;
					if (!Try(Link, Lane == 0, Lane == 0 ? 1 : Rays, Lane == 0 ? ProjectionCursor : RayCursor, Elements)) { break; }
					if (Lane == 0) { --Projections; ++Frame.Projections; } else { Rays -= Elements; Frame.Rays += Elements; }
				}
				else if (!DispatchQuery(Link, Lane, Tick)) { break; }
				NextLane[Link] = static_cast<std::uint8_t>((Lane + 1) % Lanes);
				DispatchLinkCursor = (Link + 1) % static_cast<std::uint32_t>(Links.size());
				Progress = true;
				break;
			}
			if (Progress) { break; }
		}
		if (!Progress) { break; }
	}
}
}
