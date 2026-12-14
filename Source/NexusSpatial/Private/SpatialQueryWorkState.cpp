#include "SpatialQueryWorkState.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <tuple>

namespace Nexus::Spatial
{
namespace
{
std::atomic<std::uint64_t> NextQueryIssuer{1};
std::uint64_t IssueQueryIssuer() noexcept
{
	auto Current = NextQueryIssuer.load(std::memory_order_relaxed);
	while (Current != UINT64_MAX)
	{
		if (NextQueryIssuer.compare_exchange_weak(Current, Current + 1, std::memory_order_relaxed)) { return Current; }
	}
	return 0;
}
constexpr std::size_t QueryWorkStateNoOffer = static_cast<std::size_t>(-1);
}
ESpatialStatus FSpatialQueryWorkState::Measure(const FSpatialQueryWorkConfig& Input, FSpatialQueryWorkPreparation& Out) noexcept
{
	if (Input.MaxQueries == 0 || Input.MaxQueries > FSpatialQueryServiceLimits::MaxSlots
		|| Input.MaxTileRevisions == 0 || Input.MaxTileRevisions > FSpatialQueryServiceLimits::MaxTileRevisions
		|| Input.MaxDispatches == 0 || Input.MaxDispatches > FSpatialQueryServiceLimits::MaxSlots
		|| Input.MaxQueriesPerSource == 0 || Input.MaxQueriesPerSource > Input.MaxQueries)
	{ return ESpatialStatus::InvalidInput; }
	std::size_t Bytes = sizeof(FSpatialQueryWork) + sizeof(FSpatialQueryWorkState);
	if (Bytes > Input.MaxReservedBytes) { return ESpatialStatus::Capacity; }
	constexpr auto QueryBytes = sizeof(FSlot) + sizeof(FSpatialQueryJobData);
	if (Input.MaxQueries > RuntimeSupport::FBuffer<FSlot>::max_size()
		|| Input.MaxQueries > (Input.MaxReservedBytes - Bytes) / QueryBytes) { return ESpatialStatus::Capacity; }
	Bytes += Input.MaxQueries * QueryBytes;
	if (Input.MaxDispatches > RuntimeSupport::FBuffer<FGroup>::max_size()
		|| Input.MaxDispatches > (Input.MaxReservedBytes - Bytes) / sizeof(FGroup)) { return ESpatialStatus::Capacity; }
	Bytes += Input.MaxDispatches * sizeof(FGroup);
	Out = {Bytes, std::size_t{3} + Input.MaxQueries};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Prepare(const FSpatialQueryWorkConfig& Input) noexcept
{
	if (!Slots.TryResize(Input.MaxQueries) || !Groups.TryResize(Input.MaxDispatches)) { return ESpatialStatus::AllocationFailure; }
	for (auto& Slot : Slots)
	{
		Slot.Data = RuntimeSupport::TryMakeUnique<FSpatialQueryJobData>();
		if (!Slot.Data) { return ESpatialStatus::AllocationFailure; }
	}
	const auto NewIssuer = IssueQueryIssuer();
	if (NewIssuer == 0) { return ESpatialStatus::Capacity; }
	Config = Input;
	Issuer = NewIssuer;
	return ESpatialStatus::Ready;
}
std::size_t FSpatialQueryWorkState::StorageBytes() const noexcept
{
	return sizeof(FSpatialQueryWork) + sizeof(*this) + Slots.capacity() * sizeof(FSlot)
		+ Groups.capacity() * sizeof(FGroup) + Slots.size() * sizeof(FSpatialQueryJobData);
}
bool FSpatialQueryWorkState::HasQueries() const noexcept
{
	for (const auto& Slot : Slots) { if (Slot.bUsed) { return true; } }
	return Offered != QueryWorkStateNoOffer;
}
bool FSpatialQueryWorkState::Drained() const noexcept
{
	for (const auto& Slot : Slots) { if (Slot.bUsed && Slot.Status == ESpatialStatus::Pending) { return false; } }
	for (const auto& Group : Groups) { if (Group.State != EGroupState::Free) { return false; } }
	return true;
}
FSpatialQueryTicket FSpatialQueryWorkState::Ticket(std::size_t Index) const noexcept
{
	FSpatialQueryTicket Result;
	Result.Issuer = Issuer; Result.Epoch = Epoch; Result.Slot = static_cast<std::uint32_t>(Index);
	Result.Generation = Slots[Index].Generation;
	return Result;
}
FSpatialQueryWorkTicket FSpatialQueryWorkState::WorkTicket(std::size_t Index) const noexcept
{
	FSpatialQueryWorkTicket Result;
	Result.Issuer = Issuer; Result.Epoch = Epoch; Result.Slot = static_cast<std::uint32_t>(Index);
	Result.Generation = Groups[Index].Generation;
	return Result;
}
const FSpatialQueryWorkState::FSlot* FSpatialQueryWorkState::Find(FSpatialQueryTicket Value) const noexcept
{
	return Value.IsValid() && Value.Issuer == Issuer && Value.Epoch == Epoch && Value.Slot < Slots.size()
		&& Slots[Value.Slot].bUsed && Slots[Value.Slot].Generation == Value.Generation ? &Slots[Value.Slot] : nullptr;
}
FSpatialQueryWorkState::FSlot* FSpatialQueryWorkState::Find(FSpatialQueryTicket Value) noexcept
{ return const_cast<FSlot*>(std::as_const(*this).Find(Value)); }
const FSpatialQueryWorkState::FGroup* FSpatialQueryWorkState::Find(FSpatialQueryWorkTicket Value) const noexcept
{
	return Value.IsValid() && Value.Issuer == Issuer && Value.Epoch == Epoch && Value.Slot < Groups.size()
		&& Groups[Value.Slot].State != EGroupState::Free && Groups[Value.Slot].Generation == Value.Generation ? &Groups[Value.Slot] : nullptr;
}
FSpatialQueryWorkState::FGroup* FSpatialQueryWorkState::Find(FSpatialQueryWorkTicket Value) noexcept
{ return const_cast<FGroup*>(std::as_const(*this).Find(Value)); }
bool FSpatialQueryWorkState::ValidTime(std::uint64_t Tick) const noexcept { return !bHasOwner || Tick >= LastOwnerTick; }
bool FSpatialQueryWorkState::HasRevision(const FSpatialRevision& Revision) const noexcept
{
	return std::find(Revisions.begin(), Revisions.begin() + Config.MaxTileRevisions, Revision) != Revisions.begin() + Config.MaxTileRevisions;
}
ESpatialStatus FSpatialQueryWorkState::CanSet(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept
{
	if (!Key.IsValid() || (Current && (!Current->IsValid() || Current->Key != Key))) { return ESpatialStatus::InvalidInput; }
	if (Offered != QueryWorkStateNoOffer) { return ESpatialStatus::Busy; }
	bool bFree = false;
	for (std::size_t Index = 0; Index < Config.MaxTileRevisions; ++Index)
	{
		if (Revisions[Index].Key == Key) { return !Current || Current->CanFollow(Revisions[Index]) ? ESpatialStatus::Ready : ESpatialStatus::StaleRevision; }
		bFree |= !Revisions[Index].IsValid();
	}
	return !Current || bFree ? ESpatialStatus::Ready : ESpatialStatus::Capacity;
}
ESpatialStatus FSpatialQueryWorkState::Set(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept
{
	const auto Valid = CanSet(Key, Current);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	std::size_t Free = Config.MaxTileRevisions;
	for (std::size_t Index = 0; Index < Config.MaxTileRevisions; ++Index)
	{
		if (Revisions[Index].Key == Key) { Free = Index; break; }
		if (!Revisions[Index].IsValid() && Free == Config.MaxTileRevisions) { Free = Index; }
	}
	if (Free != Config.MaxTileRevisions) { Revisions[Free] = Current ? *Current : FSpatialRevision{}; }
	for (auto& Slot : Slots)
	{
		if (Slot.bUsed && Slot.Status == ESpatialStatus::Pending && Slot.Input.Request.Query.Revision.Key == Key
			&& (!Current || Slot.Input.Request.Query.Revision != *Current)) { Finish(Slot, ESpatialStatus::StaleRevision); }
	}
	CleanupGroups();
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::CanSubmit(std::uint64_t Tick, const FSpatialQueryPreparedRequest& Input) const noexcept
{
	if (!ValidTime(Tick) || Input.Source.Id == 0 || Input.Source.Generation == 0 || Input.Source.Connection == 0
		|| Input.Request.Requester == 0 || Input.Request.Sequence == 0 || !std::isfinite(Input.OriginProjectionDistance)
		|| Input.OriginProjectionDistance < 0.0 || Input.OriginProjectionDistance > 2.0
		|| (!Input.bProjectOrigin && Input.Request.Query.Origin.Polygon == 0)
		|| static_cast<bool>(Input.Request.Query.Path.Exposure) != (Input.ExposurePublicationId != 0))
	{ return ESpatialStatus::InvalidInput; }
	if (bStopped) { return ESpatialStatus::Unavailable; }
	if (Offered != QueryWorkStateNoOffer) { return ESpatialStatus::Busy; }
	if (Input.ExpiryTick < Tick) { return ESpatialStatus::Expired; }
	bool bRegistered = false;
	for (const auto& Entry : Revisions)
	{
		if (Entry.Key == Input.Request.Query.Revision.Key)
		{
			bRegistered = true;
			if (Entry != Input.Request.Query.Revision) { return ESpatialStatus::StaleRevision; }
		}
	}
	if (!bRegistered && ((!Input.Request.Query.Overwatch && !Input.Request.Query.Definition.bAllowsNavFallback) || !Input.Request.Query.Navigation
		|| Input.Request.Query.Navigation->GetRevision() != Input.Request.Query.Revision)) { return ESpatialStatus::StaleRevision; }
	const auto Valid = FSpatialQueryJobData::ValidateInput(Input.Request.Query, false);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	if ((!Input.Request.Query.Cover || Input.Request.Query.Overwatch) && !Input.Request.Query.Navigation)
	{ return ESpatialStatus::Unavailable; }
	std::size_t SourceCount = 0;
	bool bFree = false;
	for (const auto& Slot : Slots)
	{
		bFree |= !Slot.bUsed && Slot.Generation != UINT64_MAX;
		if (Slot.bUsed && Slot.Input.Source == Input.Source)
		{
			++SourceCount;
			if (Slot.Input.Request.Requester == Input.Request.Requester && Slot.Input.Request.Sequence == Input.Request.Sequence)
			{ return ESpatialStatus::InvalidInput; }
		}
	}
	return bFree && SourceCount < Config.MaxQueriesPerSource ? ESpatialStatus::Ready : ESpatialStatus::Capacity;
}
ESpatialStatus FSpatialQueryWorkState::Submit(std::uint64_t Tick, const FSpatialQueryPreparedRequest& Input,
	FSpatialQueryDiagnosticsPublicationPool* Pool, FSpatialQueryTicket& Out) noexcept
{
	const auto Valid = CanSubmit(Tick, Input);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		auto& Slot = Slots[Index];
		if (Slot.bUsed || Slot.Generation == UINT64_MAX) { continue; }
		const auto Begun = Slot.Data->BeginPrepared(Input.Request.Query, Pool);
		if (Begun != ESpatialStatus::Pending) { return Begun; }
		Owner(Tick);
		Slot.Input = Input;
		Slot.Input.Request.Query = Slot.Data->Request;
		Slot.bUsed = true; Slot.bAdmitted = false; Slot.bWaiting = false; Slot.bOwnNavigation = false;
		Slot.Status = ESpatialStatus::Pending; Slot.Phase = ESpatialQueryWorkPhase::Queued;
		Slot.Result = {}; Slot.RetryAfter = 0;
		++Slot.Generation;
		Out = Ticket(Index);
		return ESpatialStatus::Pending;
	}
	return ESpatialStatus::Capacity;
}
void FSpatialQueryWorkState::Clear(FGroup& Group) noexcept
{
	const auto Generation = Group.Generation;
	Group = {};
	Group.Generation = Generation;
}
void FSpatialQueryWorkState::Finish(FSlot& Slot, ESpatialStatus Result) noexcept
{
	Slot.Status = Slot.Data->Finish(Result, Slot.Result);
	Slot.Phase = ESpatialQueryWorkPhase::Terminal;
	Slot.bWaiting = false;
	Slot.Input.Request.Query = {};
}
void FSpatialQueryWorkState::CleanupGroups() noexcept
{
	for (std::size_t Index = 0; Index < Groups.size(); ++Index)
	{
		auto& Group = Groups[Index];
		if (Group.State == EGroupState::Free) { continue; }
		bool bLive = false;
		for (std::size_t Member = 0; Member < Group.MembersCount; ++Member)
		{
			const auto* Slot = Find(Group.Members[Member].Ticket);
			bLive |= Slot && Slot->Status == ESpatialStatus::Pending;
		}
		if (!bLive)
		{
			if (Offered == Index) { Offered = QueryWorkStateNoOffer; }
			Clear(Group);
		}
	}
}
void FSpatialQueryWorkState::Owner(std::uint64_t Tick) noexcept
{
	LastOwnerTick = Tick; bHasOwner = true;
	for (auto& Slot : Slots)
	{
		if (Slot.bUsed && Slot.Status == ESpatialStatus::Pending && Tick > Slot.Input.ExpiryTick)
		{ Finish(Slot, ESpatialStatus::Expired); }
	}
	CleanupGroups();
}
void FSpatialQueryWorkState::Order() noexcept
{
	OrderedCount = 0;
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		if (Slots[Index].bUsed && Slots[Index].Status == ESpatialStatus::Pending) { Ordered[OrderedCount++] = Index; }
	}
	std::sort(Ordered.begin(), Ordered.begin() + OrderedCount, [this](std::size_t A, std::size_t B)
	{
		const auto& X = Slots[A].Input.Request; const auto& Y = Slots[B].Input.Request;
		return X.Priority != Y.Priority ? X.Priority > Y.Priority : std::tie(X.Requester, X.Sequence, A) < std::tie(Y.Requester, Y.Sequence, B);
	});
}
void FSpatialQueryWorkState::Pump(FSlot& Slot) noexcept
{
	if (!Slot.bAdmitted || Slot.bWaiting || Slot.Status != ESpatialStatus::Pending) { return; }
	auto& Data = *Slot.Data;
	if (Slot.Phase == ESpatialQueryWorkPhase::Generate)
	{
		const auto Status = Data.BeginAsyncGenerate();
		if (Status != ESpatialStatus::Pending) { Finish(Slot, Status); return; }
		Slot.Phase = Data.Stage == ESpatialQueryStage::Navigation ? ESpatialQueryWorkPhase::Navigation : ESpatialQueryWorkPhase::CandidateProjection;
	}
	if ((Slot.Phase == ESpatialQueryWorkPhase::OriginProjection || Slot.Phase == ESpatialQueryWorkPhase::CandidateProjection)
		&& Slot.Input.Providers.Projection == 0) { Finish(Slot, ESpatialStatus::Unavailable); return; }
	if (Slot.Phase == ESpatialQueryWorkPhase::Navigation && Slot.Input.Providers.Navigation == 0)
	{ Finish(Slot, ESpatialStatus::Unavailable); return; }
	if (Slot.Phase != ESpatialQueryWorkPhase::Rays) { return; }
	while (Data.bPacketBuilding || Data.ScoredBlocks == Data.PacketCount)
	{
		const auto Prepared = Data.PreparePacket();
		if (Prepared == ESpatialStatus::Pending && Data.bNeedsPeek)
		{
			Slot.Phase = ESpatialQueryWorkPhase::CandidateProjection;
			if (Slot.Input.Providers.Projection == 0) { Finish(Slot, ESpatialStatus::Unavailable); }
			return;
		}
		if (Prepared != ESpatialStatus::Ready) { Finish(Slot, Prepared); return; }
		if (Data.Request.Overwatch)
		{
			Data.ResolvePacketPrefix();
			if (Data.ScoredBlocks == Data.PacketCount && Data.Cursor < Data.CandidateCount) { continue; }
		}
		break;
	}
	if (Data.ScoredBlocks == Data.PacketCount || !Data.CouldRank(Data.Candidates[Data.Blocks[Data.ScoredBlocks].Candidate]))
	{
		Data.RecordPruned();
		Data.Stats.BoundPruned += Data.PacketCount - Data.ScoredBlocks + Data.CandidateCount - Data.Cursor;
		Finish(Slot, Data.Result.Count == 0 ? ESpatialStatus::Empty : ESpatialStatus::Ready);
	}
	else if (Data.Stats.RaysSubmitted == Data.Request.Definition.RayLimit) { Finish(Slot, ESpatialStatus::RayBudgetExhausted); }
	else if (Slot.Input.Providers.Rays == 0) { Finish(Slot, ESpatialStatus::Unavailable); }
}
ESpatialStatus FSpatialQueryWorkState::Plan(std::uint64_t Tick, const FSpatialQueryWorkBudget& Budget) noexcept
{
	if (!ValidTime(Tick) || (bHasPlan && Tick <= LastPlannedTick) || Budget.Admissions > Config.MaxQueries
		|| Budget.NavigationSearches > Config.MaxQueries || Budget.DispatchRays > FSpatialLimits::MaxRays
		|| Budget.ProjectionRequests > Config.MaxQueries * FSpatialQueryLimits::MaxCandidates)
	{ return ESpatialStatus::InvalidInput; }
	if (Offered != QueryWorkStateNoOffer) { return ESpatialStatus::Busy; }
	Owner(Tick);
	LastPlannedTick = Tick; bHasPlan = true;
	Stats = {}; Remaining = Budget;
	Order();
	for (std::size_t OrderIndex = 0; OrderIndex < OrderedCount; ++OrderIndex)
	{
		auto& Slot = Slots[Ordered[OrderIndex]];
		if (!bStopped && !Slot.bAdmitted && Stats.Admissions < Budget.Admissions)
		{
			Slot.bAdmitted = true; ++Stats.Admissions;
			Slot.Phase = Slot.Input.bProjectOrigin ? ESpatialQueryWorkPhase::OriginProjection : ESpatialQueryWorkPhase::Generate;
		}
		Pump(Slot);
	}
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Cancel(std::uint64_t Tick, FSpatialQueryTicket Value) noexcept
{
	if (!ValidTime(Tick)) { return ESpatialStatus::InvalidInput; }
	auto* Slot = Find(Value);
	if (!Slot) { return ESpatialStatus::StaleRevision; }
	if (Offered != QueryWorkStateNoOffer) { (void)Abort(WorkTicket(Offered)); }
	Owner(Tick);
	if (Slot->Status == ESpatialStatus::Pending) { Finish(*Slot, ESpatialStatus::Cancelled); }
	CleanupGroups();
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Poll(FSpatialQueryTicket Value, FSpatialQueryResult& Out) noexcept
{
	if (Offered != QueryWorkStateNoOffer) { return ESpatialStatus::Busy; }
	auto* Slot = Find(Value);
	if (!Slot) { return ESpatialStatus::StaleRevision; }
	const auto Status = Slot->Status;
	if (Status == ESpatialStatus::Pending) { return Status; }
	if (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty) { Out = Slot->Result; }
	Slot->Result = {}; Slot->Input = {}; Slot->bUsed = false;
	CleanupGroups();
	return Status;
}
ESpatialStatus FSpatialQueryWorkState::Observe(FSpatialQueryTicket Value, FSpatialQueryWorkObservation& Out) const noexcept
{
	const auto* Slot = Find(Value);
	if (!Slot) { return ESpatialStatus::StaleRevision; }
	Out = {Slot->Phase, Slot->Status, Slot->Data->Stats, Slot->bAdmitted, Slot->bWaiting};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryWorkState::Detach(std::uint64_t Tick, ESpatialStatus Reason) noexcept
{
	if (!ValidTime(Tick) || Reason == ESpatialStatus::Pending || Reason == ESpatialStatus::Ready || Reason == ESpatialStatus::Empty
		|| Reason > ESpatialStatus::Expired) { return ESpatialStatus::InvalidInput; }
	if (Offered != QueryWorkStateNoOffer) { (void)Abort(WorkTicket(Offered)); }
	Owner(Tick); bStopped = true;
	for (auto& Slot : Slots)
	{
		if (!Slot.bUsed) { continue; }
		if (Slot.Status == ESpatialStatus::Pending) { Finish(Slot, Reason); }
		Slot.Result = {}; Slot.Input.Request.Query = {};
	}
	for (auto& Group : Groups) { Clear(Group); }
	return ESpatialStatus::Ready;
}
}
