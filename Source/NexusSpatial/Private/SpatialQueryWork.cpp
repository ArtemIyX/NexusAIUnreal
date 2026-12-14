#include "Spatial/SpatialQueryWork.h"
#include "SpatialQueryWorkState.h"

namespace Nexus::Spatial
{
FSpatialQueryWork::FSpatialQueryWork() noexcept = default;
FSpatialQueryWork::~FSpatialQueryWork() = default;
ESpatialStatus FSpatialQueryWork::Measure(const FSpatialQueryWorkConfig& Config, FSpatialQueryWorkPreparation& Out) noexcept
{
	return FSpatialQueryWorkState::Measure(Config, Out);
}
ESpatialStatus FSpatialQueryWork::Prepare(const FSpatialQueryWorkConfig& Config) noexcept
{
	if (State && State->HasQueries()) { return ESpatialStatus::Busy; }
	FSpatialQueryWorkPreparation Measurement;
	const auto Valid = Measure(Config, Measurement);
	if (Valid != ESpatialStatus::Ready) { return Valid; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FSpatialQueryWorkState>();
	if (!Candidate) { return ESpatialStatus::AllocationFailure; }
	const auto Status = Candidate->Prepare(Config);
	if (Status == ESpatialStatus::Ready) { State = std::move(Candidate); }
	return Status;
}
std::size_t FSpatialQueryWork::GetPreparedStorageBytes() const noexcept { return State ? State->StorageBytes() : sizeof(*this); }
ESpatialStatus FSpatialQueryWork::CanSubmitPrepared(std::uint64_t Tick, const FSpatialQueryPreparedRequest& Request) const noexcept
{ return State ? State->CanSubmit(Tick, Request) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::SubmitPrepared(std::uint64_t Tick, const FSpatialQueryPreparedRequest& Request, FSpatialQueryTicket& Out) noexcept
{ return State ? State->Submit(Tick, Request, nullptr, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::SubmitPrepared(std::uint64_t Tick, const FSpatialQueryPreparedRequest& Request,
	FSpatialQueryDiagnosticsPublicationPool& Pool, FSpatialQueryTicket& Out) noexcept
{ return State ? State->Submit(Tick, Request, &Pool, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::CanSetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) const noexcept
{ return State ? State->CanSet(Key, Current) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::SetTileRevision(const FSpatialTileKey& Key, const FSpatialRevision* Current) noexcept
{ return State ? State->Set(Key, Current) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::PlanTick(std::uint64_t Tick, const FSpatialQueryWorkBudget& Budget) noexcept
{ return State ? State->Plan(Tick, Budget) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::TakeProjectionWork(std::uint64_t Tag, FSpatialQueryProjectionWork& Out) noexcept
{ return State ? State->TakeProjection(Tag, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::TakeNavigationWork(std::uint64_t Tag, FSpatialQueryNavigationWork& Out) noexcept
{ return State ? State->TakeNavigation(Tag, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::TakeRayWork(std::uint64_t Tag, std::size_t Max, FSpatialQueryRayWork& Out) noexcept
{ return State ? State->TakeRays(Tag, Max, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::CommitDispatch(FSpatialQueryWorkTicket Ticket) noexcept
{ return State ? State->Commit(Ticket) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::AbortDispatch(FSpatialQueryWorkTicket Ticket) noexcept
{ return State ? State->Abort(Ticket) : ESpatialStatus::Unavailable; }
bool FSpatialQueryWork::IsDispatchPending(FSpatialQueryWorkTicket Ticket) const noexcept { return State && State->DispatchPending(Ticket); }
bool FSpatialQueryWork::HasReadyWork(std::uint64_t Tag, ESpatialQueryWorkKind Kind) const noexcept
{ return State && State->ReadyWork(Tag, Kind); }
ESpatialStatus FSpatialQueryWork::ApplyProjection(std::uint64_t Tick, FSpatialQueryWorkTicket Ticket, ESpatialStatus Status,
	const FSpatialNavLocation& Result) noexcept
{ return State ? State->ApplyProjection(Tick, Ticket, Status, Result) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::ApplyNavigation(std::uint64_t Tick, FSpatialQueryWorkTicket Ticket, ESpatialStatus Status,
	std::span<const FSpatialPathResult> Results) noexcept
{ return State ? State->ApplyNavigation(Tick, Ticket, Status, Results) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::ApplyRays(std::uint64_t Tick, FSpatialQueryWorkTicket Ticket, ESpatialStatus Status,
	std::span<const FSpatialRayHit> Results) noexcept
{ return State ? State->ApplyRays(Tick, Ticket, Status, Results) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::RequestCancel(std::uint64_t Tick, FSpatialQueryTicket Ticket) noexcept
{ return State ? State->Cancel(Tick, Ticket) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::Poll(FSpatialQueryTicket Ticket, FSpatialQueryResult& Out) noexcept
{ return State ? State->Poll(Ticket, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::Observe(FSpatialQueryTicket Ticket, FSpatialQueryWorkObservation& Out) const noexcept
{ return State ? State->Observe(Ticket, Out) : ESpatialStatus::Unavailable; }
ESpatialStatus FSpatialQueryWork::DetachAll(std::uint64_t Tick, ESpatialStatus Reason) noexcept
{ return State ? State->Detach(Tick, Reason) : ESpatialStatus::Unavailable; }
bool FSpatialQueryWork::IsDrained() const noexcept { return !State || State->Drained(); }
FSpatialQueryServiceStats FSpatialQueryWork::GetTickStats() const noexcept { return State ? State->Stats : FSpatialQueryServiceStats{}; }
}
