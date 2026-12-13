#include "SpatialQueryWorkState.h"
#include "SpatialQueryServiceNavBatch.h"

#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
namespace
{
constexpr std::size_t QueryWorkDispatchNoOffer = static_cast<std::size_t>(-1);
bool DestinationFailure(ESpatialStatus Status) noexcept
{
	return Status == ESpatialStatus::SearchBudgetExhausted || Status == ESpatialStatus::StaleRevision
		|| Status == ESpatialStatus::Capacity || Status == ESpatialStatus::InvalidInput || Status == ESpatialStatus::Failed;
}
bool ValidHit(const FSpatialRayHit& Hit) noexcept
{
	return !Hit.bIsBlocking || (Hit.Position.IsFinite() && Hit.Normal.IsFinite() && std::isfinite(Hit.Distance) && Hit.Distance >= 0.0);
}
}
std::size_t FSpatialQueryWorkState::FreeGroup() const noexcept
{
	for (std::size_t Index = 0; Index < Groups.size(); ++Index)
	{
		if (Groups[Index].State == EGroupState::Free && Groups[Index].Generation != UINT64_MAX) { return Index; }
	}
	return QueryWorkDispatchNoOffer;
}
std::uint64_t FSpatialQueryWorkState::Expiry(const FGroup& Group) const noexcept
{
	std::uint64_t Result = 0;
	for (std::size_t Index = 0; Index < Group.MembersCount; ++Index)
	{
		const auto* Slot = Find(Group.Members[Index].Ticket);
		if (Slot && Slot->Status == ESpatialStatus::Pending) { Result = std::max(Result, Slot->Input.ExpiryTick); }
	}
	return Result;
}
ESpatialStatus FSpatialQueryWorkState::NewOffer(std::size_t Index, ESpatialQueryWorkKind Kind, std::uint64_t Tag) noexcept
{
	if (Index == QueryWorkDispatchNoOffer) { return ESpatialStatus::Capacity; }
	auto& Group = Groups[Index];
	++Group.Generation;
	Group.Kind = Kind; Group.ProviderTag = Tag; Group.State = EGroupState::Offered;
	Offered = Index;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::TakeProjection(std::uint64_t Tag, FSpatialQueryProjectionWork& Out) noexcept
{
	if (Tag == 0) { return ESpatialStatus::InvalidInput; }
	if (!bHasPlan || bStopped) { return ESpatialStatus::Empty; }
	if (Offered != QueryWorkDispatchNoOffer)
	{
		const auto& Group = Groups[Offered];
		if ((Group.Kind != ESpatialQueryWorkKind::OriginProjection && Group.Kind != ESpatialQueryWorkKind::CandidateProjection)
			|| Group.ProviderTag != Tag) { return ESpatialStatus::Busy; }
		Out = {WorkTicket(Offered), Group.Kind, Tag, Expiry(Group), Group.Revision, Group.Projection};
		return ESpatialStatus::Ready;
	}
	if (Remaining.ProjectionRequests == 0) { return ESpatialStatus::Empty; }
	Order();
	for (std::size_t OrderIndex = 0; OrderIndex < OrderedCount; ++OrderIndex)
	{
		const auto Index = Ordered[OrderIndex];
		auto& Slot = Slots[Index];
		if (!Slot.bAdmitted || Slot.bWaiting || Slot.Input.Providers.Projection != Tag
			|| (Slot.Phase != ESpatialQueryWorkPhase::OriginProjection && Slot.Phase != ESpatialQueryWorkPhase::CandidateProjection)) { continue; }
		const auto GroupIndex = FreeGroup();
		if (GroupIndex == QueryWorkDispatchNoOffer) { return ESpatialStatus::Capacity; }
		auto& Group = Groups[GroupIndex];
		Group.Revision = Slot.Input.Request.Query.Revision;
		Group.MembersCount = 1; Group.Members[0].Ticket = Ticket(Index);
		Group.Projection = Slot.Phase == ESpatialQueryWorkPhase::OriginProjection
			? FSpatialProjection{Slot.Data->Request.Origin.Position, Slot.Input.OriginProjectionDistance}
			: Slot.Data->bNeedsPeek ? Slot.Data->PeekProjection : Slot.Data->PrepareAsyncProjection();
		(void)NewOffer(GroupIndex, Slot.Phase == ESpatialQueryWorkPhase::OriginProjection
			? ESpatialQueryWorkKind::OriginProjection : ESpatialQueryWorkKind::CandidateProjection, Tag);
		Out = {WorkTicket(GroupIndex), Group.Kind, Tag, Expiry(Group), Group.Revision, Group.Projection};
		return ESpatialStatus::Ready;
	}
	return ESpatialStatus::Empty;
}
ESpatialStatus FSpatialQueryWorkState::TakeNavigation(std::uint64_t Tag, FSpatialQueryNavigationWork& Out) noexcept
{
	if (Tag == 0) { return ESpatialStatus::InvalidInput; }
	if (!bHasPlan || bStopped) { return ESpatialStatus::Empty; }
	if (Offered != QueryWorkDispatchNoOffer)
	{
		const auto& Group = Groups[Offered];
		if (Group.Kind != ESpatialQueryWorkKind::Reachability || Group.ProviderTag != Tag) { return ESpatialStatus::Busy; }
		Out = {WorkTicket(Offered), Tag, Expiry(Group), Group.Revision, Group.Query, Group.ExposureId};
		return ESpatialStatus::Ready;
	}
	if (Remaining.NavigationSearches == 0) { return ESpatialStatus::Empty; }
	Order();
	for (std::size_t OrderIndex = 0; OrderIndex < OrderedCount; ++OrderIndex)
	{
		auto& Base = Slots[Ordered[OrderIndex]];
		if (!Base.bAdmitted || Base.bWaiting || Base.Phase != ESpatialQueryWorkPhase::Navigation
			|| Base.Input.Providers.Navigation != Tag || Base.RetryAfter > LastPlannedTick) { continue; }
		const auto GroupIndex = FreeGroup();
		if (GroupIndex == QueryWorkDispatchNoOffer) { return ESpatialStatus::Capacity; }
		const auto Query = Base.Data->BuildNavigationRequest();
		FSpatialQueryServiceNavBatch Batch(Base.Input.Request.Query.Revision, Query);
		(void)Batch.Add(Ordered[OrderIndex], Query.Destinations);
		for (std::size_t Next = OrderIndex + 1; Next < OrderedCount && !Base.bOwnNavigation; ++Next)
		{
			auto& Slot = Slots[Ordered[Next]];
			if (!Slot.bAdmitted || Slot.bWaiting || Slot.bOwnNavigation || Slot.Phase != ESpatialQueryWorkPhase::Navigation
				|| Slot.Input.Providers.Navigation != Tag || Slot.Input.ExposurePublicationId != Base.Input.ExposurePublicationId
				|| Slot.Input.Request.Query.Revision != Base.Input.Request.Query.Revision || Slot.RetryAfter > LastPlannedTick) { continue; }
			const auto Candidate = Slot.Data->BuildNavigationRequest();
			if (Candidate.Origin.Polygon != Query.Origin.Polygon || Candidate.Origin.Position != Query.Origin.Position
				|| Candidate.MaxCost != Query.MaxCost || Candidate.MaxSearchNodes != Query.MaxSearchNodes
				|| Candidate.Path.Profile != Query.Path.Profile) { continue; }
			(void)Batch.Add(Ordered[Next], Candidate.Destinations);
		}
		auto& Group = Groups[GroupIndex];
		Group.Revision = Base.Input.Request.Query.Revision;
		Group.ExposureId = Base.Input.ExposurePublicationId;
		const auto Union = Batch.GetQuery();
		Group.Count = Union.Destinations.size();
		std::copy(Union.Destinations.begin(), Union.Destinations.end(), Group.Destinations.begin());
		Group.Query = Union; Group.Query.Destinations = std::span{Group.Destinations}.first(Group.Count);
		Group.MembersCount = Batch.GetMembers().size();
		for (std::size_t Index = 0; Index < Group.MembersCount; ++Index)
		{
			const auto& Member = Batch.GetMembers()[Index];
			Group.Members[Index].Ticket = Ticket(Member.Slot);
			Group.Members[Index].Count = Member.Count;
			std::copy_n(Member.Mapping.begin(), Member.Count, Group.Members[Index].Mapping.begin());
		}
		(void)NewOffer(GroupIndex, ESpatialQueryWorkKind::Reachability, Tag);
		Out = {WorkTicket(GroupIndex), Tag, Expiry(Group), Group.Revision, Group.Query, Group.ExposureId};
		return ESpatialStatus::Ready;
	}
	return ESpatialStatus::Empty;
}
ESpatialStatus FSpatialQueryWorkState::TakeRays(std::uint64_t Tag, std::size_t Max, FSpatialQueryRayWork& Out) noexcept
{
	if (Tag == 0 || Max > FSpatialLimits::MaxRays) { return ESpatialStatus::InvalidInput; }
	if (Max == 0) { return ESpatialStatus::Capacity; }
	if (!bHasPlan || bStopped) { return ESpatialStatus::Empty; }
	if (Offered != QueryWorkDispatchNoOffer)
	{
		const auto& Group = Groups[Offered];
		if (Group.Kind != ESpatialQueryWorkKind::Rays || Group.ProviderTag != Tag) { return ESpatialStatus::Busy; }
		if (Max < Group.Count) { return ESpatialStatus::Capacity; }
		Out = {WorkTicket(Offered), Tag, Expiry(Group), Group.Revision, {Group.Revision, std::span{Group.Rays}.first(Group.Count)}};
		return ESpatialStatus::Ready;
	}
	if (Remaining.DispatchRays == 0) { return ESpatialStatus::Empty; }
	Order();
	const auto GroupIndex = FreeGroup();
	if (GroupIndex == QueryWorkDispatchNoOffer) { return ESpatialStatus::Capacity; }
	auto& Group = Groups[GroupIndex];
	const auto Limit = std::min(Max, Remaining.DispatchRays);
	for (std::size_t OrderIndex = 0; OrderIndex < OrderedCount && Group.Count < Limit; ++OrderIndex)
	{
		const auto Index = Ordered[OrderIndex];
		auto& Slot = Slots[Index]; auto& Data = *Slot.Data;
		if (!Slot.bAdmitted || Slot.bWaiting || Slot.Phase != ESpatialQueryWorkPhase::Rays || Slot.Input.Providers.Rays != Tag
			|| Data.ScoredBlocks == Data.PacketCount || Data.ReceivedRays == Data.PacketRays) { continue; }
		if (Group.MembersCount != 0 && Group.Revision != Data.Request.Revision) { continue; }
		const auto Count = std::min({Limit - Group.Count, Data.PacketRays - Data.ReceivedRays,
			Data.Request.Definition.RayLimit - Data.Stats.RaysSubmitted, FSpatialQueryServiceLimits::MaxRaysPerMember});
		if (Count == 0) { continue; }
		Group.Revision = Data.Request.Revision;
		auto& Member = Group.Members[Group.MembersCount++];
		Member.Ticket = Ticket(Index); Member.Count = Count; Member.Mapping[0] = static_cast<std::uint16_t>(Group.Count);
		std::copy_n(Data.Rays.begin() + Data.ReceivedRays, Count, Group.Rays.begin() + Group.Count);
		Group.Count += Count;
	}
	if (Group.Count == 0) { return ESpatialStatus::Empty; }
	(void)NewOffer(GroupIndex, ESpatialQueryWorkKind::Rays, Tag);
	Out = {WorkTicket(GroupIndex), Tag, Expiry(Group), Group.Revision, {Group.Revision, std::span{Group.Rays}.first(Group.Count)}};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Commit(FSpatialQueryWorkTicket Value) noexcept
{
	auto* Group = Find(Value);
	if (!Group || Offered != Value.Slot || Group->State != EGroupState::Offered) { return ESpatialStatus::StaleRevision; }
	if (Group->Kind == ESpatialQueryWorkKind::Reachability)
	{
		--Remaining.NavigationSearches; ++Stats.NavigationSearches;
		Stats.NavigationDestinations += Group->Count; Stats.NavigationMembers += Group->MembersCount;
	}
	else if (Group->Kind == ESpatialQueryWorkKind::Rays)
	{
		Remaining.DispatchRays -= Group->Count; Stats.RaysDispatched += Group->Count;
		++Stats.PhysicsBatches; Stats.PhysicsMembers += Group->MembersCount;
	}
	else { --Remaining.ProjectionRequests; }
	for (std::size_t Index = 0; Index < Group->MembersCount; ++Index)
	{
		auto* Slot = Find(Group->Members[Index].Ticket);
		if (!Slot || Slot->Status != ESpatialStatus::Pending) { continue; }
		Slot->bWaiting = true;
		if (Group->Kind == ESpatialQueryWorkKind::Reachability) { ++Slot->Data->Stats.NavSearches; }
		else if (Group->Kind == ESpatialQueryWorkKind::Rays)
		{
			Slot->Data->InFlightRays = Group->Members[Index].Count;
			Slot->Data->Stats.RaysSubmitted += Group->Members[Index].Count;
			++Slot->Data->Stats.RayPackets;
		}
		else { ++Slot->Data->Stats.Projections; }
	}
	Group->State = EGroupState::InFlight; Offered = QueryWorkDispatchNoOffer;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Abort(FSpatialQueryWorkTicket Value) noexcept
{
	auto* Group = Find(Value);
	if (!Group || Offered != Value.Slot || Group->State != EGroupState::Offered) { return ESpatialStatus::StaleRevision; }
	Clear(*Group); Offered = QueryWorkDispatchNoOffer;
	return ESpatialStatus::Ready;
}
bool FSpatialQueryWorkState::DispatchPending(FSpatialQueryWorkTicket Value) const noexcept
{
	const auto* Group = Find(Value);
	if (!Group || Group->State != EGroupState::InFlight) { return false; }
	for (std::size_t Index = 0; Index < Group->MembersCount; ++Index)
	{
		const auto* Slot = Find(Group->Members[Index].Ticket);
		if (Slot && Slot->Status == ESpatialStatus::Pending) { return true; }
	}
	return false;
}
bool FSpatialQueryWorkState::ReadyWork(std::uint64_t Tag, ESpatialQueryWorkKind Kind) const noexcept
{
	if (Tag == 0 || bStopped) { return false; }
	for (const auto& Slot : Slots)
	{
		if (!Slot.bUsed || !Slot.bAdmitted || Slot.bWaiting || Slot.Status != ESpatialStatus::Pending) { continue; }
		if (Kind == ESpatialQueryWorkKind::OriginProjection && Slot.Phase == ESpatialQueryWorkPhase::OriginProjection
			&& Slot.Input.Providers.Projection == Tag) { return true; }
		if (Kind == ESpatialQueryWorkKind::CandidateProjection && Slot.Phase == ESpatialQueryWorkPhase::CandidateProjection
			&& Slot.Input.Providers.Projection == Tag) { return true; }
		if (Kind == ESpatialQueryWorkKind::Reachability && Slot.Phase == ESpatialQueryWorkPhase::Navigation
			&& Slot.Input.Providers.Navigation == Tag && Slot.RetryAfter <= LastPlannedTick) { return true; }
		if (Kind == ESpatialQueryWorkKind::Rays && Slot.Phase == ESpatialQueryWorkPhase::Rays && Slot.Input.Providers.Rays == Tag
			&& Slot.Data->ScoredBlocks != Slot.Data->PacketCount && Slot.Data->ReceivedRays < Slot.Data->PacketRays
			&& Slot.Data->Stats.RaysSubmitted < Slot.Data->Request.Definition.RayLimit) { return true; }
	}
	return false;
}
ESpatialStatus FSpatialQueryWorkState::ValidateApply(std::uint64_t Tick, FSpatialQueryWorkTicket Value,
	ESpatialQueryWorkKind Kind, ESpatialStatus Result) const noexcept
{
	if (!ValidTime(Tick) || Result > ESpatialStatus::Expired) { return ESpatialStatus::InvalidInput; }
	if (Offered != QueryWorkDispatchNoOffer) { return ESpatialStatus::Busy; }
	const auto* Group = Find(Value);
	if (!Group || Group->State != EGroupState::InFlight || Group->Kind != Kind) { return ESpatialStatus::StaleRevision; }
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::ApplyProjection(std::uint64_t Tick, FSpatialQueryWorkTicket Value,
	ESpatialStatus Result, const FSpatialNavLocation& Location) noexcept
{
	const auto* Before = Find(Value);
	const auto Kind = Before ? Before->Kind : ESpatialQueryWorkKind::OriginProjection;
	if (Kind != ESpatialQueryWorkKind::OriginProjection && Kind != ESpatialQueryWorkKind::CandidateProjection)
	{ return ESpatialStatus::StaleRevision; }
	const auto Valid = ValidateApply(Tick, Value, Kind, Result);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	Owner(Tick);
	auto* Group = Find(Value);
	if (!Group) { return ESpatialStatus::Expired; }
	if (Result == ESpatialStatus::Pending) { return Result; }
	auto* Slot = Find(Group->Members[0].Ticket);
	if (!Slot || Slot->Status != ESpatialStatus::Pending) { Clear(*Group); return ESpatialStatus::Expired; }
	Slot->bWaiting = false;
	if (Result == ESpatialStatus::Ready && (!FSpatialQueryJobData::IsPositionValid(Location.Position) || Location.Polygon == 0))
	{ Result = ESpatialStatus::Failed; }
	if (Kind == ESpatialQueryWorkKind::OriginProjection)
	{
		if (Result == ESpatialStatus::Ready && FSpatialQueryJobData::Distance(Location.Position, Group->Projection.Position) > Group->Projection.MaxDistance)
		{ Result = ESpatialStatus::Failed; }
		if (Result == ESpatialStatus::Ready)
		{
			Slot->Data->Request.Origin = Location; Slot->Phase = ESpatialQueryWorkPhase::Generate;
		}
		else { Finish(*Slot, Result); }
	}
	else if (Slot->Data->bNeedsPeek)
	{
		if (Result == ESpatialStatus::Ready || Result == ESpatialStatus::Empty)
		{
			auto& Data = *Slot->Data;
			Data.PeekResults[Data.PeekCandidate][Data.PeekSide] = {Location, Result, true};
			Data.bNeedsPeek = false;
			Slot->Phase = ESpatialQueryWorkPhase::Rays;
		}
		else { Finish(*Slot, Result); }
	}
	else
	{
		const auto Accepted = Slot->Data->AcceptAsyncProjection(Result, Location);
		if (Accepted == ESpatialStatus::Pending)
		{
			Slot->Phase = Slot->Data->Stage == ESpatialQueryStage::Navigation ? ESpatialQueryWorkPhase::Navigation
				: ESpatialQueryWorkPhase::CandidateProjection;
		}
		else { Finish(*Slot, Accepted); }
	}
	Clear(*Group);
	Pump(*Slot);
	return Result == ESpatialStatus::Ready || Result == ESpatialStatus::Empty ? ESpatialStatus::Ready : Result;
}
ESpatialStatus FSpatialQueryWorkState::ApplyNavigation(std::uint64_t Tick, FSpatialQueryWorkTicket Value,
	ESpatialStatus Result, std::span<const FSpatialPathResult> Results) noexcept
{
	const auto Valid = ValidateApply(Tick, Value, ESpatialQueryWorkKind::Reachability, Result);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	Owner(Tick);
	auto* Group = Find(Value);
	if (!Group) { return ESpatialStatus::Expired; }
	if (Result == ESpatialStatus::Pending) { return Result; }
	const bool bMalformedCount = Result == ESpatialStatus::Ready && Results.size() != Group->Count;
	bool bFailed = bMalformedCount;
	const bool bRetry = !bMalformedCount && DestinationFailure(Result) && Group->MembersCount > 1;
	for (std::size_t Index = 0; Index < Group->MembersCount; ++Index)
	{
		auto& Member = Group->Members[Index]; auto* Slot = Find(Member.Ticket);
		if (!Slot || Slot->Status != ESpatialStatus::Pending) { continue; }
		Slot->bWaiting = false;
		if (bRetry)
		{
			Slot->bOwnNavigation = true;
			Slot->RetryAfter = bHasPlan && LastPlannedTick == LastOwnerTick
				? (LastOwnerTick == UINT64_MAX ? UINT64_MAX : LastOwnerTick + 1) : LastOwnerTick;
			continue;
		}
		if (bMalformedCount) { Finish(*Slot, ESpatialStatus::Failed); continue; }
		std::array<FSpatialPathResult, FSpatialQueryLimits::MaxCandidates> OrderedResults{};
		if (Result == ESpatialStatus::Ready)
		{
			for (std::size_t Row = 0; Row < Member.Count; ++Row) { OrderedResults[Row] = Results[Member.Mapping[Row]]; }
		}
		const auto Accepted = Slot->Data->AcceptNavigation(Result, std::span{OrderedResults}.first(Member.Count), false);
		if (Accepted == ESpatialStatus::Pending) { Slot->Phase = ESpatialQueryWorkPhase::Rays; }
		else { Finish(*Slot, Accepted); bFailed |= Accepted == ESpatialStatus::Failed; }
		Pump(*Slot);
	}
	Clear(*Group);
	return bFailed ? ESpatialStatus::Failed : (Result == ESpatialStatus::Ready || bRetry ? ESpatialStatus::Ready
		: Result == ESpatialStatus::Empty ? ESpatialStatus::Failed : Result);
}
ESpatialStatus FSpatialQueryWorkState::ApplyRays(std::uint64_t Tick, FSpatialQueryWorkTicket Value,
	ESpatialStatus Result, std::span<const FSpatialRayHit> Results) noexcept
{
	const auto Valid = ValidateApply(Tick, Value, ESpatialQueryWorkKind::Rays, Result);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	Owner(Tick);
	auto* Group = Find(Value);
	if (!Group) { return ESpatialStatus::Expired; }
	if (Result == ESpatialStatus::Pending) { return Result; }
	const bool bMalformedCount = Result == ESpatialStatus::Ready && Results.size() != Group->Count;
	bool bFailed = bMalformedCount;
	for (std::size_t Index = 0; Index < Group->MembersCount; ++Index)
	{
		const auto& Member = Group->Members[Index]; auto* Slot = Find(Member.Ticket);
		if (!Slot || Slot->Status != ESpatialStatus::Pending) { continue; }
		Slot->bWaiting = false;
		if (Result != ESpatialStatus::Ready || bMalformedCount)
		{
			Finish(*Slot, Result == ESpatialStatus::Ready || Result == ESpatialStatus::Empty || Result == ESpatialStatus::Capacity
				? ESpatialStatus::Failed : Result);
			bFailed |= Slot->Status == ESpatialStatus::Failed;
			continue;
		}
		const auto Slice = Results.subspan(Member.Mapping[0], Member.Count);
		if (!std::all_of(Slice.begin(), Slice.end(), &ValidHit))
		{
			Finish(*Slot, ESpatialStatus::Failed); bFailed = true; continue;
		}
		auto& Data = *Slot->Data;
		std::copy(Slice.begin(), Slice.end(), Data.Hits.begin() + Data.ReceivedRays);
		Data.ReceivedRays += Member.Count; Data.InFlightRays = 0;
		Data.ResolvePacketPrefix();
		Pump(*Slot);
	}
	Clear(*Group); ++Stats.PhysicsDrained;
	return bFailed ? ESpatialStatus::Failed : Result == ESpatialStatus::Ready ? ESpatialStatus::Ready : Result;
}
}
