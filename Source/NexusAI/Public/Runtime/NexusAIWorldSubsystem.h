#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusAIWorldSubsystem.generated.h"

namespace Nexus::AIRuntime { class FUnrealRuntimeHost; }
namespace Nexus::Utility { class FUtilityClientSession; }

// Optional lifecycle owner; simulation and transport storage belong to pure handles.
UCLASS()
class NEXUSAI_API UNexusAIWorldSubsystem final : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> GetHostHandle() const;
	[[nodiscard]] Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> GetClientSession() const;

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	Nexus::RuntimeSupport::TShared<Nexus::AIRuntime::FUnrealRuntimeHost> Host;
	Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> Session;
};
