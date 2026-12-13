#pragma once

#include "Vision/Data/Enums/VisionStatus.h"
#include "Vision/Integration/VisionTransmittanceAdmission.h"
#include "Vision/Integration/VisionTransmittanceLimits.h"
#include "Vision/Integration/VisionTransmittanceStats.h"
#include "Vision/VisionApi.h"
#include "Vision/Data/Structs/VisionPreparation.h"
#include "Vision/VisionRayPort.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Foliage
{
class ITransmittancePort;
}

namespace Nexus::Vision
{
class FVisionTransmittanceState;

class FVisionTransmittancePort final : public IVisionRayPort
{
public:
	NEXUSVISION_API FVisionTransmittancePort() noexcept;
	NEXUSVISION_API ~FVisionTransmittancePort() override;
	FVisionTransmittancePort(const FVisionTransmittancePort&) = delete;
	FVisionTransmittancePort& operator=(const FVisionTransmittancePort&) = delete;

	[[nodiscard]] static NEXUSVISION_API EVisionStatus MeasurePreparation(const FVisionTransmittanceLimits&,
																		  FVisionPortPreparation&) noexcept;
	[[nodiscard]] NEXUSVISION_API EVisionStatus Prepare(const FVisionTransmittanceLimits& Limits) noexcept;

	// Both ports outlive accepted outer tickets. Drain via the caller's shutdown polling
	// before destroying the composition, re-preparing it or changing either backend.
	[[nodiscard]] NEXUSVISION_API EVisionStatus BindProviders(IVisionRayPort& Solid, Foliage::ITransmittancePort& Media) noexcept;

	// Call on the owner thread before the matching Vision update, after the host seals both
	// evaluation inputs. Each accepted ticket stores the revision used at admission.
	NEXUSVISION_API void SetAdmission(const FVisionTransmittanceAdmission& Admission) noexcept;
	[[nodiscard]] NEXUSVISION_API FVisionTransmittanceStats GetStats() const noexcept;

	[[nodiscard]] NEXUSVISION_API EVisionSubmitStatus Submit(FVisionSequence Ticket,
															 std::span<const FVisionRayRequest> Requests) noexcept override;
	[[nodiscard]] NEXUSVISION_API FVisionPoll Poll(FVisionSequence Ticket, std::span<FVisionRayResult> Results) noexcept override;
	NEXUSVISION_API void RequestCancel(FVisionSequence Ticket) noexcept override;

private:
	RuntimeSupport::TUnique<FVisionTransmittanceState> State;
};
} // namespace Nexus::Vision
