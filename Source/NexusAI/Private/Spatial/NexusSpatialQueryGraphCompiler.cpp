#include "Spatial/NexusSpatialQueryGraphCompiler.h"

#if WITH_EDITOR
#include <cmath>

namespace Nexus::Spatial
{
namespace
{
using ENode = ENexusSpatialGraphNodeKind;
using EPin = ENexusSpatialGraphPin;
using EType = ESpatialGraphPinType;
using EStage = ENexusSpatialProgramStageKind;
using EScalarMode = ENexusSpatialScalarBindingMode;
using FNode = FNexusSpatialGraphNode;
using FLink = FNexusSpatialGraphLink;

constexpr int32 MaxGraphNodes = static_cast<int32>(4 * FSpatialProgramLimits::MaxStages);
constexpr int32 MaxGraphLinks = static_cast<int32>(6 * FSpatialProgramLimits::MaxStages);

FText Message(const TCHAR* Text)
{
	return FText::FromString(Text);
}

bool ValidStageId(int64 Id)
{
	return Id > 0 && Id <= MAX_uint32;
}

bool IsGenerator(EStage Kind)
{
	return Kind <= EStage::GenerateGrid;
}

bool IsMeasurement(EStage Kind)
{
	return Kind >= EStage::MeasureDistance && Kind <= EStage::MeasureCustom;
}

bool IsGroup(EStage Kind)
{
	return Kind >= EStage::BeginAll && Kind <= EStage::BeginNot;
}

bool IsPredicate(EStage Kind)
{
	return IsGroup(Kind) || Kind == EStage::FilterRange;
}

bool UsesContext(EStage Kind)
{
	return IsGenerator(Kind) || IsMeasurement(Kind);
}

bool UsesScalar(EStage Kind)
{
	return Kind == EStage::MeasureCustom || Kind == EStage::FilterRange || Kind == EStage::Score;
}

bool ReadsMetric(EStage Kind)
{
	return Kind == EStage::FilterRange || Kind == EStage::Score;
}

int32 Phase(EStage Kind)
{
	if (IsGenerator(Kind))
	{
		return 0;
	}
	if (Kind <= EStage::Project)
	{
		return 1;
	}
	if (IsMeasurement(Kind))
	{
		return 2;
	}
	return Kind == EStage::Score ? 4 : 3;
}

const FNexusSpatialProgramInput* FindInput(const UNexusSpatialQueryProgram& Asset, int64 Id)
{
	return Asset.Inputs.FindByPredicate([Id](const FNexusSpatialProgramInput& Input)
	{
		return Input.Id == Id;
	});
}

const FNode* FindNode(const FNexusSpatialQueryGraph& Graph, const FGuid& Id)
{
	return Graph.Nodes.FindByPredicate([&Id](const FNode& Node)
	{
		return Node.Id == Id;
	});
}

const FLink* FindIncoming(TConstArrayView<FLink> Links, const FGuid& Node, EPin Pin)
{
	for (const FLink& Link : Links)
	{
		if (Link.To == Node && Link.ToPin == Pin)
		{
			return &Link;
		}
	}
	return nullptr;
}

const FLink* FindOutgoing(TConstArrayView<FLink> Links, const FGuid& Node, EPin Pin)
{
	for (const FLink& Link : Links)
	{
		if (Link.From == Node && Link.FromPin == Pin)
		{
			return &Link;
		}
	}
	return nullptr;
}

bool Compatible(EType Output, EType Input)
{
	return Output == Input || (Input == EType::PointOrSet && (Output == EType::Point || Output == EType::PointSet));
}

bool HasPath(TConstArrayView<FLink> Links, const FGuid& From, const FGuid& To)
{
	TSet<FGuid> Visited;
	TArray<FGuid> Pending;
	Visited.Add(From);
	Pending.Add(From);
	while (!Pending.IsEmpty())
	{
		const FGuid Current = Pending.Pop(EAllowShrinking::No);
		if (Current == To)
		{
			return true;
		}
		for (const FLink& Link : Links)
		{
			if (Link.From == Current && !Visited.Contains(Link.To))
			{
				Visited.Add(Link.To);
				Pending.Add(Link.To);
			}
		}
	}
	return false;
}

// A predicate child belongs to its containing group's flow, even for nested groups.
FGuid FindBranch(const FNexusSpatialQueryGraph& Graph, TConstArrayView<FLink> Links, FGuid Node)
{
	TSet<FGuid> Visited;
	while (Node.IsValid() && !Visited.Contains(Node))
	{
		Visited.Add(Node);
		const FNode* Entry = FindNode(Graph, Node);
		if (!Entry)
		{
			break;
		}
		if (Entry->Kind == ENode::Branch)
		{
			return Node;
		}
		if (const FLink* Parent = FindOutgoing(Links, Node, EPin::PredicateOut))
		{
			Node = Parent->To;
		}
		else if (const FLink* Previous = FindIncoming(Links, Node, EPin::FlowIn))
		{
			Node = Previous->From;
		}
		else
		{
			break;
		}
	}
	return {};
}

bool HasFlow(TConstArrayView<FLink> Links, const FGuid& Node)
{
	return FindIncoming(Links, Node, EPin::FlowIn) || FindOutgoing(Links, Node, EPin::FlowOut);
}

bool ValidateLink(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialQueryGraph& Graph,
	TConstArrayView<FLink> Links, const FLink& Link, FText& Reason)
{
	const FNode* From = FindNode(Graph, Link.From);
	const FNode* To = FindNode(Graph, Link.To);
	const auto Reject = [&Reason](const TCHAR* Text)
	{
		Reason = Message(Text);
		return false;
	};

	if (!From || !To || From->Id == To->Id)
	{
		return Reject(TEXT("A connection must join two different existing nodes."));
	}
	const TArray<FSpatialGraphPinDefinition> FromPins = GetSpatialGraphPins(Asset, *From);
	const TArray<FSpatialGraphPinDefinition> ToPins = GetSpatialGraphPins(Asset, *To);
	const FSpatialGraphPinDefinition* Output = FromPins.FindByPredicate([&Link](const auto& Definition)
	{
		return Definition.Pin == Link.FromPin && Definition.bOutput;
	});
	const FSpatialGraphPinDefinition* Input = ToPins.FindByPredicate([&Link](const auto& Definition)
	{
		return Definition.Pin == Link.ToPin && !Definition.bOutput;
	});
	if (!Output || !Input || !Compatible(Output->Type, Input->Type))
	{
		return Reject(TEXT("These pins have incompatible directions or types."));
	}
	if (Link.Order < 0 || (Link.ToPin != EPin::PredicateIn && Link.Order != 0))
	{
		return Reject(TEXT("Only predicate connections may have a nonzero order."));
	}
	for (const FLink& Existing : Links)
	{
		const bool bSameOutput = Existing.From == Link.From && Existing.FromPin == Link.FromPin;
		const bool bSameInput = Existing.To == Link.To && Existing.ToPin == Link.ToPin;
		if (bSameOutput && bSameInput)
		{
			return Reject(TEXT("These pins are already connected."));
		}
		if ((bSameOutput && !Output->bMultiple) || (bSameInput && !Input->bMultiple))
		{
			return Reject(TEXT("A single-connection pin is already occupied."));
		}
		if (Link.ToPin == EPin::PredicateIn && bSameInput && Existing.Order == Link.Order)
		{
			return Reject(TEXT("Filter group child order must be unique."));
		}
	}
	if (Link.FromPin == EPin::PredicateOut && HasFlow(Links, Link.From))
	{
		return Reject(TEXT("A predicate child cannot also be part of a candidate stream."));
	}
	if (Link.FromPin == EPin::FlowOut &&
		(FindOutgoing(Links, Link.From, EPin::PredicateOut) || FindOutgoing(Links, Link.To, EPin::PredicateOut)))
	{
		return Reject(TEXT("A predicate child cannot also be part of a candidate stream."));
	}
	if (Link.FromPin == EPin::FlowOut && To->Kind == ENode::Stage)
	{
		if (From->Kind == ENode::Branch && !IsGenerator(To->Stage.Kind))
		{
			return Reject(TEXT("A branch starts with a generator."));
		}
		if (From->Kind == ENode::Stage && Phase(From->Stage.Kind) > Phase(To->Stage.Kind))
		{
			return Reject(TEXT("Candidate stages must follow generation, transformation, measurement, filtering and scoring order."));
		}
	}
	if (Link.FromPin == EPin::MetricOut)
	{
		const FGuid SourceBranch = FindBranch(Graph, Links, From->Id);
		const FGuid TargetBranch = FindBranch(Graph, Links, To->Id);
		if (SourceBranch.IsValid() && TargetBranch.IsValid() && SourceBranch != TargetBranch)
		{
			return Reject(TEXT("Measurements cannot be shared across fallback branches."));
		}
	}
	if (HasPath(Links, Link.To, Link.From))
	{
		return Reject(TEXT("This connection would create a cycle."));
	}
	Reason = FText::GetEmpty();
	return true;
}

class FGraphLowerer
{
public:
	FGraphLowerer(const UNexusSpatialQueryProgram& InAsset, const FNexusSpatialQueryGraph& InGraph,
		TArray<FSpatialGraphIssue>& InIssues)
		: Asset(InAsset), Graph(InGraph), Issues(InIssues)
	{
	}

