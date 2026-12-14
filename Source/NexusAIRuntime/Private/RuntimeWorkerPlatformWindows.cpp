#include "RuntimeWorkerPlatform.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#ifdef Yield
#undef Yield
#endif
#include <process.h>
#include <atomic>
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
namespace
{
std::atomic_uint32_t Failures{0};
std::atomic_uint32_t Signals{0};
std::atomic_uint32_t Threads{0};
std::atomic_uint64_t Wakes{0};
std::atomic_uint64_t Timeouts{0};

bool Fails(Tests::EWorkerPlatformFault Fault) noexcept
{
	const auto Mask = static_cast<std::uint32_t>(Fault);
	if (Fault == Tests::EWorkerPlatformFault::Join)
	{
		return (Failures.fetch_and(~Mask, std::memory_order_relaxed) & Mask) != 0;
	}
	return (Failures.load(std::memory_order_relaxed) & Mask) != 0;
}
}

struct FWorkerPlatformState
{
	HANDLE Event = nullptr;
	HANDLE Thread = nullptr;
	unsigned ThreadId = 0;
	FWorkerThreadEntry Entry = nullptr;
	void* Context = nullptr;
	std::atomic_bool Launch{false};
	std::atomic_bool Closed{false};
	bool bStarted = false;

	~FWorkerPlatformState() noexcept
	{
		if (Thread != nullptr)
		{
			if (GetCurrentThreadId() != ThreadId)
			{
				if (WaitForSingleObject(Thread, INFINITE) != WAIT_OBJECT_0)
				{
					std::abort();
				}
			}
			static_cast<void>(CloseHandle(Thread));
			Threads.fetch_sub(1, std::memory_order_relaxed);
		}
		if (Event != nullptr)
		{
			static_cast<void>(CloseHandle(Event));
			Signals.fetch_sub(1, std::memory_order_relaxed);
		}
	}
};

namespace
{
unsigned __stdcall NativeEntry(void* Raw) noexcept
{
	auto* State = static_cast<FWorkerPlatformState*>(Raw);
	const FWorkerThreadEntry Entry = State->Entry;
	void* Context = State->Context;
	while (!State->Launch.load(std::memory_order_acquire))
	{
		static_cast<void>(SwitchToThread());
	}
	// Entry may release the containing platform at its tail; never touch State after invocation.
	Entry(Context);
	return 0;
}
ERuntimeWorkerStatus Wait(FWorkerPlatformState& State, DWORD Milliseconds) noexcept
{
	if (State.Closed.load(std::memory_order_acquire))
	{
		return ERuntimeWorkerStatus::Closed;
	}
	if (Fails(Tests::EWorkerPlatformFault::Wait))
	{
		return ERuntimeWorkerStatus::WaitFailure;
	}
	const DWORD Result = WaitForSingleObject(State.Event, Milliseconds);
	if (Result == WAIT_OBJECT_0)
	{
		Wakes.fetch_add(1, std::memory_order_relaxed);
	}
	else if (Result == WAIT_TIMEOUT)
	{
		Timeouts.fetch_add(1, std::memory_order_relaxed);
	}
	return Result == WAIT_OBJECT_0 || Result == WAIT_TIMEOUT ? ERuntimeWorkerStatus::Ready : ERuntimeWorkerStatus::WaitFailure;
}
}

