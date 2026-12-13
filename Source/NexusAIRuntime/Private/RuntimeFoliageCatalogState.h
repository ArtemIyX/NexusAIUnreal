#pragma once
#include "AIRuntime/RuntimeFoliage.h"
#include <atomic>

namespace Nexus::AIRuntime
{
struct FRuntimeFoliageCatalogEntryView
{
	FRuntimeFoliageKey Key;
	FRuntimeFoliageSceneLease Lease;
	std::uint64_t RetainedBytes = 0;
};
class FRuntimeFoliagePublication;
class FRuntimeFoliageCatalogState
{
public:
	[[nodiscard]] static EFoliageSceneStatus Measure(const FRuntimeFoliageConfig& Config, FRuntimeFoliageCatalogCapacity& Out) noexcept;
	[[nodiscard]] static EFoliageSceneStatus Prepare(const FRuntimeFoliageConfig& Config, RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& Out) noexcept;
	[[nodiscard]] static FRuntimeFoliagePublisher MakePublisher(const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& State) noexcept;
	[[nodiscard]] std::uint32_t PublishedCount() const noexcept;
	[[nodiscard]] bool IsClosed() const noexcept;
	void Close() noexcept;
	[[nodiscard]] EFoliageSceneStatus Find(FRuntimeFoliageKey Key, std::uint32_t VisiblePrefix, FRuntimeFoliageSceneLease& Out) const noexcept;
	[[nodiscard]] EFoliageSceneStatus ReadEntry(std::uint32_t Index, std::uint32_t VisiblePrefix, FRuntimeFoliageCatalogEntryView& Out) const noexcept;
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept;
	[[nodiscard]] FRuntimeFoliageConfig GetConfig() const noexcept { return Config; }
	[[nodiscard]] static EFoliageSceneStatus BeginPublish(const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& State,
		const FRuntimeFoliageSceneLease& Scene, FRuntimeFoliagePublication& Out) noexcept;
private:
	friend class FRuntimeFoliagePublication;
	struct FEntry
	{
		FRuntimeFoliageCatalogEntryView View;
		std::uint64_t CumulativeBytes = 0;
	};
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63, CountMask = ClosedBit - 1;
	FRuntimeFoliageConfig Config;
	RuntimeSupport::FBuffer<FEntry> Entries;
	std::atomic_uint64_t Published{0};
	std::atomic_flag Writer = ATOMIC_FLAG_INIT;
};
class FRuntimeFoliagePublication
{
public:
	FRuntimeFoliagePublication() noexcept = default;
	~FRuntimeFoliagePublication() noexcept;
	FRuntimeFoliagePublication(const FRuntimeFoliagePublication&) = delete;
	FRuntimeFoliagePublication& operator=(const FRuntimeFoliagePublication&) = delete;
	[[nodiscard]] EFoliageSceneStatus Commit(FRuntimeFoliageKey& Out) noexcept;
private:
	friend class FRuntimeFoliageCatalogState;
	void Abort() noexcept;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
	FRuntimeFoliageKey Key;
	std::uint32_t Index = 0;
	bool bNew = false;
};
}