	bool Lower(TArray<FNexusSpatialProgramBranch>& Out)
	{
		if (Graph.Version != FNexusSpatialQueryGraph::CurrentVersion)
		{
			return Fail(nullptr, TEXT("Version"), TEXT("Unsupported spatial authoring graph version."));
		}
		if (Graph.Nodes.Num() > MaxGraphNodes || Graph.Links.Num() > MaxGraphLinks ||
			Asset.Inputs.Num() > static_cast<int32>(FSpatialProgramLimits::MaxInputs))
		{
			return Fail(nullptr, NAME_None, TEXT("The spatial authoring graph exceeds its capacity."));
		}

		TSet<int64> InputIds;
		for (const FNexusSpatialProgramInput& Input : Asset.Inputs)
		{
			if (!ValidStageId(Input.Id) || Input.Kind > ENexusSpatialProgramInputKind::Scalar || InputIds.Contains(Input.Id))
			{
				return Fail(nullptr, TEXT("Inputs"), TEXT("Context input IDs and types must be valid and unique."));
			}
			InputIds.Add(Input.Id);
		}

		const FNode* Root = nullptr;
		for (const FNode& Node : Graph.Nodes)
		{
			if (!Node.Id.IsValid() || NodeIds.Contains(Node.Id) || Node.Kind > ENode::Comment)
			{
				return Fail(&Node, TEXT("Id"), TEXT("Graph node IDs and kinds must be valid and unique."));
			}
			NodeIds.Add(Node.Id);
			if (Node.ScalarMode > EScalarMode::ConstantPlusInput ||
				(Node.ScalarMode != EScalarMode::Legacy && !IsSpatialGraphScalarStage(Node)))
			{
				return Fail(&Node, TEXT("ScalarMode"), TEXT("This node has an unsupported scalar parameter mode."));
			}
			if (!Node.OutputName.IsNone() && !IsSpatialGraphMeasurement(Node))
			{
				return Fail(&Node, TEXT("OutputName"), TEXT("Only measurement stages can name a measurement output."));
			}
			if (Node.Kind == ENode::Root)
			{
				if (Root)
				{
					return Fail(&Node, NAME_None, TEXT("A query must have exactly one root."));
				}
				Root = &Node;
			}
			else if (Node.Kind == ENode::Context && !FindInput(Asset, Node.InputId))
			{
				return Fail(&Node, TEXT("InputId"), TEXT("The context input no longer exists."));
			}
			else if (Node.Kind == ENode::Stage)
			{
				if (Node.Stage.Kind > EStage::Score || Node.Stage.Kind == EStage::EndGroup)
				{
					return Fail(&Node, TEXT("Kind"), TEXT("Unsupported stage node."));
				}
				if (!ReserveStageId(Node, Node.Stage.Id))
				{
					return false;
				}
				if (IsGroup(Node.Stage.Kind) && !ReserveStageId(Node, Node.GroupEndId))
				{
					return false;
				}
			}
		}
		if (!Root)
		{
			return Fail(nullptr, NAME_None, TEXT("The query has no root."));
		}
		for (int32 Index = 0; Index < Graph.Links.Num(); ++Index)
		{
			FText Reason;
			const FLink& Link = Graph.Links[Index];
			if (!ValidateLink(Asset, Graph, TConstArrayView<FLink>(Graph.Links.GetData(), Index), Link, Reason))
			{
				const FNode* Node = FindNode(Graph, Link.To);
				const FName Field = Link.ToPin == EPin::ContextIn ? FName(TEXT("InputId")) :
					Link.ToPin == EPin::ScalarIn ? FName(TEXT("ParameterInputId")) :
					Link.ToPin == EPin::MetricIn ? FName(TEXT("MetricSlot")) : NAME_None;
				AddIssue(Node ? Node : FindNode(Graph, Link.From), Field, MoveTemp(Reason));
				return false;
			}
		}

		TArray<FNexusSpatialProgramBranch> Candidate;
		UsedNodes.Add(Root->Id);
		const FLink* NextBranch = FindOutgoing(Graph.Links, Root->Id, EPin::FallbackOut);
		while (NextBranch)
		{
			const FNode* Branch = FindNode(Graph, NextBranch->To);
			if (!Branch || Branch->Kind != ENode::Branch || UsedNodes.Contains(Branch->Id))
			{
				return Fail(Branch, NAME_None, TEXT("Fallback branches must form a single ordered chain."));
			}
			if (Candidate.Num() >= static_cast<int32>(FSpatialProgramLimits::MaxBranches))
			{
				return Fail(Branch, NAME_None, TEXT("The query exceeds the branch capacity."));
			}
			FNexusSpatialProgramBranch& Entry = Candidate.AddDefaulted_GetRef();
			Entry.Label = Branch->Label;
			UsedNodes.Add(Branch->Id);
			if (!LowerBranch(*Branch, Entry))
			{
				return false;
			}
			NextBranch = FindOutgoing(Graph.Links, Branch->Id, EPin::FallbackOut);
		}
		if (Candidate.IsEmpty())
		{
			return Fail(Root, NAME_None, TEXT("Connect at least one branch to the query root."));
		}
		for (const FNode& Node : Graph.Nodes)
		{
			if (Node.Kind != ENode::Context && Node.Kind != ENode::Comment && !UsedNodes.Contains(Node.Id))
			{
				return Fail(&Node, NAME_None, TEXT("This semantic node is disconnected from the root and its branches."));
			}
		}

		Out = MoveTemp(Candidate);
		return true;
	}

private:
	void AddIssue(const FNode* Node, FName Field, FText Text)
	{
		Issues.Add({Node ? Node->Id : FGuid{}, Node && Node->Kind == ENode::Stage ? Node->Stage.Id : 0, Field, MoveTemp(Text)});
	}

