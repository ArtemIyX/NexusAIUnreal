#pragma once
#include "AIRuntime/RuntimeBeliefNavigationCatalog.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FRuntimeBeliefNavigationCatalogEntryView
{
	Beliefs::FBeliefNavigationKey Key;
	Beliefs::FBeliefNavigationLease Lease;
	std::uint64_t RetainedBytes = 0;
};
class FRuntimeBeliefNavigationPublication;
class FRuntimeBeliefNavigationCatalogState
{
public:
	[[nodiscard]] static EBeliefNavigationPublicationStatus Measure(const FRuntimeBeliefNavigationCatalogConfig& Config, FRuntimeBeliefNavigationCatalogCapacity& Out) noexcept;
	[[nodiscard]] static EBeliefNavigationPublicationStatus Prepare(const FRuntimeBeliefNavigationCatalogConfig& Config, RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& Out) noexcept;
	[[nodiscard]] static FBeliefNavigationPublisher MakePublisher(const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& State) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EBeliefNavigationPublicationStatus Find(Beliefs::FBeliefNavigationKey Key, std::uint32_t VisiblePrefix, Beliefs::FBeliefNavigationLease& Out) const noexcept;
	[[nodiscard]] EBeliefNavigationPublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix, FRuntimeBeliefNavigationCatalogEntryView& Out) const noexcept;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
	[[nodiscard]] FRuntimeBeliefNavigationCatalogConfig GetConfig() const noexcept { return Config; }
	[[nodiscard]] static EBeliefNavigationPublicationStatus BeginPublish(const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& State,
		const Beliefs::FBeliefNavigationLease& Navigation, FRuntimeBeliefNavigationPublication& Out) noexcept;
private:
	friend class FRuntimeBeliefNavigationPublication;
	struct FEntry
	{
		FRuntimeBeliefNavigationCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63, CountMask = ClosedBit - 1;
	FRuntimeBeliefNavigationCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
};
class FRuntimeBeliefNavigationPublication
{
public:
	FRuntimeBeliefNavigationPublication() noexcept = default;
	~FRuntimeBeliefNavigationPublication() noexcept;
	FRuntimeBeliefNavigationPublication(const FRuntimeBeliefNavigationPublication&) = delete;
	FRuntimeBeliefNavigationPublication& operator=(const FRuntimeBeliefNavigationPublication&) = delete;
	[[nodiscard]] EBeliefNavigationPublicationStatus Commit(Beliefs::FBeliefNavigationKey& Out) noexcept;
private:
	friend class FRuntimeBeliefNavigationCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> State;
	Beliefs::FBeliefNavigationKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
}
