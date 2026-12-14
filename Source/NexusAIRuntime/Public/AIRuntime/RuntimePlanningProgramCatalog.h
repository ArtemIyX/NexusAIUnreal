#pragma once
#include "AIRuntime/RuntimePlanningProgram.h"
namespace Nexus::AIRuntime
{
struct FRuntimePlanningProgramCatalogConfig
{
	bool bEnabled = false;
	std::uint32_t MaxRevisions = 4;
	std::size_t MaxRetainedBytes = 2 * 1024 * 1024;
	FRuntimePlanningProgramLimits ProgramLimits;
	bool operator==(const FRuntimePlanningProgramCatalogConfig&) const = default;
};
struct FRuntimePlanningProgramCatalogCapacity { std::size_t ReservedBytes = 0, AllocationCount = 0; };
enum class EPlanningProgramPublicationStatus : std::uint8_t { Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidProgram, AllocationFailure, UnknownRevision, InvalidConfiguration };
class FRuntimePlanningProgramCatalogState;
class NEXUSAIRUNTIME_API FPlanningProgramPublisher
{
public:
	FPlanningProgramPublisher() noexcept = default;
	[[nodiscard]] EPlanningProgramPublicationStatus TryPublish(const FRuntimePlanningProgramLease&, FRuntimePlanningProgramKey&) noexcept;
private:
	friend class FRuntimePlanningProgramCatalogState;
	explicit FPlanningProgramPublisher(RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> InState) noexcept : State(std::move(InState)) {}
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> State;
};
}
