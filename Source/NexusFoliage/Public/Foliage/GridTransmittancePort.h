#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "Foliage/Data/Structs/GridTransmittanceConfig.h"
#include "Foliage/Data/Structs/GridTransmittanceStats.h"
#include "Foliage/Data/Structs/GridTransmittanceCapacity.h"
#include "Foliage/FoliageApi.h"
#include "Foliage/FoliageSnapshotHandle.h"
#include "Foliage/TransmittancePort.h"

namespace Nexus::Foliage
{
class FGridTransmittanceState;

class FGridTransmittancePort final : public ITransmittancePort
{
public:
	NEXUSFOLIAGE_API FGridTransmittancePort() noexcept;
	NEXUSFOLIAGE_API ~FGridTransmittancePort() override;
	FGridTransmittancePort(const FGridTransmittancePort&) = delete;
	FGridTransmittancePort& operator=(const FGridTransmittancePort&) = delete;

	[[nodiscard]] static NEXUSFOLIAGE_API EFoliageBuildStatus Measure(const FGridTransmittanceConfig& Config, FGridTransmittanceCapacity& Out) noexcept;
	// Re-prepare only after acknowledging all tickets.
	[[nodiscard]] NEXUSFOLIAGE_API EFoliageBuildStatus Prepare(const FGridTransmittanceConfig& Config) noexcept;
	// Publish on the owner thread at evaluation phase boundaries. Revisions must increase.
	[[nodiscard]] NEXUSFOLIAGE_API EFoliageBuildStatus Publish(const FFoliageSnapshotHandle& Snapshot) noexcept;
	[[nodiscard]] NEXUSFOLIAGE_API FGridTransmittanceStats GetStats() const noexcept;

	[[nodiscard]] NEXUSFOLIAGE_API ETransmittanceSubmitStatus Submit(
		FFoliageSequence Ticket, std::span<const FTransmittanceQuery> Queries) noexcept override;
	[[nodiscard]] NEXUSFOLIAGE_API FTransmittancePoll Poll(
		FFoliageSequence Ticket, std::span<FTransmittanceResult> Results) noexcept override;
	NEXUSFOLIAGE_API void RequestCancel(FFoliageSequence Ticket) noexcept override;

private:
	RuntimeSupport::TUnique<FGridTransmittanceState> State;
};
}
