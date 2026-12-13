#pragma once

#include "Runtime/UnrealRuntimeHost.h"

class FEvent;
class FRunnableThread;

namespace Nexus::AIRuntime
{
class FUnrealRuntimeRunnable;
enum class EUnrealRuntimeStartup : std::uint8_t { Starting, Go, Abort };

struct FUnrealRuntimeRunState
{
	FUnrealRuntimeRunState() noexcept;
	~FUnrealRuntimeRunState() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Signal() noexcept;
	[[nodiscard]] ERuntimeWorkerStatus Wait(std::uint64_t Deadline, bool bPaused) noexcept;
	[[nodiscard]] static ERuntimeWorkerStatus ReadNow(std::uint64_t& Out) noexcept;
	void JoinAndDestroy() noexcept;

	FRuntimeHostLoop Loop;
	EUnrealRuntimeHostMode Mode = EUnrealRuntimeHostMode::AutomaticWorker;
	FEvent* Wake = nullptr;
	// Management-only fields. Runnable retains State until engine Exit and thread destruction finish.
	FRunnableThread* Thread = nullptr;
	RuntimeSupport::TUnique<FUnrealRuntimeRunnable> Runnable;
	bool bJoined = false;
	std::atomic_uint32_t WorkerId{0};
	std::atomic<EUnrealRuntimeStartup> Startup{EUnrealRuntimeStartup::Starting};
	std::atomic_bool StopRequested{false};
	std::atomic_bool DesiredPaused{false};
	std::atomic_bool SignalClosed{false};
	std::atomic<ERuntimeWorkerStatus> Status{ERuntimeWorkerStatus::Ready};
	std::atomic_flag LoopGate = ATOMIC_FLAG_INIT;
	FRuntimeHostDecision LastDecision;
};
}
