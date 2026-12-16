#pragma once

#include "Spatial/SpatialPathContext.h"
#include "Spatial/SpatialProgramJob.h"
#include "Spatial/SpatialTicket.h"

namespace Nexus::Spatial
{
class INavQuery;
class IPhysicsQuery;

struct FSpatialProgramMeasurementExtension
{
	using FEvaluate = ESpatialStatus (*)(const void* UserData, const FSpatialProgramWork& Work, double& Out) noexcept;

	std::uint32_t Id = 0;
	std::uint16_t Version = 0;
	// Ready writes one finite value. Empty means unavailable for this candidate.
	// Callbacks are synchronous and must bound their work without allocating.
	FEvaluate Evaluate = nullptr;
	const void* UserData = nullptr;
};

// One adapter per active job. Ports, extension entries and callback state are borrowed;
// maintain their lifetime and thread affinity until the job drains any pending ticket.
class NEXUSSPATIAL_API FSpatialProgramProvider final : public ISpatialProgramProvider
{
public:
	explicit FSpatialProgramProvider(INavQuery* InNav, IPhysicsQuery* InPhysics,
		const FSpatialPathContext& InPath = {}, double InProjectionDistance = 1.0, double InMaxPathCost = 10000.0,
		std::span<const FSpatialProgramMeasurementExtension> InExtensions = {}) noexcept;
	~FSpatialProgramProvider() override;
	FSpatialProgramProvider(const FSpatialProgramProvider&) = delete;
	FSpatialProgramProvider& operator=(const FSpatialProgramProvider&) = delete;

	[[nodiscard]] bool Supports(ESpatialProgramOp Op, std::uint32_t Id = 0, std::uint16_t Version = 0) const noexcept override;
	[[nodiscard]] ESpatialStatus Begin(const FSpatialProgramWork& Work, std::uint64_t& Ticket,
		FSpatialProgramWorkResult& Out) noexcept override;
	[[nodiscard]] ESpatialStatus Poll(std::uint64_t Ticket, FSpatialProgramWorkResult& Out) noexcept override;
	void RequestCancel(std::uint64_t Ticket) noexcept override;

private:
	[[nodiscard]] const FSpatialProgramMeasurementExtension* FindExtension(std::uint32_t Id, std::uint16_t Version) const noexcept;
	[[nodiscard]] ESpatialStatus MeasurePath(const FSpatialProgramWork& Work, FSpatialProgramWorkResult& Out) noexcept;

	INavQuery* Nav;
	IPhysicsQuery* Physics;
	FSpatialPathContext Path;
	double ProjectionDistance;
	double MaxPathCost;
	std::span<const FSpatialProgramMeasurementExtension> Extensions;
	FSpatialTicket RayTicket;
	std::uint64_t Generation = 0;
	bool bCancelRequested = false;
};
}
