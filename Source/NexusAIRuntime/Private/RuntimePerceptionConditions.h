#pragma once
#include "AIRuntime/RuntimeBlackboardBindings.h"
#include "AIRuntime/RuntimeStage.h"

namespace Nexus::AIRuntime
{
class FRuntimeBlackboardState;
inline constexpr std::uint64_t BeliefsBlackboardProducerId = 1;
[[nodiscard]] ERuntimeStatus ApplyRuntimeBlackboardProjections(FStageContext& Context, FRuntimeBlackboardState& State,
	const FRuntimeBlackboardBindingsLease& Bindings) noexcept;
}