	bool Fail(const FNode* Node, FName Field, const TCHAR* Text)
	{
		AddIssue(Node, Field, Message(Text));
		return false;
	}

	bool ReserveStageId(const FNode& Node, int64 Id)
	{
		if (!ValidStageId(Id) || StageIds.Contains(Id))
		{
			return Fail(&Node, TEXT("Id"), TEXT("Stage IDs must be positive, unique 32-bit values."));
		}
		if (StageIds.Num() >= static_cast<int32>(FSpatialProgramLimits::MaxStages))
		{
			return Fail(&Node, NAME_None, TEXT("The query exceeds the stage capacity."));
		}
		StageIds.Add(Id);
		return true;
	}

	bool LowerBranch(const FNode& Branch, FNexusSpatialProgramBranch& Out)
	{
		TArray<const FNode*> Flow;
		TSet<FGuid> FlowIds;
		const FNode* Current = &Branch;
		for (;;)
		{
			const FLink* Link = FindOutgoing(Graph.Links, Current->Id, EPin::FlowOut);
			const FNode* Next = Link ? FindNode(Graph, Link->To) : nullptr;
			if (!Next || FlowIds.Contains(Next->Id) || UsedNodes.Contains(Next->Id))
			{
				return Fail(Current, NAME_None, TEXT("Connect the candidate stream to a single result node."));
			}
			if (Next->Kind == ENode::Result)
			{
				UsedNodes.Add(Next->Id);
				break;
			}
			if (Next->Kind != ENode::Stage || FindOutgoing(Graph.Links, Next->Id, EPin::PredicateOut))
			{
				return Fail(Next, NAME_None, TEXT("The candidate stream can include only standalone stage nodes."));
			}
			Flow.Add(Next);
			FlowIds.Add(Next->Id);
			Current = Next;
		}
		if (Flow.IsEmpty() || !IsGenerator(Flow[0]->Stage.Kind))
		{
			return Fail(&Branch, NAME_None, TEXT("Add at least one generator to this branch."));
		}

		// Reserve explicit slots before allocating automatically assigned measurements.
		TSet<int32> OccupiedMetrics;
		TSet<FName> OutputNames;
		TMap<FGuid, int32> MetricSlots;
		for (const FNode* Node : Flow)
		{
			if (IsMeasurement(Node->Stage.Kind) && !Node->OutputName.IsNone())
			{
				if (OutputNames.Contains(Node->OutputName))
				{
					return Fail(Node, TEXT("OutputName"), TEXT("Measurement output names must be unique within a branch."));
				}
				OutputNames.Add(Node->OutputName);
			}
			const int32 Slot = Node->Stage.MetricSlot;
			if (IsMeasurement(Node->Stage.Kind) && Slot != INDEX_NONE)
			{
				if (Slot < 0 || Slot >= static_cast<int32>(FSpatialProgramLimits::MaxMetrics) || OccupiedMetrics.Contains(Slot))
				{
					return Fail(Node, TEXT("MetricSlot"), TEXT("Measurement slots must be unique within a branch."));
				}
				OccupiedMetrics.Add(Slot);
				MetricSlots.Add(Node->Id, Slot);
			}
		}
		for (const FNode* Node : Flow)
		{
			if (IsMeasurement(Node->Stage.Kind) && !MetricSlots.Contains(Node->Id))
			{
				int32 Slot = 0;
				while (OccupiedMetrics.Contains(Slot))
				{
					++Slot;
				}
				if (Slot >= static_cast<int32>(FSpatialProgramLimits::MaxMetrics))
				{
					return Fail(Node, TEXT("MetricSlot"), TEXT("This branch exceeds the measurement capacity."));
				}
				OccupiedMetrics.Add(Slot);
				MetricSlots.Add(Node->Id, Slot);
			}
		}

		TMap<FGuid, int32> SeenMetrics;
		int32 CurrentPhase = 0;
		for (const FNode* Node : Flow)
		{
			const int32 NextPhase = Phase(Node->Stage.Kind);
			if (NextPhase < CurrentPhase)
			{
				return Fail(Node, NAME_None, TEXT("Candidate stages must follow phase order."));
			}
			CurrentPhase = NextPhase;
			if (const int32* Slot = MetricSlots.Find(Node->Id))
			{
				SeenMetrics.Add(Node->Id, *Slot);
			}
			if (!LowerStage(*Node, SeenMetrics, Out.Stages, 0))
			{
				return false;
			}
		}
		return true;
	}