FWorkerPlatform::FWorkerPlatform() noexcept = default;
FWorkerPlatform::~FWorkerPlatform() noexcept = default;
ERuntimeWorkerStatus FWorkerPlatform::Prepare() noexcept
{
	if (State && State->Thread != nullptr)
	{
		return ERuntimeWorkerStatus::Busy;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FWorkerPlatformState>();
	if (!Candidate)
	{
		return ERuntimeWorkerStatus::AllocationFailure;
	}
	if (Fails(Tests::EWorkerPlatformFault::SignalResource))
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	Candidate->Event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (Candidate->Event == nullptr)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	Signals.fetch_add(1, std::memory_order_relaxed);
	State.swap(Candidate);
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FWorkerPlatform::Start(FWorkerThreadEntry Entry, void* Context) noexcept
{
	if (!State)
	{
		return ERuntimeWorkerStatus::NotStarted;
	}
	if (State->bStarted || Entry == nullptr || State->Closed.load(std::memory_order_acquire))
	{
		return ERuntimeWorkerStatus::InvalidTransition;
	}
	if (Fails(Tests::EWorkerPlatformFault::ThreadStart))
	{
		return ERuntimeWorkerStatus::ThreadStartFailure;
	}
	State->Entry = Entry;
	State->Context = Context;
	const uintptr_t Thread = _beginthreadex(nullptr, 0, NativeEntry, State.get(), 0, &State->ThreadId);
	if (Thread == 0)
	{
		State->Entry = nullptr;
		State->Context = nullptr;
		return ERuntimeWorkerStatus::ThreadStartFailure;
	}
	State->Thread = reinterpret_cast<HANDLE>(Thread);
	State->bStarted = true;
	Threads.fetch_add(1, std::memory_order_relaxed);
	// The native thunk cannot invoke Entry until all platform bookkeeping is committed.
	State->Launch.store(true, std::memory_order_release);
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FWorkerPlatform::Signal() noexcept
{
	if (!State)
	{
		return ERuntimeWorkerStatus::NotStarted;
	}
	if (State->Closed.load(std::memory_order_acquire))
	{
		return ERuntimeWorkerStatus::Closed;
	}
	if (Fails(Tests::EWorkerPlatformFault::Signal) || !SetEvent(State->Event))
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	return ERuntimeWorkerStatus::Ready;
}
ERuntimeWorkerStatus FWorkerPlatform::WaitUntil(std::uint64_t DeadlineNanoseconds) noexcept
{
	if (!State)
	{
		return ERuntimeWorkerStatus::NotStarted;
	}
	std::uint64_t Now = 0;
	const auto Clock = ReadNowNanoseconds(Now);
	if (Clock != ERuntimeWorkerStatus::Ready)
	{
		return Clock;
	}
	const std::uint64_t Remaining = DeadlineNanoseconds > Now
		? (std::min)(DeadlineNanoseconds - Now, MaxNativeWaitNanoseconds) : 0;
	constexpr std::uint64_t NanosecondsPerMillisecond = 1'000'000;
	const DWORD Milliseconds = static_cast<DWORD>(Remaining / NanosecondsPerMillisecond
		+ (Remaining % NanosecondsPerMillisecond != 0));
	return Wait(*State, Milliseconds);
}
ERuntimeWorkerStatus FWorkerPlatform::WaitIndefinitely() noexcept
{
	return State ? Wait(*State, static_cast<DWORD>(MaxNativeWaitNanoseconds / 1'000'000)) : ERuntimeWorkerStatus::NotStarted;
}
ERuntimeWorkerStatus FWorkerPlatform::Join() noexcept
{
	if (!State || !State->bStarted)
	{
		return ERuntimeWorkerStatus::NotStarted;
	}
	if (IsCurrentThread())
	{
		return ERuntimeWorkerStatus::SelfJoin;
	}
	if (State->Thread == nullptr)
	{
		return ERuntimeWorkerStatus::Ready;
	}
	if (Fails(Tests::EWorkerPlatformFault::Join) || WaitForSingleObject(State->Thread, INFINITE) != WAIT_OBJECT_0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	static_cast<void>(CloseHandle(State->Thread));
	State->Thread = nullptr;
	Threads.fetch_sub(1, std::memory_order_relaxed);
	return ERuntimeWorkerStatus::Ready;
}
bool FWorkerPlatform::IsCurrentThread() const noexcept
{
	return State && State->Thread != nullptr && GetCurrentThreadId() == State->ThreadId;
}
void FWorkerPlatform::CloseSignal() noexcept
{
	if (State)
	{
		State->Closed.store(true, std::memory_order_release);
	}
}
ERuntimeWorkerStatus FWorkerPlatform::ReadNowNanoseconds(std::uint64_t& Out) noexcept
{
	if (Fails(Tests::EWorkerPlatformFault::Clock))
	{
		return ERuntimeWorkerStatus::ClockFailure;
	}
	LARGE_INTEGER Frequency;
	LARGE_INTEGER Counter;
	if (!QueryPerformanceFrequency(&Frequency) || Frequency.QuadPart <= 0
		|| !QueryPerformanceCounter(&Counter) || Counter.QuadPart < 0)
	{
		return ERuntimeWorkerStatus::ClockFailure;
	}
	constexpr std::uint64_t Scale = 1'000'000'000;
	const auto Divisor = static_cast<std::uint64_t>(Frequency.QuadPart);
	const auto Value = static_cast<std::uint64_t>(Counter.QuadPart);
	const std::uint64_t Seconds = Value / Divisor;
	const std::uint64_t Remainder = Value % Divisor;
	constexpr std::uint64_t Maximum = (std::numeric_limits<std::uint64_t>::max)();
	if (Seconds > Maximum / Scale || Remainder > Maximum / Scale)
	{
		return ERuntimeWorkerStatus::CounterOverflow;
	}
	const std::uint64_t Whole = Seconds * Scale;
	const std::uint64_t Fraction = Remainder * Scale / Divisor;
	if (Fraction > Maximum - Whole)
	{
		return ERuntimeWorkerStatus::CounterOverflow;
	}
	Out = Whole + Fraction;
	return ERuntimeWorkerStatus::Ready;
}
void FWorkerPlatform::Yield() noexcept { static_cast<void>(SwitchToThread()); }

std::uint32_t Tests::FWorkerPlatformTestAccess::SetFailures(std::uint32_t Mask) noexcept
{
	return Failures.exchange(Mask, std::memory_order_relaxed);
}
Tests::FWorkerPlatformWaits Tests::FWorkerPlatformTestAccess::ReadWaits() noexcept
{
	return {Wakes.load(std::memory_order_relaxed), Timeouts.load(std::memory_order_relaxed)};
}
Tests::FWorkerPlatformResources Tests::FWorkerPlatformTestAccess::ReadResources() noexcept
{
	return {Signals.load(std::memory_order_relaxed), Threads.load(std::memory_order_relaxed)};
}
}
#endif
