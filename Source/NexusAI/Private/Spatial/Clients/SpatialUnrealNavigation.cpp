#include "SpatialUnrealClientState.h"

namespace Nexus::Spatial::UnrealClient
{
namespace
{
ESpatialStatus LoadExposure(FState& State, const AIRuntime::FSpatialLargeProviderRequest& Request,
	FSpatialExposureLease& Out) noexcept
{
	if (Request.Exposure.PublicationId == 0) { return Request.ExposureBytes.empty() ? ESpatialStatus::Ready : ESpatialStatus::InvalidInput; }
	if (Request.Exposure.Source != Request.Revision) { return ESpatialStatus::StaleRevision; }
	FExposure* Empty = nullptr;
	for (FExposure& Entry : State.Exposure)
	{
		if (Entry.Key == Request.Exposure)
		{
			if (!Entry.Raster || !FSpatialExposureCodec::Matches(*Entry.Raster, Request.ExposureBytes)) { return ESpatialStatus::InvalidInput; }
			Out = Entry.Raster; return ESpatialStatus::Ready;
		}
		if (!Entry.Raster && !Empty) { Empty = &Entry; }
	}
	if (!Empty) { return ESpatialStatus::Capacity; }
	constexpr auto MaximumStorage = sizeof(RuntimeSupport::Detail::FSharedAllocation<FSpatialExposureRaster>)
		+ FSpatialExposureRaster::MaxCells * sizeof(FSpatialExposureCell);
	if (MaximumStorage > ExposureBudget - State.ExposureBytes) { return ESpatialStatus::Capacity; }
	FSpatialExposureLease Candidate;
	const auto Status = FSpatialExposureCodec::Load(Request.ExposureBytes, Candidate);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Candidate->GetSource() != Request.Revision) { return ESpatialStatus::StaleRevision; }
	Empty->Key = Request.Exposure; Empty->Bytes = Candidate->GetRetainedStorageBytes(); Empty->Raster = Candidate;
	State.ExposureBytes += Empty->Bytes; Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}
}
void RunNavigation(FState& State) noexcept
{
	FLink& Link = State.Links[0];
	unsigned Budget = 2;
	for (std::size_t Offset = 0; Offset < WorkSlots; ++Offset)
	{
		FWork& Work = Link.Work[(Link.Cursor + Offset) % WorkSlots];
		if (Work.Phase != EWorkPhase::Native || Budget == 0) { continue; }
		--Budget;
		AIRuntime::FSpatialLargeProviderRequest Request;
		ESpatialStatus Status = ESpatialStatus::Unavailable;
		if (Work.Expiry <= State.Tick) { Status = ESpatialStatus::Expired; }
		else if (Work.Epoch != Link.Epoch) { Status = ESpatialStatus::StaleRevision; }
		else if (!Decode(Link, Work, Request)) { Status = ESpatialStatus::InvalidInput; }
		else if (State.Navigation && (Status = ClassifySource(State, Work.Revision)) == ESpatialStatus::Ready)
		{
			auto Provider = State.Navigation;
			if (Request.Kind == AIRuntime::ESpatialProviderWork::QueryNavigation)
			{
				FSpatialReachabilityRequest Reach;
				Reach.Origin = Request.Origin; Reach.Destinations = Request.Destinations; Reach.MaxCost = Request.MaxCost;
				Reach.MaxSearchNodes = Request.MaxSearchNodes; Reach.Path.Profile = Request.Path;
				Status = LoadExposure(State, Request, Reach.Path.Exposure);
				if (Status == ESpatialStatus::Ready)
				{
					FNativeCall Call(State);
					Status = Provider->TestReachability(Work.Revision, Reach, Link.Paths);
				}
				if (Status == ESpatialStatus::Ready)
				{
					if (AIRuntime::EncodeSpatialNavigationResults(std::span{Link.Paths}.first(Request.Destinations.size()),
						Work.Result, Work.ResultBytes) != AIRuntime::ERuntimeStatus::Ready) { Status = ESpatialStatus::Failed; }
				}
			}
			else
			{
				FSpatialNavLocation Projected;
				{
					FNativeCall Call(State);
					Status = Provider->Project(Work.Revision, {Request.Origin.Position, Request.ProjectionDistance}, Projected);
				}
				if (Status == ESpatialStatus::Ready
					&& AIRuntime::EncodeSpatialProjectionResult(Projected, Work.Result, Work.ResultBytes) != AIRuntime::ERuntimeStatus::Ready)
				{
					Status = ESpatialStatus::Failed;
				}
			}
		}
		if (State.bClosing) { ResetWork(State, Link, Work); continue; }
		if (Work.Epoch != Link.Epoch) { Status = ESpatialStatus::StaleRevision; }
		Work.Outcome = ProviderStatus(Status);
		if (Status != ESpatialStatus::Ready) { Work.ResultBytes = 0; }
		Work.Phase = EWorkPhase::Result;
	}
}
}
