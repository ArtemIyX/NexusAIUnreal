#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AITransport/EndpointRegistry.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusAIWorldSubsystem.generated.h"

namespace Nexus::AIRuntime
{
class FUnrealRuntimeHost;

// Pure external handles only. Queue roles remain serialized by their external owner.
struct FUnrealRuntimeClientEndpoint
{
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
	AITransport::FDuplexPort Data;
};
}

// Optional engine lifecycle owner. Simulation and storage belong to the independently owned host.
UCLASS()
class NEXUSAI_API UNexusAIWorldSubsystem final : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	// External client operations; obtain shared handles on the game thread before handing them to another owner.
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> GetHostHandle() const;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeClientEndpoint> GetClientEndpoint() const;

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> Host;
	Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeClientEndpoint> Client;
};
