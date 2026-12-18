#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Algo/Reverse.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Spatial/SpatialGraphNodeRegistry.h"
#include "UObject/UnrealType.h"
#include <algorithm>

namespace Nexus::Spatial::Tests
{
namespace
{
using EKind = ENexusSpatialProgramStageKind;
using EPin = ENexusSpatialGraphPin;

FNexusSpatialProgramStage& AddLegacyStage(FNexusSpatialProgramBranch& Branch, int64 Id, EKind Kind,
	int64 InputId = 0, int32 MetricSlot = 0)
{
	FNexusSpatialProgramStage& Stage = Branch.Stages.AddDefaulted_GetRef();
	Stage.Id = Id;
	Stage.Kind = Kind;
	Stage.InputId = InputId;
	Stage.MetricSlot = MetricSlot;
	return Stage;
}

UNexusSpatialQueryProgram* MakeLegacyProgram()
{
	UNexusSpatialQueryProgram* Asset = NewObject<UNexusSpatialQueryProgram>();
	Asset->QueryId = 51;
	Asset->Revision = 3;
	Asset->ResultLimit = 1;
	Asset->Inputs = {
		{91, TEXT("Lookouts"), ENexusSpatialProgramInputKind::PointSet},
		{92, TEXT("Ground"), ENexusSpatialProgramInputKind::Point},
		{93, TEXT("Threshold"), ENexusSpatialProgramInputKind::Scalar}
	};
	FNexusSpatialProgramBranch& Primary = Asset->Branches.AddDefaulted_GetRef();
	Primary.Label = TEXT("Primary");
	AddLegacyStage(Primary, 11, EKind::GeneratePointSet, 91);
	AddLegacyStage(Primary, 12, EKind::MeasureHeight, 92, 7);
	AddLegacyStage(Primary, 13, EKind::MeasureDistance, 92, 2);
	AddLegacyStage(Primary, 14, EKind::BeginAll);
	FNexusSpatialProgramStage& Range = AddLegacyStage(Primary, 15, EKind::FilterRange, 0, 7);
	Range.Minimum = 100.0;
	Range.Maximum = 200.0;
	Range.ParameterInputId = 93;
	AddLegacyStage(Primary, 16, EKind::BeginAny);
	AddLegacyStage(Primary, 17, EKind::FilterRange, 0, 2).Maximum = 100.0;
	AddLegacyStage(Primary, 18, EKind::BeginNot);
	AddLegacyStage(Primary, 19, EKind::FilterRange, 0, 7).Maximum = 1.0;
	AddLegacyStage(Primary, 20, EKind::EndGroup);
	AddLegacyStage(Primary, 21, EKind::EndGroup);
	AddLegacyStage(Primary, 22, EKind::EndGroup);
	AddLegacyStage(Primary, 23, EKind::Score, 0, 7).Maximum = 10.0;

	FNexusSpatialProgramBranch& Fallback = Asset->Branches.AddDefaulted_GetRef();
	Fallback.Label = TEXT("Fallback");
	AddLegacyStage(Fallback, 31, EKind::GeneratePointSet, 91);
	AddLegacyStage(Fallback, 32, EKind::MeasureHeight, 92, 11);
	AddLegacyStage(Fallback, 33, EKind::Score, 0, 11).Maximum = 10.0;

	FNexusSpatialProgramTestCase& Fixture = Asset->TestCases.AddDefaulted_GetRef();
	Fixture.Label = TEXT("Fallback selects highest point");
	FNexusSpatialProgramTestInput& Points = Fixture.Inputs.AddDefaulted_GetRef();
	Points.InputId = 91;
	Points.Kind = ENexusSpatialProgramInputKind::PointSet;
	Points.Points = {FVector(3.0, 0.0, 3.0), FVector(6.0, 0.0, 7.0)};
	Fixture.ExpectedWinner = Points.Points.Last();
	Fixture.bCheckWinner = true;
	Fixture.Inputs.AddDefaulted_GetRef().InputId = 92;
	FNexusSpatialProgramTestInput& Scalar = Fixture.Inputs.AddDefaulted_GetRef();
	Scalar.InputId = 93;
	Scalar.Kind = ENexusSpatialProgramInputKind::Scalar;
	Scalar.Scalar = 1.0;
	return Asset;
}

FGuid StageGuid(const FNexusSpatialQueryGraph& Graph, int64 StageId)
{
	const FNexusSpatialGraphNode* Node = Graph.Nodes.FindByPredicate([StageId](const FNexusSpatialGraphNode& Candidate)
	{
		return Candidate.Kind == ENexusSpatialGraphNodeKind::Stage && Candidate.Stage.Id == StageId;
	});
	return Node ? Node->Id : FGuid{};
}

bool EqualBytes(const FSpatialProgramLease& A, const FSpatialProgramLease& B)
{
	return A && B && std::ranges::equal(A->GetBytes(), B->GetBytes());
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialGraphMigrationTest, "NexusAI.Spatial.Program.Graph.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialGraphMigrationTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram* Asset = MakeLegacyProgram();
	const TArray<FNexusSpatialProgramBranch> Legacy = Asset->Branches;
	if (!TestTrue(TEXT("Legacy query cooks"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialProgramLease Original = Asset->AcquireRevision();
	FText Error;
	if (!TestTrue(TEXT("Legacy query migrates"), Asset->EnsureAuthoringGraph(Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestEqual(TEXT("Graph authoring version"), Asset->AuthoringGraph.Version, FNexusSpatialQueryGraph::CurrentVersion);
	TestTrue(TEXT("Graph is authoritative after migration"), Asset->Branches.IsEmpty());
	if (!TestFalse(TEXT("Migrated graph contains nodes"), Asset->AuthoringGraph.Nodes.IsEmpty()))
	{
		return false;
	}
	const FGuid InitialRoot = Asset->AuthoringGraph.Nodes[0].Id;
	TestTrue(TEXT("Repeated migration is idempotent"), Asset->EnsureAuthoringGraph(Error) &&
		!Asset->AuthoringGraph.Nodes.IsEmpty() && Asset->AuthoringGraph.Nodes[0].Id == InitialRoot);
	TArray<FNexusSpatialProgramBranch> Lowered;
	TArray<FSpatialGraphIssue> Issues;
	if (!TestTrue(TEXT("Graph lowers to portable stages"), CompileSpatialGraphAuthoring(*Asset, Lowered, Issues)))
	{
		return false;
	}
	if (!TestEqual(TEXT("Fallback branch count preserved"), Lowered.Num(), Legacy.Num()))
	{
		return false;
	}
	for (int32 BranchIndex = 0; BranchIndex < Legacy.Num(); ++BranchIndex)
	{
		const auto& Before = Legacy[BranchIndex];
		const auto& After = Lowered[BranchIndex];
		TestEqual(TEXT("Branch label preserved"), After.Label, Before.Label);
		if (!TestEqual(TEXT("Stage count preserved"), After.Stages.Num(), Before.Stages.Num()))
		{
			return false;
		}
		for (int32 StageIndex = 0; StageIndex < Before.Stages.Num(); ++StageIndex)
		{
			TestEqual(TEXT("Stable stage identity preserved"), After.Stages[StageIndex].Id, Before.Stages[StageIndex].Id);
			TestEqual(TEXT("Stage order preserved"), static_cast<int32>(After.Stages[StageIndex].Kind),
				static_cast<int32>(Before.Stages[StageIndex].Kind));
		}
	}
	TestEqual(TEXT("Explicit primary metric slot retained"), Lowered[0].Stages[1].MetricSlot, 7);
	TestEqual(TEXT("Explicit fallback metric slot retained"), Lowered[1].Stages[1].MetricSlot, 11);

	// Storage iteration order and visual layout cannot affect query semantics.
	Asset->AuthoringGraph.Nodes[0].Position = FIntPoint(817, -42);
	const FGuid MovedNode = Asset->AuthoringGraph.Nodes[0].Id;
	Algo::Reverse(Asset->AuthoringGraph.Nodes);
	Algo::Reverse(Asset->AuthoringGraph.Links);
	TestTrue(TEXT("Reordered graph cooks"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready);
	TestTrue(TEXT("Migrated nested predicates and fallback preserve identical bytes"), EqualBytes(Original, Asset->AcquireRevision()));
	FString Report;
	const bool bFixturePassed = Asset->RunTestCase(0, Report);
	TestTrue(Report, bFixturePassed);

	TArray<uint8> Archive;
	FObjectWriter Writer(Asset, Archive);
	UNexusSpatialQueryProgram* Loaded = NewObject<UNexusSpatialQueryProgram>();
	FObjectReader Reader(Loaded, Archive);
	TestTrue(TEXT("Graph archives without errors"), !Writer.IsError() && !Reader.IsError());
	UNexusSpatialQueryProgram* Copy = DuplicateObject(Asset, GetTransientPackage());
	for (UNexusSpatialQueryProgram* RoundTrip : {Loaded, Copy})
	{
		TestEqual(TEXT("Graph version survives serialization"), RoundTrip->AuthoringGraph.Version, Asset->AuthoringGraph.Version);
		TestEqual(TEXT("Graph layout version survives serialization"), RoundTrip->AuthoringGraph.LayoutVersion, Asset->AuthoringGraph.LayoutVersion);
		TestEqual(TEXT("Graph node count survives serialization"), RoundTrip->AuthoringGraph.Nodes.Num(), Asset->AuthoringGraph.Nodes.Num());
		TestEqual(TEXT("Graph edge count survives serialization"), RoundTrip->AuthoringGraph.Links.Num(), Asset->AuthoringGraph.Links.Num());
		const FNexusSpatialGraphNode* Node = RoundTrip->AuthoringGraph.Nodes.FindByPredicate([MovedNode](const auto& Entry)
		{
			return Entry.Id == MovedNode;
		});
		TestTrue(TEXT("Stable node GUID and layout survive serialization"), Node && Node->Position == FIntPoint(817, -42));
		TestTrue(TEXT("Portable cooked bytes survive serialization"), EqualBytes(Original, RoundTrip->AcquireRevision()));
		TestTrue(TEXT("Serialized graph recooks"), RoundTrip->RecookAuthoring().Status == ESpatialStatus::Ready);
		TestTrue(TEXT("Serialized edges preserve byte parity"), EqualBytes(Original, RoundTrip->AcquireRevision()));
	}
	const FProperty* GraphProperty = FindFProperty<FProperty>(UNexusSpatialQueryProgram::StaticClass(),
		GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph));
	TestTrue(TEXT("Graph authoring property is editor-only"), GraphProperty && GraphProperty->HasAnyPropertyFlags(CPF_EditorOnly));
	UNexusSpatialQueryProgram* InvalidLegacy = MakeLegacyProgram();
	if (TestTrue(TEXT("Baseline legacy asset cooks"), InvalidLegacy->RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		const FSpatialProgramLease Previous = InvalidLegacy->AcquireRevision();
		InvalidLegacy->Branches[0].Stages[2].MetricSlot = InvalidLegacy->Branches[0].Stages[1].MetricSlot;
		TestFalse(TEXT("Legacy duplicate metric slot prevents migration"), InvalidLegacy->EnsureAuthoringGraph(Error));
		TestTrue(TEXT("Failed migration preserves legacy authoring and active lease"),
			InvalidLegacy->AuthoringGraph.Version == 0 && InvalidLegacy->AuthoringGraph.Nodes.IsEmpty() &&
			InvalidLegacy->Branches.Num() == Legacy.Num() && InvalidLegacy->Branches[0].Stages.Num() == Legacy[0].Stages.Num() &&
			InvalidLegacy->AcquireRevision().get() == Previous.get());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialGraphNamedVariablesTest, "NexusAI.Spatial.Program.Graph.NamedVariables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialGraphNamedVariablesTest::RunTest(const FString&)
{
	using EMode = ENexusSpatialScalarBindingMode;
	UNexusSpatialQueryProgram* Asset = MakeLegacyProgram();
	// Two identical default aliases exercise deterministic collision suffixes within a branch.
	Asset->Branches[0].Stages[2].Kind = EKind::MeasureHeight;
	FText Error;
	if (!TestTrue(TEXT("Baseline legacy program cooks and migrates"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready &&
		Asset->EnsureAuthoringGraph(Error)))
	{
		return false;
	}
	const FSpatialProgramLease Original = Asset->AcquireRevision();
	const FGuid HeightId = StageGuid(Asset->AuthoringGraph, 12);
	const FGuid SecondHeightId = StageGuid(Asset->AuthoringGraph, 13);
	const FGuid ParameterId = StageGuid(Asset->AuthoringGraph, 15);
	const auto FindNode = [Asset](FGuid Id)
	{
		return Asset->AuthoringGraph.Nodes.FindByPredicate([Id](const auto& Node) { return Node.Id == Id; });
	};
	if (!TestTrue(TEXT("Measurement and parameter nodes exist"), FindNode(HeightId) && FindNode(SecondHeightId) && FindNode(ParameterId)))
	{
		return false;
	}
	const FName HeightName = FindNode(HeightId)->OutputName;
	const FName SecondHeightName = FindNode(SecondHeightId)->OutputName;
	TestTrue(TEXT("Legacy measurements have unique branch-local aliases"),
		!HeightName.IsNone() && !SecondHeightName.IsNone() && HeightName != SecondHeightName);
	TestTrue(TEXT("Legacy nonzero scalar base plus a binding is migrated"),
		FindNode(ParameterId)->ScalarMode == EMode::ConstantPlusInput);
	// Emulate the version-one graph fields missing from an older serialized asset.
	for (FNexusSpatialGraphNode& Node : Asset->AuthoringGraph.Nodes)
	{
		Node.OutputName = NAME_None;
		Node.ScalarMode = EMode::Legacy;
	}
	Algo::Reverse(Asset->AuthoringGraph.Nodes);
	Algo::Reverse(Asset->AuthoringGraph.Links);
	if (!TestTrue(TEXT("Existing version-one graphs receive metadata"), Asset->EnsureAuthoringGraph(Error)))
	{
		return false;
	}
	TestTrue(TEXT("Migration gives deterministic aliases and binding mode despite storage order"),
		FindNode(HeightId)->OutputName == HeightName && FindNode(SecondHeightId)->OutputName == SecondHeightName &&
		FindNode(ParameterId)->ScalarMode == EMode::ConstantPlusInput);
	FindNode(HeightId)->OutputName = TEXT("HeightAboveGround");
	Asset->Inputs[1].Label = TEXT("ReferencePoint");
	TestTrue(TEXT("Renaming an input and a variable preserves the authored binding identity and cooked bytes"),
		Asset->RecookAuthoring().Status == ESpatialStatus::Ready && EqualBytes(Original, Asset->AcquireRevision()));

	FNexusSpatialGraphNode* Parameter = FindNode(ParameterId);
	Parameter->Stage.Minimum = 0.0;
	Parameter->ScalarMode = EMode::ConstantPlusInput;
	if (!TestTrue(TEXT("A zero constant plus a scalar input is explicit and valid"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialProgramLease ZeroBase = Asset->AcquireRevision();
	Parameter->ScalarMode = EMode::Legacy;
	if (!TestTrue(TEXT("Legacy scalar link with a zero base migrates to input-only mode"), Asset->EnsureAuthoringGraph(Error)))
	{
		return false;
	}
	Parameter = FindNode(ParameterId);
	TestTrue(TEXT("Input-only has the same cooked semantics as zero constant plus input"), Parameter &&
		Parameter->ScalarMode == EMode::Input && Asset->RecookAuthoring().Status == ESpatialStatus::Ready &&
		EqualBytes(ZeroBase, Asset->AcquireRevision()));
	if (!Parameter)
	{
		return false;
	}
	const FSpatialProgramLease Committed = Asset->AcquireRevision();
	Asset->AuthoringGraph.Links.RemoveAll([ParameterId](const auto& Link)
	{
		return Link.To == ParameterId && Link.ToPin == EPin::ScalarIn;
	});
	TestFalse(TEXT("Input-only mode requires a scalar binding"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready);
	TestTrue(TEXT("Missing required binding preserves published revision"), Asset->AcquireRevision().get() == Committed.get());
	Parameter->ScalarMode = EMode::Constant;
	TestTrue(TEXT("Explicit constant does not require the scalar input"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready);

	TArray<uint8> Archive;
	FObjectWriter Writer(Asset, Archive);
	UNexusSpatialQueryProgram* Loaded = NewObject<UNexusSpatialQueryProgram>();
	FObjectReader Reader(Loaded, Archive);
	TestTrue(TEXT("Named output and scalar mode survive asset serialization"),
		!Writer.IsError() && !Reader.IsError() &&
		FNexusSpatialQueryGraph::StaticStruct()->CompareScriptStruct(&Asset->AuthoringGraph, &Loaded->AuthoringGraph, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialGraphVerticalLayoutTest, "NexusAI.Spatial.Program.Graph.VerticalLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialGraphVerticalLayoutTest::RunTest(const FString&)
{
	using ENode = ENexusSpatialGraphNodeKind;
	UNexusSpatialQueryProgram* Asset = MakeLegacyProgram();
	FText Error;
	if (!TestTrue(TEXT("Legacy query cooks and migrates"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready &&
		Asset->EnsureAuthoringGraph(Error)))
	{
		return false;
	}
	const FSpatialProgramLease Original = Asset->AcquireRevision();
	FNexusSpatialQueryGraph& Graph = Asset->AuthoringGraph;
	TestEqual(TEXT("Legacy migration generates the current vertical layout"), Graph.LayoutVersion, FNexusSpatialQueryGraph::CurrentLayoutVersion);
	const FNexusSpatialGraphNode* Primary = Graph.Nodes.FindByPredicate([](const auto& Node)
	{
		return Node.Kind == ENode::Branch && Node.Label == TEXT("Primary");
	});
	const FNexusSpatialGraphNode* Fallback = Graph.Nodes.FindByPredicate([](const auto& Node)
	{
		return Node.Kind == ENode::Branch && Node.Label == TEXT("Fallback");
	});
	const FNexusSpatialGraphNode* Root = Graph.Nodes.FindByPredicate([](const auto& Node) { return Node.Kind == ENode::Root; });
	if (!TestTrue(TEXT("Graph contains root and both ordered branches"), Root && Primary && Fallback))
	{
		return false;
	}
	TestTrue(TEXT("Root is centered above the ordered alternatives"), Root->Position.Y < Primary->Position.Y &&
		Primary->Position.Y == Fallback->Position.Y && Primary->Position.X < Fallback->Position.X &&
		Root->Position.X == (Primary->Position.X + Fallback->Position.X) / 2);
	const auto FindNode = [&Graph](FGuid Id)
	{
		return Graph.Nodes.FindByPredicate([Id](const auto& Node) { return Node.Id == Id; });
	};
	for (const FNexusSpatialGraphLink& Link : Graph.Links)
	{
		const auto* From = FindNode(Link.From);
		const auto* To = FindNode(Link.To);
		if (!TestTrue(TEXT("Every layout link retains its endpoints"), From && To))
		{
			return false;
		}
		if (Link.FromPin == EPin::FlowOut)
		{
			TestTrue(TEXT("Candidate flow stays in the same column and progresses downward"), From->Position.X == To->Position.X &&
				From->Position.Y < To->Position.Y);
		}
		else if (Link.ToPin == EPin::PredicateIn)
		{
			TestTrue(TEXT("Group predicate is indented to the right of its parent"), From->Position.X > To->Position.X);
		}
	}
	const auto* FirstPredicate = FindNode(StageGuid(Graph, 15));
	const auto* SecondPredicate = FindNode(StageGuid(Graph, 16));
	if (!TestTrue(TEXT("Ordered predicate nodes exist"), FirstPredicate && SecondPredicate))
	{
		return false;
	}
	TestTrue(TEXT("Sibling predicates are stacked in authoring order"), FirstPredicate->Position.X == SecondPredicate->Position.X &&
		FirstPredicate->Position.Y < SecondPredicate->Position.Y);
	const int32 OriginalLinkCount = Graph.Links.Num();
	FNexusSpatialGraphNode& Comment = Graph.Nodes.AddDefaulted_GetRef();
	Comment.Id = FGuid::NewGuid();
	Comment.Kind = ENode::Comment;
	Comment.Position = FIntPoint(170, -720);
	const FGuid CommentId = Comment.Id;
	const FIntPoint CommentPosition = Comment.Position;

	TMap<FGuid, FIntPoint> FirstLayout;
	for (const FNexusSpatialGraphNode& Node : Graph.Nodes)
	{
		FirstLayout.Add(Node.Id, Node.Position);
	}
	Algo::Reverse(Graph.Nodes);
	Algo::Reverse(Graph.Links);
	Graph.LayoutVersion = 0;
	LayoutSpatialGraphVertically(Graph);
	TestEqual(TEXT("Explicit layout marks the graph with the current layout version"), Graph.LayoutVersion, FNexusSpatialQueryGraph::CurrentLayoutVersion);
	TestEqual(TEXT("Layout preserves link count"), Graph.Links.Num(), OriginalLinkCount);
	for (const FNexusSpatialGraphNode& Node : Graph.Nodes)
	{
		const FIntPoint* Previous = FirstLayout.Find(Node.Id);
		TestTrue(TEXT("Layout is deterministic despite reordered graph storage"), Previous && *Previous == Node.Position);
	}
	const auto* MovedComment = FindNode(CommentId);
	TestTrue(TEXT("Automatic layout preserves authored comment placement"), MovedComment && MovedComment->Position == CommentPosition);
	TestTrue(TEXT("Vertical layout leaves cooked bytes identical"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready &&
		EqualBytes(Original, Asset->AcquireRevision()));

	FNexusSpatialQueryGraph InvalidDraft = Graph;
	InvalidDraft.LayoutVersion = 0;
	FNexusSpatialGraphNode& Orphan = InvalidDraft.Nodes.AddDefaulted_GetRef();
	Orphan.Id = FGuid::NewGuid();
	Orphan.Kind = ENode::Stage;
	const FGuid OrphanId = Orphan.Id;
	InvalidDraft.Links.Add({OrphanId, EPin::FlowOut, OrphanId, EPin::FlowIn, 0});
	LayoutSpatialGraphVertically(InvalidDraft);
	TestTrue(TEXT("Layout preserves malformed draft nodes and cyclic links for repair"), InvalidDraft.Nodes.Num() == Graph.Nodes.Num() + 1 &&
		InvalidDraft.Links.Num() == Graph.Links.Num() + 1 && InvalidDraft.LayoutVersion == FNexusSpatialQueryGraph::CurrentLayoutVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialGraphValidationTest, "NexusAI.Spatial.Program.Graph.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialGraphValidationTest::RunTest(const FString&)
{
	UNexusSpatialQueryProgram* Asset = MakeLegacyProgram();
	FText Error;
	if (!TestTrue(TEXT("Baseline graph cooks"), Asset->EnsureAuthoringGraph(Error) &&
		Asset->RecookAuthoring().Status == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialProgramLease Original = Asset->AcquireRevision();
	const FNexusSpatialQueryGraph Valid = Asset->AuthoringGraph;
	const FGuid Generate = StageGuid(Valid, 11);
	const FGuid Measure = StageGuid(Valid, 12);
	const FGuid SecondMeasure = StageGuid(Valid, 13);
	const FGuid Score = StageGuid(Valid, 23);
	const FGuid OtherMeasure = StageGuid(Valid, 32);
	const FNexusSpatialGraphNode* Scalar = Valid.Nodes.FindByPredicate([](const auto& Node)
	{
		return Node.Kind == ENexusSpatialGraphNodeKind::Context && Node.InputId == 93;
	});
	if (!TestTrue(TEXT("Migration created required stage and context nodes"),
		Generate.IsValid() && Measure.IsValid() && SecondMeasure.IsValid() && Score.IsValid() && OtherMeasure.IsValid() && Scalar))
	{
		return false;
	}

	const auto Reject = [&](const TCHAR* Case)
	{
		TArray<FNexusSpatialProgramBranch> Lowered;
		Lowered.AddDefaulted_GetRef().Label = TEXT("Previous output");
		TArray<FSpatialGraphIssue> Issues;
		TestFalse(FString::Printf(TEXT("%s rejected by graph compiler"), Case), CompileSpatialGraphAuthoring(*Asset, Lowered, Issues));
		TestTrue(FString::Printf(TEXT("%s produces a graph diagnostic"), Case), !Issues.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s leaves caller output untouched"), Case), Lowered.Num() == 1 && Lowered[0].Label == FName(TEXT("Previous output")));
		FSpatialProgramLease Candidate = Original;
		TestTrue(FString::Printf(TEXT("%s cannot replace output lease"), Case),
			Asset->CookAuthoring(Candidate).Status != ESpatialStatus::Ready && Candidate.get() == Original.get());
		TestTrue(FString::Printf(TEXT("%s preserves published lease"), Case),
			Asset->RecookAuthoring().Status != ESpatialStatus::Ready && Asset->AcquireRevision().get() == Original.get());
		Asset->AuthoringGraph = Valid;
	};

	Asset->AuthoringGraph.Links.RemoveAll([Generate](const auto& Link)
	{
		return Link.To == Generate && Link.ToPin == EPin::ContextIn;
	});
	const FNexusSpatialGraphLink WrongType{Scalar->Id, EPin::ContextOut, Generate, EPin::ContextIn};
	TestFalse(TEXT("Schema rejects scalar-to-point-set connection"), CanConnectSpatialGraphPins(*Asset, WrongType, Error));
	Asset->AuthoringGraph.Links.Add(WrongType);
	Reject(TEXT("Incompatible pin types"));

	Asset->AuthoringGraph.Links.RemoveAll([Measure, SecondMeasure](const auto& Link)
	{
		return (Link.To == Measure && Link.ToPin == EPin::FlowIn) || (Link.From == SecondMeasure && Link.FromPin == EPin::FlowOut);
	});
	const FNexusSpatialGraphLink Cycle{SecondMeasure, EPin::FlowOut, Measure, EPin::FlowIn};
	TestFalse(TEXT("Schema rejects cycle"), CanConnectSpatialGraphPins(*Asset, Cycle, Error));
	Asset->AuthoringGraph.Links.Add(Cycle);
	Reject(TEXT("Candidate cycle"));

	Asset->AuthoringGraph.Links.RemoveAll([Score](const auto& Link)
	{
		return Link.To == Score && Link.ToPin == EPin::MetricIn;
	});
	const FNexusSpatialGraphLink CrossBranch{OtherMeasure, EPin::MetricOut, Score, EPin::MetricIn};
	TestFalse(TEXT("Schema rejects cross-branch measurement"), CanConnectSpatialGraphPins(*Asset, CrossBranch, Error));
	Asset->AuthoringGraph.Links.Add(CrossBranch);
	Reject(TEXT("Cross-branch measurement"));

	const FNexusSpatialGraphLink DuplicateWriter{SecondMeasure, EPin::MetricOut, Score, EPin::MetricIn};
	TestFalse(TEXT("Schema rejects second measurement writer"), CanConnectSpatialGraphPins(*Asset, DuplicateWriter, Error));
	Asset->AuthoringGraph.Links.Add(DuplicateWriter);
	Reject(TEXT("Multiple metric writers"));

	FNexusSpatialGraphNode& Disconnected = Asset->AuthoringGraph.Nodes.AddDefaulted_GetRef();
	Disconnected.Id = FGuid::NewGuid();
	Disconnected.Stage.Id = 999;
	Disconnected.Stage.Kind = EKind::Deduplicate;
	Reject(TEXT("Unconnected stage"));
	TestTrue(TEXT("Restoring a valid graph recooks"), Asset->RecookAuthoring().Status == ESpatialStatus::Ready);
	TestTrue(TEXT("Restored graph retains original bytes"), EqualBytes(Original, Asset->AcquireRevision()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialGraphRegistryTest, "NexusAI.Spatial.Program.Graph.Registry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialGraphRegistryTest::RunTest(const FString&)
{
	using namespace Editor;
	FSpatialGraphNodeDescriptor Descriptor;
	Descriptor.Key = TEXT("NexusAutomation_CustomMeasurement");
	Descriptor.Label = FText::FromString(TEXT("Custom measurement"));
	Descriptor.Category = FText::FromString(TEXT("Measurements"));
	Descriptor.Defaults.Kind = EKind::MeasureCustom;
	Descriptor.Defaults.ExtensionId = 124;
	Descriptor.Defaults.ExtensionVersion = 3;
	if (!TestTrue(TEXT("Registered measurement template accepted"), FSpatialGraphNodeRegistry::Register(Descriptor)))
	{
		return false;
	}
	TestFalse(TEXT("Duplicate keys rejected"), FSpatialGraphNodeRegistry::Register(Descriptor));
	const TArray<FSpatialGraphNodeDescriptor> Registered = FSpatialGraphNodeRegistry::GetRegistered();
	const FSpatialGraphNodeDescriptor* Entry = Registered.FindByPredicate([&Descriptor](const auto& Candidate)
	{
		return Candidate.Key == Descriptor.Key;
	});
	TestTrue(TEXT("Template preserves provider identity and version"),
		Entry && Entry->Defaults.Kind == EKind::MeasureCustom && Entry->Defaults.ExtensionId == 124 &&
		Entry->Defaults.ExtensionVersion == 3);
	FSpatialGraphNodeRegistry::Unregister(Descriptor.Key);
	TestFalse(TEXT("Unregistration removes template"), FSpatialGraphNodeRegistry::GetRegistered().ContainsByPredicate([&Descriptor](const auto& Candidate)
	{
		return Candidate.Key == Descriptor.Key;
	}));
	return true;
}
}
#endif
