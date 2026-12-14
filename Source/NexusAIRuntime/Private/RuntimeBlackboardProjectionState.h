#pragma once
#include "AIRuntime/RuntimeConfig.h"

namespace Nexus::AIRuntime
{
class FRuntimeBlackboardState;
class FStageContext;
struct FRuntimeBlackboardProjectionState
{
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig&, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig&) noexcept;
	[[nodiscard]] ERuntimeStatus Apply(FStageContext&, FRuntimeBlackboardState&, const FRuntimeBlackboardBindingsLease&) noexcept;
	RuntimeSupport::FBuffer<FRuntimeBeliefAudience> Audiences;
	RuntimeSupport::FBuffer<FRuntimeBeliefTrackRecord> Tracks;
	RuntimeSupport::FBuffer<Beliefs::FBeliefMode> Modes;
	RuntimeSupport::FBuffer<Beliefs::FBeliefReappearance> Reappearances;
	RuntimeSupport::FBuffer<FRuntimeBeliefTransition> Transitions;
};
}
