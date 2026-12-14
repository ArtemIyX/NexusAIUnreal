#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "AIRuntime/RuntimeTypes.h"
#include "NexusAIWorldSubsystem.generated.h"

namespace Nexus::AIRuntime { class FUnrealRuntimeHost; class FSpatialClientSession; struct FUnrealRuntimeClientHandles; }
namespace Nexus::Utility { class FUtilityClientSession; }

// Optional lifecycle owner; simulation and transport storage belong to pure handles.
UCLASS()
class NEXUSAI_API UNexusAIWorldSubsystem final : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	void OnWorldBeginPlay(UWorld& InWorld) override;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> GetHostHandle() const;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> GetClientSession() const;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FSpatialClientSession> GetSpatialSession() const;
	[[nodiscard]] Nexus::AIRuntime::ERuntimeStatus AcquireClientSessions(Nexus::AIRuntime::FUnrealRuntimeClientHandles& Out);

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	[[nodiscard]] Nexus::AIRuntime::ERuntimeStatus EnsureRuntime() const;
	mutable Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> Host;
	mutable Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> Session;
	mutable Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FSpatialClientSession> SpatialSession;
	mutable std::uint64_t ClientGeneration = 0;
	mutable std::uint32_t ClientSlot = 0;
	mutable bool bPreparingRuntime = false;
	bool bInitializedRuntime = false;
	std::uint64_t LifecycleEpoch = 0;
};
