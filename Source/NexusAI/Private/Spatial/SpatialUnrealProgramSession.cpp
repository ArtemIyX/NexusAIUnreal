#include "Spatial/SpatialUnrealProgramSession.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace Nexus::Spatial
{
struct FSpatialUnrealProgramSession::FState
{
	FState() noexcept = default;

	void Attach(UWorld& InWorld) noexcept
	{
		World = &InWorld;
		Tick = FWorldDelegates::OnWorldPreActorTick.AddRaw(this, &FState::Pump);
		Cleanup = FWorldDelegates::OnWorldCleanup.AddRaw(this, &FState::WorldCleanup);
		Unregistered = IModularFeatures::Get().OnModularFeatureUnregistered().AddRaw(this, &FState::FactoryRemoved);
	}

	~FState()
	{
		FWorldDelegates::OnWorldPreActorTick.Remove(Tick);
		FWorldDelegates::OnWorldCleanup.Remove(Cleanup);
		IModularFeatures::Get().OnModularFeatureUnregistered().Remove(Unregistered);
		Retire();
	}

	void Retire() noexcept
	{
		bRetireRequested = true;
		if (bCalling || bRetired)
		{
			return;
		}
		bRetired = true;
		const TGuardValue<bool> InNativeCall(bCalling, true);
		Runtime.RequestCancel();
		if (Physics)
		{
			// Native shutdown detaches callbacks and guarantees terminal replies on next poll.
			Physics->BeginShutdown();
		}
		if (Runtime.IsPending())
		{
			FSpatialProgramResult Discarded;
			static_cast<void>(Runtime.Advance(Revision, 0, Discarded));
		}
		const ESpatialStatus Released = Runtime.Reset();
		ensureMsgf(Released == ESpatialStatus::Ready, TEXT("Spatial program provider did not drain after native shutdown."));
		Physics.reset();
	}

	void WorldCleanup(UWorld* InWorld, bool, bool) noexcept
	{
		if (World.Get() == InWorld)
		{
			Retire();
		}
	}

	void FactoryRemoved(const FName& Type, IModularFeature*) noexcept
	{
		if (Type == INexusSpatialNavFactory::GetFeatureName() || Type == INexusSpatialPhysicsFactory::GetFeatureName())
		{
			Retire();
		}
	}

	void Pump(UWorld* InWorld, ELevelTick, float) noexcept
	{
		if (bRetired || bCalling || !Physics || World.Get() != InWorld || !InWorld || !InWorld->bInTick)
		{
			return;
		}
		bCalling = true;
		Physics->Pump();
		EndCall();
	}

	void EndCall() noexcept
	{
		bCalling = false;
		if (bRetireRequested)
		{
			Retire();
		}
		else if (bCancelRequested)
		{
			bCancelRequested = false;
			Cancel();
		}
	}

	void Cancel() noexcept
	{
		if (bCalling)
		{
			bCancelRequested = true;
			return;
		}
		bCalling = true;
		Runtime.RequestCancel();
		// Cancelling is idempotent and can cause callbacks requesting the same cancellation.
		bCancelRequested = false;
		EndCall();
	}

	TWeakObjectPtr<UWorld> World;
	FSpatialRevision Revision;
	FDelegateHandle Tick;
	FDelegateHandle Cleanup;
	FDelegateHandle Unregistered;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Physics;
	AIRuntime::FRuntimeSpatialProgramSession Runtime;
	bool bCalling = false;
	bool bRetireRequested = false;
	bool bCancelRequested = false;
	bool bRetired = false;
};

FSpatialUnrealProgramSession::FSpatialUnrealProgramSession() noexcept = default;
FSpatialUnrealProgramSession::~FSpatialUnrealProgramSession()
{
	checkf(!State || IsInGameThread(), TEXT("Spatial native providers must be released on the game thread."));
}

ESpatialStatus FSpatialUnrealProgramSession::Prepare(UWorld& World, const FSpatialRevision& Revision,
	const FSpatialPathContext& Path, double ProjectionDistance, double MaxPathCost,
	std::span<const FSpatialProgramMeasurementExtension> Extensions) noexcept
{
	if (!IsInGameThread() || World.bIsTearingDown || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (bPreparing || (State && (State->bCalling || State->Runtime.IsPending())))
	{
		return ESpatialStatus::Busy;
	}
	const TGuardValue<bool> Preparing(bPreparing, true);
	auto Prepared = RuntimeSupport::TryMakeUnique<FState>();
	if (!Prepared)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Prepared->Revision = Revision;
	Prepared->Attach(World);
	Prepared->bCalling = true;
	ESpatialStatus Status = ESpatialStatus::Ready;
	RuntimeSupport::TShared<INavQuery> Navigation;
	auto& Features = IModularFeatures::Get();
	const FName NavFeature = INexusSpatialNavFactory::GetFeatureName();
	const FName PhysicsFeature = INexusSpatialPhysicsFactory::GetFeatureName();
	if (Features.GetModularFeatureImplementationCount(NavFeature) == 1)
	{
		auto* Factory = static_cast<INexusSpatialNavFactory*>(Features.GetModularFeatureImplementation(NavFeature, 0));
		Status = Factory->Create(World, Navigation);
	}
	if (Status == ESpatialStatus::Ready && !Prepared->bRetireRequested &&
		Features.GetModularFeatureImplementationCount(PhysicsFeature) == 1)
	{
		auto* Factory = static_cast<INexusSpatialPhysicsFactory*>(Features.GetModularFeatureImplementation(PhysicsFeature, 0));
		Status = Factory->Create(World, Prepared->Physics);
		if (Status == ESpatialStatus::Ready && Prepared->Physics && !Prepared->bRetireRequested)
		{
			Status = Prepared->Physics->SetTileRevision(Revision.Key, &Revision);
		}
	}
	if (Status == ESpatialStatus::Ready && !Prepared->bRetireRequested)
	{
		Status = Prepared->Runtime.Prepare(std::move(Navigation), Prepared->Physics, Path,
			ProjectionDistance, MaxPathCost, Extensions);
	}
	Prepared->EndCall();
	if (Prepared->bRetired)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Status == ESpatialStatus::Ready)
	{
		State = std::move(Prepared);
	}
	return Status;
}

ESpatialStatus FSpatialUnrealProgramSession::Begin(const FSpatialProgramRequest& Request) noexcept
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || State->bRetired || !State->World.IsValid())
	{
		return ESpatialStatus::Unavailable;
	}
	if (bPreparing || State->bCalling)
	{
		return ESpatialStatus::Busy;
	}
	if (Request.Revision != State->Revision)
	{
		return ESpatialStatus::StaleRevision;
	}
	State->bCalling = true;
	const ESpatialStatus Status = State->Runtime.Begin(Request);
	State->EndCall();
	return State->bRetired ? ESpatialStatus::StaleRevision : Status;
}

ESpatialStatus FSpatialUnrealProgramSession::Advance(const FSpatialRevision& Current,
	std::size_t WorkQuota, FSpatialProgramResult& Out) noexcept
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!State || State->bRetired)
	{
		return ESpatialStatus::Unavailable;
	}
	if (bPreparing || State->bCalling)
	{
		return ESpatialStatus::Busy;
	}
	State->bCalling = true;
	FSpatialProgramResult Candidate;
	const ESpatialStatus Status = State->Runtime.Advance(Current, WorkQuota, Candidate);
	State->EndCall();
	if (State->bRetired)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Status == ESpatialStatus::Ready)
	{
		Out = Candidate;
	}
	return Status;
}

void FSpatialUnrealProgramSession::RequestCancel() noexcept
{
	if (IsInGameThread() && State && !State->bRetired && !bPreparing)
	{
		State->Cancel();
	}
}

std::span<const FSpatialProgramCandidateDiagnostic> FSpatialUnrealProgramSession::GetDiagnostics() const noexcept
{
	return IsInGameThread() && State && !State->bRetired
		? State->Runtime.GetDiagnostics() : std::span<const FSpatialProgramCandidateDiagnostic>{};
}
}