	bool LowerStage(const FNode& Node, const TMap<FGuid, int32>& SeenMetrics,
		TArray<FNexusSpatialProgramStage>& Out, int32 GroupDepth)
	{
		if (UsedNodes.Contains(Node.Id))
		{
			return Fail(&Node, NAME_None, TEXT("A semantic stage may appear only once in the query."));
		}
		if (GroupDepth > 0 && (!IsPredicate(Node.Stage.Kind) || HasFlow(Graph.Links, Node.Id)))
		{
			return Fail(&Node, NAME_None, TEXT("Group children must be predicates detached from the candidate stream."));
		}
		UsedNodes.Add(Node.Id);
		FNexusSpatialProgramStage Stage = Node.Stage;
		if (UsesContext(Stage.Kind))
		{
			const FLink* Link = FindIncoming(Graph.Links, Node.Id, EPin::ContextIn);
			const FNode* Context = Link ? FindNode(Graph, Link->From) : nullptr;
			if (!Context && Stage.Kind != EStage::MeasureCustom)
			{
				return Fail(&Node, TEXT("InputId"), TEXT("Connect a context input to this stage."));
			}
			Stage.InputId = Context ? Context->InputId : 0;
		}
		if (UsesScalar(Stage.Kind))
		{
			const FLink* Link = FindIncoming(Graph.Links, Node.Id, EPin::ScalarIn);
			const FNode* Context = Link ? FindNode(Graph, Link->From) : nullptr;
			if (Node.ScalarMode == EScalarMode::Constant && Context)
			{
				return Fail(&Node, TEXT("ScalarMode"), TEXT("Constant mode cannot have a scalar input binding."));
			}
			if ((Node.ScalarMode == EScalarMode::Input || Node.ScalarMode == EScalarMode::ConstantPlusInput) && !Context)
			{
				return Fail(&Node, TEXT("ParameterInputId"), TEXT("Choose a scalar input for this parameter mode."));
			}
			if (Node.ScalarMode == EScalarMode::Input)
			{
				if (Stage.Kind == EStage::MeasureCustom)
				{
					Stage.ExtensionArgument = 0.0;
				}
				else
				{
					Stage.Minimum = 0.0;
				}
			}
			Stage.ParameterInputId = Context ? Context->InputId : 0;
		}
		if (IsMeasurement(Stage.Kind))
		{
			const int32* Slot = SeenMetrics.Find(Node.Id);
			if (!Slot)
			{
				return Fail(&Node, TEXT("MetricSlot"), TEXT("Measurement must belong to this candidate stream."));
			}
			Stage.MetricSlot = *Slot;
		}
		if (ReadsMetric(Stage.Kind))
		{
			const FLink* Link = FindIncoming(Graph.Links, Node.Id, EPin::MetricIn);
			const int32* Slot = Link ? SeenMetrics.Find(Link->From) : nullptr;
			if (!Slot)
			{
				return Fail(&Node, TEXT("MetricSlot"), TEXT("Connect an earlier measurement in the same branch."));
			}
			Stage.MetricSlot = *Slot;
		}
		Out.Add(MoveTemp(Stage));

		if (IsGroup(Node.Stage.Kind))
		{
			if (GroupDepth >= static_cast<int32>(FSpatialProgramLimits::MaxFilterDepth))
			{
				return Fail(&Node, NAME_None, TEXT("Filter group nesting exceeds its capacity."));
			}
			TArray<const FLink*> Children;
			for (const FLink& Link : Graph.Links)
			{
				if (Link.To == Node.Id && Link.ToPin == EPin::PredicateIn)
				{
					Children.Add(&Link);
				}
			}
			if (Children.IsEmpty() || (Node.Stage.Kind == EStage::BeginNot && Children.Num() != 1))
			{
				return Fail(&Node, NAME_None, TEXT("All and Any groups require at least one predicate, Not requires exactly one."));
			}
			Children.Sort([](const FLink& Left, const FLink& Right)
			{
				return Left.Order < Right.Order;
			});
			for (const FLink* ChildLink : Children)
			{
				const FNode* Child = FindNode(Graph, ChildLink->From);
				if (!Child || !LowerStage(*Child, SeenMetrics, Out, GroupDepth + 1))
				{
					return false;
				}
			}
			FNexusSpatialProgramStage End;
			End.Kind = EStage::EndGroup;
			End.Id = Node.GroupEndId;
			Out.Add(MoveTemp(End));
		}
		return true;
	}

