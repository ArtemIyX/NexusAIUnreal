#include "Spatial/SpatialProgramEditorModel.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "Algo/Count.h"
#include <cmath>

namespace Nexus::Spatial::Editor
{
namespace
{
using EKind = ENexusSpatialProgramStageKind;
using EInput = ENexusSpatialProgramInputKind;
using FLimits = FSpatialProgramLimits;
using EPin = ENexusSpatialGraphPin;
using ENode = ENexusSpatialGraphNodeKind;
using EMode = ENexusSpatialScalarBindingMode;
using FNode = FNexusSpatialGraphNode;
using FLink = FNexusSpatialGraphLink;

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

const FNode* FindGraphNode(const FNexusSpatialQueryGraph& Graph, FGuid Id)
{
	return Graph.Nodes.FindByPredicate([Id](const FNode& Node) { return Node.Id == Id; });
}

FNode* FindGraphNode(FNexusSpatialQueryGraph& Graph, FGuid Id)
{
	return Graph.Nodes.FindByPredicate([Id](const FNode& Node) { return Node.Id == Id; });
}

const FLink* FindBinding(const FNexusSpatialQueryGraph& Graph, FGuid TargetId, EPin Pin)
{
	return Graph.Links.FindByPredicate([TargetId, Pin](const FLink& Link)
	{
		return Link.To == TargetId && Link.ToPin == Pin;
	});
}

const FNexusSpatialProgramInput* FindInput(const UNexusSpatialQueryProgram& Asset, int64 InputId)
{
	return Asset.Inputs.FindByPredicate([InputId](const FNexusSpatialProgramInput& Input) { return Input.Id == InputId; });
}

bool Reject(FText& Reason, const TCHAR* Message)
{
	Reason = T(Message);
	return false;
}

bool HasBindingPin(const UNexusSpatialQueryProgram& Asset, const FNode& Target, EPin Pin)
{
	const TArray<FSpatialGraphPinDefinition> Pins = GetSpatialGraphPins(Asset, Target);
	return Pins.ContainsByPredicate([Pin](const FSpatialGraphPinDefinition& Definition)
	{
		return Definition.Pin == Pin && !Definition.bOutput;
	});
}

void ClearBinding(FNexusSpatialQueryGraph& Graph, FGuid TargetId, EPin Pin)
{
	Graph.Links.RemoveAll([TargetId, Pin](const FLink& Link)
	{
		return Link.To == TargetId && Link.ToPin == Pin;
	});
}

void RemoveDanglingContexts(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Graph)
{
	// A deleted input can leave a hidden context in an older asset. Preserve its identity until
	// the last affected consumer is repaired, then discard the now-unused invalid context.
	Graph.Nodes.RemoveAll([&Asset, &Graph](const FNode& Node)
	{
		return Node.Kind == ENode::Context && !FindInput(Asset, Node.InputId) &&
			!Graph.Links.ContainsByPredicate([&Node](const FLink& Link) { return Link.From == Node.Id || Link.To == Node.Id; });
	});
}

bool PrepareBinding(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Candidate,
	FGuid TargetId, EPin ToPin, FText& Reason)
{
	const FNode* Target = FindGraphNode(Candidate, TargetId);
	if (!Target || Target->Kind != ENode::Stage || !HasBindingPin(Asset, *Target, ToPin))
	{
		return Reject(Reason, TEXT("This stage does not accept that binding."));
	}
	if (Candidate.Version != FNexusSpatialQueryGraph::CurrentVersion)
	{
		return Reject(Reason, TEXT("The authoring graph version is unsupported."));
	}
	ClearBinding(Candidate, TargetId, ToPin);
	return true;
}

bool AddCandidateBinding(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Candidate,
	const FLink& Link, FText& Reason)
{
	if (!CanConnectSpatialGraphPins(Asset, Candidate, Link, Reason))
	{
		return false;
	}
	Candidate.Links.Add(Link);
	return true;
}

bool AddCandidateInput(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Candidate,
	FGuid TargetId, EPin Pin, int64 InputId, FText& Reason)
{
	const FNexusSpatialProgramInput* Input = FindInput(Asset, InputId);
	if (!Input || InputId <= 0)
	{
		return Reject(Reason, TEXT("The selected input no longer exists."));
	}
	const FNode* Context = Candidate.Nodes.FindByPredicate([InputId](const FNode& Node)
	{
		return Node.Kind == ENode::Context && Node.InputId == InputId;
	});
	FGuid ContextId;
	if (Context)
	{
		ContextId = Context->Id;
	}
	else
	{
		FNode& NewContext = Candidate.Nodes.AddDefaulted_GetRef();
		ContextId = FGuid::NewGuid();
		NewContext.Id = ContextId;
		NewContext.Kind = ENode::Context;
		NewContext.Label = Input->Label;
		NewContext.InputId = InputId;
	}
	const FLink Link{ContextId, EPin::ContextOut, TargetId, Pin, 0};
	return AddCandidateBinding(Asset, Candidate, Link, Reason);
}

bool CanChooseMeasurement(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialQueryGraph& Candidate,
	const FLink& Link, FText& Reason)
{
	const FGuid TargetBranch = FindSpatialGraphBranch(Candidate, Link.To);
	if (TargetBranch.IsValid() && FindSpatialGraphBranch(Candidate, Link.From) != TargetBranch)
	{
		return Reject(Reason, TEXT("Choose a measurement from this stage's own branch."));
	}
	return CanConnectSpatialGraphPins(Asset, Candidate, Link, Reason);
}

EMode ModeForLinkedScalar(const FNode& Target)
{
	const double Base = Target.Stage.Kind == EKind::MeasureCustom ? Target.Stage.ExtensionArgument : Target.Stage.Minimum;
	return Base == 0.0 && !std::signbit(Base) ? EMode::Input : EMode::ConstantPlusInput;
}

bool NameIsUsed(const FNexusSpatialQueryGraph& Graph, FGuid ProducerId, FGuid BranchId, FName OutputName)
{
	return Graph.Nodes.ContainsByPredicate([&Graph, ProducerId, BranchId, OutputName](const FNode& Node)
	{
		return Node.Id != ProducerId && IsSpatialGraphMeasurement(Node) && Node.OutputName == OutputName &&
			FindSpatialGraphBranch(Graph, Node.Id) == BranchId;
	});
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

int64 GetInputBinding(const UNexusSpatialQueryProgram& Asset, FGuid TargetId, EPin Pin)
{
	if (Pin != EPin::ContextIn && Pin != EPin::ScalarIn)
	{
		return 0;
	}
	const FLink* Link = FindBinding(Asset.AuthoringGraph, TargetId, Pin);
	const FNode* Source = Link ? FindGraphNode(Asset.AuthoringGraph, Link->From) : nullptr;
	return Source && Source->Kind == ENode::Context && Link->FromPin == EPin::ContextOut ? Source->InputId : 0;
}

FGuid GetMeasurementBinding(const UNexusSpatialQueryProgram& Asset, FGuid TargetId)
{
	const FLink* Link = FindBinding(Asset.AuthoringGraph, TargetId, EPin::MetricIn);
	return Link && Link->FromPin == EPin::MetricOut ? Link->From : FGuid{};
}

TArray<int64> GetCompatibleInputIds(const UNexusSpatialQueryProgram& Asset, FGuid TargetId, EPin Pin)
{
	TArray<int64> Choices;
	if (Pin != EPin::ContextIn && Pin != EPin::ScalarIn)
	{
		return Choices;
	}
	FNexusSpatialQueryGraph Base = Asset.AuthoringGraph;
	FText Reason;
	if (!PrepareBinding(Asset, Base, TargetId, Pin, Reason))
	{
		return Choices;
	}
	for (const FNexusSpatialProgramInput& Input : Asset.Inputs)
	{
		FNexusSpatialQueryGraph Candidate = Base;
		if (AddCandidateInput(Asset, Candidate, TargetId, Pin, Input.Id, Reason))
		{
			Choices.AddUnique(Input.Id);
		}
	}
	return Choices;
}

TArray<FGuid> GetCompatibleMeasurementIds(const UNexusSpatialQueryProgram& Asset, FGuid TargetId)
{
	TArray<FGuid> Choices;
	FNexusSpatialQueryGraph Candidate = Asset.AuthoringGraph;
	FText Reason;
	if (!PrepareBinding(Asset, Candidate, TargetId, EPin::MetricIn, Reason) ||
		!FindSpatialGraphBranch(Candidate, TargetId).IsValid())
	{
		return Choices;
	}
	for (const FMeasurementVariable& Variable : GetMeasurementVariables(Asset))
	{
		const FLink Link{Variable.NodeId, EPin::MetricOut, TargetId, EPin::MetricIn, 0};
		if (CanChooseMeasurement(Asset, Candidate, Link, Reason))
		{
			Choices.Add(Variable.NodeId);
		}
	}
	return Choices;
}

TArray<FMeasurementVariable> GetMeasurementVariables(const UNexusSpatialQueryProgram& Asset)
{
	const FNexusSpatialQueryGraph& Graph = Asset.AuthoringGraph;
	TArray<FMeasurementVariable> Variables;
	TMap<FGuid, TArray<FGuid>> ConsumersByProducer;
	for (const FLink& Link : Graph.Links)
	{
		if (Link.FromPin == EPin::MetricOut && Link.ToPin == EPin::MetricIn)
		{
			ConsumersByProducer.FindOrAdd(Link.From).AddUnique(Link.To);
		}
	}
	for (const FNode& Node : Graph.Nodes)
	{
		if (IsSpatialGraphMeasurement(Node))
		{
			FMeasurementVariable& Variable = Variables.AddDefaulted_GetRef();
			Variable.BranchId = FindSpatialGraphBranch(Graph, Node.Id);
			Variable.NodeId = Node.Id;
			Variable.OutputName = Node.OutputName;
			if (const TArray<FGuid>* Consumers = ConsumersByProducer.Find(Node.Id))
			{
				Variable.Consumers = *Consumers;
			}
		}
	}
	// A user's creation order can differ from execution order. Follow fallback and candidate
	// links, then place disconnected draft branches and measurements after connected ones.
	const auto Follow = [&Graph](FGuid From, EPin Pin)
	{
		const FLink* Link = Graph.Links.FindByPredicate([From, Pin](const FLink& Entry)
		{
			return Entry.From == From && Entry.FromPin == Pin;
		});
		return Link ? Link->To : FGuid{};
	};

	TArray<FGuid> Branches;
	const FNode* Root = Graph.Nodes.FindByPredicate([](const FNode& Node) { return Node.Kind == ENode::Root; });
	if (Root)
	{
		for (FGuid Id = Follow(Root->Id, EPin::FallbackOut); Id.IsValid() && !Branches.Contains(Id);
			Id = Follow(Id, EPin::FallbackOut))
		{
			Branches.Add(Id);
		}
	}
	for (const FNode& Node : Graph.Nodes)
	{
		if (Node.Kind == ENode::Branch)
		{
			Branches.AddUnique(Node.Id);
		}
	}
	Branches.Add(FGuid{});
	TMap<FGuid, int32> FlowOrder;
	for (FGuid Branch : Branches)
	{
		int32 Order = 0;
		for (FGuid Id = Follow(Branch, EPin::FlowOut); Id.IsValid() && !FlowOrder.Contains(Id);
			Id = Follow(Id, EPin::FlowOut))
		{
			FlowOrder.Add(Id, Order++);
		}
	}
	Variables.StableSort([&Branches, &FlowOrder](const FMeasurementVariable& Left, const FMeasurementVariable& Right)
	{
		if (Left.BranchId != Right.BranchId)
		{
			return Branches.IndexOfByKey(Left.BranchId) < Branches.IndexOfByKey(Right.BranchId);
		}
		const int32* LeftOrder = FlowOrder.Find(Left.NodeId);
		const int32* RightOrder = FlowOrder.Find(Right.NodeId);
		return (LeftOrder ? *LeftOrder : MAX_int32) < (RightOrder ? *RightOrder : MAX_int32);
	});
	return Variables;
}

TArray<FGuid> GetInputConsumers(const UNexusSpatialQueryProgram& Asset, int64 InputId)
{
	const FNexusSpatialQueryGraph& Graph = Asset.AuthoringGraph;
	TSet<FGuid> ContextIds;
	for (const FNode& Node : Graph.Nodes)
	{
		if (Node.Kind == ENode::Context && Node.InputId == InputId)
		{
			ContextIds.Add(Node.Id);
		}
	}
	TArray<FGuid> Consumers;
	for (const FLink& Link : Graph.Links)
	{
		if (ContextIds.Contains(Link.From) && Link.FromPin == EPin::ContextOut &&
			(Link.ToPin == EPin::ContextIn || Link.ToPin == EPin::ScalarIn))
		{
			Consumers.AddUnique(Link.To);
		}
	}
	return Consumers;
}

EMode GetScalarBindingMode(const UNexusSpatialQueryProgram& Asset, FGuid TargetId)
{
	const FNode* Target = FindGraphNode(Asset.AuthoringGraph, TargetId);
	if (!Target)
	{
		return EMode::Constant;
	}
	if (Target->ScalarMode != EMode::Legacy)
	{
		return Target->ScalarMode;
	}
	return FindBinding(Asset.AuthoringGraph, TargetId, EPin::ScalarIn) ? ModeForLinkedScalar(*Target) : EMode::Constant;
}

bool TrySetInputBinding(UNexusSpatialQueryProgram& Asset, FGuid TargetId, EPin Pin, int64 InputId, FText& Reason)
{
	if (Pin != EPin::ContextIn && Pin != EPin::ScalarIn)
	{
		return Reject(Reason, TEXT("Select a context or scalar input field."));
	}
	if (InputId < 0)
	{
		return Reject(Reason, TEXT("An input ID must be positive."));
	}
	FNexusSpatialQueryGraph Candidate = Asset.AuthoringGraph;
	if (!PrepareBinding(Asset, Candidate, TargetId, Pin, Reason))
	{
		return false;
	}
	if (Pin == EPin::ScalarIn)
	{
		FNode* Target = FindGraphNode(Candidate, TargetId);
		if (Target->ScalarMode == EMode::Constant && InputId != 0)
		{
			return Reject(Reason, TEXT("Choose Input or Constant + Input before assigning a scalar input."));
		}
		if (Target->ScalarMode == EMode::Legacy)
		{
			Target->ScalarMode = InputId != 0 ? ModeForLinkedScalar(*Target) : GetScalarBindingMode(Asset, TargetId);
		}
	}
	if (InputId != 0 && !AddCandidateInput(Asset, Candidate, TargetId, Pin, InputId, Reason))
	{
		return false;
	}
	RemoveDanglingContexts(Asset, Candidate);
	Asset.AuthoringGraph = MoveTemp(Candidate);
	Reason = FText::GetEmpty();
	return true;
}

bool TrySetMeasurementBinding(UNexusSpatialQueryProgram& Asset, FGuid TargetId, FGuid ProducerId, FText& Reason)
{
	FNexusSpatialQueryGraph Candidate = Asset.AuthoringGraph;
	if (!PrepareBinding(Asset, Candidate, TargetId, EPin::MetricIn, Reason))
	{
		return false;
	}
	if (ProducerId.IsValid())
	{
		const FLink Link{ProducerId, EPin::MetricOut, TargetId, EPin::MetricIn, 0};
		if (!CanChooseMeasurement(Asset, Candidate, Link, Reason))
		{
			return false;
		}
		Candidate.Links.Add(Link);
	}
	Asset.AuthoringGraph = MoveTemp(Candidate);
	Reason = FText::GetEmpty();
	return true;
}

FName MakeUniqueMeasurementOutputName(const FNexusSpatialQueryGraph& Graph, FGuid ProducerId, FName SuggestedName)
{
	const FGuid BranchId = FindSpatialGraphBranch(Graph, ProducerId);
	FString Base = SuggestedName.IsNone() ? FString(TEXT("Measurement")) : SuggestedName.ToString().TrimStartAndEnd();
	if (Base.IsEmpty())
	{
		Base = TEXT("Measurement");
	}
	FName Name(*Base);
	for (int32 Suffix = 2; NameIsUsed(Graph, ProducerId, BranchId, Name); ++Suffix)
	{
		const FString Ending = FString::Printf(TEXT("_%d"), Suffix);
		Name = FName(*(Base.Left(NAME_SIZE - 1 - Ending.Len()) + Ending));
	}
	return Name;
}

bool TryRenameMeasurementOutput(UNexusSpatialQueryProgram& Asset, FGuid ProducerId, FName OutputName, FText& Reason)
{
	FNexusSpatialQueryGraph& Graph = Asset.AuthoringGraph;
	FNode* Producer = FindGraphNode(Graph, ProducerId);
	if (!Producer || !IsSpatialGraphMeasurement(*Producer))
	{
		return Reject(Reason, TEXT("Select a measurement to rename its output."));
	}
	if (OutputName.IsNone() || OutputName.ToString().TrimStartAndEnd().IsEmpty())
	{
		return Reject(Reason, TEXT("Enter a name for the measurement output."));
	}
	if (NameIsUsed(Graph, ProducerId, FindSpatialGraphBranch(Graph, ProducerId), OutputName))
	{
		return Reject(Reason, TEXT("Measurement output names must be unique within their branch."));
	}
	Producer->OutputName = OutputName;
	Reason = FText::GetEmpty();
	return true;
}

bool TrySetScalarBindingMode(UNexusSpatialQueryProgram& Asset, FGuid TargetId, EMode Mode, FText& Reason)
{
	if (Mode != EMode::Constant && Mode != EMode::Input && Mode != EMode::ConstantPlusInput)
	{
		return Reject(Reason, TEXT("Select a supported scalar binding mode."));
	}
	FNexusSpatialQueryGraph Candidate = Asset.AuthoringGraph;
	FNode* Target = FindGraphNode(Candidate, TargetId);
	if (!Target || Target->Kind != ENode::Stage || !HasBindingPin(Asset, *Target, EPin::ScalarIn))
	{
		return Reject(Reason, TEXT("This stage does not accept a scalar binding."));
	}
	Target->ScalarMode = Mode;
	if (Mode == EMode::Constant)
	{
		ClearBinding(Candidate, TargetId, EPin::ScalarIn);
		RemoveDanglingContexts(Asset, Candidate);
	}
	Asset.AuthoringGraph = MoveTemp(Candidate);
	Reason = FText::GetEmpty();
	return true;
}

bool TryRemoveNamedInput(UNexusSpatialQueryProgram& Asset, int64 InputId, FText& Reason)
{
	if (!FindInput(Asset, InputId))
	{
		return Reject(Reason, TEXT("The input no longer exists."));
	}
	FNexusSpatialQueryGraph Candidate = Asset.AuthoringGraph;
	TSet<FGuid> ContextIds;
	for (const FNode& Node : Candidate.Nodes)
	{
		if (Node.Kind == ENode::Context && Node.InputId == InputId)
		{
			ContextIds.Add(Node.Id);
		}
	}
	// Preserve the previously selected scalar mode when its source is deleted.
	for (const FLink& Link : Candidate.Links)
	{
		if (Link.ToPin == EPin::ScalarIn && ContextIds.Contains(Link.From))
		{
			FNode* Consumer = FindGraphNode(Candidate, Link.To);
			if (Consumer && Consumer->ScalarMode == EMode::Legacy)
			{
				Consumer->ScalarMode = GetScalarBindingMode(Asset, Consumer->Id);
			}
		}
	}
	Candidate.Nodes.RemoveAll([&ContextIds](const FNode& Node) { return ContextIds.Contains(Node.Id); });
	Candidate.Links.RemoveAll([&ContextIds](const FLink& Link)
	{
		return ContextIds.Contains(Link.From) || ContextIds.Contains(Link.To);
	});
	Asset.Inputs.RemoveAll([InputId](const FNexusSpatialProgramInput& Input) { return Input.Id == InputId; });
	Asset.AuthoringGraph = MoveTemp(Candidate);
	Reason = FText::GetEmpty();
	return true;
}

namespace
{
void AppendNamedBindingIssues(const UNexusSpatialQueryProgram& Asset, TArray<FProgramIssue>& Issues)
{
	const FNexusSpatialQueryGraph& Graph = Asset.AuthoringGraph;
	const auto Add = [&Issues](const FNode& Node, FName Field, FText Message)
	{
		Issues.Add({INDEX_NONE, Node.Stage.Id, Field, MoveTemp(Message), Node.Id});
	};
	FNexusSpatialQueryGraph Candidate = Graph;
	for (const FNode& Node : Graph.Nodes)
	{
		if (Node.Kind != ENode::Stage)
		{
			continue;
		}
		if (IsSpatialGraphMeasurement(Node))
		{
			if (Node.OutputName.IsNone() || Node.OutputName.ToString().TrimStartAndEnd().IsEmpty())
			{
				Add(Node, TEXT("OutputName"), T(TEXT("Enter a name for the measurement output.")));
			}
			else if (NameIsUsed(Graph, Node.Id, FindSpatialGraphBranch(Graph, Node.Id), Node.OutputName))
			{
				Add(Node, TEXT("OutputName"), T(TEXT("Measurement output names must be unique within their branch.")));
			}
		}

		const TArray<FSpatialGraphPinDefinition> Pins = GetSpatialGraphPins(Asset, Node);
		for (const FSpatialGraphPinDefinition& Pin : Pins)
		{
			if (Pin.bOutput)
			{
				continue;
			}
			FName Field;
			bool bRequired = false;
			switch (Pin.Pin)
			{
			case EPin::ContextIn:
				Field = TEXT("InputId");
				bRequired = Node.Stage.Kind != EKind::MeasureCustom;
				break;
			case EPin::MetricIn:
				Field = TEXT("MetricSlot");
				bRequired = true;
				break;
			case EPin::ScalarIn:
				Field = TEXT("ParameterInputId");
				switch (Node.ScalarMode)
				{
				case EMode::Constant:
				case EMode::Input:
				case EMode::ConstantPlusInput:
					break;
				default:
					Add(Node, TEXT("ScalarMode"), T(TEXT("Select a scalar binding mode.")));
					break;
				}
				bRequired = Node.ScalarMode == EMode::Input || Node.ScalarMode == EMode::ConstantPlusInput;
				break;
			default:
				continue;
			}

			const int32 LinkIndex = Graph.Links.IndexOfByPredicate([&Node, &Pin](const FLink& Link)
			{
				return Link.To == Node.Id && Link.ToPin == Pin.Pin;
			});
			if (LinkIndex == INDEX_NONE)
			{
				if (bRequired)
				{
					Add(Node, Field, Pin.Pin == EPin::MetricIn ?
						T(TEXT("Choose an earlier measurement in this branch.")) :
						T(TEXT("Choose a compatible input.")));
				}
				continue;
			}
			if (Pin.Pin == EPin::ScalarIn && Node.ScalarMode == EMode::Constant)
			{
				Add(Node, TEXT("ScalarMode"), T(TEXT("Constant mode cannot have a scalar input binding.")));
				continue;
			}

			const FLink& Link = Graph.Links[LinkIndex];
			Candidate.Links.RemoveAt(LinkIndex, 1, EAllowShrinking::No);
			FText Reason;
			const bool bValid = Pin.Pin == EPin::MetricIn ?
				CanChooseMeasurement(Asset, Candidate, Link, Reason) :
				CanConnectSpatialGraphPins(Asset, Candidate, Link, Reason);
			if (!bValid)
			{
				Add(Node, Field, MoveTemp(Reason));
			}
			Candidate.Links.Insert(Link, LinkIndex);
		}
	}
}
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
		AppendNamedBindingIssues(Asset, Issues);
		TArray<FSpatialGraphIssue> GraphIssues;
		if (!CompileSpatialGraphAuthoring(Asset, Lowered, GraphIssues))
		{
			for (const FSpatialGraphIssue& Issue : GraphIssues)
			{
				if (!Issues.ContainsByPredicate([&Issue](const FProgramIssue& Existing)
				{
					return Existing.GraphNodeId == Issue.NodeId && Existing.Field == Issue.Field;
				}))
				{
					Issues.Add({INDEX_NONE, Issue.StageId, Issue.Field, Issue.Message, Issue.NodeId});
				}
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
