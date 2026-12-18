#include "Spatial/SpatialProgramEditorModel.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "Algo/Count.h"

namespace Nexus::Spatial::Editor
{
namespace
{
using EKind = ENexusSpatialProgramStageKind;
using EInput = ENexusSpatialProgramInputKind;
using FLimits = FSpatialProgramLimits;

FText T(const TCHAR* Value)
{
	return FText::FromString(Value);
}

int64 NextStageId(const UNexusSpatialQueryProgram& Asset)
{
	TSet<int64> Occupied;
	for (const FNexusSpatialProgramBranch& Branch : Asset.Branches)
	{
		for (const FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			Occupied.Add(Stage.Id);
		}
	}
	int64 Id = 1;
	while (Occupied.Contains(Id))
	{
		++Id;
	}
	return Id;
}

int32 FindStage(const FNexusSpatialProgramBranch& Branch, int64 Id)
{
	return Branch.Stages.IndexOfByPredicate([Id](const FNexusSpatialProgramStage& Stage) { return Stage.Id == Id; });
}

bool AcceptsInput(EKind Kind, EInput Input)
{
	if (Kind == EKind::GeneratePointSet)
	{
		return Input == EInput::PointSet;
	}
	if (PhaseOf(Kind) == EProgramPhase::Generate)
	{
		return Input == EInput::Point;
	}
	return Input == EInput::Point || Input == EInput::PointSet;
}

FNexusSpatialProgramStage NewStage(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialProgramBranch& Branch, EKind Kind)
{
	FNexusSpatialProgramStage Stage;
	Stage.Id = NextStageId(Asset);
	Stage.Kind = Kind;
	Stage.Label = FName(*StageName(Kind).ToString());
	const EProgramPhase Phase = PhaseOf(Kind);
	if (Phase == EProgramPhase::Generate || Phase == EProgramPhase::Measure)
	{
		if (const FNexusSpatialProgramInput* Input = Asset.Inputs.FindByPredicate([Kind](const auto& Entry) { return AcceptsInput(Kind, Entry.Kind); }))
		{
			Stage.InputId = Input->Id;
		}
	}
	if (Phase == EProgramPhase::Measure)
	{
		TSet<int32> Used;
		for (const FNexusSpatialProgramStage& Existing : Branch.Stages)
		{
			if (PhaseOf(Existing.Kind) == EProgramPhase::Measure)
			{
				Used.Add(Existing.MetricSlot);
			}
		}
		for (int32 Slot = 0; Slot < static_cast<int32>(FLimits::MaxMetrics); ++Slot)
		{
			if (!Used.Contains(Slot))
			{
				Stage.MetricSlot = Slot;
				break;
			}
		}
	}
	else if (Kind == EKind::FilterRange || Kind == EKind::Score)
	{
		if (const FNexusSpatialProgramStage* Metric = Branch.Stages.FindByPredicate([](const auto& Entry) { return PhaseOf(Entry.Kind) == EProgramPhase::Measure; }))
		{
			Stage.MetricSlot = Metric->MetricSlot;
		}
	}
	return Stage;
}

int32 ItemEnd(TConstArrayView<FNexusSpatialProgramStage> Stages, int32 Start)
{
	return Stages.IsValidIndex(Start) && IsGroup(Stages[Start].Kind) ? FindGroupEnd(Stages, Start) : Start;
}

int32 ParentGroupIndex(TConstArrayView<FNexusSpatialProgramStage> Stages, int32 Index)
{
	TArray<int32, TInlineAllocator<8>> Stack;
	for (int32 Current = 0; Current < Index; ++Current)
	{
		if (IsGroup(Stages[Current].Kind))
		{
			Stack.Add(Current);
		}
		else if (Stages[Current].Kind == EKind::EndGroup && !Stack.IsEmpty())
		{
			Stack.Pop(EAllowShrinking::No);
		}
	}
	return Stack.IsEmpty() ? INDEX_NONE : Stack.Last();
}

int32 TotalStages(const UNexusSpatialQueryProgram& Asset)
{
	int32 Total = 0;
	for (const FNexusSpatialProgramBranch& Branch : Asset.Branches)
	{
		Total += Branch.Stages.Num();
	}
	return Total;
}
}

EProgramPhase PhaseOf(ENexusSpatialProgramStageKind Kind)
{
	switch (Kind)
	{
	case EKind::GeneratePoint: case EKind::GeneratePointSet: case EKind::GenerateRing: case EKind::GenerateGrid: return EProgramPhase::Generate;
	case EKind::Offset: case EKind::Deduplicate: case EKind::Project: return EProgramPhase::Transform;
	case EKind::MeasureDistance: case EKind::MeasureHeight: case EKind::MeasurePathDistance: case EKind::MeasureVisibility: case EKind::MeasureCustom: return EProgramPhase::Measure;
	case EKind::BeginAll: case EKind::BeginAny: case EKind::BeginNot: case EKind::EndGroup: case EKind::FilterRange: return EProgramPhase::Filter;
	default: return EProgramPhase::Score;
	}
}

FText StageName(ENexusSpatialProgramStageKind Kind)
{
	switch (Kind)
	{
	case EKind::GeneratePoint: return T(TEXT("Point"));
	case EKind::GeneratePointSet: return T(TEXT("Point Set"));
	case EKind::GenerateRing: return T(TEXT("Ring"));
	case EKind::GenerateGrid: return T(TEXT("Grid"));
	case EKind::Offset: return T(TEXT("Offset"));
	case EKind::Deduplicate: return T(TEXT("Deduplicate"));
	case EKind::Project: return T(TEXT("Project to Navigation"));
	case EKind::MeasureDistance: return T(TEXT("Distance"));
	case EKind::MeasureHeight: return T(TEXT("Height"));
	case EKind::MeasurePathDistance: return T(TEXT("Path Distance"));
	case EKind::MeasureVisibility: return T(TEXT("Visibility"));
	case EKind::MeasureCustom: return T(TEXT("Custom Measurement"));
	case EKind::BeginAll: return T(TEXT("All (AND)"));
	case EKind::BeginAny: return T(TEXT("Any (OR)"));
	case EKind::BeginNot: return T(TEXT("Not (NOT)"));
	case EKind::EndGroup: return T(TEXT("End Group"));
	case EKind::FilterRange: return T(TEXT("Range Filter"));
	case EKind::Score: return T(TEXT("Weighted Score"));
	default: return T(TEXT("Unknown stage"));
	}
}

FText InputKindName(ENexusSpatialProgramInputKind Kind)
{
	switch (Kind)
	{
	case EInput::Point: return T(TEXT("Point"));
	case EInput::PointSet: return T(TEXT("Point set"));
	case EInput::Scalar: return T(TEXT("Scalar"));
	default: return T(TEXT("Unknown input"));
	}
}

bool IsGroup(ENexusSpatialProgramStageKind Kind)
{
	return Kind == EKind::BeginAll || Kind == EKind::BeginAny || Kind == EKind::BeginNot;
}

int32 FindGroupEnd(TConstArrayView<FNexusSpatialProgramStage> Stages, int32 Begin)
{
	if (!Stages.IsValidIndex(Begin) || !IsGroup(Stages[Begin].Kind))
	{
		return INDEX_NONE;
	}
	int32 Depth = 1;
	for (int32 Index = Begin + 1; Index < Stages.Num(); ++Index)
	{
		if (IsGroup(Stages[Index].Kind))
		{
			++Depth;
		}
		else if (Stages[Index].Kind == EKind::EndGroup && --Depth == 0)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int64 AddStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, EKind Kind, int64 ParentGroup)
{
	const int32 AddedCount = IsGroup(Kind) ? 3 : 1;
	if (Asset.AuthoringGraph.Version != 0 || !Asset.Branches.IsValidIndex(BranchIndex) || Kind == EKind::EndGroup || TotalStages(Asset) + AddedCount > static_cast<int32>(FLimits::MaxStages))
	{
		return 0;
	}
	FNexusSpatialProgramBranch& Branch = Asset.Branches[BranchIndex];
	const EProgramPhase Phase = PhaseOf(Kind);
	if (Phase == EProgramPhase::Measure && Algo::CountIf(Branch.Stages, [](const auto& Entry) { return PhaseOf(Entry.Kind) == EProgramPhase::Measure; }) >= static_cast<int32>(FLimits::MaxMetrics))
	{
		return 0;
	}
	int32 Insert = Branch.Stages.Num();
	if (ParentGroup != 0)
	{
		const int32 Parent = FindStage(Branch, ParentGroup);
		if (!Branch.Stages.IsValidIndex(Parent) || Phase != EProgramPhase::Filter || !IsGroup(Branch.Stages[Parent].Kind))
		{
			return 0;
		}
		Insert = FindGroupEnd(Branch.Stages, Parent);
		if (Insert == INDEX_NONE || (Branch.Stages[Parent].Kind == EKind::BeginNot && Insert != Parent + 1))
		{
			return 0;
		}
		int32 Depth = 1;
		for (int32 Index = ParentGroupIndex(Branch.Stages, Parent); Index != INDEX_NONE; Index = ParentGroupIndex(Branch.Stages, Index))
		{
			++Depth;
		}
		if (IsGroup(Kind) && Depth >= static_cast<int32>(FLimits::MaxFilterDepth))
		{
			return 0;
		}
	}
	else
	{
		const int32 NextPhase = Branch.Stages.IndexOfByPredicate([Phase](const auto& Entry) { return PhaseOf(Entry.Kind) > Phase; });
		if (NextPhase != INDEX_NONE)
		{
			Insert = NextPhase;
		}
	}

	FNexusSpatialProgramStage Stage = NewStage(Asset, Branch, Kind);
	const int64 Id = Stage.Id;
	Branch.Stages.Insert(Stage, Insert);
	if (IsGroup(Kind))
	{
		const FNexusSpatialProgramStage Rule = NewStage(Asset, Branch, EKind::FilterRange);
		Branch.Stages.Insert(Rule, Insert + 1);
		const FNexusSpatialProgramStage End = NewStage(Asset, Branch, EKind::EndGroup);
		Branch.Stages.Insert(End, Insert + 2);
	}
	return Id;
}

bool RemoveStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, int64 StageId)
{
	if (Asset.AuthoringGraph.Version != 0 || !Asset.Branches.IsValidIndex(BranchIndex))
	{
		return false;
	}
	TArray<FNexusSpatialProgramStage>& Stages = Asset.Branches[BranchIndex].Stages;
	const int32 Index = FindStage(Asset.Branches[BranchIndex], StageId);
	if (!Stages.IsValidIndex(Index))
	{
		return false;
	}
	const int32 End = ItemEnd(Stages, Index);
	Stages.RemoveAt(Index, End == INDEX_NONE ? 1 : End - Index + 1);
	return true;
}

bool MoveStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, int64 StageId, int32 Direction)
{
	if (Asset.AuthoringGraph.Version != 0 || !Asset.Branches.IsValidIndex(BranchIndex) || (Direction != -1 && Direction != 1))
	{
		return false;
	}
	FNexusSpatialProgramBranch& Branch = Asset.Branches[BranchIndex];
	TArray<FNexusSpatialProgramStage>& Stages = Branch.Stages;
	const int32 Index = FindStage(Branch, StageId);
	if (!Stages.IsValidIndex(Index) || Stages[Index].Kind == EKind::EndGroup)
	{
		return false;
	}
	const int32 End = ItemEnd(Stages, Index);
	if (End == INDEX_NONE)
	{
		return false;
	}
	const int32 Parent = ParentGroupIndex(Stages, Index);
	int32 Other = End + 1;
	if (Direction < 0)
	{
		Other = INDEX_NONE;
		for (int32 Current = Parent == INDEX_NONE ? 0 : Parent + 1; Current < Index;)
		{
			Other = Current;
			const int32 CurrentEnd = ItemEnd(Stages, Current);
			if (CurrentEnd == INDEX_NONE || CurrentEnd >= Index)
			{
				return false;
			}
			Current = CurrentEnd + 1;
		}
	}
	if (!Stages.IsValidIndex(Other) || Stages[Other].Kind == EKind::EndGroup ||
		ParentGroupIndex(Stages, Other) != Parent || PhaseOf(Stages[Other].Kind) != PhaseOf(Stages[Index].Kind))
	{
		return false;
	}
	const int32 OtherEnd = ItemEnd(Stages, Other);
	if (OtherEnd == INDEX_NONE)
	{
		return false;
	}
	TArray<FNexusSpatialProgramStage> Moved;
	Moved.Append(Stages.GetData() + Index, End - Index + 1);
	const int32 Count = Moved.Num();
	Stages.RemoveAt(Index, Count);
	Stages.Insert(Moved, Direction < 0 ? Other : OtherEnd + 1 - Count);
	return true;
}

