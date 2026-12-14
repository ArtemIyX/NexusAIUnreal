#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "ConditionVM/ConditionBundle.h"

namespace Nexus::AIRuntime
{
struct FRuntimeConditionBundleCatalogConfig
{
	bool bEnabled = false;
	std::uint32_t MaxRevisions = 4;
	std::uint64_t MaxRetainedBytes = 2 * 1024 * 1024;
	ConditionVM::FConditionBundleLimits BundleLimits;
	bool operator==(const FRuntimeConditionBundleCatalogConfig&) const = default;
};
struct FRuntimeConditionBundleCatalogCapacity
{
	std::uint64_t ReservedBytes = 0, AllocationCount = 0;
	bool operator==(const FRuntimeConditionBundleCatalogCapacity&) const = default;
};
enum class EConditionBundlePublicationStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidBundle,
	AllocationFailure, UnknownRevision, InvalidConfiguration
};
class FRuntimeConditionBundleCatalogState;
// Publication retains immutable portable storage; Close never waits for a publisher.
class NEXUSAIRUNTIME_API FConditionBundlePublisher
{
public:
	FConditionBundlePublisher() noexcept = default;
	~FConditionBundlePublisher() noexcept;
	FConditionBundlePublisher(FConditionBundlePublisher&&) noexcept;
	FConditionBundlePublisher& operator=(FConditionBundlePublisher&&) noexcept;
	FConditionBundlePublisher(const FConditionBundlePublisher&) = delete;
	FConditionBundlePublisher& operator=(const FConditionBundlePublisher&) = delete;
	[[nodiscard]] EConditionBundlePublicationStatus TryPublish(const ConditionVM::FConditionBundleLease& Bundle, ConditionVM::FConditionBundleKey& OutKey) const noexcept;
private:
	friend class FRuntimeConditionBundleCatalogState;
	explicit FConditionBundlePublisher(RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> InState) noexcept;
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> State;
};
}
