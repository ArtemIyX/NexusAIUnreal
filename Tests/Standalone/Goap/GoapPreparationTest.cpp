#include "Goap/GoapActionSet.h"
#include "Goap/GoapPlanner.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

using namespace Nexus::GOAP;
namespace Support = Nexus::RuntimeSupport;
namespace
{
void Require(bool Value, const char* Message)
{
	if (!Value)
	{
		std::fprintf(stderr, "GOAP preparation: %s\n", Message);
		std::exit(1);
	}
}
bool Equal(const FGoapPreparationCapacity& First, const FGoapPreparationCapacity& Second)
{
	return First.ReservedBytes == Second.ReservedBytes && First.ColdPeakBytes == Second.ColdPeakBytes &&
		First.ColdScratchBytes == Second.ColdScratchBytes && First.AllocationCount == Second.AllocationCount;
}
}
int main()
{
	static_assert(std::is_nothrow_default_constructible_v<FGoapWorkspace>);
	static_assert(std::is_nothrow_constructible_v<FGoapWorkspace, std::size_t>);
	static_assert(std::is_final_v<FGoapActionSet>);
	const auto InitialAttempts = Support::FFallibleAllocation::AllocationAttempts();
	FGoapWorkspace Workspace;
	FGoapActionSet Owned;
	Require(Workspace.GetNodeCapacity() == 0 && Workspace.GetStorageBytes() == sizeof(FGoapWorkspace) &&
		!Owned.IsPrepared() && Owned.GetActions().empty() && Support::FFallibleAllocation::AllocationAttempts() == InitialAttempts,
		"default instances are empty and make no allocation attempt");
	std::array<FGoapAction, 3> Actions{{
		{1, {}, {1, 0}, 2},
		{2, {1, 0}, {2, 0}, 1},
		{3, {}, {3, 0}, 4}}};
	FGoapPreparationCapacity ActionCapacity, WorkspaceCapacity;
	Require(FGoapActionSet::MeasurePreparation(3, Actions, {}, ActionCapacity).Status == EGoapPreparationStatus::Ready &&
		FGoapWorkspace::MeasurePreparation(16, {}, WorkspaceCapacity) == EGoapPreparationStatus::Ready &&
		Support::FFallibleAllocation::AllocationAttempts() == InitialAttempts, "measurements are allocation-free");
	Require(ActionCapacity.AllocationCount == 1 && WorkspaceCapacity.AllocationCount == 3 &&
		WorkspaceCapacity.ColdScratchBytes == 0 &&
		WorkspaceCapacity.ColdPeakBytes == WorkspaceCapacity.ReservedBytes - sizeof(FGoapWorkspace), "capacity accounts for all retained buffers");
	Require(Owned.Prepare(3, Actions).Status == EGoapPreparationStatus::Ready &&
		Workspace.Prepare(16) == EGoapPreparationStatus::Ready &&
		Owned.GetStorageBytes() == ActionCapacity.ReservedBytes && Workspace.GetStorageBytes() == WorkspaceCapacity.ReservedBytes,
		"checked preparation matches measured retained bytes");
	Actions[0].Id = 99;
	Require(Owned.GetActions()[0].Id == 1 && Owned.GetAllowedFacts() == 3, "prepared actions own caller values");
	FGoapRequest Request;
	Request.AllowedFacts = Owned.GetAllowedFacts();
	Request.Actions = Owned.GetActions();
	Request.Goal.RequiredTrue = 3;
	Request.Limits.NodeBudget = 16;
	std::array<FGoapActionId, 8> Output{};
	const auto Plan = FGoapPlanner::Plan(Request, Workspace, Output);
	Require(Plan.Status == EGoapStatus::Found && Plan.StepCount == 2 && Plan.TotalCost == 3 &&
		Output[0] == 1 && Output[1] == 2, "owned definitions preserve lower-cost ordered planning");
	const auto PreviousBytes = Workspace.GetStorageBytes();
	{
		Support::FAllocationFailureScope Failure(0);
		Require(Workspace.Prepare(32) == EGoapPreparationStatus::AllocationFailure &&
			Workspace.GetNodeCapacity() == 16 && Workspace.GetStorageBytes() == PreviousBytes,
			"failed workspace candidate preserves prior capacity");
	}
	Require(FGoapPlanner::Plan(Request, Workspace, Output).Status == EGoapStatus::Found, "prior workspace remains usable after failed replacement");
	FGoapPreparationLimits Small;
	Small.MaxPreparedBytes = WorkspaceCapacity.ReservedBytes - 1;
	auto Sentinel = WorkspaceCapacity;
	Require(FGoapWorkspace::MeasurePreparation(16, Small, Sentinel) == EGoapPreparationStatus::CapacityExceeded &&
		Equal(Sentinel, WorkspaceCapacity) && Workspace.Prepare(16, Small) == EGoapPreparationStatus::CapacityExceeded &&
		Workspace.GetStorageBytes() == PreviousBytes, "byte preflight preserves output and old workspace");
	Require(FGoapWorkspace::MeasurePreparation((std::numeric_limits<std::size_t>::max)(), {}, Sentinel) == EGoapPreparationStatus::CapacityExceeded &&
		Equal(Sentinel, WorkspaceCapacity), "unsupported node count rejected before allocation");
	Small = {};
	Small.MaxColdPeakBytes = 0;
	Require(Workspace.Prepare(16, Small) == EGoapPreparationStatus::InvalidConfiguration, "zero byte ceiling rejected");

	FGoapActionSet Candidate;
	{
		Support::FAllocationFailureScope Failure(0);
		Require(Candidate.Prepare(3, Owned.GetActions()).Status == EGoapPreparationStatus::AllocationFailure &&
			!Candidate.IsPrepared() && Candidate.GetActions().empty(), "failed action preparation remains empty");
	}
	Require(Candidate.Prepare(3, Owned.GetActions()).Status == EGoapPreparationStatus::Ready &&
		Candidate.Prepare(0, {}).Status == EGoapPreparationStatus::AlreadyPrepared && Candidate.GetActions()[0].Id == 1,
		"action preparation retries safely then stays immutable");
	Actions[0].Id = 1;
	Actions[1].Precondition.RequiredFalse = 1;
	auto InvalidCapacity = ActionCapacity;
	const auto Invalid = FGoapActionSet::MeasurePreparation(3, Actions, {}, InvalidCapacity);
	Require(Invalid.Status == EGoapPreparationStatus::InvalidActions &&
		Invalid.ValidationReason == EGoapValidationReason::ConflictingPrecondition &&
		Invalid.InvalidActionIndex == 1 && Equal(InvalidCapacity, ActionCapacity), "existing validation precedence and diagnostic index preserved");
	FGoapWorkspace Legacy((std::numeric_limits<std::size_t>::max)());
	Require(Legacy.GetNodeCapacity() == FGoapLimits::MaxSupportedNodes &&
		Workspace.Prepare(0) == EGoapPreparationStatus::Ready && Workspace.GetNodeCapacity() == 0,
		"legacy constructor clamp and explicit empty replacement retained");
	return 0;
}
