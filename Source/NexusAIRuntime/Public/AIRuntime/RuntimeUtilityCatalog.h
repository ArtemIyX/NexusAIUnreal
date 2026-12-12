#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "Utility/UtilityRuntimeProfile.h"

#include <cstdint>

namespace Nexus::AIRuntime
{
struct FUtilityRevisionKey
{
	std::uint32_t Profile = 0;
	std::uint64_t Revision = 0;
	bool operator==(const FUtilityRevisionKey&) const = default;
};

struct FUtilityCatalogConfig
{
	std::uint32_t MaxRevisions = 16;
	std::uint64_t MaxRetainedProfileBytes = 16 * 1024 * 1024;
	bool operator==(const FUtilityCatalogConfig&) const = default;
};

enum class EUtilityPublicationStatus : std::uint8_t
{
	Ready,
	Busy,
	Closed,
	NotPrepared,
	Full,
	ByteCapacity,
	IdentityConflict,
	InvalidProfile,
	AllocationFailure,
	UnknownRevision,
	InvalidConfiguration,
};

class FUtilityCatalogState;

// Calls may overlap; moving or destroying this handle requires quiescence.
class NEXUSAIRUNTIME_API FUtilityRevisionPublisher
{
public:
	FUtilityRevisionPublisher() noexcept = default;
	~FUtilityRevisionPublisher() noexcept;
	FUtilityRevisionPublisher(FUtilityRevisionPublisher&&) noexcept;
	FUtilityRevisionPublisher& operator=(FUtilityRevisionPublisher&&) noexcept;
	FUtilityRevisionPublisher(const FUtilityRevisionPublisher&) = delete;
	FUtilityRevisionPublisher& operator=(const FUtilityRevisionPublisher&) = delete;

	[[nodiscard]] EUtilityPublicationStatus TryPublish(
		const Utility::FUtilityRuntimeProfileLease& Profile, FUtilityRevisionKey& OutKey) const noexcept;

private:
	friend class FUtilityCatalogState;
	explicit FUtilityRevisionPublisher(RuntimeSupport::TShared<FUtilityCatalogState> InState) noexcept;

	RuntimeSupport::TShared<FUtilityCatalogState> State;
};
}