	const UNexusSpatialQueryProgram& Asset;
	const FNexusSpatialQueryGraph& Graph;
	TArray<FSpatialGraphIssue>& Issues;
	TSet<FGuid> NodeIds;
	TSet<FGuid> UsedNodes;
	TSet<int64> StageIds;
};

class FLegacyGraphBuilder
{
public:
	explicit FLegacyGraphBuilder(const UNexusSpatialQueryProgram& InAsset) : Asset(InAsset) {}

	bool Build(FNexusSpatialQueryGraph& Out, FText& Error)
	{
		if (Asset.Inputs.Num() > static_cast<int32>(FSpatialProgramLimits::MaxInputs) ||
			Asset.Branches.Num() > static_cast<int32>(FSpatialProgramLimits::MaxBranches))
		{
			Error = Message(TEXT("The legacy program exceeds its input or branch capacity."));
			return false;
		}
		int32 StageCount = 0;
		for (const FNexusSpatialProgramBranch& Branch : Asset.Branches)
		{
			if (Branch.Stages.Num() > static_cast<int32>(FSpatialProgramLimits::MaxStages) - StageCount)
			{
				Error = Message(TEXT("The legacy program exceeds its stage capacity."));
				return false;
			}
			StageCount += Branch.Stages.Num();
		}
		Graph.Version = FNexusSpatialQueryGraph::CurrentVersion;
		const FGuid Root = AddNode(ENode::Root, TEXT("Query"));
		for (int32 Index = 0; Index < Asset.Inputs.Num(); ++Index)
		{
			const FNexusSpatialProgramInput& Input = Asset.Inputs[Index];
			if (!ValidStageId(Input.Id) || Contexts.Contains(Input.Id) || Input.Kind > ENexusSpatialProgramInputKind::Scalar)
			{
				Error = Message(TEXT("The legacy program has invalid or duplicate context definitions."));
				return false;
			}
			const FGuid Id = AddNode(ENode::Context, Input.Label);
			Graph.Nodes.Last().InputId = Input.Id;
			Contexts.Add(Input.Id, Id);
		}
		FGuid PreviousBranch = Root;
		for (const FNexusSpatialProgramBranch& Branch : Asset.Branches)
		{
			const FGuid BranchId = AddNode(ENode::Branch, Branch.Label);
			AddLink(PreviousBranch, EPin::FallbackOut, BranchId, EPin::FallbackIn);
			PreviousBranch = BranchId;
			if (!BuildBranch(Branch, BranchId, Error))
			{
				return false;
			}
		}
		NormalizeSpatialGraphAuthoringMetadata(Graph);
		// Lower the candidate without mutating the asset. A compilable migration must retain
		// the exact branch order, stage order, IDs and all runtime-relevant references.
		TArray<FNexusSpatialProgramBranch> Lowered;
		TArray<FSpatialGraphIssue> Issues;
		const bool bLowered = FGraphLowerer(Asset, Graph, Issues).Lower(Lowered);
		if (bLowered && !MatchesLegacy(Lowered))
		{
			Error = Message(TEXT("The migrated graph would change the legacy program's stage order or references."));
			return false;
		}
		if (!bLowered)
		{
			// Incomplete drafts can be repaired in the graph, but a working legacy query
			// must never become invalid merely by opening its asset editor.
			FSpatialProgramLease LegacyProgram;
			if (Asset.CookAuthoring(LegacyProgram).Status == ESpatialStatus::Ready)
			{
				Error = Issues.IsEmpty() ? Message(TEXT("The legacy program could not be represented as a valid graph.")) : Issues[0].Message;
				return false;
			}
		}
		LayoutSpatialGraphVertically(Graph);
		Out = MoveTemp(Graph);
		Error = FText::GetEmpty();
		return true;
	}

private:
	bool MatchesLegacy(const TArray<FNexusSpatialProgramBranch>& Lowered) const
	{
		if (Asset.Branches.Num() != Lowered.Num())
		{
			return false;
		}
		for (int32 BranchIndex = 0; BranchIndex < Lowered.Num(); ++BranchIndex)
		{
			const FNexusSpatialProgramBranch& Original = Asset.Branches[BranchIndex];
			const FNexusSpatialProgramBranch& Candidate = Lowered[BranchIndex];
			if (Original.Label != Candidate.Label || Original.Stages.Num() != Candidate.Stages.Num())
			{
				return false;
			}
			for (int32 StageIndex = 0; StageIndex < Candidate.Stages.Num(); ++StageIndex)
			{
				const FNexusSpatialProgramStage& Before = Original.Stages[StageIndex];
				const FNexusSpatialProgramStage& After = Candidate.Stages[StageIndex];
				// Group ends have no parameters in the runtime representation.
				if (Before.Id != After.Id || Before.Kind != After.Kind ||
					(UsesContext(Before.Kind) && Before.InputId != After.InputId) ||
					(UsesScalar(Before.Kind) && Before.ParameterInputId != After.ParameterInputId) ||
					((IsMeasurement(Before.Kind) || ReadsMetric(Before.Kind)) && Before.MetricSlot != After.MetricSlot))
				{
					return false;
				}
			}
		}
		return true;
	}

