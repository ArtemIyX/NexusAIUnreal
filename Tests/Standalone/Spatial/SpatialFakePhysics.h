#pragma once

#include "Spatial/IPhysicsQuery.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialFakePhysics final : public IPhysicsQuery
{
public:
	void Publish(const FSpatialRevision& Revision) noexcept { Active = Revision; }
	[[nodiscard]] ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override;
	[[nodiscard]] FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override;
	void RequestCancel(FSpatialTicket Ticket) noexcept override;
	void Finish() noexcept { bHasFinished = true; }
	void EnableCoverScene() noexcept { bUsesCoverScene = true; }
	void EnableOverwatchScene() noexcept { bUsesOverwatchScene = true; }
	void RestrictCoverFanToAxis() noexcept { bUsesSparseFan = true; }
	void BlockLateralPath(double Height = 1.0) noexcept { LateralBlockerHeight = Height; }
	void MixStandingMaterial() noexcept { bMixesStandingMaterial = true; }
	void InjectInvalidHit() noexcept { bInjectsInvalidHit = true; }
	void DropQueryShelterSouthOf(const FSpatialPoint& Target, double Y) noexcept
	{
		ShelterTarget = Target;
		ShelterMinimumY = Y;
		bDropsQueryShelter = true;
	}
	void AcceptQueryShelterTo(const FSpatialPoint& Target) noexcept
	{
		ShelterTarget = Target;
		bAcceptsQueryShelter = true;
	}
	[[nodiscard]] std::uint32_t GetSubmissionCount() const noexcept { return Generation; }
	[[nodiscard]] std::size_t GetCancelCount() const noexcept { return Cancellations; }
	[[nodiscard]] const FSpatialRevision& GetRetainedRevision() const noexcept { return Retained; }

private:
	[[nodiscard]] bool Owns(FSpatialTicket Ticket) const noexcept;
	[[nodiscard]] FSpatialRayHit Probe(const FSpatialRay& Ray) const noexcept;
	[[nodiscard]] FSpatialRayHit ProbeCoverBlockers(const FSpatialRay& Ray) const noexcept;
	[[nodiscard]] static FSpatialRayHit ProbeClearanceBlocker(const FSpatialRay& Ray) noexcept;

	FSpatialPoint ShelterTarget;
	double ShelterMinimumY = 0.0;
	bool bDropsQueryShelter = false;
	bool bAcceptsQueryShelter = false;
	bool bUsesSparseFan = false;
	FSpatialRevision Active;
	FSpatialRevision Retained;
	std::array<FSpatialRay, FSpatialLimits::MaxRays> Rays;
	std::size_t Count = 0;
	std::size_t Cancellations = 0;
	std::uint32_t Generation = 0;
	bool bHasFinished = false;
	bool bIsCancelled = false;
	bool bUsesCoverScene = false;
	bool bUsesOverwatchScene = false;
	double LateralBlockerHeight = 0.0;
	bool bMixesStandingMaterial = false;
	bool bInjectsInvalidHit = false;
};
}
