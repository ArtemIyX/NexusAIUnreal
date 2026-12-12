#include "RuntimeWorkerPlatform.h"

#if defined(__linux__) && !defined(_WIN32)
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <limits>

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
	pthread_mutex_t Mutex{};
	pthread_cond_t Condition{};
	pthread_t Thread{};
	FWorkerThreadEntry Entry = nullptr;
	void* Context = nullptr;
	std::atomic_bool Launch{false};
	std::atomic_bool Closed{false};
	bool bMutex = false;
	bool bCondition = false;
	bool bStarted = false;
	bool bJoined = false;
	bool bPending = false;

	~FWorkerPlatformState() noexcept
	{
		if (bStarted && !bJoined)
		{
			const int Result = pthread_equal(pthread_self(), Thread) != 0 ? pthread_detach(Thread) : pthread_join(Thread, nullptr);
			if (Result != 0)
			{
				std::abort();
			}
			Threads.fetch_sub(1, std::memory_order_relaxed);
		}
		if (bCondition)
		{
			if (pthread_cond_destroy(&Condition) != 0)
			{
				std::abort();
			}
		}
		if (bMutex)
		{
			if (pthread_mutex_destroy(&Mutex) != 0)
			{
				std::abort();
			}
			Signals.fetch_sub(1, std::memory_order_relaxed);
		}
	}
};
namespace
{
void* NativeEntry(void* Raw) noexcept
{
	auto* State = static_cast<FWorkerPlatformState*>(Raw);
	const FWorkerThreadEntry Entry = State->Entry;
	void* Context = State->Context;
	while (!State->Launch.load(std::memory_order_acquire))
	{
		static_cast<void>(sched_yield());
	}
	// The containing state may release itself at Entry's tail.
	Entry(Context);
	return nullptr;
}
ERuntimeWorkerStatus Wait(FWorkerPlatformState& State, std::uint64_t Deadline) noexcept
{
	if (State.Closed.load(std::memory_order_acquire))
	{
		return ERuntimeWorkerStatus::Closed;
	}
	if (Fails(Tests::EWorkerPlatformFault::Wait))
	{
		return ERuntimeWorkerStatus::WaitFailure;
	}
	constexpr std::uint64_t Scale = 1'000'000'000;
	const std::uint64_t Seconds = Deadline / Scale;
	if (Seconds > static_cast<std::uint64_t>((std::numeric_limits<time_t>::max)()))
	{
		return ERuntimeWorkerStatus::CounterOverflow;
	}
	const timespec Target{static_cast<time_t>(Seconds), static_cast<long>(Deadline % Scale)};
	if (pthread_mutex_lock(&State.Mutex) != 0)
	{
		return ERuntimeWorkerStatus::WaitFailure;
	}
	int Result = 0;
	if (!State.bPending && !State.Closed.load(std::memory_order_acquire))
	{
		Result = pthread_cond_timedwait(&State.Condition, &State.Mutex, &Target);
	}
	if (State.bPending)
	{
		Wakes.fetch_add(1, std::memory_order_relaxed);
	}
	else if (Result == ETIMEDOUT)
	{
		Timeouts.fetch_add(1, std::memory_order_relaxed);
	}
	State.bPending = false;
	const bool bClosed = State.Closed.load(std::memory_order_acquire);
	const int Unlocked = pthread_mutex_unlock(&State.Mutex);
	if ((Result != 0 && Result != ETIMEDOUT) || Unlocked != 0)
	{
		return ERuntimeWorkerStatus::WaitFailure;
	}
	return bClosed ? ERuntimeWorkerStatus::Closed : ERuntimeWorkerStatus::Ready;
}
}
FWorkerPlatform::FWorkerPlatform() noexcept = default;
FWorkerPlatform::~FWorkerPlatform() noexcept = default;
ERuntimeWorkerStatus FWorkerPlatform::Prepare() noexcept
{
	if (State && State->bStarted && !State->bJoined)
	{
		return ERuntimeWorkerStatus::Busy;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FWorkerPlatformState>();
	if (!Candidate)
	{
		return ERuntimeWorkerStatus::AllocationFailure;
	}
	if (Fails(Tests::EWorkerPlatformFault::SignalResource) || Fails(Tests::EWorkerPlatformFault::MutexResource)
		|| pthread_mutex_init(&Candidate->Mutex, nullptr) != 0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	Candidate->bMutex = true;
	Signals.fetch_add(1, std::memory_order_relaxed);
	pthread_condattr_t Attributes;
	if (Fails(Tests::EWorkerPlatformFault::ConditionAttributes) || pthread_condattr_init(&Attributes) != 0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	if (Fails(Tests::EWorkerPlatformFault::MonotonicCondition) || pthread_condattr_setclock(&Attributes, CLOCK_MONOTONIC) != 0)
	{
		static_cast<void>(pthread_condattr_destroy(&Attributes));
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	const int Created = Fails(Tests::EWorkerPlatformFault::ConditionResource) ? EINVAL
		: pthread_cond_init(&Candidate->Condition, &Attributes);
	const int AttributesDestroyed = pthread_condattr_destroy(&Attributes);
	if (Created == 0)
	{
		Candidate->bCondition = true;
	}
	if (Created != 0 || AttributesDestroyed != 0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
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
	if (pthread_create(&State->Thread, nullptr, NativeEntry, State.get()) != 0)
	{
		State->Entry = nullptr;
		State->Context = nullptr;
		return ERuntimeWorkerStatus::ThreadStartFailure;
	}
	State->bStarted = true;
	Threads.fetch_add(1, std::memory_order_relaxed);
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
	if (Fails(Tests::EWorkerPlatformFault::Signal) || pthread_mutex_lock(&State->Mutex) != 0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	State->bPending = true;
	const int Signaled = pthread_cond_signal(&State->Condition);
	const int Unlocked = pthread_mutex_unlock(&State->Mutex);
	return Signaled == 0 && Unlocked == 0 ? ERuntimeWorkerStatus::Ready : ERuntimeWorkerStatus::PlatformFailure;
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
	if (MaxNativeWaitNanoseconds > (std::numeric_limits<std::uint64_t>::max)() - Now)
	{
		return ERuntimeWorkerStatus::CounterOverflow;
	}
	return Wait(*State, (std::min)(DeadlineNanoseconds, Now + MaxNativeWaitNanoseconds));
}
ERuntimeWorkerStatus FWorkerPlatform::WaitIndefinitely() noexcept
{
	return WaitUntil((std::numeric_limits<std::uint64_t>::max)());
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
	if (State->bJoined)
	{
		return ERuntimeWorkerStatus::Ready;
	}
	if (Fails(Tests::EWorkerPlatformFault::Join) || pthread_join(State->Thread, nullptr) != 0)
	{
		return ERuntimeWorkerStatus::PlatformFailure;
	}
	State->bJoined = true;
	Threads.fetch_sub(1, std::memory_order_relaxed);
	return ERuntimeWorkerStatus::Ready;
}
bool FWorkerPlatform::IsCurrentThread() const noexcept
{
	return State && State->bStarted && !State->bJoined && pthread_equal(pthread_self(), State->Thread) != 0;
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
	timespec Now{};
	if (clock_gettime(CLOCK_MONOTONIC, &Now) != 0 || Now.tv_sec < 0 || Now.tv_nsec < 0 || Now.tv_nsec >= 1'000'000'000)
	{
		return ERuntimeWorkerStatus::ClockFailure;
	}
	constexpr std::uint64_t Scale = 1'000'000'000;
	constexpr std::uint64_t Maximum = (std::numeric_limits<std::uint64_t>::max)();
	const auto Seconds = static_cast<std::uint64_t>(Now.tv_sec);
	const auto Fraction = static_cast<std::uint64_t>(Now.tv_nsec);
	if (Seconds > (Maximum - Fraction) / Scale)
	{
		return ERuntimeWorkerStatus::CounterOverflow;
	}
	Out = Seconds * Scale + Fraction;
	return ERuntimeWorkerStatus::Ready;
}
void FWorkerPlatform::Yield() noexcept { static_cast<void>(sched_yield()); }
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
