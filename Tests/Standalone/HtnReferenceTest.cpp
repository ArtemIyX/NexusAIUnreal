#include "Htn/HtnPlanner.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnWorkspace.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>
#include <vector>

namespace Nexus::HTN::Tests
{
class FHtnReferenceTest
{
public:
	static bool Run();

private:
	static constexpr FHtnIndex PrimitiveCount = 6;
	static constexpr FHtnIndex CompoundCount = 4;
	static constexpr FHtnIndex MethodsPerCompound = 3;
	static constexpr FHtnIndex MaxSubtasks = 2;
	static constexpr FHtnFactMask AllowedFacts = 15;
	static constexpr FHtnIndex TrialCount = 512;
	static constexpr std::size_t Capacity = 64;
	using FPending = std::vector<std::pair<FHtnTaskRef, FHtnDepth>>;

	std::uint32_t Next() noexcept;
	FHtnCondition MakeCondition() noexcept;
	void Generate();
	bool Expand(FPending Pending);
	bool ExpandMethod(const FPending& Pending, const FHtnMethodTraceEntry& Trial);
	bool DispatchPrimitive(FHtnTaskId Index);
	bool Compare(const FHtnDomain& Domain, FHtnWorkspace& Workspace, const FHtnRequest& Request);
	bool CompareFound(const FHtnResult& Result, const FHtnPlanOutput& Output) const;
	static bool Matches(FHtnFactMask Facts, const FHtnCondition& Condition) noexcept;

	std::array<FHtnPrimitive, PrimitiveCount> Primitives{};
	std::array<FHtnCompound, CompoundCount> Compounds{};
	std::array<FHtnMethod, CompoundCount * MethodsPerCompound> Methods{};
	std::vector<FHtnTaskRef> Subtasks;
	std::vector<FHtnPlanStep> Orders;
	std::vector<FHtnMethodTraceEntry> Trace;
	FHtnFactMask Facts = 0;
	std::uint32_t State = 0x41b12f22;
};

std::uint32_t FHtnReferenceTest::Next() noexcept
{
	State ^= State << 13;
	State ^= State >> 17;
	State ^= State << 5;
	return State;
}

FHtnCondition FHtnReferenceTest::MakeCondition() noexcept
{
	const FHtnFactMask Positive = AllowedFacts & Next() & Next();
	return {Positive, AllowedFacts & Next() & Next() & ~Positive};
}

void FHtnReferenceTest::Generate()
{
	Subtasks.clear();
	for (FHtnIndex Index = 0; Index < PrimitiveCount; ++Index)
	{
		const FHtnFactMask Set = AllowedFacts & Next();
		Primitives[Index] = {MakeCondition(), {Set, AllowedFacts & Next() & ~Set}, Index + PrimitiveCount, Next()};
	}

	for (FHtnIndex CompoundIndex = 0; CompoundIndex < CompoundCount; ++CompoundIndex)
	{
		const FHtnIndex First = CompoundIndex * MethodsPerCompound;
		Compounds[CompoundIndex] = {First, MethodsPerCompound};
		for (FHtnIndex Offset = 0; Offset < MethodsPerCompound; ++Offset)
		{
			const FHtnIndex Count = Next() % (MaxSubtasks + 1);
			Methods[First + Offset] = {MakeCondition(), static_cast<FHtnPriority>(Next() % MethodsPerCompound),
				static_cast<FHtnIndex>(Subtasks.size()), Count};
			const FHtnIndex LaterCompounds = CompoundCount - CompoundIndex - 1;
			for (FHtnIndex Child = 0; Child < Count; ++Child)
			{
				const FHtnIndex Index = Next() % (PrimitiveCount + LaterCompounds);
				if (Index < PrimitiveCount)
				{
					Subtasks.push_back({EHtnTaskKind::Primitive, Index});
				}
				else
				{
					Subtasks.push_back({EHtnTaskKind::Compound, CompoundIndex + 1 + Index - PrimitiveCount});
				}
			}
		}
	}
}

bool FHtnReferenceTest::Matches(const FHtnFactMask Snapshot, const FHtnCondition& Condition) noexcept
{
	return (Snapshot & Condition.RequiredTrue) == Condition.RequiredTrue && (Snapshot & Condition.RequiredFalse) == 0;
}

bool FHtnReferenceTest::DispatchPrimitive(const FHtnTaskId Index)
{
	const FHtnPrimitive& Primitive = Primitives[Index];
	if (!Matches(Facts, Primitive.Condition))
	{
		return false;
	}
	Facts = (Facts | Primitive.Effects.SetMask) & ~Primitive.Effects.ClearMask;
	Orders.push_back({Index, Primitive.OperatorId, Primitive.PayloadId});
	return true;
}

bool FHtnReferenceTest::ExpandMethod(const FPending& Pending, const FHtnMethodTraceEntry& Trial)
{
	const FHtnMethod& Method = Methods[Trial.Method];
	if (!Matches(Facts, Method.Condition))
	{
		return false;
	}

	const FHtnFactMask PreviousFacts = Facts;
	const std::size_t PreviousSteps = Orders.size();
	const std::size_t PreviousTrace = Trace.size();
	Trace.push_back(Trial);
	FPending Continuation;
	Continuation.reserve(Method.SubtaskCount + Pending.size());
	for (FHtnIndex Offset = 0; Offset < Method.SubtaskCount; ++Offset)
	{
		Continuation.emplace_back(Subtasks[Method.FirstSubtask + Offset], Trial.Depth + 1);
	}
	Continuation.insert(Continuation.end(), Pending.begin(), Pending.end());
	if (Expand(std::move(Continuation)))
	{
		return true;
	}

	Facts = PreviousFacts;
	Orders.resize(PreviousSteps);
	Trace.resize(PreviousTrace);
	return false;
}

bool FHtnReferenceTest::Expand(FPending Pending)
{
	if (Pending.empty())
	{
		return true;
	}
	const FHtnTaskRef Task = Pending.front().first;
	const FHtnDepth Depth = Pending.front().second;
	Pending.erase(Pending.begin());
	if (Task.Kind == EHtnTaskKind::Primitive)
	{
		return DispatchPrimitive(Task.Index) && Expand(std::move(Pending));
	}

	const FHtnMethodId First = Compounds[Task.Index].FirstMethod;
	using FMethodKey = std::pair<std::int64_t, FHtnMethodId>;
	std::array<FMethodKey, MethodsPerCompound> Candidates{};
	for (FHtnIndex Offset = 0; Offset < MethodsPerCompound; ++Offset)
	{
		const FHtnMethodId Id = First + Offset;
		Candidates[Offset] = {-static_cast<std::int64_t>(Methods[Id].Priority), Id};
	}
	std::sort(Candidates.begin(), Candidates.end());
	for (const FMethodKey& Candidate : Candidates)
	{
		if (ExpandMethod(Pending, {Task.Index, Candidate.second, Depth}))
		{
			return true;
		}
	}
	return false;
}

bool FHtnReferenceTest::CompareFound(const FHtnResult& Result, const FHtnPlanOutput& Output) const
{
	if (Result.StepCount != Orders.size() || Result.TraceCount != Trace.size() || Result.FinalFacts != Facts)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Orders.size(); ++Index)
	{
		const FHtnPlanStep& Actual = Output.Steps[Index];
		const FHtnPlanStep& Expected = Orders[Index];
		if (Actual.Primitive != Expected.Primitive || Actual.OperatorId != Expected.OperatorId
			|| Actual.PayloadId != Expected.PayloadId)
		{
			return false;
		}
	}
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		const FHtnMethodTraceEntry& Actual = Output.Trace[Index];
		const FHtnMethodTraceEntry& Expected = Trace[Index];
		if (Actual.Compound != Expected.Compound || Actual.Method != Expected.Method || Actual.Depth != Expected.Depth)
		{
			return false;
		}
	}
	return true;
}

