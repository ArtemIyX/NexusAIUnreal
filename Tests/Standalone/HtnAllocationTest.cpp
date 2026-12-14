#include "Htn/HtnPlanner.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace Nexus::HTN::Tests
{
class FHtnAllocationTest
{
public:
	static std::size_t AllocationCount;
	static bool Run();

private:
	static constexpr FHtnIndex RejectedGuards = 64;
	static constexpr FHtnOperationCount GuardBudget = RejectedGuards / 2 + 2;
	static bool Exercise(const FHtnDomain& Domain, FHtnWorkspace& Workspace, FHtnWorkspace& EmptyWorkspace,
		const FHtnPlanOutput& Output) noexcept;
};

std::size_t FHtnAllocationTest::AllocationCount = 0;

bool FHtnAllocationTest::Exercise(const FHtnDomain& Domain, FHtnWorkspace& Workspace, FHtnWorkspace& EmptyWorkspace,
	const FHtnPlanOutput& Output) noexcept
{
	constexpr FHtnTaskRef Root{EHtnTaskKind::Compound, 0};
	constexpr FHtnTaskRef InvalidRoot{};
	const FHtnResult Found = FHtnPlanner::Plan(Domain, {Root, 1, {}}, Workspace, Output);
	const FHtnResult NoPlan = FHtnPlanner::Plan(Domain, {Root, 0, {}}, Workspace, Output);
	const FHtnResult Budget = FHtnPlanner::Plan(Domain, {Root, 1, {GuardBudget, HtnHardMaxDepth}}, Workspace, Output);
	const FHtnResult Depth = FHtnPlanner::Plan(Domain, {Root, 1, {HtnDefaultMaxOperations, 1}}, Workspace, Output);
	const FHtnResult Scratch = FHtnPlanner::Plan(Domain, {Root, 1, {}}, EmptyWorkspace, Output);
	const FHtnResult Short = FHtnPlanner::Plan(Domain, {Root, 1, {}}, Workspace, {});
	const FHtnResult Invalid = FHtnPlanner::Plan(Domain, {InvalidRoot, 1, {}}, Workspace, Output);
	const FHtnResult Reused = FHtnPlanner::Plan(Domain, {Root, 1, {}}, Workspace, Output);
	return Found.Status == EHtnStatus::Found && Found.StepCount == 1 && Found.TraceCount == 1
		&& NoPlan.Status == EHtnStatus::NoPlan && Budget.Status == EHtnStatus::BudgetExceeded
		&& Budget.Limit == EHtnLimitKind::Operations && Budget.Stats.Operations == GuardBudget
		&& Depth.Status == EHtnStatus::BudgetExceeded && Depth.Limit == EHtnLimitKind::Depth
		&& Scratch.Status == EHtnStatus::WorkspaceTooSmall && Short.Status == EHtnStatus::OutputTooSmall
		&& Invalid.Status == EHtnStatus::InvalidRequest && Reused.Status == EHtnStatus::Found
		&& Reused.StepCount == Found.StepCount;
}

bool FHtnAllocationTest::Run()
{
	constexpr std::array<FHtnPrimitive, 2> Primitives{{{{1, 0}, {}, 10, 0}, {{2, 0}, {}, 11, 0}}};
	constexpr FHtnIndex MethodCount = RejectedGuards + 2;
	constexpr std::array<FHtnCompound, 1> Compounds{{{0, MethodCount}}};
	std::array<FHtnMethod, MethodCount> Methods{};
	Methods.fill({{2, 0}, 2, 0, 0});
	Methods[RejectedGuards] = {{}, 1, 0, 1};
	Methods[RejectedGuards + 1] = {{}, 0, 1, 1};
	constexpr std::array<FHtnTaskRef, 2> Subtasks{{{EHtnTaskKind::Primitive, 1}, {EHtnTaskKind::Primitive, 0}}};
	FHtnDomain Domain;
	if (Domain.Prepare({3, Primitives, Compounds, Methods, Subtasks}).Error != EHtnValidationError::None)
	{
		std::fputs("HTN allocation probe preparation failed\n", stderr);
		return false;
	}

	FHtnWorkspace Workspace{{2, 1, 1, 1}};
	FHtnWorkspace EmptyWorkspace{{0, 0, 0, 0}};
	std::array<FHtnPlanStep, 1> Steps{};
	std::array<FHtnMethodTraceEntry, 1> Trace{};
	const FHtnPlanOutput Output{Steps, Trace};

	const std::size_t BeforeCalibration = AllocationCount;
	void* const Calibration = ::operator new(sizeof(FHtnWorkspace));
	::operator delete(Calibration);
	if (AllocationCount != BeforeCalibration + 1)
	{
		std::fputs("HTN allocation counter calibration failed\n", stderr);
		return false;
	}

	const std::size_t Before = AllocationCount;
	const bool bAreStatusesValid = Exercise(Domain, Workspace, EmptyWorkspace, Output);
	const std::size_t After = AllocationCount;
	std::printf("HTN allocation probe: %s, post-provisioning allocations: %zu\n",
		bAreStatusesValid ? "passed" : "failed", After - Before);
	return bAreStatusesValid && Before == After;
}
}

void* operator new(const std::size_t Size)
{
	void* const Memory = std::malloc(Size == 0 ? 1 : Size);
	if (!Memory)
	{
		throw std::bad_alloc{};
	}
	++Nexus::HTN::Tests::FHtnAllocationTest::AllocationCount;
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
	++Nexus::HTN::Tests::FHtnAllocationTest::AllocationCount;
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
	return Nexus::HTN::Tests::FHtnAllocationTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
