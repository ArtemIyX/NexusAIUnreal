#include "Runtime/UnrealRuntimeBootstrap.h"
#include "UnrealRuntimeBootstrapState.h"

#include <thread>

namespace Nexus::AIRuntime
{
FUnrealRuntimeBootstrapState::~FUnrealRuntimeBootstrapState() noexcept
{
	while (Close() == ERuntimeWorkerStatus::Busy) { std::this_thread::yield(); }
}
ERuntimeWorkerStatus FUnrealRuntimeBootstrapState::Close() noexcept
{
	if (Clients.Utility) { static_cast<void>(Clients.Utility->Close()); }
	if (Clients.Spatial) { static_cast<void>(Clients.Spatial->Close()); }
	if (bClosed) { return ERuntimeWorkerStatus::Ready; }
	if (bStarted)
	{
		const auto Stopped = Host->RequestStop();
		if (Stopped == ERuntimeWorkerStatus::Busy) { return Stopped; }
		const auto Joined = Host->Join();
		if (Joined == ERuntimeWorkerStatus::Busy || Joined == ERuntimeWorkerStatus::SelfJoin) { return Joined; }
		bClosed = true;
		return Joined != ERuntimeWorkerStatus::Ready ? Joined : Stopped;
	}
	if (Instance)
	{
		const auto Stopped = Instance->Stop();
		if (Stopped == ERuntimeStatus::Busy) { return ERuntimeWorkerStatus::Busy; }
		bClosed = true;
		if (Stopped != ERuntimeStatus::Ready && Stopped != ERuntimeStatus::NotPrepared) { return ERuntimeWorkerStatus::RuntimeFailure; }
	}
	bClosed = true;
	return ERuntimeWorkerStatus::Ready;
}
FUnrealRuntimeBootstrap::FUnrealRuntimeBootstrap() noexcept = default;
FUnrealRuntimeBootstrap::~FUnrealRuntimeBootstrap() noexcept = default;

ERuntimeWorkerStatus FUnrealRuntimeBootstrap::StartHost(EUnrealRuntimeHostMode Mode,
	RuntimeSupport::TShared<FUnrealRuntimeHost>& OutHost) noexcept
{
	if (!State) { return ERuntimeWorkerStatus::NotStarted; }
	if (State->bClosed || State->bStarted) { return ERuntimeWorkerStatus::InvalidTransition; }
	const auto Started = State->Host->Start(State->Instance, State->Owner, {}, Mode);
	if (Started != ERuntimeWorkerStatus::Ready) { return Started; }
	State->bStarted = true;
	OutHost = State->Host;
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FUnrealRuntimeBootstrap::Close() noexcept
{
	return State ? State->Close() : ERuntimeWorkerStatus::Ready;
}
}
