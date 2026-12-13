#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeInstanceState.h"
#include "RuntimeSpatialQueryWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialProviderRevision.h"
#include "Spatial/Providers/SpatialExposureCodec.h"

namespace Nexus::AIRuntime
{
namespace
{
constexpr auto QueryProjectionCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection);
constexpr auto QueryNavigationCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability);
constexpr auto QueryRayCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays);
Spatial::ESpatialStatus QueryProviderDomain(EProviderStatus Status) noexcept
{
	switch (Status)
	{
		case EProviderStatus::Ready: return Spatial::ESpatialStatus::Ready;
		case EProviderStatus::Empty: return Spatial::ESpatialStatus::Empty;
		case EProviderStatus::Unavailable:
		case EProviderStatus::Unsupported: return Spatial::ESpatialStatus::Unavailable;
		case EProviderStatus::StaleRevision: return Spatial::ESpatialStatus::StaleRevision;
		case EProviderStatus::Cancelled: return Spatial::ESpatialStatus::Cancelled;
		case EProviderStatus::Expired: return Spatial::ESpatialStatus::Expired;
		default: return Spatial::ESpatialStatus::Failed;
	}
}
bool ReadQueryResult(const FRuntimeSpatialCredit& Credit, std::span<const std::byte> Bytes,
	Spatial::FSpatialNavLocation& Projection, FRuntimeSpatialQueryState& Queries) noexcept
{
	QueryWire::FReader R{Bytes};
	if (Credit.Capability == QueryProjectionCapability) { Projection = QueryWire::Location(R); return R.Done() && Projection.Polygon != 0; }
	const auto Count = R.Get(2);
	if (Count != Credit.Elements) { return false; }
	if (Credit.Capability == QueryNavigationCapability)
	{
		if (Count > Queries.PathResults.size()) { return false; }
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			auto& Value = Queries.PathResults[Index]; Value.bIsReachable = R.Boolean(); Value.Cost = R.Real(); Value.Distance = R.Real();
			Value.IntegratedExposure = R.Real(); Value.ExposureCoverage = static_cast<Spatial::ESpatialExposureCoverage>(R.Get(1));
			if (!QueryWire::ValidPath(Value)) { return false; }
		}
	}
	else
	{
		if (Count > Queries.HitResults.size()) { return false; }
		for (std::size_t Index = 0; Index < Count; ++Index) { Queries.HitResults[Index] = QueryWire::Hit(R); }
	}
	return R.Done();
}
}
bool FRuntimeSpatialState::PublishLarge(std::uint32_t LinkIndex, FSpatialLargeProviderRequest& Body, const FSpatialSourceLease& Source,
	FRuntimeSpatialCredit& Credit, std::uint64_t Tick) noexcept
{
	auto& Link = Links[LinkIndex];
	if (!Queries || !Link.bLarge || !Link.bActive || Link.bClosed || !Source) { return false; }
	Body.Key = {Link.Descriptor.Id, 1, 1}; Body.Schema = Link.Descriptor.RequestSchema;
	Body.ExpiryTick = (std::min)(Body.ExpiryTick, Tick > UINT64_MAX - Config.Providers.DefaultLifetimeTicks ? UINT64_MAX : Tick + Config.Providers.DefaultLifetimeTicks);
	std::size_t Written = 0;
	if (EncodeSpatialLargeProviderRequest(Body, Queries->LargeBytes, Written) != ERuntimeStatus::Ready) { return false; }
	if (Mode != EMode::Manual && (DispatchCount >= Dispatches.size() || Written > DispatchBytes.size() - DispatchBytesUsed)) { ++Frame.DispatchFailures; return false; }
	std::array<std::byte, 128> Metadata;
	QueryWire::FWriter W{Metadata}; W.Put(static_cast<std::uint8_t>(Body.Kind), 1); W.Revision(Body.Revision); QueryWire::Exposure(W, Body.Exposure);
	W.Put(Body.Destinations.size(), 2); W.Put(Body.Rays.size(), 2);
	FProviderReservation Reservation; FProviderDispatchView View;
	if (Ledger.Reserve(Link.Binding, Tick, {Body.Capability, Body.Schema, Body.ExpiryTick, std::span{Metadata}.first(W.Offset), Source.GetContext()}, Reservation, View) != EProviderStatus::Ready) { return false; }
	Body.Key = View.Key; Body.ExpiryTick = View.ExpiryTick;
	if (EncodeSpatialLargeProviderRequest(Body, Queries->LargeBytes, Written) != ERuntimeStatus::Ready) { static_cast<void>(Ledger.Abort(Reservation)); return false; }
	const auto Elements = static_cast<std::uint32_t>(Body.Capability == QueryProjectionCapability ? 1 : Body.Capability == QueryNavigationCapability ? Body.Destinations.size() : Body.Rays.size());
	const FSpatialDispatchRecord Record{Tick, View.Key, Body.Capability, static_cast<std::uint32_t>(Written), Elements};
	if (Mode == EMode::Replay)
	{
		if (DispatchCount >= ExpectedCount || ExpectedDispatches[DispatchCount] != Record
			|| !std::equal(Queries->LargeBytes.begin(), Queries->LargeBytes.begin() + Written, ExpectedBytes.begin() + ExpectedOffsets[DispatchCount]))
		{
			static_cast<void>(Ledger.Abort(Reservation)); bDispatchMismatch = true; ++Frame.DispatchFailures; return false;
		}
	}
	else if (Link.LargeOutbound.TrySend(Body.Schema, std::span{Queries->LargeBytes}.first(Written)) != AITransport::ETransportStatus::Success)
	{
		static_cast<void>(Ledger.Abort(Reservation)); bDispatchMismatch = true; ++Frame.DispatchFailures; return false;
	}
	FProviderTicket Ticket;
	if (Ledger.Commit(Reservation, Ticket) != EProviderStatus::Ready) { bDispatchMismatch = true; ++Frame.DispatchFailures; return false; }
	Credit.Key = View.Key; Credit.Peer = Link.Descriptor.Peer; Credit.Revision = Body.Revision; Credit.Kind = Body.Kind;
	Credit.Source = Source; Credit.Context = Source.GetContext(); Credit.Capability = Body.Capability; Credit.Link = LinkIndex; Credit.Elements = Elements;
	Credit.Ticket = Ticket; Credit.bUsed = true; Credit.bHeld = true; Credit.bTicket = true;
	if (Mode != EMode::Manual)
	{
		Dispatches[DispatchCount] = Record; DispatchOffsets[DispatchCount] = DispatchBytesUsed;
		std::copy_n(Queries->LargeBytes.begin(), Written, DispatchBytes.begin() + DispatchBytesUsed); DispatchBytesUsed += static_cast<std::uint32_t>(Written); ++DispatchCount;
	}
	return true;
}
bool FRuntimeSpatialState::DispatchQuery(std::uint32_t LinkIndex, std::uint8_t Lane, std::uint64_t Tick) noexcept
{
	if (!Queries || !Links[LinkIndex].bLarge || !Links[LinkIndex].bActive || Links[LinkIndex].bClosed) { return false; }
	FRuntimeSpatialCredit* Credit = nullptr; std::uint32_t Held = 0;
	for (std::uint32_t Offset = 0; Offset < Config.LogicalCreditsPerLink; ++Offset)
	{
		auto& Item = Credits[LinkIndex * Config.LogicalCreditsPerLink + Offset]; Held += Item.bUsed && Item.bHeld ? 1 : 0;
		if (!Item.bUsed && !Credit) { Credit = &Item; }
	}
	if (!Credit || Held >= Config.LogicalCreditsPerLink) { return false; }
	const auto Tag = Links[LinkIndex].Descriptor.Id;
	FSpatialLargeProviderRequest Body; Spatial::FSpatialQueryWorkTicket Ticket;
	FSpatialExposureCatalogLease ExposureLease;
	if (Lane == 2)
	{
		Spatial::FSpatialQueryProjectionWork Work;
		if (Queries->Work.TakeProjectionWork(Tag, Work) != Spatial::ESpatialStatus::Ready) { return false; }
		Ticket = Work.Ticket; Body.Kind = Work.Kind == Spatial::ESpatialQueryWorkKind::OriginProjection ? ESpatialProviderWork::QueryOriginProjection : ESpatialProviderWork::QueryCandidateProjection;
		Body.Revision = Work.Revision; Body.ExpiryTick = Work.ExpiryTick; Body.Capability = QueryProjectionCapability;
		Body.Origin.Position = Work.Projection.Position; Body.ProjectionDistance = Work.Projection.MaxDistance;
	}
	else if (Lane == 3)
	{
		Spatial::FSpatialQueryNavigationWork Work;
		if (Queries->Work.TakeNavigationWork(Tag, Work) != Spatial::ESpatialStatus::Ready) { return false; }
		Ticket = Work.Ticket; Body.Kind = ESpatialProviderWork::QueryNavigation; Body.Revision = Work.Revision; Body.ExpiryTick = Work.ExpiryTick; Body.Capability = QueryNavigationCapability;
		Body.Origin = Work.Query.Origin; Body.Destinations = Work.Query.Destinations; Body.MaxCost = Work.Query.MaxCost;
		Body.MaxSearchNodes = static_cast<std::uint32_t>(Work.Query.MaxSearchNodes); Body.Path = Work.Query.Path.Profile;
		if (Work.ExposurePublicationId != 0)
		{
			Body.Exposure = {Work.ExposurePublicationId, Work.Revision}; std::size_t Count = 0;
			if (Queries->Exposures->Find(Body.Exposure, Queries->VisibleExposurePrefix, ExposureLease) != ESpatialExposurePublicationStatus::Ready
				|| Spatial::FSpatialExposureCodec::Write(*Work.Query.Path.Exposure, Queries->ExposureBytes, Count) != Spatial::ESpatialStatus::Ready)
			{
				static_cast<void>(Queries->Work.AbortDispatch(Ticket)); return false;
			}
			Body.ExposureBytes = std::span{Queries->ExposureBytes}.first(Count);
		}
	}
	else
	{
		Spatial::FSpatialQueryRayWork Work;
		if (Queries->Work.TakeRayWork(Tag, SpatialQueryMaxDispatchRays, Work) != Spatial::ESpatialStatus::Ready) { return false; }
		Ticket = Work.Ticket; Body.Kind = ESpatialProviderWork::QueryRays; Body.Revision = Work.Revision; Body.ExpiryTick = Work.ExpiryTick;
		Body.Capability = QueryRayCapability; Body.Rays = Work.Batch.Rays;
	}
	FSpatialSourceLease Source;
	if (Catalog->Find({Body.Revision}, VisiblePrefix, Source) != ESpatialSourcePublicationStatus::Ready || !PublishLarge(LinkIndex, Body, Source, *Credit, Tick))
	{
		static_cast<void>(Queries->Work.AbortDispatch(Ticket)); return false;
	}
	Credit->bQuery = true; Credit->QueryToken = Ticket; Credit->Tile = NoSpatialSlot; Credit->Exposure = std::move(ExposureLease);
	if (Queries->Work.CommitDispatch(Ticket) != Spatial::ESpatialStatus::Ready) { bDispatchMismatch = true; ++Frame.DispatchFailures; }
	return true;
}
FSpatialServiceResult FRuntimeSpatialState::AdmitQuery(FProviderPeerKey Peer, const FSpatialQueryCommandView& Command, std::uint64_t Tick, bool bAck) noexcept
{
	FRuntimeSpatialCredit* Credit = nullptr;
	for (auto& Item : Credits) { if (Item.bUsed && Item.Key == Command.ProviderKey) { Credit = &Item; break; } }
	if (!Queries || !Credit || !Links[Credit->Link].bLarge || Credit->Peer != Peer || Credit->Capability != Command.Capability
		|| Credit->Revision != Command.Revision || Command.ProviderSchema != Links[Credit->Link].Descriptor.ResultSchema
		|| (bAck && (!Credit->bHeld || !Command.Result.empty())))
	{
		++Frame.StaleResults; return {ERuntimeStatus::SpatialFailure, Spatial::ESpatialStatus::StaleRevision, EProviderStatus::StaleTicket};
	}
	if (bAck) { Credit->bHeld = false; if (Credit->bTombstone || !Credit->bTicket) { *Credit = {}; } return {}; }
	if (Credit->bQuery && Credit->bTicket && !Queries->Work.IsDispatchPending(Credit->QueryToken))
	{
		static_cast<void>(Ledger.RequestCancel(Credit->Ticket, Tick)); FProviderResult Terminal;
		if (Ledger.Poll(Credit->Ticket, ResultBytes, Terminal) == EProviderStatus::Ready) { Credit->bTicket = false; Credit->bTombstone = Credit->bHeld; }
	}
	if (Credit->bTombstone || !Credit->bTicket) { *Credit = {}; return {}; }
	auto Outcome = Command.Outcome; auto Result = Command.Result;
	Spatial::FSpatialNavLocation Projection;
	if (Outcome == EProviderStatus::Ready && !ReadQueryResult(*Credit, Result, Projection, *Queries)) { Outcome = EProviderStatus::Failed; Result = {}; }
	std::array<std::byte, 40> Revision;
	static_cast<void>(Spatial::FSpatialProviderRevisionCodec::Encode(Command.Revision, Revision));
	const auto Status = Ledger.AdmitResult(Tick, Peer, Command.ProviderKey, Command.Capability, Command.ProviderSchema, Revision, Outcome, Result);
	if (Status != EProviderStatus::Ready && Status != EProviderStatus::Expired) { return {ERuntimeStatus::SpatialFailure, QueryProviderDomain(Status), Status}; }
	Credit->bHeld = false; return {};
}
void FRuntimeSpatialState::ConsumeQuery(FRuntimeSpatialCredit& Credit, const FProviderResult& Result, std::uint64_t Tick) noexcept
{
	if (!Queries) { return; }
	Spatial::FSpatialNavLocation Projection; auto Status = QueryProviderDomain(Result.Outcome);
	if (Result.Outcome == EProviderStatus::Ready && !ReadQueryResult(Credit, std::span{ResultBytes}.first(Result.ResultBytes), Projection, *Queries)) { Status = Spatial::ESpatialStatus::Failed; }
	if (Credit.Capability == QueryProjectionCapability) { static_cast<void>(Queries->Work.ApplyProjection(Tick, Credit.QueryToken, Status, Projection)); }
	else if (Credit.Capability == QueryNavigationCapability)
	{
		static_cast<void>(Queries->Work.ApplyNavigation(Tick, Credit.QueryToken, Status, Status == Spatial::ESpatialStatus::Ready ? std::span{Queries->PathResults}.first(Credit.Elements) : std::span<const Spatial::FSpatialPathResult>{}));
	}
	else
	{
		if (Status == Spatial::ESpatialStatus::Empty) { std::fill_n(Queries->HitResults.begin(), Credit.Elements, Spatial::FSpatialRayHit{}); Status = Spatial::ESpatialStatus::Ready; }
		static_cast<void>(Queries->Work.ApplyRays(Tick, Credit.QueryToken, Status, Status == Spatial::ESpatialStatus::Ready ? std::span{Queries->HitResults}.first(Credit.Elements) : std::span<const Spatial::FSpatialRayHit>{}));
	}
}
}