	struct FGroup
	{
		int32 NodeIndex;
		int32 NextOrder = 0;
	};

	FGuid AddNode(ENode Kind, FName Label = NAME_None)
	{
		FNode& Node = Graph.Nodes.AddDefaulted_GetRef();
		// Migration produces deterministic, collision-free graph identities within this asset.
		Node.Id = FGuid(0x4E535047, 0, 0, static_cast<uint32>(Graph.Nodes.Num()));
		Node.Kind = Kind;
		Node.Label = Label;
		return Node.Id;
	}

	void AddLink(FGuid From, EPin FromPin, FGuid To, EPin ToPin, int32 Order = 0)
	{
		Graph.Links.Add({From, FromPin, To, ToPin, Order});
	}

	bool BuildBranch(const FNexusSpatialProgramBranch& Branch, FGuid BranchId, FText& Error)
	{
		FGuid LastFlow = BranchId;
		TArray<FGroup> Groups;
		TMap<int32, FGuid> Measurements;
		for (const FNexusSpatialProgramStage& Stage : Branch.Stages)
		{
			if (Stage.Kind > EStage::Score)
			{
				Error = Message(TEXT("The legacy program contains an unsupported stage kind."));
				return false;
			}
			if (Stage.Kind == EStage::EndGroup)
			{
				if (Groups.IsEmpty())
				{
					Error = Message(TEXT("The legacy program contains an unmatched filter group end."));
					return false;
				}
				Graph.Nodes[Groups.Pop(EAllowShrinking::No).NodeIndex].GroupEndId = Stage.Id;
				continue;
			}
			if (!Groups.IsEmpty() && !IsPredicate(Stage.Kind))
			{
				Error = Message(TEXT("A legacy filter group contains a non-predicate stage."));
				return false;
			}
			const bool bNested = !Groups.IsEmpty();
			const FGuid Id = AddNode(ENode::Stage);
			const int32 NodeIndex = Graph.Nodes.Num() - 1;
			Graph.Nodes[NodeIndex].Stage = Stage;

			if (bNested)
			{
				FGroup& Parent = Groups.Last();
				AddLink(Id, EPin::PredicateOut, Graph.Nodes[Parent.NodeIndex].Id, EPin::PredicateIn, Parent.NextOrder++);
			}
			else
			{
				AddLink(LastFlow, EPin::FlowOut, Id, EPin::FlowIn);
				LastFlow = Id;
			}
			if (IsGroup(Stage.Kind))
			{
				Groups.Add({NodeIndex});
			}
			if (UsesContext(Stage.Kind) && Stage.InputId != 0)
			{
				const FGuid* Context = Contexts.Find(Stage.InputId);
				if (!Context)
				{
					Error = Message(TEXT("A legacy stage references a missing context input."));
					return false;
				}
				AddLink(*Context, EPin::ContextOut, Id, EPin::ContextIn);
			}
			if (UsesScalar(Stage.Kind) && Stage.ParameterInputId != 0)
			{
				const FGuid* Context = Contexts.Find(Stage.ParameterInputId);
				if (!Context)
				{
					Error = Message(TEXT("A legacy stage references a missing scalar input."));
					return false;
				}
				AddLink(*Context, EPin::ContextOut, Id, EPin::ScalarIn);
			}
			if (IsMeasurement(Stage.Kind))
			{
				if (Stage.MetricSlot == INDEX_NONE)
				{
					Error = Message(TEXT("A legacy measurement uses an invalid slot that would become automatic after migration."));
					return false;
				}
				if (Measurements.Contains(Stage.MetricSlot))
				{
					Error = Message(TEXT("The legacy branch contains duplicate measurement slots."));
					return false;
				}
				Measurements.Add(Stage.MetricSlot, Id);
			}
			if (ReadsMetric(Stage.Kind))
			{
				const FGuid* Measurement = Measurements.Find(Stage.MetricSlot);
				if (!Measurement)
				{
					Error = Message(TEXT("A legacy filter or score references an undefined measurement."));
					return false;
				}
				AddLink(*Measurement, EPin::MetricOut, Id, EPin::MetricIn);
			}
		}
		if (!Groups.IsEmpty())
		{
			Error = Message(TEXT("The legacy program contains an unclosed filter group."));
			return false;
		}
		const FGuid Result = AddNode(ENode::Result, TEXT("Result"));
		AddLink(LastFlow, EPin::FlowOut, Result, EPin::FlowIn);
		return true;
	}