int64 AddInput(UNexusSpatialQueryProgram& Asset, EInput Kind)
{
	if (Asset.Inputs.Num() >= static_cast<int32>(FLimits::MaxInputs))
	{
		return 0;
	}
	TSet<int64> Occupied;
	for (const FNexusSpatialProgramInput& Input : Asset.Inputs)
	{
		Occupied.Add(Input.Id);
	}
	// Never silently rebind a dangling stage or saved fixture reference after an input is deleted.
	for (const FNexusSpatialProgramBranch& Branch : Asset.Branches)
	{
		for (const FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			Occupied.Add(Stage.InputId);
			Occupied.Add(Stage.ParameterInputId);
		}
	}
	for (const FNexusSpatialGraphNode& Node : Asset.AuthoringGraph.Nodes)
	{
		if (Node.Kind == ENexusSpatialGraphNodeKind::Context)
		{
			Occupied.Add(Node.InputId);
		}
	}
	for (const FNexusSpatialProgramTestCase& Test : Asset.TestCases)
	{
		for (const FNexusSpatialProgramTestInput& Binding : Test.Inputs)
		{
			Occupied.Add(Binding.InputId);
		}
	}
	int64 Id = 1;
	while (Occupied.Contains(Id))
	{
		++Id;
	}
	Asset.Inputs.Add({Id, FName(*InputKindName(Kind).ToString()), Kind});
	return Id;
}

