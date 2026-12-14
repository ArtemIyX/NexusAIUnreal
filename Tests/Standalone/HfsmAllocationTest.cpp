#include "Hfsm/HfsmRuntime.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::HFSM::Tests
{
class FHfsmAllocationTest
{
public:
	static std::size_t AllocationCount;

	[[nodiscard]] static bool Run()
	{
		constexpr std::array<FHfsmState, 3> States{{{FHfsmLimits::InvalidId, WaitState},
			{Root, FHfsmLimits::InvalidId, 0, 1}, {Root, FHfsmLimits::InvalidId, 1, 1}}};
		constexpr std::array<FHfsmTaskBinding, 2> Bindings{{{0}, {0}}};
		constexpr std::array<FHfsmTask, 1> Tasks{{{Enter, Tick, Exit}}};
		constexpr std::array<FHfsmTransition, 2> Transitions{{
			{WaitState, WorkState, EHfsmTrigger::Event, InterruptEvent},
			{WorkState, WaitState, EHfsmTrigger::Success},
		}};

		FHfsmProgram Program;
		const FHfsmDiagnostic Diagnostic = Program.Prepare({States, Bindings, Tasks, {}, Transitions});
		if (Diagnostic.Error != EHfsmValidationError::None)
		{
			std::fputs("HFSM allocation probe could not prepare the fixture\n", stderr);
			return false;
		}

		const std::size_t BeforeCalibration = AllocationCount;
		void* const Calibration = ::operator new(sizeof(FHfsmInstance));
		::operator delete(Calibration);
		if (AllocationCount == BeforeCalibration)
		{
			std::fputs("HFSM allocation counter did not observe calibration\n", stderr);
			return false;
		}

		FHfsmInstance Instance{Program.GetRequiredBindingCount()};
		FHfsmAllocationTest Host;
		const std::size_t Before = AllocationCount;
		const bool bIsTraceValid = Exercise(Program, Instance, Host);
		const std::size_t Allocations = AllocationCount - Before;
		std::printf("HFSM standalone trace: %s, post-setup allocations: %zu\n", bIsTraceValid ? "passed" : "failed",
			Allocations);
		return bIsTraceValid && Allocations == 0;
	}

private:
	static constexpr FHfsmStateId Root = 0;
	static constexpr FHfsmStateId WaitState = 1;
	static constexpr FHfsmStateId WorkState = 2;
	static constexpr FHfsmEventMask WakeEvent = 1;
	static constexpr FHfsmEventMask InterruptEvent = 2;

	[[nodiscard]] static bool Exercise(const FHfsmProgram& Program, FHfsmInstance& Instance, FHfsmAllocationTest& Host)
	{
		const FHfsmResult Started = FHfsmRuntime::Start(Program, Instance, &Host);
		const FHfsmResult Waiting = FHfsmRuntime::Step(Instance, 0);
		const FHfsmResult Parked = FHfsmRuntime::Step(Instance, 0);
		const FHfsmResult Woken = FHfsmRuntime::Step(Instance, WakeEvent);
		const FHfsmResult Interrupted = FHfsmRuntime::Step(Instance, InterruptEvent);
		const FHfsmResult Completed = FHfsmRuntime::Step(Instance, 0);
		const FHfsmResult Stopped = FHfsmRuntime::Stop(Instance);
		const FHfsmResult Restarted = FHfsmRuntime::Start(Program, Instance, &Host);
		const FHfsmResult Restopped = FHfsmRuntime::Stop(Instance);
		return Started.ActiveLeaf == WaitState && Waiting.Status == EHfsmStatus::Waiting
			&& Parked.Status == EHfsmStatus::Waiting && Woken.Status == EHfsmStatus::Running
			&& Interrupted.ActiveLeaf == WorkState && Interrupted.Transition == 0 && Completed.ActiveLeaf == WaitState
			&& Completed.Transition == 1 && Completed.CompletingState == WorkState
			&& Stopped.Status == EHfsmStatus::Idle && Restarted.ActiveLeaf == WaitState
			&& Restopped.Status == EHfsmStatus::Idle && Host.EnterCount == 4 && Host.TickCount == 4
			&& Host.ExitCount == Host.EnterCount;
	}

	static void Enter(void* Context, const FHfsmTaskArgs&) noexcept
	{
		++static_cast<FHfsmAllocationTest*>(Context)->EnterCount;
	}

	[[nodiscard]] static FHfsmTaskResult Tick(void* Context, const FHfsmTaskArgs& Args) noexcept
	{
		++static_cast<FHfsmAllocationTest*>(Context)->TickCount;
		if (Args.State == WorkState)
		{
			return {EHfsmTaskStatus::Succeeded};
		}
		if ((Args.Events & WakeEvent) != 0)
		{
			return {EHfsmTaskStatus::Running};
		}
		return {EHfsmTaskStatus::Waiting, WakeEvent};
	}

	static void Exit(void* Context, const FHfsmTaskArgs&, EHfsmExitReason) noexcept
	{
		++static_cast<FHfsmAllocationTest*>(Context)->ExitCount;
	}

	std::size_t EnterCount = 0;
	std::size_t TickCount = 0;
	std::size_t ExitCount = 0;
};

std::size_t FHfsmAllocationTest::AllocationCount = 0;
}

void* operator new(const std::size_t Size)
{
	void* const Memory = std::malloc(Size == 0 ? 1 : Size);
	if (!Memory)
	{
		throw std::bad_alloc{};
	}
	++Nexus::HFSM::Tests::FHfsmAllocationTest::AllocationCount;
	return Memory;
}

void* operator new[](const std::size_t Size)
{
	return ::operator new(Size);
}

void operator delete(void* Memory) noexcept
{
	std::free(Memory);
}

void operator delete[](void* Memory) noexcept
{
	::operator delete(Memory);
}

void operator delete(void* Memory, std::size_t) noexcept
{
	::operator delete(Memory);
}

void operator delete[](void* Memory, std::size_t) noexcept
{
	::operator delete(Memory);
}

void* operator new(const std::size_t Size, const std::align_val_t Alignment)
{
	const std::size_t Align = static_cast<std::size_t>(Alignment);
	const std::size_t Bytes = Size == 0 ? 1 : Size;
#if defined(_WIN32)
	void* const Memory = _aligned_malloc(Bytes, Align);
#else
	if (Bytes > std::numeric_limits<std::size_t>::max() - (Align - 1))
	{
		throw std::bad_alloc{};
	}
	void* const Memory = std::aligned_alloc(Align, (Bytes + Align - 1) & ~(Align - 1));
#endif
	if (!Memory)
	{
		throw std::bad_alloc{};
	}
	++Nexus::HFSM::Tests::FHfsmAllocationTest::AllocationCount;
	return Memory;
}

void* operator new[](const std::size_t Size, const std::align_val_t Alignment)
{
	return ::operator new(Size, Alignment);
}

void operator delete(void* Memory, std::align_val_t) noexcept
{
#if defined(_WIN32)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}

void operator delete[](void* Memory, const std::align_val_t Alignment) noexcept
{
	::operator delete(Memory, Alignment);
}

void operator delete(void* Memory, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Memory, Alignment);
}

void operator delete[](void* Memory, std::size_t, const std::align_val_t Alignment) noexcept
{
	::operator delete(Memory, Alignment);
}

int main()
{
	return Nexus::HFSM::Tests::FHfsmAllocationTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
