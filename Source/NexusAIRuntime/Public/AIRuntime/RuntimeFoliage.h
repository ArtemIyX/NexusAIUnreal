#pragma once
#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeProviderData.h"
#include "Foliage/Data/Structs/FoliageGridConfig.h"
#include "Foliage/Data/Structs/FoliageEnvironment.h"
#include "Foliage/FoliageSnapshotHandle.h"
#include <optional>

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t FoliageSceneSchema = 310;
struct FRuntimeFoliageKey
{
	std::uint64_t Id = 0, Revision = 0;
	bool operator==(const FRuntimeFoliageKey&) const = default;
};
struct FRuntimeFoliageSceneLimits
{
	std::uint32_t MaxProfiles = 16, MaxPlacements = 256, MaxTiles = 64, MaxMedia = 16;
	std::uint32_t MaxCells = 4096, MaxReferences = 32768;
	std::uint64_t MaxCanonicalBytes = 1024 * 1024, MaxSnapshotBytes = 8 * 1024 * 1024;
	std::uint64_t MaxRetainedBytes = 10 * 1024 * 1024, MaxColdPeakBytes = 12 * 1024 * 1024;
	bool operator==(const FRuntimeFoliageSceneLimits&) const = default;
};
struct FRuntimeFoliageConfig
{
	bool bEnabled = false;
	std::uint32_t MaxRevisions = 4;
	std::uint64_t MaxRetainedBytes = 40 * 1024 * 1024;
	FRuntimeFoliageSceneLimits SceneLimits;
	bool operator==(const FRuntimeFoliageConfig&) const = default;
};
struct FRuntimeFoliageSceneView
{
	FRuntimeFoliageKey Key;
	std::span<const std::byte> CookedGeometry;
	Foliage::FFoliageGridConfig Grid{2.0, 32, false, 64, 16, 256, 4096, 32768, 16, 8 * 1024 * 1024};
	Foliage::FFoliageEnvironment Environment;
	std::optional<double> DefaultRegionalSigma;
};
// Heap storage bounds exclude caller input, previous output leases, and allocator bookkeeping.
struct FRuntimeFoliageSceneCapacity
{
	std::uint64_t CanonicalBytes = 0, SnapshotByteLimit = 0, RetainedByteLimit = 0, ColdPeakByteLimit = 0;
	bool operator==(const FRuntimeFoliageSceneCapacity&) const = default;
};
struct FRuntimeFoliageCatalogCapacity
{
	std::uint64_t ReservedBytes = 0, AllocationCount = 0;
	bool operator==(const FRuntimeFoliageCatalogCapacity&) const = default;
};
enum class EFoliageSceneStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidScene,
	AllocationFailure, UnknownRevision, InvalidConfiguration, UnsupportedVersion, Capacity
};
class FRuntimeFoliageSceneLease;
[[nodiscard]] NEXUSAIRUNTIME_API EFoliageSceneStatus MeasureFoliageScene(const FRuntimeFoliageSceneView& View,
	const FRuntimeFoliageSceneLimits& Limits, FRuntimeFoliageSceneCapacity& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API EFoliageSceneStatus PrepareFoliageScene(const FRuntimeFoliageSceneView& View,
	const FRuntimeFoliageSceneLimits& Limits, FRuntimeFoliageSceneLease& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API EFoliageSceneStatus PrepareFoliageScene(std::span<const std::byte> CanonicalEnvelope,
	const FRuntimeFoliageSceneLimits& Limits, FRuntimeFoliageSceneLease& Out) noexcept;

// Copies retain only immutable portable data. Caller-held leases and cold replacement peaks have independent budgets.
class FRuntimeFoliageSceneLease
{
public:
	[[nodiscard]] FRuntimeFoliageKey GetKey() const noexcept { return Key; }
	[[nodiscard]] Foliage::FFoliageSnapshotHandle GetSnapshot() const noexcept { return Snapshot; }
	[[nodiscard]] FProviderDataLease GetContext() const noexcept { return Context; }
	[[nodiscard]] NEXUSAIRUNTIME_API std::uint64_t GetRetainedBytes() const noexcept;
	[[nodiscard]] explicit operator bool() const noexcept { return Snapshot && Context; }
private:
	friend NEXUSAIRUNTIME_API EFoliageSceneStatus PrepareFoliageScene(const FRuntimeFoliageSceneView&, const FRuntimeFoliageSceneLimits&, FRuntimeFoliageSceneLease&) noexcept;
	friend NEXUSAIRUNTIME_API EFoliageSceneStatus PrepareFoliageScene(std::span<const std::byte>, const FRuntimeFoliageSceneLimits&, FRuntimeFoliageSceneLease&) noexcept;
	FRuntimeFoliageKey Key;
	Foliage::FFoliageSnapshotHandle Snapshot;
	FProviderDataLease Context;
};
class FRuntimeFoliageCatalogState;
// Calls may overlap via Busy. Moving/destruction requires quiescence. Close never waits for a publisher.
class NEXUSAIRUNTIME_API FRuntimeFoliagePublisher
{
public:
	FRuntimeFoliagePublisher() noexcept = default;
	~FRuntimeFoliagePublisher() noexcept;
	FRuntimeFoliagePublisher(FRuntimeFoliagePublisher&&) noexcept;
	FRuntimeFoliagePublisher& operator=(FRuntimeFoliagePublisher&&) noexcept;
	FRuntimeFoliagePublisher(const FRuntimeFoliagePublisher&) = delete;
	FRuntimeFoliagePublisher& operator=(const FRuntimeFoliagePublisher&) = delete;
	[[nodiscard]] EFoliageSceneStatus TryPublish(const FRuntimeFoliageSceneLease& Scene, FRuntimeFoliageKey& OutKey) const noexcept;
private:
	friend class FRuntimeFoliageCatalogState;
	explicit FRuntimeFoliagePublisher(RuntimeSupport::TShared<FRuntimeFoliageCatalogState> InState) noexcept;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> State;
};
}
