#pragma once

#include "AIRuntime/RuntimeSpatialSourceCatalog.h"

#include <atomic>

namespace Nexus::AIRuntime
{
struct FSpatialSourceCatalogEntryView
{
	FSpatialSourceKey Key;
	FSpatialSourceLease Lease;
	std::uint64_t RetainedBytes = 0;
};
class FSpatialSourcePublication;
namespace Tests { struct FSpatialSourceCatalogTestAccess; }

// All prefix reads acquire immutable committed entries. Close keeps those entries readable for stopped manifest export.
class FSpatialSourceCatalogState
{
public:
	FSpatialSourceCatalogState() noexcept = default;
	FSpatialSourceCatalogState(const FSpatialSourceCatalogState&) = delete;
	FSpatialSourceCatalogState& operator=(const FSpatialSourceCatalogState&) = delete;
	FSpatialSourceCatalogState(FSpatialSourceCatalogState&&) = delete;
	FSpatialSourceCatalogState& operator=(FSpatialSourceCatalogState&&) = delete;
	[[nodiscard]] static ESpatialSourcePublicationStatus Measure(const FSpatialSourceCatalogConfig& Config, FSpatialSourceCatalogCapacity& Out) noexcept;
	[[nodiscard]] static ESpatialSourcePublicationStatus Prepare(const FSpatialSourceCatalogConfig& Config, RuntimeSupport::TShared<FSpatialSourceCatalogState>& Out) noexcept;
	[[nodiscard]] static FSpatialSourcePublisher MakePublisher(const RuntimeSupport::TShared<FSpatialSourceCatalogState>& State) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] ESpatialSourcePublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix, FSpatialSourceCatalogEntryView& Out) const noexcept;
	[[nodiscard]] ESpatialSourcePublicationStatus Find(FSpatialSourceKey Key, std::uint32_t VisiblePrefix, FSpatialSourceLease& Out) const noexcept;
	[[nodiscard]] FSpatialSourceCatalogConfig GetConfig() const noexcept { return Config; }
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
private:
	friend class FSpatialSourcePublisher;
	friend class FSpatialSourcePublication;
	friend struct Tests::FSpatialSourceCatalogTestAccess;
	[[nodiscard]] static ESpatialSourcePublicationStatus BeginPublish(const RuntimeSupport::TShared<FSpatialSourceCatalogState>& State,
		const Spatial::FSpatialNavLease& Nav, FSpatialSourcePublication& Out) noexcept;
	struct FEntry
	{
		FSpatialSourceCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
	static constexpr std::uint64_t CountMask = ClosedBit - 1;
	FSpatialSourceCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
	bool bPrepared = false;
};

// One internal transaction also provides a callback-free test seam between candidate initialization and atomic commit.
class FSpatialSourcePublication
{
public:
	FSpatialSourcePublication() noexcept = default;
	~FSpatialSourcePublication() noexcept;
	FSpatialSourcePublication(const FSpatialSourcePublication&) = delete;
	FSpatialSourcePublication& operator=(const FSpatialSourcePublication&) = delete;
	[[nodiscard]] ESpatialSourcePublicationStatus Commit(FSpatialSourceKey& Out) noexcept;
private:
	friend class FSpatialSourceCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FSpatialSourceCatalogState> State;
	FSpatialSourceKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
}
