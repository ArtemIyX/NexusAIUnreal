#pragma once

#include "AIRuntime/RuntimeSpatialProgramSession.h"

class UWorld;

namespace Nexus::Spatial
{
// Game-thread adapter for the world's registered native factories. The revision
// is supplied by the caller and must identify the world snapshot it is using.
class NEXUSAI_API FSpatialUnrealProgramSession final
{
public:
	FSpatialUnrealProgramSession() noexcept;
	~FSpatialUnrealProgramSession();
	FSpatialUnrealProgramSession(const FSpatialUnrealProgramSession&) = delete;
	FSpatialUnrealProgramSession& operator=(const FSpatialUnrealProgramSession&) = delete;

	[[nodiscard]] ESpatialStatus Prepare(UWorld& World, const FSpatialRevision& Revision,
		const FSpatialPathContext& Path = {}, double ProjectionDistance = 1.0, double MaxPathCost = 10'000.0,
		std::span<const FSpatialProgramMeasurementExtension> Extensions = {}) noexcept;
	[[nodiscard]] ESpatialStatus Begin(const FSpatialProgramRequest& Request) noexcept;
	[[nodiscard]] ESpatialStatus Advance(const FSpatialRevision& Current, std::size_t WorkQuota,
		FSpatialProgramResult& Out) noexcept;
	void RequestCancel() noexcept;
	[[nodiscard]] std::span<const FSpatialProgramCandidateDiagnostic> GetDiagnostics() const noexcept;

private:
	struct FState;
	RuntimeSupport::TUnique<FState> State;
	bool bPreparing = false;
};
}
