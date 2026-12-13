#include "SpatialUnrealClientState.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"

namespace Nexus::Spatial::UnrealClient
{
namespace
{
FDelegateHandle SpatialClientRegistration, SpatialClientUnregistration, SpatialClientPreActor, SpatialClientCleanup;
void RetireDirty(FState& State) noexcept
{
	if (State.NativeDepth != 0 || State.bRetiring) { return; }
	State.bRetiring = true;
	++State.NativeDepth;
	if (State.bNavDirty || State.bClosing) { State.Navigation.reset(); }
	if ((State.bPhysicsDirty || State.bClosing) && State.Physics)
	{
		auto Retiring = std::move(State.Physics);
		Retiring->BeginShutdown();
		for (FWork& Work : State.Links[1].Work)
		{
			if (Work.Phase == EWorkPhase::NativePending)
			{
				static_cast<void>(Retiring->PollRays(Work.NativeTicket, State.Links[1].Hits));
				Work.Phase = State.bClosing ? EWorkPhase::Free : EWorkPhase::Result;
				Work.Outcome = AIRuntime::EProviderStatus::StaleRevision; Work.ResultBytes = 0;
			}
		}
	}
	--State.NativeDepth;
	State.bRetiring = false;
}
void FactoryChanged(const FName& Type, IModularFeature*) noexcept
{
	if (!IsInGameThread()) { return; }
	const bool bNav = Type == INexusSpatialNavFactory::GetFeatureName();
	const bool bRays = Type == INexusSpatialPhysicsFactory::GetFeatureName();
	if (!bNav && !bRays) { return; }
	for (auto& Entry : Registry)
	{
		auto State = Entry;
		if (!State || State->bClosing) { continue; }
		FLink& Link = State->Links[bNav ? 0 : 1];
		if (Link.Epoch != UINT64_MAX) { ++Link.Epoch; }
		else { State->bClosing = true; }
		Link.bWantActive = false; Link.bDirty = true; Link.bReplace = true;
		if (bNav) { State->bNavDirty = true; State->NavStatus = ESpatialStatus::Unavailable; }
		else { State->bPhysicsDirty = true; State->PhysicsStatus = ESpatialStatus::Unavailable; }
		RetireDirty(*State);
	}
}
void PreActorTick(UWorld* World, ELevelTick, float) noexcept
{
	if (!IsInGameThread() || !World || !World->bInTick) { return; }
	for (auto& Entry : Registry)
	{
		auto State = Entry;
		if (!State || State->bClosing || State->NativeDepth != 0 || State->bPhysicsDirty || State->World.Get() != World || !State->Physics) { continue; }
		FNativeCall Call(*State);
		auto Provider = State->Physics;
		Provider->Pump();
	}
}
void WorldCleanup(UWorld* World, bool, bool) noexcept
{
	if (!IsInGameThread()) { return; }
	for (auto& Entry : Registry)
	{
		auto State = Entry;
		if (!State || State->World.Get() != World) { continue; }
		State->bClosing = true;
		State->bNavDirty = true; State->bPhysicsDirty = true;
		RetireNative(*State);
	}
}
}
void EnsureDelegates() noexcept
{
	if (SpatialClientRegistration.IsValid()) { return; }
	auto& Features = IModularFeatures::Get();
	SpatialClientRegistration = Features.OnModularFeatureRegistered().AddStatic(&FactoryChanged);
	SpatialClientUnregistration = Features.OnModularFeatureUnregistered().AddStatic(&FactoryChanged);
	SpatialClientPreActor = FWorldDelegates::OnWorldPreActorTick.AddStatic(&PreActorTick);
	SpatialClientCleanup = FWorldDelegates::OnWorldCleanup.AddStatic(&WorldCleanup);
}
void ReleaseDelegatesIfEmpty() noexcept
{
	for (const auto& Entry : Registry) { if (Entry) { return; } }
	auto& Features = IModularFeatures::Get();
	Features.OnModularFeatureRegistered().Remove(SpatialClientRegistration);
	Features.OnModularFeatureUnregistered().Remove(SpatialClientUnregistration);
	FWorldDelegates::OnWorldPreActorTick.Remove(SpatialClientPreActor);
	FWorldDelegates::OnWorldCleanup.Remove(SpatialClientCleanup);
	SpatialClientRegistration.Reset(); SpatialClientUnregistration.Reset(); SpatialClientPreActor.Reset(); SpatialClientCleanup.Reset();
}
void RetireNative(FState& State) noexcept
{
	RetireDirty(State);
	if (State.NativeDepth != 0 || State.bRetiring) { return; }
	if (State.bClosing)
	{
		for (FLink& Link : State.Links)
		{
			for (FWork& Work : Link.Work) { ResetWork(State, Link, Work); }
		}
		State.World.Reset();
	}
}
void AfterNativeCall(FState& State) noexcept
{
	if (State.NativeDepth != 0) { return; }
	RetireNative(State);
	if (State.bFinishing)
	{
		for (std::size_t Index = 0; Index < Registry.size(); ++Index)
		{
			if (Registry[Index].get() == &State)
			{
				FinishCloseSpatialUnrealClientAfterRuntimeStopped({State.Generation, static_cast<std::uint32_t>(Index)});
				break;
			}
		}
	}
}
void RefreshNative(FState& State) noexcept
{
	if (State.NativeDepth != 0 || State.bClosing) { return; }
	RetireDirty(State);
	UWorld* World = State.World.Get();
	if (!World || World->bIsTearingDown) { State.bClosing = true; RetireNative(State); return; }
	auto& Features = IModularFeatures::Get();
	if (State.bNavDirty)
	{
		State.bNavDirty = false;
		const auto Epoch = State.Links[0].Epoch;
		const auto Name = INexusSpatialNavFactory::GetFeatureName();
		if (Features.GetModularFeatureImplementationCount(Name) == 1)
		{
			FNativeCall Call(State);
			RuntimeSupport::TShared<INavQuery> Candidate;
			auto* Factory = static_cast<INexusSpatialNavFactory*>(Features.GetModularFeatureImplementation(Name, 0));
			const auto Status = Factory->Create(*World, Candidate);
			if (!State.bClosing && Epoch == State.Links[0].Epoch)
			{
				State.NavStatus = Status; State.Navigation = std::move(Candidate);
				if (State.Navigation)
				{
					for (FSource& Source : State.Source)
					{
						if (Source.Nav && SourceCurrent(State, Source))
						{
							FSpatialNavLease Refreshed;
							if (State.Navigation->AcquireTile(Source.Address.Revision, Refreshed) == ESpatialStatus::Ready)
							{
								Source.Nav = std::move(Refreshed);
							}
							if (State.bClosing || State.bNavDirty) { break; }
						}
					}
				}
			}
		}
		State.Links[0].bWantActive = static_cast<bool>(State.Navigation); State.Links[0].bDirty = true;
	}
	if (State.bPhysicsDirty && !State.bClosing)
	{
		State.bPhysicsDirty = false;
		const auto Epoch = State.Links[1].Epoch;
		const auto Name = INexusSpatialPhysicsFactory::GetFeatureName();
		if (Features.GetModularFeatureImplementationCount(Name) == 1)
		{
			FNativeCall Call(State);
			RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Candidate;
			auto* Factory = static_cast<INexusSpatialPhysicsFactory*>(Features.GetModularFeatureImplementation(Name, 0));
			const auto Status = Factory->Create(*World, Candidate);
			if (!State.bClosing && Epoch == State.Links[1].Epoch)
			{
				State.PhysicsStatus = Status; State.Physics = std::move(Candidate);
				if (State.Physics)
				{
					for (const FSource& Source : State.Source)
					{
						if (Source.Nav && SourceCurrent(State, Source))
						{
							const auto& Revision = Source.Address.Revision;
							static_cast<void>(State.Physics->SetTileRevision(Revision.Key, &Revision));
							if (State.bClosing || State.bPhysicsDirty) { break; }
						}
					}
				}
			}
		}
		State.Links[1].bWantActive = static_cast<bool>(State.Physics); State.Links[1].bDirty = true;
	}
}
}

namespace Nexus::Spatial
{
using namespace UnrealClient;
void BeginCloseSpatialUnrealClient(FSpatialUnrealClientHandle Client) noexcept
{
	auto State = Find(Client);
	if (!State) { return; }
	State->bClosing = true; State->bNavDirty = true; State->bPhysicsDirty = true;
	RetireNative(*State);
}
bool IsSpatialUnrealClientNativeQuiescent(FSpatialUnrealClientHandle Client) noexcept
{
	auto State = Find(Client);
	return State && State->NativeDepth == 0 && !State->bRetiring && !State->Navigation && !State->Physics;
}
void FinishCloseSpatialUnrealClientAfterRuntimeStopped(FSpatialUnrealClientHandle Client) noexcept
{
	auto State = Find(Client);
	if (!State) { return; }
	BeginCloseSpatialUnrealClient(Client);
	if (!IsSpatialUnrealClientNativeQuiescent(Client)) { State->bFinishing = true; return; }
	for (FLink& Link : State->Links)
	{
		Link.Ports.Requests.RequestClose(); Link.Results.Close();
		Link.Ports.Controller->Close();
	}
	Registry[Client.Slot].reset();
	ReleaseDelegatesIfEmpty();
}
}
