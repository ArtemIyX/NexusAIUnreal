#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"
#include "Htn/HtnPlanner.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cstdio>

using namespace Nexus::HTN;
namespace Support = Nexus::RuntimeSupport;
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)

namespace
{
struct FDefinition
{
	std::array<FHtnPrimitive, 2> Primitives{{{{}, {}, 11, 0}, {{}, {}, 22, 0}}};
	std::array<FHtnCompound, 1> Compounds{{{0, 4}}};
	std::array<FHtnMethod, 4> Methods{{{{}, 1, 0, 1}, {{}, 4, 1, 1}, {{}, 4, 2, 1}, {{}, 0, 3, 1}}};
	std::array<FHtnTaskRef, 4> Subtasks{
		{{EHtnTaskKind::Primitive, 0}, {EHtnTaskKind::Primitive, 1}, {EHtnTaskKind::Primitive, 0}, {EHtnTaskKind::Primitive, 0}}};
	FHtnDomainDefinition View() const
	{
		return {1, Primitives, Compounds, Methods, Subtasks};
	}
};
bool Found(const FHtnDomain& Domain, FHtnWorkspace& Workspace)
{
	std::array<FHtnPlanStep, 4> Steps;
	std::array<FHtnMethodTraceEntry, 4> Trace;
	const auto Result = FHtnPlanner::Plan(Domain, {{EHtnTaskKind::Compound, 0}, 0, {}}, Workspace, {Steps, Trace});
	return Result.Status == EHtnStatus::Found && Result.StepCount == 1 && Result.TraceCount == 1 && Steps[0].OperatorId == 22 &&
		   Trace[0].Method == 1;
}
bool DomainPreparation()
{
	FDefinition Input;
	FHtnPreparationLimits ScalarLimits;
	ScalarLimits.bEnablePackedGuards = false;
	FHtnPreparationCapacity ScalarCapacity, PackedCapacity;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FHtnDomain::MeasurePreparation(Input.View(), ScalarLimits, ScalarCapacity).Error == EHtnValidationError::None &&
			FHtnDomain::MeasurePreparation(Input.View(), {}, PackedCapacity).Error == EHtnValidationError::None &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(ScalarCapacity.AllocationCount == 8 && PackedCapacity.AllocationCount == 11 &&
			PackedCapacity.ReservedBytes > ScalarCapacity.ReservedBytes);
	FHtnDomain Retry;
	{
		Support::FAllocationFailureScope Fail(0);
		REQUIRE(Retry.Prepare(Input.View()).Error == EHtnValidationError::AllocationFailure && !Retry.IsPrepared() &&
				Retry.GetPrimitives().empty());
	}
	REQUIRE(Retry.Prepare(Input.View(), ScalarLimits).Error == EHtnValidationError::None &&
			Retry.GetPreparedStorageBytes() == ScalarCapacity.ReservedBytes);
	const auto* Previous = Retry.GetPrimitives().data();
	REQUIRE(Retry.Prepare({}).Error == EHtnValidationError::AlreadyPrepared && Retry.GetPrimitives().data() == Previous);
	FHtnDomain OptionalFallback;
	{
		Support::FAllocationFailureScope Fail(ScalarCapacity.AllocationCount);
		REQUIRE(OptionalFallback.Prepare(Input.View()).Error == EHtnValidationError::None &&
				OptionalFallback.GetPreparedStorageBytes() == ScalarCapacity.ReservedBytes);
	}
	FHtnPreparationLimits Tight;
	Tight.MaxPreparedBytes = ScalarCapacity.ReservedBytes;
	FHtnDomain ByteFallback;
	REQUIRE(ByteFallback.Prepare(Input.View(), Tight).Error == EHtnValidationError::None &&
			ByteFallback.GetPreparedStorageBytes() == ScalarCapacity.ReservedBytes);
	Tight = {};
	Tight.MaxColdPeakBytes = ScalarCapacity.ColdPeakBytes;
	FHtnDomain PeakFallback;
	REQUIRE(PeakFallback.Prepare(Input.View(), Tight).Error == EHtnValidationError::None &&
			PeakFallback.GetPreparedStorageBytes() == ScalarCapacity.ReservedBytes);
	FHtnWorkspace Workspace;
	REQUIRE(Workspace.Prepare({32, 16, 8, 8}) == EHtnStatus::Ready && Found(Retry, Workspace) && Found(OptionalFallback, Workspace) &&
			Found(ByteFallback, Workspace) && Found(PeakFallback, Workspace));
	Input.Methods[1].Priority = -99;
	Input.Primitives[1].OperatorId = 99;
	REQUIRE(Found(Retry, Workspace) && Found(OptionalFallback, Workspace));
	return true;
}
bool WorkspacePreparation()
{
	FHtnWorkspace Workspace;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	FHtnPreparationCapacity Empty;
	REQUIRE(FHtnWorkspace::MeasurePreparation({}, {}, Empty) == EHtnStatus::Ready && Empty.AllocationCount == 0 &&
			Empty.ColdPeakBytes == 0 && Workspace.Prepare({}) == EHtnStatus::Ready &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	FHtnPreparationCapacity Capacity;
	REQUIRE(FHtnWorkspace::MeasurePreparation({32, 16, 8, 8}, {}, Capacity) == EHtnStatus::Ready &&
			Workspace.Prepare({32, 16, 8, 8}) == EHtnStatus::Ready && Workspace.GetPreparedStorageBytes() == Capacity.ReservedBytes);
	{
		Support::FAllocationFailureScope Fail(0);
		REQUIRE(Workspace.Prepare({64, 32, 16, 16}) == EHtnStatus::AllocationFailure && Workspace.GetLimits().AgendaNodes == 32 &&
				Workspace.GetPreparedStorageBytes() == Capacity.ReservedBytes);
	}
	FHtnPreparationLimits Tight;
	Tight.MaxPreparedBytes = Capacity.ReservedBytes - 1;
	FHtnPreparationCapacity Unchanged{11, 22, 33, 44};
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FHtnWorkspace::MeasurePreparation({32, 16, 8, 8}, Tight, Unchanged) == EHtnStatus::CapacityExceeded &&
			Unchanged.ReservedBytes == 11 && Unchanged.ColdScratchBytes == 22 && Unchanged.ColdPeakBytes == 33 &&
			Unchanged.AllocationCount == 44 && Workspace.Prepare({32, 16, 8, 8}, Tight) == EHtnStatus::CapacityExceeded &&
			Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	FDefinition Input;
	FHtnDomain Domain;
	REQUIRE(Domain.Prepare(Input.View()).Error == EHtnValidationError::None && Found(Domain, Workspace));
	return true;
}
bool Validation()
{
	FDefinition Input;
	Input.Subtasks[0] = {EHtnTaskKind::Compound, 0};
	FHtnDomain Domain;
	REQUIRE(Domain.Prepare(Input.View()).Error == EHtnValidationError::RecursiveCompound && !Domain.IsPrepared());
	Input = {};
	FHtnPreparationLimits Tight;
	Tight.MaxPreparedBytes = sizeof(FHtnDomain) - 1;
	FHtnPreparationCapacity Output{11, 22, 33, 44};
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FHtnDomain::MeasurePreparation(Input.View(), Tight, Output).Error == EHtnValidationError::CapacityExceeded &&
			Output.ReservedBytes == 11 && Output.ColdScratchBytes == 22 && Output.ColdPeakBytes == 33 && Output.AllocationCount == 44 &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	FHtnDomain Empty;
	REQUIRE(Empty.Prepare({}).Error == EHtnValidationError::None && Empty.IsPrepared() && Empty.GetMaxDepth() == 0 &&
			Support::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
} // namespace
int main()
{
	return DomainPreparation() && WorkspacePreparation() && Validation() ? 0 : 1;
}
