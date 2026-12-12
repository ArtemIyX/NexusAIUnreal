#include "RuntimeWorkerPlatform.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <atomic>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <string_view>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace
{
thread_local bool bProbe = false;
thread_local std::size_t Allocations = 0;
void Count() noexcept { if (bProbe) { ++Allocations; } }
void* Allocate(std::size_t Bytes)
{
	Count();
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (Memory == nullptr) { std::abort(); }
	return Memory;
}
}
void* operator new(std::size_t Bytes) { return Allocate(Bytes); }
void* operator new[](std::size_t Bytes) { return Allocate(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment)
{
	Count();
#if defined(_WIN32)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, static_cast<std::size_t>(Alignment));
#else
	const auto Align = static_cast<std::size_t>(Alignment);
	void* Memory = std::aligned_alloc(Align, ((Bytes == 0 ? 1 : Bytes) + Align - 1) / Align * Align);
#endif
	if (Memory == nullptr) { std::abort(); }
	return Memory;
}
void* operator new[](std::size_t Bytes, std::align_val_t Alignment) { return ::operator new(Bytes, Alignment); }
void operator delete(void* Memory, std::align_val_t) noexcept
{
#if defined(_WIN32)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}
void operator delete[](void* Memory, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete(void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete[](void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
using EStatus = ERuntimeWorkerStatus;
using FAccess = FWorkerPlatformTestAccess;
std::uint32_t Mask(EWorkerPlatformFault Fault) noexcept { return static_cast<std::uint32_t>(Fault); }
struct FFaultScope
{
	explicit FFaultScope(EWorkerPlatformFault Fault) noexcept : Prior(FAccess::SetFailures(Mask(Fault))) {}
	~FFaultScope() noexcept { static_cast<void>(FAccess::SetFailures(Prior)); }
	std::uint32_t Prior;
};
void Await(const std::atomic_bool& Flag) noexcept
{
	while (!Flag.load(std::memory_order_acquire))
	{
		FWorkerPlatform::Yield();
	}
}

bool Preparation()
{
	const auto Baseline = FAccess::ReadResources();
	{
		FWorkerPlatform Platform;
		REQUIRE(Platform.Signal() == EStatus::NotStarted);
		REQUIRE(Platform.WaitUntil(0) == EStatus::NotStarted);
		REQUIRE(Platform.Prepare() == EStatus::Ready);
		const auto Prepared = FAccess::ReadResources();
		REQUIRE(Prepared.Signals == Baseline.Signals + 1 && Prepared.Threads == Baseline.Threads);
		{
			const RuntimeSupport::FAllocationFailureScope Failure(0);
			REQUIRE(Platform.Prepare() == EStatus::AllocationFailure);
		}
		REQUIRE(FAccess::ReadResources() == Prepared);
		{
			const FFaultScope Failure(EWorkerPlatformFault::SignalResource);
			REQUIRE(Platform.Prepare() == EStatus::PlatformFailure);
		}
		REQUIRE(FAccess::ReadResources() == Prepared);
#if defined(__linux__)
		for (auto Fault : {EWorkerPlatformFault::MutexResource, EWorkerPlatformFault::ConditionAttributes,
			EWorkerPlatformFault::MonotonicCondition, EWorkerPlatformFault::ConditionResource})
		{
			const FFaultScope Failure(Fault);
			REQUIRE(Platform.Prepare() == EStatus::PlatformFailure);
			REQUIRE(FAccess::ReadResources() == Prepared);
		}
#endif
		REQUIRE(Platform.Signal() == EStatus::Ready);
		REQUIRE(Platform.WaitIndefinitely() == EStatus::Ready);
		REQUIRE(Platform.Prepare() == EStatus::Ready);
		REQUIRE(FAccess::ReadResources() == Prepared);
		Platform.CloseSignal();
		REQUIRE(Platform.Signal() == EStatus::Closed);
		REQUIRE(Platform.WaitIndefinitely() == EStatus::Closed);
	}
	REQUIRE(FAccess::ReadResources() == Baseline);
	return true;
}

bool Wake()
{
	FWorkerPlatform Platform;
	REQUIRE(Platform.Prepare() == EStatus::Ready);
	const auto Before = FAccess::ReadWaits();
	REQUIRE(Platform.Signal() == EStatus::Ready && Platform.Signal() == EStatus::Ready);
	REQUIRE(Platform.WaitIndefinitely() == EStatus::Ready);
	const auto Woke = FAccess::ReadWaits();
	REQUIRE(Woke.Wakes == Before.Wakes + 1 && Woke.Timeouts == Before.Timeouts);
	REQUIRE(Platform.WaitUntil(0) == EStatus::Ready);
	REQUIRE(FAccess::ReadWaits().Timeouts == Before.Timeouts + 1);
	return true;
}

bool Deadlines()
{
	FWorkerPlatform Platform;
	REQUIRE(Platform.Prepare() == EStatus::Ready);
	std::uint64_t First = 0;
	std::uint64_t Second = 0;
	REQUIRE(FWorkerPlatform::ReadNowNanoseconds(First) == EStatus::Ready);
	REQUIRE(FWorkerPlatform::ReadNowNanoseconds(Second) == EStatus::Ready && Second >= First);
	const auto Before = FAccess::ReadWaits().Timeouts;
	REQUIRE(Platform.WaitUntil(First) == EStatus::Ready);
	REQUIRE(Platform.WaitUntil((std::numeric_limits<std::uint64_t>::max)()) == EStatus::Ready);
	REQUIRE(Platform.WaitIndefinitely() == EStatus::Ready);
	REQUIRE(FAccess::ReadWaits().Timeouts == Before + 3);
	return true;
}

void Noop(void* Raw) noexcept { static_cast<std::atomic_bool*>(Raw)->store(true, std::memory_order_release); }
bool Faults()
{
	FWorkerPlatform Platform;
	REQUIRE(Platform.Prepare() == EStatus::Ready);
	std::uint64_t Unchanged = 123;
	{
		const FFaultScope Failure(EWorkerPlatformFault::Clock);
		REQUIRE(FWorkerPlatform::ReadNowNanoseconds(Unchanged) == EStatus::ClockFailure && Unchanged == 123);
		REQUIRE(Platform.WaitUntil(0) == EStatus::ClockFailure);
	}
	{
		const FFaultScope Failure(EWorkerPlatformFault::Wait);
		REQUIRE(Platform.WaitIndefinitely() == EStatus::WaitFailure);
	}
	{
		const FFaultScope Failure(EWorkerPlatformFault::Signal);
		REQUIRE(Platform.Signal() == EStatus::PlatformFailure);
	}
	std::atomic_bool Ran{false};
	const auto Before = FAccess::ReadResources();
	{
		const FFaultScope Failure(EWorkerPlatformFault::ThreadStart);
		REQUIRE(Platform.Start(Noop, &Ran) == EStatus::ThreadStartFailure);
	}
	REQUIRE(!Ran.load() && FAccess::ReadResources() == Before);
	REQUIRE(Platform.Start(Noop, &Ran) == EStatus::Ready);
	{
		const FFaultScope Failure(EWorkerPlatformFault::Join);
		REQUIRE(Platform.Join() == EStatus::PlatformFailure);
	}
	REQUIRE(Platform.Join() == EStatus::Ready && Platform.Join() == EStatus::Ready && Ran.load());
	REQUIRE(FAccess::ReadResources() == Before);
	return true;
}

bool JoinRetry()
{
	const auto Before = FAccess::ReadResources();
	{
		FWorkerPlatform Platform;
		std::atomic_bool Ran{false};
		REQUIRE(Platform.Prepare() == EStatus::Ready && Platform.Start(Noop, &Ran) == EStatus::Ready);
		const auto Previous = FAccess::SetFailures(Mask(EWorkerPlatformFault::Join) | Mask(EWorkerPlatformFault::Signal));
		REQUIRE(Platform.Join() == EStatus::PlatformFailure);
		// The join fault is consumed without clearing the unrelated persistent signal fault.
		REQUIRE(Platform.Join() == EStatus::Ready && Ran.load(std::memory_order_acquire));
		REQUIRE(Platform.Signal() == EStatus::PlatformFailure);
		REQUIRE(Platform.Signal() == EStatus::PlatformFailure);
		static_cast<void>(FAccess::SetFailures(Previous));
	}
	REQUIRE(FAccess::ReadResources() == Before);
	std::atomic_bool DestroyedRan{false};
	{
		const FFaultScope Failure(EWorkerPlatformFault::Join);
		{
			FWorkerPlatform Platform;
			REQUIRE(Platform.Prepare() == EStatus::Ready && Platform.Start(Noop, &DestroyedRan) == EStatus::Ready);
			REQUIRE(Platform.Join() == EStatus::PlatformFailure);
		}
		REQUIRE(DestroyedRan.load(std::memory_order_acquire) && FAccess::ReadResources() == Before);
	}
	return true;
}

struct FWaiter
{
	FWorkerPlatform* Platform = nullptr;
	std::atomic_bool Entered{false};
	std::atomic_bool Stop{false};
	std::atomic_bool Done{false};
	EStatus Status = EStatus::Ready;
	static void Run(void* Raw) noexcept
	{
		auto& Self = *static_cast<FWaiter*>(Raw);
		Self.Entered.store(true, std::memory_order_release);
		do
		{
			Self.Status = Self.Platform->WaitIndefinitely();
			if (Self.Status != EStatus::Ready) { break; }
		}
		while (!Self.Stop.load(std::memory_order_acquire));
		Self.Done.store(true, std::memory_order_release);
	}
};
bool ThreadsTest()
{
	const auto Before = FAccess::ReadResources();
	FWaiter Waiter;
	{
		FWorkerPlatform Platform;
		Waiter.Platform = &Platform;
		REQUIRE(Platform.Prepare() == EStatus::Ready);
		REQUIRE(Platform.Start(FWaiter::Run, &Waiter) == EStatus::Ready);
		Await(Waiter.Entered);
		REQUIRE(Platform.Prepare() == EStatus::Busy);
		Waiter.Stop.store(true, std::memory_order_release);
		REQUIRE(Platform.Signal() == EStatus::Ready && Platform.Join() == EStatus::Ready);
		REQUIRE(Waiter.Done.load() && Waiter.Status == EStatus::Ready);
		Platform.CloseSignal();
	}
	REQUIRE(FAccess::ReadResources() == Before);
	// External destruction joins even when the caller did not explicitly join.
	std::atomic_bool Done{false};
	{
		FWorkerPlatform Platform;
		REQUIRE(Platform.Prepare() == EStatus::Ready);
		REQUIRE(Platform.Start(Noop, &Done) == EStatus::Ready);
	}
	REQUIRE(Done.load() && FAccess::ReadResources() == Before);
	FWaiter Fallback;
	{
		FWorkerPlatform Platform;
		Fallback.Platform = &Platform;
		REQUIRE(Platform.Prepare() == EStatus::Ready);
		const auto Timeouts = FAccess::ReadWaits().Timeouts;
		REQUIRE(Platform.Start(FWaiter::Run, &Fallback) == EStatus::Ready);
		Await(Fallback.Entered);
		Fallback.Stop.store(true, std::memory_order_release);
		{
			const FFaultScope FailedWake(EWorkerPlatformFault::Signal);
			REQUIRE(Platform.Signal() == EStatus::PlatformFailure);
			REQUIRE(Platform.Join() == EStatus::Ready);
		}
		REQUIRE(Fallback.Done.load() && FAccess::ReadWaits().Timeouts > Timeouts);
	}
	REQUIRE(FAccess::ReadResources() == Before);
	return true;
}

struct FConcurrentJoin
{
	FWorkerPlatform* Worker = nullptr;
	FWaiter* Waiter = nullptr;
	std::barrier<> Gate{2};
	std::atomic_bool JoinEntered{false};
	std::atomic_bool JoinDone{false};
	EStatus Joined = EStatus::NotStarted;
	bool bSignalsReady = false;
	std::uint32_t Sent = 0;
	static void Join(void* Raw) noexcept
	{
		auto& Self = *static_cast<FConcurrentJoin*>(Raw);
		Self.Gate.arrive_and_wait();
		Self.JoinEntered.store(true, std::memory_order_release);
		Self.Joined = Self.Worker->Join();
		Self.JoinDone.store(true, std::memory_order_release);
	}
	static void Signal(void* Raw) noexcept
	{
		auto& Self = *static_cast<FConcurrentJoin*>(Raw);
		Self.Gate.arrive_and_wait();
		Await(Self.JoinEntered);
		bool bReady = true;
		// Keep the worker alive while another controller enters its blocking join.
		for (unsigned Index = 0; Index < 1000; ++Index)
		{
			bReady = Self.Worker->Signal() == EStatus::Ready && bReady;
			++Self.Sent;
		}
		Self.Waiter->Stop.store(true, std::memory_order_release);
		do
		{
			bReady = Self.Worker->Signal() == EStatus::Ready && bReady;
			++Self.Sent;
			FWorkerPlatform::Yield();
		}
		while (!Self.JoinDone.load(std::memory_order_acquire));
		Self.bSignalsReady = bReady;
	}
};
bool ConcurrentJoin()
{
	const auto Before = FAccess::ReadResources();
	{
		FWorkerPlatform Worker;
		FWorkerPlatform Joiner;
		FWorkerPlatform Signaler;
		REQUIRE(Worker.Prepare() == EStatus::Ready && Joiner.Prepare() == EStatus::Ready
			&& Signaler.Prepare() == EStatus::Ready);
		FWaiter Waiter;
		Waiter.Platform = &Worker;
		FConcurrentJoin Context;
		Context.Worker = &Worker;
		Context.Waiter = &Waiter;
		REQUIRE(Worker.Start(FWaiter::Run, &Waiter) == EStatus::Ready);
		Await(Waiter.Entered);
		REQUIRE(Joiner.Start(FConcurrentJoin::Join, &Context) == EStatus::Ready);
		REQUIRE(Signaler.Start(FConcurrentJoin::Signal, &Context) == EStatus::Ready);
		REQUIRE(Joiner.Join() == EStatus::Ready && Signaler.Join() == EStatus::Ready);
		REQUIRE(Context.Joined == EStatus::Ready && Context.JoinDone.load(std::memory_order_acquire)
			&& Context.bSignalsReady && Context.Sent >= 1001 && Waiter.Done.load(std::memory_order_acquire));
		REQUIRE(Worker.Join() == EStatus::Ready && Worker.Signal() == EStatus::Ready);
		Worker.CloseSignal();
		REQUIRE(Worker.Signal() == EStatus::Closed);
	}
	REQUIRE(FAccess::ReadResources() == Before);
	return true;
}

struct FSelf
{
	FWorkerPlatform* Platform = nullptr;
	EStatus Joined = EStatus::Ready;
	std::atomic_bool Done{false};
	static void Run(void* Raw) noexcept
	{
		auto& Self = *static_cast<FSelf*>(Raw);
		Self.Joined = Self.Platform->Join();
	}
	static void Release(void* Raw) noexcept
	{
		auto& Self = *static_cast<FSelf*>(Raw);
		delete Self.Platform;
		// Last access to caller context; NativeEntry must not inspect platform storage afterwards.
		Self.Done.store(true, std::memory_order_release);
	}
};
bool SelfTest()
{
	const auto Before = FAccess::ReadResources();
	FSelf Context;
	{
		FWorkerPlatform Platform;
		Context.Platform = &Platform;
		REQUIRE(Platform.Prepare() == EStatus::Ready && Platform.Start(FSelf::Run, &Context) == EStatus::Ready);
		REQUIRE(Platform.Join() == EStatus::Ready && Context.Joined == EStatus::SelfJoin);
	}
	Context.Platform = new FWorkerPlatform;
	REQUIRE(Context.Platform->Prepare() == EStatus::Ready);
	REQUIRE(Context.Platform->Start(FSelf::Release, &Context) == EStatus::Ready);
	Await(Context.Done);
	REQUIRE(FAccess::ReadResources() == Before);
	return true;
}

struct FAllocationRun
{
	FWorkerPlatform* Platform = nullptr;
	bool Passed = false;
	static void Run(void* Raw) noexcept
	{
		auto& Self = *static_cast<FAllocationRun*>(Raw);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		Allocations = 0;
		bProbe = true;
		bool Passed = true;
		for (unsigned Index = 0; Index < 1000; ++Index)
		{
			std::uint64_t Now = 0;
			Passed = Passed && Self.Platform->Signal() == EStatus::Ready
				&& Self.Platform->WaitUntil((std::numeric_limits<std::uint64_t>::max)()) == EStatus::Ready
				&& FWorkerPlatform::ReadNowNanoseconds(Now) == EStatus::Ready;
		}
		bProbe = false;
		Self.Passed = Passed && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before;
	}
};
bool AllocationTest()
{
	Allocations = 0;
	bProbe = true;
	void* Ordinary = ::operator new(17);
	void* Aligned = ::operator new(64, std::align_val_t{64});
	::operator delete(Ordinary);
	::operator delete(Aligned, std::align_val_t{64});
	bProbe = false;
	REQUIRE(Allocations == 2);
	FWorkerPlatform Platform;
	REQUIRE(Platform.Prepare() == EStatus::Ready);
	FAllocationRun Context;
	Context.Platform = &Platform;
	REQUIRE(Platform.Start(FAllocationRun::Run, &Context) == EStatus::Ready && Platform.Join() == EStatus::Ready);
	REQUIRE(Context.Passed);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 1; }
#if !defined(_WIN32) && !defined(__linux__)
	Nexus::AIRuntime::FWorkerPlatform Platform;
	return Platform.Prepare() == Nexus::AIRuntime::ERuntimeWorkerStatus::UnsupportedPlatform ? 0 : 1;
#else
	const std::string_view Case = Argv[1];
	const bool Passed = Case == "preparation" ? Preparation() : Case == "wake" ? Wake()
		: Case == "deadlines" ? Deadlines() : Case == "faults" ? Faults()
		: Case == "joinretry" ? JoinRetry() : Case == "threads" ? ThreadsTest() : Case == "self" ? SelfTest()
		: Case == "concurrentjoin" ? ConcurrentJoin() : Case == "allocations" ? AllocationTest() : false;
	return Passed ? 0 : 1;
#endif
}
