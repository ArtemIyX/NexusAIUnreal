#pragma once

#include "HAL/Runnable.h"
#include "UnrealRuntimeRunState.h"

namespace Nexus::AIRuntime
{
class FUnrealRuntimeRunnable final : public FRunnable
{
public:
	explicit FUnrealRuntimeRunnable(RuntimeSupport::TShared<FUnrealRuntimeRunState> InState) noexcept;
	~FUnrealRuntimeRunnable() override;
	uint32 Run() override;
	void Stop() override;
	void Exit() override;
private:
	RuntimeSupport::TShared<FUnrealRuntimeRunState> State;
};
}