	const UNexusSpatialQueryProgram& Asset;
	FNexusSpatialQueryGraph Graph;
	TMap<int64, FGuid> Contexts;
};
}

TArray<FSpatialGraphPinDefinition> GetSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FNode& Node)
{
	switch (Node.Kind)
	{
	case ENode::Root:
		return {{EPin::FallbackOut, EType::Fallback, true}};
	case ENode::Branch:
		return {{EPin::FallbackIn, EType::Fallback}, {EPin::FallbackOut, EType::Fallback, true},
			{EPin::FlowOut, EType::Candidates, true}};
	case ENode::Result:
		return {{EPin::FlowIn, EType::Candidates}};
	case ENode::Context:
		if (const FNexusSpatialProgramInput* Input = FindInput(Asset, Node.InputId))
		{
			switch (Input->Kind)
			{
			case ENexusSpatialProgramInputKind::Point:
				return {{EPin::ContextOut, EType::Point, true, true}};
			case ENexusSpatialProgramInputKind::PointSet:
				return {{EPin::ContextOut, EType::PointSet, true, true}};
			case ENexusSpatialProgramInputKind::Scalar:
				return {{EPin::ContextOut, EType::Scalar, true, true}};
			}
		}
		return {};
	case ENode::Stage:
		break;
	default:
		return {};
	}
	const EStage Kind = Node.Stage.Kind;
	if (Kind > EStage::Score || Kind == EStage::EndGroup)
	{
		return {};
	}
	TArray<FSpatialGraphPinDefinition> Pins{{EPin::FlowIn, EType::Candidates}, {EPin::FlowOut, EType::Candidates, true}};
	if (UsesContext(Kind))
	{
		Pins.Add({EPin::ContextIn, Kind == EStage::GeneratePointSet ? EType::PointSet :
			IsGenerator(Kind) ? EType::Point : EType::PointOrSet});
	}
	if (UsesScalar(Kind))
	{
		Pins.Add({EPin::ScalarIn, EType::Scalar});
	}
	if (IsMeasurement(Kind))
	{
		Pins.Add({EPin::MetricOut, EType::Metric, true, true});
	}
	if (ReadsMetric(Kind))
	{
		Pins.Add({EPin::MetricIn, EType::Metric});
	}
	if (IsPredicate(Kind))
	{
		Pins.Add({EPin::PredicateOut, EType::Predicate, true});
	}
	if (IsGroup(Kind))
	{
		Pins.Add({EPin::PredicateIn, EType::Predicate, false, Kind != EStage::BeginNot});
	}
	return Pins;
}

