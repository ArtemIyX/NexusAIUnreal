#include "HtnBenchmarkWorkload.h"

namespace Nexus::HTN::Tests
{
FHtnBenchmarkWorkload::FHtnBenchmarkWorkload(const char* InLabel)
	: Label(InLabel)
{
}

FHtnTaskRef FHtnBenchmarkWorkload::Primitive(const FHtnTaskId Index)
{
	return {EHtnTaskKind::Primitive, Index};
}

FHtnTaskRef FHtnBenchmarkWorkload::Compound(const FHtnTaskId Index)
{
	return {EHtnTaskKind::Compound, Index};
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeImmediate()
{
	FHtnBenchmarkWorkload Case{"Immediate"};
	Case.Primitives = {{{}, {}, 0, 0}};
	Case.Request.Root = Primitive(0);
	Case.ExpectedSteps = 1;
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeSearchArea()
{
	constexpr FHtnFactMask Reserved = 1;
	constexpr FHtnFactMask Radio = 2;
	constexpr FHtnFactMask CheckedIn = 4;
	constexpr FHtnFactMask Access = 8;
	constexpr FHtnFactMask Surveyed = 16;
	constexpr FHtnFactMask Done = 32;

	FHtnBenchmarkWorkload Case{"SearchArea"};
	Case.AllowedFacts = Reserved | Radio | CheckedIn | Access | Surveyed | Done;
	Case.Request.InitialFacts = Radio | Access;
	Case.ExpectedFacts = Radio | Access | CheckedIn | Surveyed | Done;
	Case.ExpectedSteps = 5;
	Case.Primitives = {
		{{Radio, 0}, {CheckedIn, 0}, 0, 0},
		{{CheckedIn, 0}, {Reserved, 0}, 1, 0},
		{{Reserved, Access}, {Surveyed, 0}, 2, 0},
		{{Access, Reserved}, {}, 3, 0},
		{{Access | CheckedIn, Reserved}, {Surveyed, 0}, 4, 0},
		{{Surveyed, 0}, {}, 5, 0},
		{{Surveyed, 0}, {Done, 0}, 6, 0},
	};
	Case.Compounds = {{0, 2}, {2, 2}, {4, 2}};
	Case.Methods = {
		{{}, 0, 0, 3},
		{{0, Radio}, 10, 3, 0},
		{{}, 10, 3, 2},
		{{0, Reserved}, 0, 5, 2},
		{{Radio, 0}, 5, 7, 2},
		{{}, 0, 8, 1},
	};
	Case.Subtasks = {
		Primitive(0),
		Compound(1),
		Compound(2),
		Primitive(1),
		Primitive(2),
		Primitive(3),
		Primitive(4),
		Primitive(5),
		Primitive(6),
	};
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeDeep()
{
	FHtnBenchmarkWorkload Case{"Deep"};
	constexpr FHtnDepth CompoundCount = HtnHardMaxDepth - 1;
	Case.Primitives = {{{}, {}, 0, 0}};
	Case.Compounds.reserve(CompoundCount);
	Case.Methods.reserve(CompoundCount);
	Case.Subtasks.reserve(CompoundCount);
	for (FHtnIndex Index = 0; Index < CompoundCount; ++Index)
	{
		Case.Compounds.push_back({Index, 1});
		Case.Methods.push_back({{}, 0, Index, 1});
		Case.Subtasks.push_back(Index + 1 == CompoundCount ? Primitive(0) : Compound(Index + 1));
	}
	Case.ExpectedSteps = 1;
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeRejectedGuards()
{
	constexpr FHtnIndex RejectedCount = 64;
	FHtnBenchmarkWorkload Case{"RejectedGuards"};
	Case.AllowedFacts = 1;
	Case.Compounds = {{0, RejectedCount + 1}};
	Case.Methods.assign(RejectedCount, {{1, 0}, 1, 0, 0});
	Case.Methods.push_back({});
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeBacktracking()
{
	constexpr FHtnIndex ChoiceCount = 8;
	constexpr FHtnFactMask Required = 1;
	FHtnBenchmarkWorkload Case{"HeavyBacktracking"};
	Case.AllowedFacts = Required;
	Case.ExpectedStatus = EHtnStatus::NoPlan;
	Case.Request.Limits.MaxOperations = 4096;
	Case.Primitives = {{{}, {}, 0, 0}, {{Required, 0}, {}, 1, 0}};
	Case.Compounds = {{0, 1}, {1, 2}};
	Case.Methods = {{{}, 0, 0, ChoiceCount + 1}, {{}, 1, ChoiceCount + 1, 1}, {{}, 0, ChoiceCount + 1, 1}};
	Case.Subtasks.assign(ChoiceCount, Compound(1));
	Case.Subtasks.push_back(Primitive(1));
	Case.Subtasks.push_back(Primitive(0));
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeBudget()
{
	FHtnBenchmarkWorkload Case = MakeBacktracking();
	Case.Label = "BudgetExhaustion";
	Case.ExpectedStatus = EHtnStatus::BudgetExceeded;
	Case.Request.Limits.MaxOperations = HtnDefaultMaxOperations;
	return Case;
}

FHtnBenchmarkWorkload FHtnBenchmarkWorkload::MakeWide(
	const char* Label, const FHtnIndex Width, const FHtnIndex FirstMatch, const bool bHasRollback)
{
	constexpr FHtnFactMask Ready = FHtnFactMask{1} << 63;
	constexpr FHtnFactMask Missing = 1;
	constexpr FHtnFactMask Finished = 2;
	constexpr FHtnTaskId WideCompound = 1;
	constexpr FHtnIndex FirstWideMethod = 1;
	constexpr FHtnIndex FallbackMethod = 0;
	constexpr FHtnTaskId FinishTask = 0;
	constexpr FHtnTaskId TentativeTask = 1;
	constexpr FHtnTaskId ConfirmTask = 2;
	FHtnBenchmarkWorkload Case{Label};
	Case.AllowedFacts = Ready | Missing | Finished;
	Case.Request.InitialFacts = Ready;
	Case.Request.Root = Compound(WideCompound);
	Case.ExpectedFacts = Ready;
	Case.Compounds = {{0, 1}, {FirstWideMethod, Width}};
	Case.Methods.assign(Width + FirstWideMethod, {{Missing, 0}, 0, 0, 0});
	Case.Methods[0] = {};
	if (FirstMatch >= Width)
	{
		Case.ExpectedStatus = EHtnStatus::NoPlan;
		return Case;
	}

	FHtnMethod& Winner = Case.Methods[FirstWideMethod + FirstMatch];
	Winner.Condition = {Ready, Missing};
	if (!bHasRollback)
	{
		return Case;
	}

	Case.Request.Root = Compound(0);
	Case.ExpectedFacts |= Finished;
	Case.ExpectedSteps = 2;
	Case.Primitives = {
		{{Finished, 0}, {}, FinishTask, 0},
		{{Ready, 0}, {}, TentativeTask, 0},
		{{Ready, 0}, {Finished, 0}, ConfirmTask, 0},
	};
	Case.Subtasks = {Compound(WideCompound), Primitive(FinishTask), Primitive(TentativeTask), Primitive(ConfirmTask)};
	Case.Methods[0] = {{}, 0, 0, 2};
	Case.Methods[FirstWideMethod + FallbackMethod] = {{Ready, Missing}, 0, 2, 1};
	Winner.FirstSubtask = 3;
	Winner.SubtaskCount = 1;
	return Case;
}

FHtnDomainDefinition FHtnBenchmarkWorkload::Definition() const
{
	return {AllowedFacts, Primitives, Compounds, Methods, Subtasks};
}

bool FHtnBenchmarkWorkload::ValidateResult(const FHtnResult& Result) const
{
	if (Result.Status != ExpectedStatus)
	{
		return false;
	}
	if (ExpectedStatus == EHtnStatus::Found)
	{
		return Result.FinalFacts == ExpectedFacts && Result.StepCount == ExpectedSteps;
	}
	return ExpectedStatus != EHtnStatus::BudgetExceeded || Result.Stats.Operations == Request.Limits.MaxOperations;
}
}
