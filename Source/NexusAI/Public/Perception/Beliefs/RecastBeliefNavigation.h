#pragma once

#include "Beliefs/BeliefNavigation.h"
#include "Perception/Beliefs/BeliefRecastStatus.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "HAL/Platform.h"

class UWorld;

namespace Nexus::Perception
{
class FBeliefRecastStorage;
struct FBeliefRecastRequest;

// Captures a bounded physical Recast graph on the game thread. Each published snapshot owns copied geometry.
class NEXUSAI_API FRecastBeliefNavigation final
{
public:
	FRecastBeliefNavigation() noexcept;
	~FRecastBeliefNavigation();
	FRecastBeliefNavigation(const FRecastBeliefNavigation&) = delete;
	FRecastBeliefNavigation& operator=(const FRecastBeliefNavigation&) = delete;

	// Rebuild notifications, level streaming, and replaced node references fence acquisition.
	// Request a new revision after any manual native chunk edits as well.
	// Minimum footprint. Ordered adjacency uses only spare budget and can fall back to generic queries.
	[[nodiscard]] static EBeliefRecastStatus MeasurePreparation(
		const FBeliefRecastRequest& Request, std::size_t& OutBytes) noexcept;
	[[nodiscard]] EBeliefRecastStatus Publish(const FBeliefRecastRequest& Request) noexcept;
	[[nodiscard]] RuntimeSupport::TShared<const Beliefs::IBeliefNavigation> Acquire(
		UWorld& World, std::uint64_t ExpectedRevision) const noexcept;

private:
	RuntimeSupport::TUnique<FBeliefRecastStorage> Active;
};
}
