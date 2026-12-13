#pragma once

#include "Goap/Data/Structs/GoapAction.h"
#include "Goap/Data/Structs/GoapPreparation.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <span>

namespace Nexus::GOAP
{
class FGoapActionSet final
{
public:
	NEXUSGOAP_API FGoapActionSet() noexcept;
	NEXUSGOAP_API ~FGoapActionSet() noexcept;
	FGoapActionSet(const FGoapActionSet&) = delete;
	FGoapActionSet& operator=(const FGoapActionSet&) = delete;

	[[nodiscard]] static NEXUSGOAP_API FGoapPreparationDiagnostic MeasurePreparation(
		FGoapFactMask AllowedFacts, std::span<const FGoapAction> Actions,
		const FGoapPreparationLimits& Limits, FGoapPreparationCapacity& Out) noexcept;
	// Successful preparation owns immutable values; a second preparation returns AlreadyPrepared.
	[[nodiscard]] NEXUSGOAP_API FGoapPreparationDiagnostic Prepare(
		FGoapFactMask AllowedFacts, std::span<const FGoapAction> Actions,
		const FGoapPreparationLimits& Limits = {}) noexcept;
	[[nodiscard]] bool IsPrepared() const noexcept { return bPrepared; }
	[[nodiscard]] std::span<const FGoapAction> GetActions() const noexcept { return {Actions.data(), Actions.size()}; }
	[[nodiscard]] FGoapFactMask GetAllowedFacts() const noexcept { return AllowedFacts; }
	[[nodiscard]] NEXUSGOAP_API std::size_t GetStorageBytes() const noexcept;

private:
	RuntimeSupport::FBuffer<FGoapAction> Actions;
	FGoapFactMask AllowedFacts = 0;
	bool bPrepared = false;
};
}
