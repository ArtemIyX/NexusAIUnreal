#pragma once

#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeWorkerPlatform.h"

namespace Nexus::AIRuntime
{
enum class EWorkerStartup : std::uint8_t { Starting, Go, Abort };

struct FRuntimeWorkerState
{
	FWorkerPlatform Platform;
	FRuntimeHostLoop Loop;
	RuntimeSupport::TShared<FRuntimeWorkerState> ThreadReference;
	std::atomic<EWorkerStartup> Startup{EWorkerStartup::Starting};
	std::atomic_bool StopRequested{false};
	std::atomic_bool DesiredPaused{false};
	std::atomic<ERuntimeWorkerStatus> Status{ERuntimeWorkerStatus::Ready};
	std::atomic_flag LoopGate = ATOMIC_FLAG_INIT;
	FRuntimeHostDecision LastDecision;
	bool bJoined = false;
};
}
