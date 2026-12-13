#pragma once

#include "AIRuntime/RuntimeSpatialExposureCatalog.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FSpatialExposureCatalogEntryView
{
	FSpatialExposureKey Key;
	FSpatialExposureCatalogLease Lease;
	// Actual raster allocation size; shared input allocations are charged only once in the catalog total.
	std::uint64_t RetainedBytes = 0;
};
class FSpatialExposurePublication;
namespace Tests { struct FSpatialExposureCatalogTestAccess; }

// Prepare/destruction require quiescent operations. Acquired prefixes and committed entries remain readable after Close.
class FSpatialExposureCatalogState
{
public:
	FSpatialExposureCatalogState() noexcept = default;
	FSpatialExposureCatalogState(const FSpatialExposureCatalogState&) = delete;
	FSpatialExposureCatalogState& operator=(const FSpatialExposureCatalogState&) = delete;
	FSpatialExposureCatalogState(FSpatialExposureCatalogState&&) = delete;
	FSpatialExposureCatalogState& operator=(FSpatialExposureCatalogState&&) = delete;
	[[nodiscard]] static ESpatialExposurePublicationStatus Measure(const FSpatialExposureCatalogConfig& Config, FSpatialExposureCatalogCapacity& Out) noexcept;
	[[nodiscard]] static ESpatialExposurePublicationStatus Prepare(const FSpatialExposureCatalogConfig& Config, RuntimeSupport::TShared<FSpatialExposureCatalogState>& Out) noexcept;
	[[nodiscard]] static FSpatialExposurePublisher MakePublisher(const RuntimeSupport::TShared<FSpatialExposureCatalogState>& State) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] ESpatialExposurePublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix, FSpatialExposureCatalogEntryView& Out) const noexcept;
	[[nodiscard]] ESpatialExposurePublicationStatus Find(FSpatialExposureKey Key, std::uint32_t VisiblePrefix, FSpatialExposureCatalogLease& Out) const noexcept;
	[[nodiscard]] FSpatialExposureCatalogConfig GetConfig() const noexcept { return Config; }
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
private:
	friend class FSpatialExposurePublisher;
	friend class FSpatialExposurePublication;
	friend struct Tests::FSpatialExposureCatalogTestAccess;
	[[nodiscard]] static ESpatialExposurePublicationStatus BeginPublish(const RuntimeSupport::TShared<FSpatialExposureCatalogState>& State,
		std::uint64_t PublicationId, const Spatial::FSpatialExposureLease& Exposure, FSpatialExposurePublication& Out) noexcept;
	struct FEntry
	{
		FSpatialExposureCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
	static constexpr std::uint64_t CountMask = ClosedBit - 1;
	FSpatialExposureCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
	bool bPrepared = false;
};

// Callback-free seam between candidate initialization and atomic publication.
class FSpatialExposurePublication
{
public:
	FSpatialExposurePublication() noexcept = default;
	~FSpatialExposurePublication() noexcept;
	FSpatialExposurePublication(const FSpatialExposurePublication&) = delete;
	FSpatialExposurePublication& operator=(const FSpatialExposurePublication&) = delete;
	[[nodiscard]] ESpatialExposurePublicationStatus Commit(FSpatialExposureKey& Out) noexcept;
private:
	friend class FSpatialExposureCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
	FSpatialExposureKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
}