bool FHtnReferenceTest::Compare(const FHtnDomain& Domain, FHtnWorkspace& Workspace, const FHtnRequest& Request)
{
	Orders.clear();
	Trace.clear();
	Facts = Request.InitialFacts;
	const bool bIsFound = Expand({{Request.Root, 1}});
	std::array<FHtnPlanStep, Capacity> ActualOrders{};
	std::array<FHtnMethodTraceEntry, Capacity> ActualTrace{};
	const FHtnPlanOutput Output{ActualOrders, ActualTrace};
	const FHtnResult Result = FHtnPlanner::Plan(Domain, Request, Workspace, Output);
	if (!bIsFound)
	{
		return Result.Status == EHtnStatus::NoPlan;
	}
	return Result.Status == EHtnStatus::Found && CompareFound(Result, Output);
}

bool FHtnReferenceTest::Run()
{
	FHtnReferenceTest Reference;
	FHtnWorkspace Workspace{{Capacity, Capacity, Capacity, Capacity}};
	for (FHtnIndex Trial = 0; Trial < TrialCount; ++Trial)
	{
		Reference.Generate();
		FHtnDomain Domain;
		const FHtnDomainDefinition Definition{
			AllowedFacts, Reference.Primitives, Reference.Compounds, Reference.Methods, Reference.Subtasks};
		if (Domain.Prepare(Definition).Error != EHtnValidationError::None)
		{
			std::fprintf(stderr, "Generated acyclic domain %u failed preparation\n", Trial);
			return false;
		}
		for (FHtnFactMask Initial = 0; Initial <= AllowedFacts; ++Initial)
		{
			const FHtnRequest Request{{EHtnTaskKind::Compound, 0}, Initial, {8192, HtnHardMaxDepth}};
			if (!Reference.Compare(Domain, Workspace, Request))
			{
				std::fprintf(stderr, "HTN reference mismatch at domain %u, facts %llu\n", Trial,
					static_cast<unsigned long long>(Initial));
				return false;
			}
		}
	}
	std::printf("HTN reference: %u generated DAGs, %llu fact snapshots each\n", TrialCount,
		static_cast<unsigned long long>(AllowedFacts + 1));
	return true;
}
}

int main()
{
	return Nexus::HTN::Tests::FHtnReferenceTest::Run() ? 0 : 1;
}
