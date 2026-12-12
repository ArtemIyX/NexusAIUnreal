#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialHostTrace.h"
#include "SpatialWorldState.h"
#include "Templates/UnrealTemplate.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/PlatformTime.h"
#endif

using namespace Nexus::Spatial;

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Spatial
{
class FSpatialAutomationCycles
{
public:
	explicit FSpatialAutomationCycles(std::uint64_t* InCycles)
		: Cycles(InCycles), Start(InCycles ? FPlatformTime::Cycles64() : 0)
	{
	}

	~FSpatialAutomationCycles()
	{
		if (Cycles)
		{
			*Cycles += FPlatformTime::Cycles64() - Start;
		}
	}

private:
	std::uint64_t* Cycles;
	std::uint64_t Start;
};
}

void UNexusSpatialWorldSubsystem::EnableAutomationTiming(bool bEnabled)
{
	if (IsInGameThread() && !bIsCallingProviders)
	{
		bCollectAutomationTiming = bEnabled;
		AutomationTiming = {};
	}
}

FSpatialWorldAutomationTiming UNexusSpatialWorldSubsystem::GetAutomationTiming() const
{
	return IsInGameThread() && !bIsCallingProviders ? AutomationTiming : FSpatialWorldAutomationTiming{};
}
#endif

void UNexusSpatialWorldSubsystem::Tick(float DeltaTime)
{
	if (!IsInGameThread() || !IsInitialized() || bIsCallingProviders || !State)
	{
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (bCollectAutomationTiming)
	{
		AutomationTiming = {};
	}
	const FSpatialAutomationCycles MeasureTick(bCollectAutomationTiming ? &AutomationTiming.TickCycles : nullptr);
#endif
	NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_WorldUpdate);
#if WITH_EDITOR
	if (CanContinueProviderCalls())
	{
		RetireDiscardedEditorTiles();
	}
#endif
	if (State && CanContinueProviderCalls())
	{
		const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
		Super::Tick(DeltaTime);
		{
			NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_PhysicsPump);
			State->Physics->Pump();
		}
		if (CanContinueProviderCalls())
		{
			AdvanceJobs();
		}
		if (CanContinueProviderCalls())
		{
			TickQueries();
		}
		if (CanContinueProviderCalls())
		{
			AdmitJobs();
		}
	}
	FinishProviderCalls();
}

void UNexusSpatialWorldSubsystem::AdvanceJobs()
{
	for (FSpatialWorldTile& Tile : State->Tiles)
	{
		if (!Tile.Job.IsBusy())
		{
			continue;
		}
		const FSpatialRevision Current = Tile.bIsRetired ? FSpatialRevision{} : Tile.Observation.Requested;
		FSpatialCoverLease Completed;
		ESpatialStatus Status;
		{
#if WITH_DEV_AUTOMATION_TESTS
			if (bCollectAutomationTiming)
			{
				++AutomationTiming.CoverAdvances;
			}
			const FSpatialAutomationCycles MeasureAdvance(bCollectAutomationTiming ? &AutomationTiming.CoverAdvanceCycles : nullptr);
#endif
			Status = Tile.Job.Advance(Current, Completed);
		}
		if (!CanContinueProviderCalls())
		{
			return;
		}
		if (Completed)
		{
			Tile.Observation.Active = MoveTemp(Completed);
		}
		if (Tile.bIsRetired && Status != ESpatialStatus::Pending)
		{
			Tile.Release();
		}
		else if (!Tile.bIsQueued)
		{
			Tile.Observation.Status = Status;
		}
	}
}

void UNexusSpatialWorldSubsystem::AdmitJobs()
{
	const std::size_t First = State->AdmissionCursor;
	std::size_t Admitted = 0;
	for (std::size_t Offset = 0; Offset < State->Tiles.size() && Admitted < FSpatialWorldState::AdmissionsPerTick; ++Offset)
	{
		const std::size_t Index = (First + Offset) % State->Tiles.size();
		FSpatialWorldTile& Tile = State->Tiles[Index];
		if (!Tile.bIsQueued || Tile.Job.IsBusy())
		{
			continue;
		}
		Tile.bIsQueued = false;
		++Admitted;
		State->AdmissionCursor = (Index + 1) % State->Tiles.size();
		{
#if WITH_DEV_AUTOMATION_TESTS
			if (bCollectAutomationTiming)
			{
				++AutomationTiming.CoverPrepares;
			}
			const FSpatialAutomationCycles MeasurePrepare(bCollectAutomationTiming ? &AutomationTiming.CoverPrepareCycles : nullptr);
#endif
			Tile.Observation.Status = Tile.Job.Prepare({});
		}
		if (Tile.Observation.Status == ESpatialStatus::Ready)
		{
#if WITH_DEV_AUTOMATION_TESTS
			if (bCollectAutomationTiming)
			{
				++AutomationTiming.CoverBegins;
			}
			const FSpatialAutomationCycles MeasureBegin(bCollectAutomationTiming ? &AutomationTiming.CoverBeginCycles : nullptr);
#endif
			Tile.Observation.Status = Tile.Job.Begin(*State, *State, Tile.Observation.Requested);
		}
		if (!CanContinueProviderCalls())
		{
			return;
		}
	}
}