bool CanConnectSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FLink& Link, FText& Reason)
{
	return CanConnectSpatialGraphPins(Asset, Asset.AuthoringGraph, Link, Reason);
}

bool CanConnectSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialQueryGraph& Graph,
	const FLink& Link, FText& Reason)
{
	if (Graph.Version != FNexusSpatialQueryGraph::CurrentVersion ||
		Graph.Nodes.Num() > MaxGraphNodes || Graph.Links.Num() >= MaxGraphLinks)
	{
		Reason = Message(TEXT("The graph version or capacity does not support this connection."));
		return false;
	}
	return ValidateLink(Asset, Graph, Graph.Links, Link, Reason);
}

bool IsSpatialGraphMeasurement(const FNode& Node)
{
	return Node.Kind == ENode::Stage && IsMeasurement(Node.Stage.Kind);
}

bool IsSpatialGraphScalarStage(const FNode& Node)
{
	return Node.Kind == ENode::Stage && UsesScalar(Node.Stage.Kind);
}

FGuid FindSpatialGraphBranch(const FNexusSpatialQueryGraph& Graph, FGuid NodeId)
{
	return FindBranch(Graph, Graph.Links, NodeId);
}

bool NormalizeSpatialGraphAuthoringMetadata(FNexusSpatialQueryGraph& Graph)
{
	if (Graph.Version != FNexusSpatialQueryGraph::CurrentVersion ||
		Graph.Nodes.Num() > MaxGraphNodes || Graph.Links.Num() > MaxGraphLinks)
	{
		return false;
	}
	bool bChanged = false;
	TMap<FGuid, TSet<FName>> NamesByBranch;
	TArray<int32> UnnamedMeasurements;
	for (int32 Index = 0; Index < Graph.Nodes.Num(); ++Index)
	{
		FNode& Node = Graph.Nodes[Index];
		if (IsSpatialGraphMeasurement(Node))
		{
			if (Node.OutputName.IsNone())
			{
				UnnamedMeasurements.Add(Index);
			}
			else
			{
				NamesByBranch.FindOrAdd(FindSpatialGraphBranch(Graph, Node.Id)).Add(Node.OutputName);
			}
		}
		if (IsSpatialGraphScalarStage(Node) && Node.ScalarMode == EScalarMode::Legacy)
		{
			const double Base = Node.Stage.Kind == EStage::MeasureCustom ? Node.Stage.ExtensionArgument : Node.Stage.Minimum;
			if (!FindIncoming(Graph.Links, Node.Id, EPin::ScalarIn))
			{
				Node.ScalarMode = EScalarMode::Constant;
			}
			else if (Base == 0.0 && !std::signbit(Base))
			{
				Node.ScalarMode = EScalarMode::Input;
			}
			else
			{
				Node.ScalarMode = EScalarMode::ConstantPlusInput;
			}
			bChanged = true;
		}
	}
	UnnamedMeasurements.Sort([&Graph](int32 Left, int32 Right)
	{
		return Graph.Nodes[Left].Stage.Id < Graph.Nodes[Right].Stage.Id;
	});
	for (int32 Index : UnnamedMeasurements)
	{
		FNode& Node = Graph.Nodes[Index];
		FString Base;
		if (!Node.Stage.Label.IsNone())
		{
			Base = Node.Stage.Label.ToString();
		}
		else
		{
			switch (Node.Stage.Kind)
			{
			case EStage::MeasureDistance: Base = TEXT("Distance"); break;
			case EStage::MeasureHeight: Base = TEXT("Height"); break;
			case EStage::MeasurePathDistance: Base = TEXT("PathDistance"); break;
			case EStage::MeasureVisibility: Base = TEXT("Visibility"); break;
			default: Base = TEXT("CustomMeasurement"); break;
			}
		}
		// Reserve room for a suffix, even when the existing label reaches the name limit.
		Base.LeftInline(NAME_SIZE - 16);
		TSet<FName>& UsedNames = NamesByBranch.FindOrAdd(FindSpatialGraphBranch(Graph, Node.Id));
		FName Candidate(*Base);
		int32 Suffix = 2;
		while (UsedNames.Contains(Candidate))
		{
			Candidate = FName(*FString::Printf(TEXT("%s_%d"), *Base, Suffix++));
		}
		Node.OutputName = Candidate;
		UsedNames.Add(Candidate);
		bChanged = true;
	}
	return bChanged;
}

bool BuildLegacySpatialGraph(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Out, FText& Error)
{
	return FLegacyGraphBuilder(Asset).Build(Out, Error);
}

bool CompileSpatialGraphAuthoring(const UNexusSpatialQueryProgram& Asset,
	TArray<FNexusSpatialProgramBranch>& Out, TArray<FSpatialGraphIssue>& Issues)
{
	Issues.Reset();
	return FGraphLowerer(Asset, Asset.AuthoringGraph, Issues).Lower(Out);
}
}
#endif
