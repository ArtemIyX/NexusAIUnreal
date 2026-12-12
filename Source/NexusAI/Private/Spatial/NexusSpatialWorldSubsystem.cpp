#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "SpatialHostTrace.h"
#include "SpatialWorldState.h"
#include "Features/IModularFeatures.h"
#include "Engine/World.h"
#include "Templates/UnrealTemplate.h"

DEFINE_LOG_CATEGORY_STATIC(LogNexusSpatialWorld, Log, All);

using namespace Nexus::Spatial;

UNexusSpatialWorldSubsystem::UNexusSpatialWorldSubsystem() = default;
UNexusSpatialWorldSubsystem::~UNexusSpatialWorldSubsystem() = default;

void UNexusSpatialWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bIsStopping = false;
	IModularFeatures& Features = IModularFeatures::Get();
	Registration = Features.OnModularFeatureRegistered().AddUObject(this, &UNexusSpatialWorldSubsystem::OnFactoryChanged);
	Unregistration = Features.OnModularFeatureUnregistered().AddUObject(this, &UNexusSpatialWorldSubsystem::OnFactoryChanged);
}

void UNexusSpatialWorldSubsystem::Deinitialize()
{
	bIsStopping = true;
	IModularFeatures& Features = IModularFeatures::Get();
	Features.OnModularFeatureRegistered().Remove(Registration);
	Features.OnModularFeatureUnregistered().Remove(Unregistration);
	FinishProviderCalls();
	Super::Deinitialize();
}

bool UNexusSpatialWorldSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
#if WITH_EDITOR
	if (Type == EWorldType::Editor)
	{
		return true;
	}
#endif
	return Type == EWorldType::Game || Type == EWorldType::PIE || Type == EWorldType::GamePreview;
}

#if WITH_EDITOR
bool UNexusSpatialWorldSubsystem::IsTickableInEditor() const
{
	return State && !bIsStopping;
}
#endif

TStatId UNexusSpatialWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UNexusSpatialWorldSubsystem, STATGROUP_Tickables);
}

ESpatialStatus UNexusSpatialWorldSubsystem::ResolveProviders()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || bIsStopping)
	{
		return ESpatialStatus::Unavailable;
	}
	if (State)
	{
		return ESpatialStatus::Ready;
	}
	IModularFeatures& Features = IModularFeatures::Get();
	const FName NavName = INexusSpatialNavFactory::GetFeatureName();
	const FName PhysicsName = INexusSpatialPhysicsFactory::GetFeatureName();
	const int32 NavCount = Features.GetModularFeatureImplementationCount(NavName);
	const int32 PhysicsCount = Features.GetModularFeatureImplementationCount(PhysicsName);
	if (NavCount > 1 || PhysicsCount > 1)
	{
		return ESpatialStatus::Failed;
	}
	if (NavCount != 1 || PhysicsCount != 1)
	{
		return ESpatialStatus::Unavailable;
	}

	const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
	Nexus::RuntimeSupport::TShared<FSpatialWorldState> NewState = Nexus::RuntimeSupport::TryMakeShared<FSpatialWorldState>(*this);
	if (!NewState)
	{
		return ESpatialStatus::AllocationFailure;
	}
	INexusSpatialNavFactory* NavFactory = static_cast<INexusSpatialNavFactory*>(Features.GetModularFeatureImplementation(NavName, 0));
	INexusSpatialPhysicsFactory* PhysicsFactory = static_cast<INexusSpatialPhysicsFactory*>(Features.GetModularFeatureImplementation(PhysicsName, 0));
	if (!NavFactory || !PhysicsFactory)
	{
		return ESpatialStatus::Unavailable;
	}
	const ESpatialStatus NavStatus = NavFactory->Create(*World, NewState->Navigation);
	if (!CanContinueProviderCalls())
	{
		return ESpatialStatus::Unavailable;
	}
	if (NavStatus != ESpatialStatus::Ready || !NewState->Navigation)
	{
		return NavStatus == ESpatialStatus::Ready ? ESpatialStatus::Failed : NavStatus;
	}
	const ESpatialStatus PhysicsStatus = PhysicsFactory->Create(*World, NewState->Physics);
	if (!CanContinueProviderCalls())
	{
		if (NewState->Physics)
		{
			NewState->Physics->BeginShutdown();
		}
		return ESpatialStatus::Unavailable;
	}
	if (PhysicsStatus != ESpatialStatus::Ready || !NewState->Physics)
	{
		return PhysicsStatus == ESpatialStatus::Ready ? ESpatialStatus::Failed : PhysicsStatus;
	}
	State = MoveTemp(NewState);
	return ESpatialStatus::Ready;
}

bool UNexusSpatialWorldSubsystem::CanContinueProviderCalls() const
{
	const UWorld* World = GetWorld();
	return !bIsStopping && !bIsProviderSetDirty && IsValid(World) && !World->bIsTearingDown;
}

void UNexusSpatialWorldSubsystem::OnFactoryChanged(const FName& Type, IModularFeature*)
{
	if (!IsInGameThread()
		|| (Type != INexusSpatialNavFactory::GetFeatureName() && Type != INexusSpatialPhysicsFactory::GetFeatureName()))
	{
		return;
	}
	bIsProviderSetDirty = true;
	FinishProviderCalls();
}

void UNexusSpatialWorldSubsystem::FinishProviderCalls()
{
	if (bIsCallingProviders)
	{
		return;
	}
	if (!CanContinueProviderCalls())
	{
		StopProviders();
	}
	bIsProviderSetDirty = false;
}

void UNexusSpatialWorldSubsystem::StopProviders()
{
	NEXUS_SPATIAL_HOST_SCOPE(NexusSpatial_ProviderRetire);
	if (!State)
	{
		return;
	}
	const TGuardValue<bool> CallingProviders(bIsCallingProviders, true);
	Nexus::RuntimeSupport::TShared<FSpatialWorldState> Retiring = MoveTemp(State);
	Retiring->bIsDraining = true;
	for (FSpatialWorldTile& Tile : Retiring->Tiles)
	{
		Tile.Job.RequestCancel();
	}
	Retiring->Physics->BeginShutdown();
	DrainQueries(*Retiring);
	for (FSpatialWorldTile& Tile : Retiring->Tiles)
	{
		if (Tile.Job.IsBusy() && Tile.Job.Advance({}, Tile.Observation.Active) == ESpatialStatus::Pending)
		{
			UE_LOG(LogNexusSpatialWorld, Error, TEXT("Spatial physics provider failed to acknowledge detached work during shutdown."));
		}
	}
}
