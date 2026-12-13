#include "SpatialUnrealClientState.h"

namespace Nexus::Spatial::UnrealClient
{
void PollPhysics(FState& State, FSpatialUnrealClientProgress&) noexcept
{
	FLink& Link = State.Links[1];
	unsigned Budget = 8;
	for (FWork& Work : Link.Work)
	{
		if (Budget == 0 || (Work.Phase != EWorkPhase::Native && Work.Phase != EWorkPhase::NativePending)) { continue; }
		--Budget;
		ESpatialStatus Status = ESpatialStatus::Unavailable;
		auto Provider = State.Physics;
		// Expiry is inclusive in Runtime. The earliest result admission is after this completed tick.
		const bool bExpired = Work.Expiry <= State.Tick;
		const bool bStale = Work.Epoch != Link.Epoch;
		AIRuntime::FSpatialLargeProviderRequest Request;
		const bool bDecoded = Decode(Link, Work, Request);
		const auto ExpectedCount = bDecoded ? Request.Rays.size() : 0;
		const auto SourceStatus = Provider ? ClassifySource(State, Work.Revision) : ESpatialStatus::Unavailable;
		if (Work.Phase == EWorkPhase::NativePending && Provider)
		{
			if (bStale) { Work.Outcome = AIRuntime::EProviderStatus::StaleRevision; }
			else if (Work.Outcome == AIRuntime::EProviderStatus::Ready)
			{
				if (bExpired || !bDecoded) { Work.Outcome = AIRuntime::EProviderStatus::Failed; }
				else if (SourceStatus != ESpatialStatus::Ready) { Work.Outcome = ProviderStatus(SourceStatus); }
			}
			FSpatialPoll Poll;
			{
				FNativeCall Call(State);
				if (Work.Outcome != AIRuntime::EProviderStatus::Ready || State.bClosing)
				{
					Provider->RequestCancel(Work.NativeTicket);
				}
				Poll = Provider->PollRays(Work.NativeTicket, Link.Hits);
				if (Poll.Status != ESpatialStatus::Pending) { Work.Phase = EWorkPhase::Native; }
			}
			Status = Poll.Status;
			if (State.bClosing) { ResetWork(State, Link, Work); continue; }
			// Withdrawal changes the eventual result, not ownership of a still-pending native ticket.
			if (Status == ESpatialStatus::Pending && Work.Phase == EWorkPhase::NativePending) { continue; }
			if (Work.Epoch != Link.Epoch) { Work.Outcome = AIRuntime::EProviderStatus::StaleRevision; }
			if (Work.Outcome != AIRuntime::EProviderStatus::Ready)
			{
				Work.ResultBytes = 0; Work.Phase = EWorkPhase::Result; continue;
			}
			if (Work.Epoch != Link.Epoch) { Status = ESpatialStatus::StaleRevision; }
			else if (bExpired) { Status = ESpatialStatus::Expired; }
			else if (!bDecoded) { Status = ESpatialStatus::InvalidInput; }
			else if (SourceStatus != ESpatialStatus::Ready) { Status = SourceStatus; }
			else if (Status == ESpatialStatus::Pending) { continue; }
			else if (Status == ESpatialStatus::Ready)
			{
				if (Poll.Count > Link.Hits.size() || Poll.Count != ExpectedCount
					|| AIRuntime::EncodeSpatialQueryRayResults(std::span{Link.Hits}.first(Poll.Count),
						Work.Result, Work.ResultBytes) != AIRuntime::ERuntimeStatus::Ready)
				{
					Status = ESpatialStatus::Failed;
				}
			}
		}
		else if (bExpired) { Status = ESpatialStatus::Expired; }
		else if (bStale) { Status = ESpatialStatus::StaleRevision; }
		else if (!bDecoded) { Status = ESpatialStatus::InvalidInput; }
		else if (Provider && (Status = SourceStatus) == ESpatialStatus::Ready)
		{
			{
				FNativeCall Call(State);
				Status = Provider->SubmitRays({Work.Revision, Request.Rays}, Work.NativeTicket);
				if (Status == ESpatialStatus::Pending) { Work.Phase = EWorkPhase::NativePending; }
			}
			if (State.bClosing) { ResetWork(State, Link, Work); continue; }
			if (Work.Epoch != Link.Epoch) { Status = ESpatialStatus::StaleRevision; }
			else if (Status == ESpatialStatus::Capacity || Status == ESpatialStatus::Pending) { continue; }
		}
		if (State.bClosing) { ResetWork(State, Link, Work); continue; }
		if (Work.Epoch != Link.Epoch) { Status = ESpatialStatus::StaleRevision; }
		Work.Outcome = ProviderStatus(Status); Work.Phase = EWorkPhase::Result;
		if (Status != ESpatialStatus::Ready) { Work.ResultBytes = 0; }
	}
}
}
