#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "Spatial/SpatialExposureRaster.h"

namespace Nexus::AIRuntime
{
struct FSpatialExposureKey
{
	std::uint64_t PublicationId = 0;
	Spatial::FSpatialRevision Source;
	bool operator==(const FSpatialExposureKey&) const = default;
};
struct FSpatialExposureCatalogConfig
{
	std::uint32_t MaxPublications = 64;
	std::uint64_t MaxRetainedBytes = 16 * 1024 * 1024;
	bool operator==(const FSpatialExposureCatalogConfig&) const = default;
};
struct FSpatialExposureCatalogCapacity
{
	std::uint64_t ReservedBytes = 0;
	std::uint64_t AllocationCount = 0;
	bool operator==(const FSpatialExposureCatalogCapacity&) const = default;
};
enum class ESpatialExposurePublicationStatus : std::uint8_t
{
	Ready, Busy, Closed, NotPrepared, Full, ByteCapacity, IdentityConflict, InvalidExposure,
	AllocationFailure, UnknownPublication, InvalidConfiguration
};
class FSpatialExposureCatalogState;

// Logical identity survives independently of the raster pointer. Caller-held copies have caller-side lifetime/budget responsibility.
class FSpatialExposureCatalogLease
{
public:
	FSpatialExposureCatalogLease() noexcept = default;
	[[nodiscard]] Spatial::FSpatialExposureLease GetExposure() const noexcept { return Exposure; }
	[[nodiscard]] FSpatialExposureKey GetKey() const noexcept { return Key; }
	[[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(Exposure); }
private:
	friend class FSpatialExposureCatalogState;
	FSpatialExposureKey Key;
	Spatial::FSpatialExposureLease Exposure;
};

// Calls may overlap via Busy. Moving/destruction requires quiescence. Close never waits for a publisher or retained reader.
class NEXUSAIRUNTIME_API FSpatialExposurePublisher
{
public:
	FSpatialExposurePublisher() noexcept = default;
	~FSpatialExposurePublisher() noexcept;
	FSpatialExposurePublisher(FSpatialExposurePublisher&& Other) noexcept;
	FSpatialExposurePublisher& operator=(FSpatialExposurePublisher&& Other) noexcept;
	FSpatialExposurePublisher(const FSpatialExposurePublisher&) = delete;
	FSpatialExposurePublisher& operator=(const FSpatialExposurePublisher&) = delete;
	[[nodiscard]] ESpatialExposurePublicationStatus TryPublish(std::uint64_t PublicationId,
		const Spatial::FSpatialExposureLease& Exposure, FSpatialExposureKey& OutKey) const noexcept;
private:
	friend class FSpatialExposureCatalogState;
	explicit FSpatialExposurePublisher(RuntimeSupport::TShared<FSpatialExposureCatalogState> InState) noexcept;
	RuntimeSupport::TShared<FSpatialExposureCatalogState> State;
};
}
