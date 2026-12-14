#pragma once

#include "Spatial/SpatialCoverPublicationPool.h"
#include "Spatial/SpatialCoverSample.h"
#include "Spatial/SpatialCoverSettings.h"
#include "Spatial/SpatialLimits.h"
#include "Spatial/SpatialProjection.h"
#include "Spatial/SpatialRay.h"
#include "Spatial/SpatialRayHit.h"
#include "Spatial/SpatialBoundary.h"

namespace Nexus::Spatial
{
enum class ESpatialCoverWorkPhase : std::uint8_t
{
	Idle, ProjectBase, ProjectLeft, ProjectRight, RayBatch, Complete, Terminal,
};
class FSpatialCoverWork;
class FSpatialCoverWorkToken
{
public:
	FSpatialCoverWorkToken() noexcept = default;
	[[nodiscard]] bool IsValid() const noexcept { return Issuer != 0 && Generation != 0 && Sequence != 0; }
	[[nodiscard]] bool operator==(const FSpatialCoverWorkToken&) const noexcept = default;

private:
	friend class FSpatialCoverWork;
	std::uint64_t Issuer = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Sequence = 0;
};
struct FSpatialCoverProjectionWork
{
	FSpatialCoverWorkToken Token;
	FSpatialRevision Revision;
	FSpatialProjection Projection;
};
struct FSpatialCoverRayWork
{
	FSpatialCoverWorkToken Token;
	FSpatialRevision Revision;
	std::span<const FSpatialRay> Rays;
};
struct FSpatialCoverWorkPreparation
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
};
class FSpatialCoverGenerator;
namespace Tests { struct FSpatialCoverWorkTestAccess; }
// One serialized owner; no provider interface or borrowed input survives Begin.
class NEXUSSPATIAL_API FSpatialCoverWork
{
public:
	FSpatialCoverWork() noexcept = default;
	FSpatialCoverWork(const FSpatialCoverWork&) = delete;
	FSpatialCoverWork& operator=(const FSpatialCoverWork&) = delete;
	FSpatialCoverWork(FSpatialCoverWork&& Other) noexcept;
	FSpatialCoverWork& operator=(FSpatialCoverWork&& Other) noexcept;

	[[nodiscard]] static ESpatialStatus Measure(const FSpatialCoverSettings& Settings,
		FSpatialCoverWorkPreparation& Out) noexcept;
	[[nodiscard]] ESpatialStatus Prepare(const FSpatialCoverSettings& Settings) noexcept;
	[[nodiscard]] ESpatialStatus Begin(FSpatialCoverPublicationPool& Pool, const FSpatialRevision& Revision,
		std::span<const FSpatialBoundary> Boundaries) noexcept;
	// Ready from Accept means that response was consumed; ReadPhase selects the next operation.
	[[nodiscard]] ESpatialStatus GetNextProjection(FSpatialCoverProjectionWork& Out) const noexcept;
	[[nodiscard]] ESpatialStatus AcceptProjectionResult(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision,
		ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept;
	// The offered span/token remains stable across retry. The span expires on accept, cancel, finish or move.
	[[nodiscard]] ESpatialStatus GetNextRayBatch(std::size_t MaxRays, FSpatialCoverRayWork& Out) noexcept;
	[[nodiscard]] ESpatialStatus AcceptRayResults(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision,
		ESpatialStatus Status, std::span<const FSpatialRayHit> Hits) noexcept;
	// Only Ready/Empty publish. Current must still equal the exact revision Begin accepted.
	[[nodiscard]] ESpatialStatus Finish(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept;
	void Cancel() noexcept;
	[[nodiscard]] ESpatialCoverWorkPhase ReadPhase() const noexcept { return Phase; }
	[[nodiscard]] ESpatialStatus ReadStatus() const noexcept { return Status; }
	[[nodiscard]] bool IsBusy() const noexcept { return static_cast<bool>(Candidate); }
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

private:
	friend class FSpatialCoverGenerator;
	friend struct Tests::FSpatialCoverWorkTestAccess;
	static constexpr std::size_t RaysPerSample = 47;
	static constexpr std::size_t SamplesPerBatch = FSpatialLimits::MaxRays / RaysPerSample;
	static constexpr std::size_t BoundaryCapacity = FSpatialLimits::MaxBoundaries < FSpatialLimits::MaxNavBytes / sizeof(FSpatialBoundary)
		? FSpatialLimits::MaxBoundaries : FSpatialLimits::MaxNavBytes / sizeof(FSpatialBoundary);
	[[nodiscard]] static ESpatialStatus ValidateSettings(const FSpatialCoverSettings& Settings) noexcept;
	[[nodiscard]] ESpatialStatus ValidateBoundaries(std::span<const FSpatialBoundary> Input) noexcept;
	[[nodiscard]] ESpatialStatus BeginUnpooled(RuntimeSupport::TShared<FSpatialCoverTile> Tile,
		const FSpatialRevision& Revision, std::span<const FSpatialBoundary> Input) noexcept;
	void Start(RuntimeSupport::TShared<FSpatialCoverTile> Tile, const FSpatialRevision& Revision,
		std::size_t Count) noexcept;
	void NextSample() noexcept;
	void SetProjection() noexcept;
	[[nodiscard]] ESpatialStatus CheckProjection(const FSpatialNavLocation& Location) const noexcept;
	[[nodiscard]] bool Matches(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision) const noexcept;
	[[nodiscard]] FSpatialCoverWorkToken MakeToken() const noexcept;
	[[nodiscard]] ESpatialStatus Abort(ESpatialStatus Reason) noexcept;
	void BuildBatch() noexcept;
	[[nodiscard]] bool ConsumeBatch() noexcept;
	[[nodiscard]] static bool IsRayValid(const FSpatialRay& Ray) noexcept;
	void MergeDuplicates() noexcept;
	[[nodiscard]] bool IsDuplicate(const FSpatialCoverPoint& Point) const noexcept;
	[[nodiscard]] std::uint8_t ReadProtection(std::uint64_t Material) const noexcept;

	RuntimeSupport::FBuffer<FSpatialBoundary> Boundaries;
	RuntimeSupport::TShared<FSpatialCoverTile> Candidate;
	FSpatialCoverSettings Config;
	std::array<FSpatialCoverMaterial, FSpatialCoverLimits::MaxMaterials> Materials{};
	std::array<FSpatialCoverSample, FSpatialCoverLimits::MaxSamples> Samples{};
	std::array<FSpatialRay, SamplesPerBatch * RaysPerSample> Rays{};
	std::array<FSpatialRayHit, SamplesPerBatch * RaysPerSample> Hits{};
	FSpatialCoverSample CurrentSample{};
	FSpatialProjection Projection{};
	std::uint64_t Issuer = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Sequence = 0;
	std::size_t BoundaryCount = 0;
	std::size_t EdgeIndex = 0;
	std::size_t EdgeSamples = 0;
	std::size_t SampleOrdinal = 0;
	std::size_t SampleCount = 0;
	std::size_t Processed = 0;
	std::size_t BatchSamples = 0;
	std::size_t Received = 0;
	std::size_t Offered = 0;
	ESpatialCoverWorkPhase Phase = ESpatialCoverWorkPhase::Idle;
	ESpatialStatus Status = ESpatialStatus::InvalidInput;
	bool bPrepared = false;
};
}
