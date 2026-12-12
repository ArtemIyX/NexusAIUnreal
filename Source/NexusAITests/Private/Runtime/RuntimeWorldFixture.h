#pragma once

#include "Runtime/NexusAIWorldSubsystem.h"
#include "Runtime/UnrealRuntimeHost.h"
#include "AIRuntime/RuntimeWorker.h"

class UWorld;

namespace Nexus::AIRuntime::Tests
{
class FRuntimeWorldFixture
{
public:
	~FRuntimeWorldFixture();
	[[nodiscard]] bool Start(EWorldType::Type Type = EWorldType::Game);
	void Stop();
	[[nodiscard]] UNexusAIWorldSubsystem* GetSubsystem() const { return Subsystem; }

private:
	UWorld* World = nullptr;
	UNexusAIWorldSubsystem* Subsystem = nullptr;
};

// These helpers block the external management/game thread; only the pure host is observed by background work.
[[nodiscard]] bool ObserveRuntimeHost(RuntimeSupport::TShared<FUnrealRuntimeHost> Host,
	FRuntimeWorkerObservation& Out, bool bRequirePaused = false);
[[nodiscard]] bool ProveRuntimeProgressDuringStall(RuntimeSupport::TShared<FUnrealRuntimeHost> Host,
	std::uint64_t& Before, std::uint64_t& After);
[[nodiscard]] bool ReleaseRuntimeHandlesOffGameThread(RuntimeSupport::TShared<FUnrealRuntimeHost>& Host,
	RuntimeSupport::TShared<FUnrealRuntimeClientEndpoint>& Client, AITransport::FSnapshotLease& Lease);
}
