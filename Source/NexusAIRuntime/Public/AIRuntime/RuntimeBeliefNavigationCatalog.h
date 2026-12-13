#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "Beliefs/BeliefNavigationSnapshot.h"

namespace Nexus::AIRuntime
{
struct FRuntimeBeliefNavigationCatalogConfig
{
	bool bEnabled = false;
	std::uint32_t MaxRevisions = 4;
	std::uint64_t MaxRetainedBytes = 2 * 1024 * 1024;
	Beliefs::FBeliefNavigationLimits SnapshotLimits;
	bool operator==(const FRuntimeBeliefNavigationCatalogConfig&) const = default;
};
struct FRuntimeBeliefNavigationCatalogCapacity
{
	std::uint64_t ReservedBytes = 0, AllocationCount = 0;
	bool operator==(const FRuntimeBeliefNavigationCatalogCapacity&) const = default;
};
enum class EBeliefNavigationPublicationStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidNavigation,
	AllocationFailure, UnknownRevision, InvalidConfiguration
};
class FRuntimeBeliefNavigationCatalogState;
// Copies of published snapshots retain only immutable portable graph storage.
// Calls may overlap via Busy. Moving/destruction requires quiescence; Close never waits for a publisher.
class NEXUSAIRUNTIME_API FBeliefNavigationPublisher
{
public:
	FBeliefNavigationPublisher() noexcept = default;
	~FBeliefNavigationPublisher() noexcept;
	FBeliefNavigationPublisher(FBeliefNavigationPublisher&&) noexcept;
	FBeliefNavigationPublisher& operator=(FBeliefNavigationPublisher&&) noexcept;
	FBeliefNavigationPublisher(const FBeliefNavigationPublisher&) = delete;
	FBeliefNavigationPublisher& operator=(const FBeliefNavigationPublisher&) = delete;
	[[nodiscard]] EBeliefNavigationPublicationStatus TryPublish(const Beliefs::FBeliefNavigationLease& Navigation, Beliefs::FBeliefNavigationKey& OutKey) const noexcept;
private:
	friend class FRuntimeBeliefNavigationCatalogState;
	explicit FBeliefNavigationPublisher(RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> InState) noexcept;
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> State;
};
}
