#include "Spatial/SpatialEditorPreviewController.h"
#include "SpatialEditorPreviewState.h"
#include "Runtime/UnrealRuntimeBootstrap.h"
#include "Engine/World.h"
#include "Templates/UnrealTemplate.h"
#include "Misc/CoreDelegates.h"
#include <thread>

namespace Nexus::Spatial::Editor
{
namespace Tests
{
std::atomic_uint32_t PreviewFailures{0};
std::atomic_uint64_t PreviewStates{0}, PreviewPumps{0}, PreviewNativeClients{0};
}
FSpatialEditorPreviewState::FSpatialEditorPreviewState() noexcept
{
	Tests::PreviewStates.fetch_add(1, std::memory_order_relaxed);
}
FSpatialEditorPreviewState::~FSpatialEditorPreviewState()
{
	FinishClose();
	Tests::PreviewStates.fetch_sub(1, std::memory_order_relaxed);
}
void FSpatialEditorPreviewState::Close()
{
	bCloseRequested = true;
	RemoveRegistrations();
	if (!bPumping) { FinishClose(); }
}
void FSpatialEditorPreviewState::RemoveRegistrations()
{
	if (PumpHandle.IsValid())
	{
		const auto Handle = PumpHandle;
		PumpHandle.Reset();
		FCoreDelegates::OnEndFrame.Remove(Handle);
		Tests::PreviewPumps.fetch_sub(1, std::memory_order_relaxed);
	}
	if (CleanupHandle.IsValid())
	{
		const auto Handle = CleanupHandle;
		CleanupHandle.Reset();
		FWorldDelegates::OnWorldCleanup.Remove(Handle);
	}
}
void FSpatialEditorPreviewState::FinishClose()
{
	RemoveRegistrations();
	if (bClosed) { return; }
	bClosed = true;
	if (Display) { Display->Abandon(); }
	if (Client) { (void)Client->Close(); }
	if (Native.IsValid()) { BeginCloseSpatialUnrealClient(Native); }
	if (Host)
	{
		(void)Host->RequestStop();
		// Native owners remain on this thread until the independent worker actually exits.
		while (Host->Join() != AIRuntime::ERuntimeWorkerStatus::Ready) { std::this_thread::yield(); }
	}
	if (Bootstrap) { (void)Bootstrap->Close(); }
	if (Native.IsValid())
	{
		FinishCloseSpatialUnrealClientAfterRuntimeStopped(Native);
		Native = {};
		Tests::PreviewNativeClients.fetch_sub(1, std::memory_order_relaxed);
	}
	Client.reset();
	Host.reset();
	Bootstrap.reset();
	if (Status == ESpatialStatus::Pending) { Status = ESpatialStatus::Cancelled; }
}
void FSpatialEditorPreviewState::Pump()
{
	if (!IsInGameThread() || bPumping || bClosed || Status != ESpatialStatus::Pending) { return; }
	{
		const TGuardValue<bool> Pumping(bPumping, true);
		auto Work = [&]()
		{
			UWorld* CurrentWorld = World.Get();
			if (!CurrentWorld || CurrentWorld->bIsTearingDown) { Status = ESpatialStatus::Cancelled; bCloseRequested = true; return; }
			AIRuntime::FRuntimeWorkerObservation Observation;
			if (Host->TryObserve(Observation) == AIRuntime::ERuntimeWorkerStatus::Ready)
			{
				LastTick = Observation.Runtime.Clock.Tick;
			}
			if (LastTick > Config.LifetimeTicks) { Status = ESpatialStatus::Expired; return; }
			if (bTrackSource && !IsSpatialUnrealSourceCurrent(Native, Address))
			{ Status = ESpatialStatus::StaleRevision; return; }
			FSpatialUnrealClientProgress NativeProgress;
			const auto NativeStatus = PumpSpatialUnrealNativeIO(Native, LastTick, NativeProgress);
			if (bCloseRequested) { return; }
			if (NativeStatus != ESpatialStatus::Ready && NativeStatus != ESpatialStatus::Pending)
			{ Status = NativeStatus; return; }
			AIRuntime::FSpatialClientProgress Progress;
			const auto Pumped = Client->Pump({}, Progress);
			if (Pumped.Status != AIRuntime::ESpatialClientStatus::Ready && Pumped.Status != AIRuntime::ESpatialClientStatus::Busy)
			{ Status = Pumped.Status == AIRuntime::ESpatialClientStatus::Closed ? ESpatialStatus::Cancelled : ESpatialStatus::Failed; return; }
			(void)Host->Notify();
			RequestViewportFrames();
			if (bQuerySubmitted)
			{
				Status = Display->Advance();
				return;
			}
			AIRuntime::FSpatialClientTileMirror Mirror;
			const auto Read = Client->ReadTileMirror(Tile, Mirror);
			if (Read.Status != AIRuntime::ESpatialClientStatus::Ready || !Mirror.bRegistered) { return; }
			// Query admission waits for the owned terrain mutation and a newer completed tile observation.
			if (Progress.Queued != 0 || Mirror.Observation.Requested != Query.Revision
				|| Mirror.Observation.bCoverQueued || Mirror.Observation.bCoverBusy)
			{ return; }
			if (Query.Overwatch && TerrainOperation != 0)
			{
				if (Mirror.LastOperation < TerrainOperation) { return; }
				if (Mirror.LastOperation != TerrainOperation || Mirror.LastResult.Status != AIRuntime::ESpatialClientStatus::Ready
					|| Mirror.LastResult.Server.Status != AIRuntime::ERuntimeStatus::Ready
					|| Mirror.LastResult.Outcome != AITransport::ERequestOutcome::Completed)
				{
					const auto Failed = Mirror.LastResult.Server.Spatial;
					Status = Failed != ESpatialStatus::Ready && Failed != ESpatialStatus::Pending ? Failed : ESpatialStatus::Failed;
					return;
				}
				if (!bTerrainAcknowledged)
				{
					bTerrainAcknowledged = true;
					TerrainAckTick = Mirror.Observation.Tick;
					return;
				}
				if (Mirror.Observation.Tick <= TerrainAckTick || Mirror.Observation.bTerrainQueued
					|| Mirror.Observation.TerrainStatus == ESpatialStatus::Pending) { return; }
				if (Mirror.Observation.TerrainStatus != ESpatialStatus::Ready) { Status = Mirror.Observation.TerrainStatus; return; }
				if (Mirror.Observation.TerrainRevision != Query.Revision) { Status = ESpatialStatus::StaleRevision; return; }
			}
			else if (Mirror.Observation.bTerrainQueued) { return; }
			const auto Cover = Mirror.Observation.CoverStatus;
			if (Cover == ESpatialStatus::Pending) { return; }
			if (Cover != ESpatialStatus::Ready && Cover != ESpatialStatus::Empty)
			{
				if (!Query.Overwatch && !Query.Definition.bAllowsNavFallback) { Status = Cover; return; }
				Query.Source = AIRuntime::ESpatialQueryInputSource::NavigationFallback;
			}
			const auto Submitted = Display->Begin(Client, Tile, Query);
			if (bCloseRequested) { return; }
			if (Submitted == ESpatialStatus::Pending) { bQuerySubmitted = true; }
			else if (Submitted != ESpatialStatus::Capacity) { Status = Submitted; }
		};
		Work();
	}
	if (bCloseRequested) { FinishClose(); }
}
}
