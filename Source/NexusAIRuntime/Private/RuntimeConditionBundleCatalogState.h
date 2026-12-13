#pragma once
#include "AIRuntime/RuntimeConditionBundleCatalog.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FRuntimeConditionBundleCatalogEntryView
{
	ConditionVM::FConditionBundleKey Key;
	ConditionVM::FConditionBundleLease Lease;
	std::uint64_t RetainedBytes = 0;
};
class FRuntimeConditionBundlePublication;
class FRuntimeConditionBundleCatalogState
{
public:
	[[nodiscard]] static EConditionBundlePublicationStatus Measure(const FRuntimeConditionBundleCatalogConfig& Config, FRuntimeConditionBundleCatalogCapacity& Out) noexcept;
	[[nodiscard]] static EConditionBundlePublicationStatus Prepare(const FRuntimeConditionBundleCatalogConfig& Config, RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& Out) noexcept;
	[[nodiscard]] static FConditionBundlePublisher MakePublisher(const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& State) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EConditionBundlePublicationStatus Find(ConditionVM::FConditionBundleKey Key, std::uint32_t VisiblePrefix, ConditionVM::FConditionBundleLease& Out) const noexcept;
	[[nodiscard]] EConditionBundlePublicationStatus ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix, FRuntimeConditionBundleCatalogEntryView& Out) const noexcept;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
	[[nodiscard]] FRuntimeConditionBundleCatalogConfig GetConfig() const noexcept { return Config; }
	[[nodiscard]] static EConditionBundlePublicationStatus BeginPublish(const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& State,
		const ConditionVM::FConditionBundleLease& Bundle, FRuntimeConditionBundlePublication& Out) noexcept;
private:
	friend class FRuntimeConditionBundlePublication;
	struct FEntry
	{
		FRuntimeConditionBundleCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63, CountMask = ClosedBit - 1;
	FRuntimeConditionBundleCatalogConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
};
class FRuntimeConditionBundlePublication
{
public:
	FRuntimeConditionBundlePublication() noexcept = default;
	~FRuntimeConditionBundlePublication() noexcept;
	FRuntimeConditionBundlePublication(const FRuntimeConditionBundlePublication&) = delete;
	FRuntimeConditionBundlePublication& operator=(const FRuntimeConditionBundlePublication&) = delete;
	[[nodiscard]] EConditionBundlePublicationStatus Commit(ConditionVM::FConditionBundleKey& Out) noexcept;
private:
	friend class FRuntimeConditionBundleCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> State;
	ConditionVM::FConditionBundleKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
}
