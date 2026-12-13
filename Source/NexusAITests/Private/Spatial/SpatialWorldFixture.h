#pragma once

#include "Runtime/UnrealRuntimeBootstrap.h"
#include "Engine/World.h"
#include "Spatial/SpatialUnrealProviderClient.h"

class UWorld;

namespace Nexus::Spatial::Tests
{
struct FSpatialFixtureRuntime;

class FSpatialWorldFixture
{
public:
	FSpatialWorldFixture() noexcept;
	~FSpatialWorldFixture();
	[[nodiscard]] bool Start(EWorldType::Type Type = EWorldType::Game);
	[[nodiscard]] bool StartRuntime(AIRuntime::EUnrealRuntimeHostMode Mode = AIRuntime::EUnrealRuntimeHostMode::Manual);
	// Native geometry fixtures may attach their existing world; this fixture does not destroy that world.
	[[nodiscard]] bool StartRuntime(UWorld& InWorld,
		AIRuntime::EUnrealRuntimeHostMode Mode = AIRuntime::EUnrealRuntimeHostMode::Manual);
	void Step(int32 Count = 1);
	[[nodiscard]] bool PumpIO(FSpatialUnrealClientProgress* OutNativeProgress = nullptr);
	[[nodiscard]] AIRuntime::ERuntimeStatus AdvanceAI(std::uint64_t Count, AIRuntime::FRuntimeAdvanceResult& Out);
	void Stop();
	[[nodiscard]] UWorld* GetWorld() const { return World; }
	[[nodiscard]] RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> GetClientSession() const noexcept;
	[[nodiscard]] RuntimeSupport::TShared<AIRuntime::FUnrealRuntimeHost> GetRuntimeHost() const noexcept;
	[[nodiscard]] FSpatialUnrealClientHandle GetNativeClientHandle() const noexcept;
	[[nodiscard]] bool PublishSource(const FSpatialRevision& Revision);
	[[nodiscard]] AIRuntime::FSpatialRequestProviders GetCoverProviders() const noexcept;
	[[nodiscard]] AIRuntime::FSpatialQueryProviders GetQueryProviders() const noexcept;

private:
	UWorld* World = nullptr;
	bool bOwnsWorld = false;
	RuntimeSupport::TShared<FSpatialFixtureRuntime> Runtime;
};
}