void SyncTestBindings(const UNexusSpatialQueryProgram& Asset, FNexusSpatialProgramTestCase& Test)
{
	TArray<FNexusSpatialProgramTestInput> NewInputs;
	for (const FNexusSpatialProgramInput& Input : Asset.Inputs)
	{
		if (const FNexusSpatialProgramTestInput* Existing = Test.Inputs.FindByPredicate([&Input](const auto& Entry)
		{
			return Entry.InputId == Input.Id && Entry.Kind == Input.Kind;
		}))
		{
			NewInputs.Add(*Existing);
		}
		else
		{
			FNexusSpatialProgramTestInput& Binding = NewInputs.AddDefaulted_GetRef();
			Binding.InputId = Input.Id;
			Binding.Kind = Input.Kind;
		}
	}
	Test.Inputs = MoveTemp(NewInputs);
}

TArray<FProgramIssue> ValidateProgram(const UNexusSpatialQueryProgram& Asset)
{
	TArray<FProgramIssue> Issues;
	const auto NodeForStage = [&Asset](int64 StageId)
	{
		if (StageId > 0)
		{
			if (const auto* Node = Asset.AuthoringGraph.Nodes.FindByPredicate([StageId](const FNexusSpatialGraphNode& Entry)
			{
				return Entry.Kind == ENexusSpatialGraphNodeKind::Stage && (Entry.Stage.Id == StageId || Entry.GroupEndId == StageId);
			}))
			{
				return Node->Id;
			}
		}
		return FGuid();
	};
	const auto Add = [&Issues, &NodeForStage](int32 Branch, int64 Stage, FName Field, const TCHAR* Message)
	{
		Issues.Add({Branch, Stage, Field, T(Message), NodeForStage(Stage)});
	};
	if (Asset.QueryId <= 0)
	{
		Add(INDEX_NONE, 0, TEXT("QueryId"), TEXT("Query ID must be positive."));
	}
	if (Asset.Revision <= 0)
	{
		Add(INDEX_NONE, 0, TEXT("Revision"), TEXT("Revision must be positive."));
	}
	const auto Check = [&Add](FName Field, int32 Value, int32 Maximum)
	{
		if (Value <= 0 || Value > Maximum)
		{
			Add(INDEX_NONE, 0, Field, TEXT("Budget is outside its supported range."));
		}
	};
	Check(TEXT("CandidateLimit"), Asset.CandidateLimit, FLimits::MaxCandidates);
	Check(TEXT("ResultLimit"), Asset.ResultLimit, FLimits::MaxResults);
	if (Asset.ResultLimit > Asset.CandidateLimit)
	{
		Add(INDEX_NONE, 0, TEXT("ResultLimit"), TEXT("Result limit cannot exceed the candidate limit."));
	}
	Check(TEXT("RayLimit"), Asset.RayLimit, FLimits::MaxRays);
	Check(TEXT("SearchNodeLimit"), Asset.SearchNodeLimit, FLimits::MaxSearchNodes);
	TArray<FNexusSpatialProgramBranch> Lowered;
	TConstArrayView<FNexusSpatialProgramBranch> Branches(Asset.Branches);
	if (Asset.AuthoringGraph.Version != 0)
	{
		TArray<FSpatialGraphIssue> GraphIssues;
		if (!CompileSpatialGraphAuthoring(Asset, Lowered, GraphIssues))
		{
			for (const FSpatialGraphIssue& Issue : GraphIssues)
			{
				Issues.Add({INDEX_NONE, Issue.StageId, Issue.Field, Issue.Message, Issue.NodeId});
			}
			if (GraphIssues.IsEmpty())
			{
				Add(INDEX_NONE, 0, NAME_None, TEXT("The authoring graph could not be compiled."));
			}
			return Issues;
		}
		Branches = TConstArrayView<FNexusSpatialProgramBranch>(Lowered);
	}
	if (Branches.IsEmpty())
	{
		Add(INDEX_NONE, 0, NAME_None, TEXT("Add at least one branch."));
	}
	for (int32 BranchIndex = 0; BranchIndex < Branches.Num(); ++BranchIndex)
	{
		const auto& Stages = Branches[BranchIndex].Stages;
		if (Stages.IsEmpty() || PhaseOf(Stages[0].Kind) != EProgramPhase::Generate)
		{
			Add(BranchIndex, 0, NAME_None, TEXT("Branch needs a generator as its first stage."));
		}
		TSet<int32> Metrics;
		for (int32 Index = 0; Index < Stages.Num(); ++Index)
		{
			const FNexusSpatialProgramStage& Stage = Stages[Index];
			const EProgramPhase Phase = PhaseOf(Stage.Kind);
			if (Phase == EProgramPhase::Generate || Phase == EProgramPhase::Measure)
			{
				const auto* Input = Asset.Inputs.FindByPredicate([&Stage](const auto& Entry) { return Entry.Id == Stage.InputId; });
				if (!(Stage.Kind == EKind::MeasureCustom && Stage.InputId == 0) && (!Input || !AcceptsInput(Stage.Kind, Input->Kind)))
				{
					Add(BranchIndex, Stage.Id, TEXT("InputId"), TEXT("Choose a compatible context input."));
				}
			}
			if (Phase == EProgramPhase::Measure)
			{
				if (Stage.MetricSlot < 0 || Stage.MetricSlot >= static_cast<int32>(FLimits::MaxMetrics) || Metrics.Contains(Stage.MetricSlot))
				{
					Add(BranchIndex, Stage.Id, TEXT("MetricSlot"), TEXT("Choose a unique measurement slot from 0 to 15."));
				}
				Metrics.Add(Stage.MetricSlot);
			}
			if (Stage.Kind == EKind::Score || Stage.Kind == EKind::FilterRange)
			{
				if (!Metrics.Contains(Stage.MetricSlot))
				{
					Add(BranchIndex, Stage.Id, TEXT("MetricSlot"), TEXT("Choose a measurement defined before this stage."));
				}
				if (!FMath::IsFinite(Stage.Minimum) || !FMath::IsFinite(Stage.Maximum) ||
					Stage.Maximum < Stage.Minimum || (Stage.Kind == EKind::Score && Stage.Maximum == Stage.Minimum))
				{
					Add(BranchIndex, Stage.Id, TEXT("Maximum"), Stage.Kind == EKind::Score
						? TEXT("Score maximum must be greater than minimum.") : TEXT("Filter maximum must not be below minimum."));
				}
				if (Stage.Kind == EKind::Score && (!FMath::IsFinite(Stage.Weight) || Stage.Weight <= 0))
				{
					Add(BranchIndex, Stage.Id, TEXT("Weight"), TEXT("Score weight must be greater than zero."));
				}
			}
			if (Stage.Kind == EKind::FilterRange || Stage.Kind == EKind::Score || Stage.Kind == EKind::MeasureCustom)
			{
				if (Stage.ParameterInputId != 0 && !Asset.Inputs.ContainsByPredicate([&Stage](const auto& Entry)
				{
					return Entry.Id == Stage.ParameterInputId && Entry.Kind == EInput::Scalar;
				}))
				{
					Add(BranchIndex, Stage.Id, TEXT("ParameterInputId"), TEXT("Choose a scalar context input or None."));
				}
			}
			if (IsGroup(Stage.Kind))
			{
				const int32 End = FindGroupEnd(Stages, Index);
				if (End <= Index + 1)
				{
					Add(BranchIndex, Stage.Id, NAME_None, TEXT("A filter group must contain at least one rule and a closing boundary."));
				}
				else if (Stage.Kind == EKind::BeginNot)
				{
					const int32 FirstChildEnd = ItemEnd(Stages, Index + 1);
					if (FirstChildEnd != End - 1)
					{
						Add(BranchIndex, Stage.Id, TEXT("Kind"), TEXT("A Not group must contain exactly one child rule."));
					}
				}
			}
			if (Stage.Kind == EKind::GenerateRing || Stage.Kind == EKind::GenerateGrid)
			{
				const int64 Count = Stage.Kind == EKind::GenerateGrid ? static_cast<int64>(Stage.Samples) * Stage.Samples : Stage.Samples;
				if (Stage.Samples <= 0 || Count > Asset.CandidateLimit)
				{
					Add(BranchIndex, Stage.Id, TEXT("Samples"), TEXT("Sample count exceeds the candidate budget."));
				}
				if (!FMath::IsFinite(Stage.Distance) || Stage.Distance <= 0)
				{
					Add(BranchIndex, Stage.Id, TEXT("Distance"), TEXT("Radius or spacing must be greater than zero."));
				}
			}
		}
	}
	FSpatialProgramLease Candidate;
	const FSpatialProgramDiagnostic Diagnostic = Asset.CookAuthoring(Candidate);
	if (Diagnostic.Status != ESpatialStatus::Ready && !Issues.ContainsByPredicate([&Diagnostic](const FProgramIssue& Issue)
	{
		return Issue.StageId == Diagnostic.StageId;
	}))
	{
		int32 Branch = INDEX_NONE;
		for (int32 Index = 0; Index < Branches.Num(); ++Index)
		{
			if (FindStage(Branches[Index], Diagnostic.StageId) != INDEX_NONE)
			{
				Branch = Index;
				break;
			}
		}
		const TCHAR* Reason = Diagnostic.Status == ESpatialStatus::Capacity ? TEXT("The query exceeds a supported capacity or work budget.")
			: Diagnostic.Status == ESpatialStatus::AllocationFailure ? TEXT("Could not allocate the cooked program.")
			: Diagnostic.Status == ESpatialStatus::UnsupportedVersion ? TEXT("The program version is unsupported.")
			: TEXT("The query compiler rejected this definition. Check the stage order, references and settings.");
		Issues.Add({Branch, Diagnostic.StageId, NAME_None, T(Reason), NodeForStage(Diagnostic.StageId)});
	}
	return Issues;
}
}
