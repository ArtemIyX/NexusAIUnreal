#pragma once

#include "AIRuntime/RuntimeProviderData.h"
#include "Spatial/SpatialNavSnapshot.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t SpatialSourceContextSchema = 1;
struct FSpatialSourceKey
{
	Spatial::FSpatialRevision Revision;
	bool operator==(const FSpatialSourceKey&) const = default;
};
struct FSpatialSourceCatalogConfig
{
	std::uint32_t MaxRevisions = 64;
	std::uint64_t MaxRetainedBytes = 16 * 1024 * 1024;
	bool operator==(const FSpatialSourceCatalogConfig&) const = default;
};
struct FSpatialSourceCatalogCapacity
{
	std::uint64_t ReservedBytes = 0;
	std::uint64_t AllocationCount = 0;
	bool operator==(const FSpatialSourceCatalogCapacity&) const = default;
};
enum class ESpatialSourcePublicationStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidSource,
	AllocationFailure, UnknownRevision, InvalidConfiguration
};
class FSpatialSourceCatalogState;

// The two pure immutable objects survive the catalog. Caller-acquired copies have caller-side lifetime/budget responsibility.
class FSpatialSourceLease
{
public:
	FSpatialSourceLease() noexcept = default;
	[[nodiscard]] Spatial::FSpatialNavLease GetNav() const noexcept { return Nav; }
	[[nodiscard]] FProviderDataLease GetContext() const noexcept { return Context; }
	[[nodiscard]] FSpatialSourceKey GetKey() const noexcept { return Nav ? FSpatialSourceKey{Nav->GetRevision()} : FSpatialSourceKey{}; }
	[[nodiscard]] explicit operator bool() const noexcept { return Nav && Context; }
private:
	friend class FSpatialSourceCatalogState;
	Spatial::FSpatialNavLease Nav;
	FProviderDataLease Context;
};

// Calls may overlap via Busy. Moving/destruction requires quiescence. Publication is cold; Stop/Close never waits for it.
class NEXUSAIRUNTIME_API FSpatialSourcePublisher
{
public:
	FSpatialSourcePublisher() noexcept = default;
	~FSpatialSourcePublisher() noexcept;
	FSpatialSourcePublisher(FSpatialSourcePublisher&& Other) noexcept;
	FSpatialSourcePublisher& operator=(FSpatialSourcePublisher&& Other) noexcept;
	FSpatialSourcePublisher(const FSpatialSourcePublisher&) = delete;
	FSpatialSourcePublisher& operator=(const FSpatialSourcePublisher&) = delete;
	[[nodiscard]] ESpatialSourcePublicationStatus TryPublish(const Spatial::FSpatialNavLease& Nav, FSpatialSourceKey& OutKey) const noexcept;
private:
	friend class FSpatialSourceCatalogState;
	explicit FSpatialSourcePublisher(RuntimeSupport::TShared<FSpatialSourceCatalogState> InState) noexcept;
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
};
}
