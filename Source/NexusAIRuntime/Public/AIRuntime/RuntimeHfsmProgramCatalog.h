#pragma once
#include "AIRuntime/RuntimeHfsmProgram.h"

namespace Nexus::AIRuntime
{
struct FRuntimeHfsmProgramCatalogConfig
{
	bool bEnabled = false;
	std::uint32_t MaxRevisions = 4;
	std::uint64_t MaxRetainedBytes = 2 * 1024 * 1024;
	FRuntimeHfsmProgramLimits ProgramLimits;
	bool operator==(const FRuntimeHfsmProgramCatalogConfig&) const = default;
};
struct FRuntimeHfsmProgramCatalogCapacity { std::uint64_t ReservedBytes = 0, AllocationCount = 0; };
enum class EHfsmProgramPublicationStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidProgram, AllocationFailure, UnknownRevision, InvalidConfiguration
};
class FRuntimeHfsmProgramCatalogState;
class NEXUSAIRUNTIME_API FHfsmProgramPublisher
{
public:
	FHfsmProgramPublisher() noexcept = default;
	~FHfsmProgramPublisher() noexcept;
	FHfsmProgramPublisher(FHfsmProgramPublisher&&) noexcept;
	FHfsmProgramPublisher& operator=(FHfsmProgramPublisher&&) noexcept;
	FHfsmProgramPublisher(const FHfsmProgramPublisher&) = delete;
	FHfsmProgramPublisher& operator=(const FHfsmProgramPublisher&) = delete;
	[[nodiscard]] EHfsmProgramPublicationStatus TryPublish(const FRuntimeHfsmProgramLease&, FRuntimeHfsmProgramKey&) const noexcept;
private:
	friend class FRuntimeHfsmProgramCatalogState;
	explicit FHfsmProgramPublisher(RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState>) noexcept;
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> State;
};
}
