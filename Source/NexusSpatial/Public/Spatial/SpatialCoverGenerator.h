#pragma once

#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialCoverSample.h"
#include "Spatial/SpatialCoverSettings.h"
#include "Spatial/SpatialCoverTile.h"

namespace Nexus::Spatial
{
// A job is serialized on the provider's owning thread. Keep it and the physics provider
// alive through terminal Advance, including after cancellation. Prepare is the allocation boundary.
class NEXUSSPATIAL_API FSpatialCoverGenerator
{
public:
	FSpatialCoverGenerator() noexcept = default;
	FSpatialCoverGenerator(const FSpatialCoverGenerator&) = delete;
	FSpatialCoverGenerator& operator=(const FSpatialCoverGenerator&) = delete;

	[[nodiscard]] ESpatialStatus Prepare(const FSpatialCoverSettings& Settings) noexcept;
	// Begin acquires a bounded nav lease and projects samples. Advance submits and polls bounded ray batches.
	[[nodiscard]] ESpatialStatus Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialRevision& Revision) noexcept;
	// Only Ready and Empty replace Out. An empty complete tile remains distinguishable from unavailable data.
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept;
	void RequestCancel() noexcept;
	[[nodiscard]] bool IsBusy() const noexcept { return PhysicsProvider != nullptr; }

private:
	static constexpr std::size_t RaysPerSample = 47;
	static constexpr std::size_t SamplesPerBatch = FSpatialLimits::MaxRays / RaysPerSample;
	[[nodiscard]] static ESpatialStatus ValidateSettings(const FSpatialCoverSettings& Settings) noexcept;
	[[nodiscard]] ESpatialStatus CollectSamples(INavQuery& Nav) noexcept;
	[[nodiscard]] ESpatialStatus SampleEdge(INavQuery& Nav, const FSpatialBoundary& Edge, std::size_t& Attempted) noexcept;
	[[nodiscard]] ESpatialStatus ProjectSample(INavQuery& Nav, const FSpatialBoundary& Edge, FSpatialCoverSample Sample) noexcept;
	[[nodiscard]] ESpatialStatus ProjectLateral(INavQuery& Nav, const FSpatialBoundary& Edge, FSpatialCoverSample& Sample) noexcept;
	[[nodiscard]] ESpatialStatus ProjectWalkable(INavQuery& Nav, const FSpatialBoundary& Edge,
		const FSpatialPoint& Normal, const FSpatialPoint& Position, FSpatialNavLocation& Out) noexcept;
	void BuildBatch() noexcept;
	[[nodiscard]] bool ConsumeBatch() noexcept;
	[[nodiscard]] static bool IsRayValid(const FSpatialRay& Ray) noexcept;
	void MergeDuplicates() noexcept;
	[[nodiscard]] bool IsDuplicate(const FSpatialCoverPoint& Point) const noexcept;
	[[nodiscard]] std::uint8_t ReadProtection(std::uint64_t Material) const noexcept;
	void Stop(ESpatialStatus Reason) noexcept;
	[[nodiscard]] ESpatialStatus Finish(ESpatialStatus Status) noexcept;
	[[nodiscard]] ESpatialStatus FinishTile(FSpatialCoverLease& Out) noexcept;
	[[nodiscard]] ESpatialStatus PollBatch() noexcept;

	RuntimeSupport::TShared<FSpatialCoverTile> Candidate;
	FSpatialNavLease Navigation;
	IPhysicsQuery* PhysicsProvider = nullptr;
	FSpatialCoverSettings Config;
	std::array<FSpatialCoverMaterial, FSpatialCoverLimits::MaxMaterials> Materials;
	std::array<FSpatialCoverSample, FSpatialCoverLimits::MaxSamples> Samples;
	std::array<FSpatialRay, SamplesPerBatch * RaysPerSample> Rays;
	std::array<FSpatialRayHit, SamplesPerBatch * RaysPerSample> Hits;
	FSpatialTicket Pending;
	ESpatialStatus StopReason = ESpatialStatus::Pending;
	std::size_t SampleCount = 0;
	std::size_t Processed = 0;
	std::size_t BatchSamples = 0;
};
}
