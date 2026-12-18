#include "Spatial/SSpatialNativeGraph.h"

#include "EdGraph/EdGraphPin.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "HAL/PlatformApplicationMisc.h"
#include "JsonObjectConverter.h"
#include "Logging/TokenizedMessage.h"
#include "ScopedTransaction.h"
#include "Spatial/NexusSpatialEdGraph.h"
#include "Spatial/SpatialProgramEditorModel.h"

#define LOCTEXT_NAMESPACE "SpatialNativeGraph"

namespace Nexus::Spatial::Editor
{
namespace
{
constexpr TCHAR ClipboardPrefix[] = TEXT("NexusSpatialGraph:1\n");

const FNexusSpatialGraphLink* FindOutputLink(const FNexusSpatialQueryGraph& Graph, FGuid From, ENexusSpatialGraphPin Pin)
{
	return Graph.Links.FindByPredicate([From, Pin](const FNexusSpatialGraphLink& Link)
	{
		return Link.From == From && Link.FromPin == Pin;
	});
}

const FNexusSpatialGraphNode* FindRecord(const FNexusSpatialQueryGraph& Graph, FGuid Id)
{
	return Graph.Nodes.FindByPredicate([Id](const FNexusSpatialGraphNode& Node) { return Node.Id == Id; });
}
}

void SSpatialNativeGraph::Construct(const FArguments& InArgs)
{
	NodeSelected = InArgs._OnNodeSelected;
	Graph.Reset(NewObject<UNexusSpatialEdGraph>(GetTransientPackage(), NAME_None, RF_Transient));
	Graph->Asset = InArgs._Asset;
	Graph->Schema = UNexusSpatialEdGraphSchema::StaticClass();
	Graph->OnAuthoringChanged = InArgs._OnGraphChanged;
	Graph->RebuildProjection();

	const TSharedRef<FUICommandList> Commands = MakeShared<FUICommandList>();
	const FGenericCommands& Generic = FGenericCommands::Get();
	Commands->MapAction(Generic.Delete, FExecuteAction::CreateSP(this, &SSpatialNativeGraph::ExecuteDelete),
		FCanExecuteAction::CreateSP(this, &SSpatialNativeGraph::CanDelete));
	Commands->MapAction(Generic.Copy, FExecuteAction::CreateSP(this, &SSpatialNativeGraph::Copy),
		FCanExecuteAction::CreateSP(this, &SSpatialNativeGraph::CanCopy));
	Commands->MapAction(Generic.Cut, FExecuteAction::CreateSP(this, &SSpatialNativeGraph::Cut),
		FCanExecuteAction::CreateSP(this, &SSpatialNativeGraph::CanCopy));
	Commands->MapAction(Generic.Paste, FExecuteAction::CreateSP(this, &SSpatialNativeGraph::Paste));
	Commands->MapAction(Generic.Duplicate, FExecuteAction::CreateSP(this, &SSpatialNativeGraph::Duplicate),
		FCanExecuteAction::CreateSP(this, &SSpatialNativeGraph::CanCopy));

	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &SSpatialNativeGraph::SelectionChanged);
	ChildSlot
	[
		SAssignNew(GraphEditor, SGraphEditor)
		.GraphToEdit(Graph.Get())
		.AdditionalCommands(Commands)
		.GraphEvents(Events)
		.IsEditable(true)
		.AutoExpandActionMenu(true)
	];
}

UEdGraph* SSpatialNativeGraph::GetEdGraph() const
{
	return Graph.Get();
}

void SSpatialNativeGraph::RefreshFromAsset()
{
	const TSet<FGuid> Selection = SelectedIds();
	if (GraphEditor)
	{
		GraphEditor->ClearSelectionSet();
	}
	Graph->RebuildProjection();
	for (FGuid Id : Selection)
	{
		if (UEdGraphNode* Node = Graph->FindNode(Id))
		{
			GraphEditor->SetNodeSelection(Node, true);
		}
	}
}

void SSpatialNativeGraph::SelectNode(FGuid Id)
{
	if (GraphEditor)
	{
		if (UEdGraphNode* Node = Graph->FindNode(Id))
		{
			GraphEditor->ClearSelectionSet();
			GraphEditor->JumpToNode(Node, false, true);
		}
		else
		{
			GraphEditor->ClearSelectionSet();
		}
	}
}

void SSpatialNativeGraph::SelectionChanged(const FGraphPanelSelectionSet& Selected)
{
	FGuid Id;
	if (Selected.Num() == 1)
	{
		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(*Selected.CreateConstIterator()))
		{
			Id = Node->NodeGuid;
		}
	}
	NodeSelected.ExecuteIfBound(Id);
}

void SSpatialNativeGraph::SetIssues(const TArray<FSpatialGraphIssue>& Issues)
{
	TMap<FGuid, FString> Messages;
	for (const FSpatialGraphIssue& Issue : Issues)
	{
		if (Issue.NodeId.IsValid())
		{
			FString& Message = Messages.FindOrAdd(Issue.NodeId);
			if (!Message.IsEmpty())
			{
				Message += TEXT("\n");
			}
			Message += Issue.Message.ToString();
		}
	}
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		const FString* Message = Messages.Find(Node->NodeGuid);
		const FString NewMessage = Message ? *Message : FString();
		if (Node->ErrorMsg != NewMessage || Node->bHasCompilerMessage != !NewMessage.IsEmpty())
		{
			Node->ErrorMsg = NewMessage;
			Node->ErrorType = EMessageSeverity::Error;
			Node->bHasCompilerMessage = !NewMessage.IsEmpty();
			Graph->NotifyNodeChanged(Node);
		}
	}
}

FVector2f SSpatialNativeGraph::NewNodePosition() const
{
	return GraphEditor ? FVector2f(GraphEditor->GetPasteLocation2f()) : FVector2f::ZeroVector;
}

void SSpatialNativeGraph::AddDefinition(FNexusSpatialGraphNode Definition)
{
	if (UEdGraphNode* Node = Graph->AddDefinition(MoveTemp(Definition), NewNodePosition()))
	{
		SelectNode(Node->NodeGuid);
	}
}

FReply SSpatialNativeGraph::AddStage(const FNexusSpatialProgramStage& Defaults)
{
	FNexusSpatialGraphNode Definition;
	Definition.Stage = Defaults;
	AddDefinition(MoveTemp(Definition));
	return FReply::Handled();
}

FReply SSpatialNativeGraph::AddBranch()
{
	UNexusSpatialQueryProgram* Asset = Graph->Asset.Get();
	if (!Asset)
	{
		return FReply::Handled();
	}
	const FNexusSpatialGraphNode* Root = Asset->AuthoringGraph.Nodes.FindByPredicate([](const FNexusSpatialGraphNode& Record)
	{
		return Record.Kind == ENexusSpatialGraphNodeKind::Root;
	});
	FGuid Tail = Root ? Root->Id : FGuid();
	TSet<FGuid> Visited;
	while (Tail.IsValid())
	{
		if (Visited.Contains(Tail))
		{
			Tail.Invalidate();
			break;
		}
		Visited.Add(Tail);
		const FNexusSpatialGraphLink* Link = FindOutputLink(Asset->AuthoringGraph, Tail, ENexusSpatialGraphPin::FallbackOut);
		if (!Link)
		{
			break;
		}
		Tail = Link->To;
	}
	const FScopedTransaction Transaction(LOCTEXT("AddBranch", "Add spatial query branch"));
	FNexusSpatialGraphNode Definition;
	Definition.Kind = ENexusSpatialGraphNodeKind::Branch;
	UEdGraphNode* Branch = nullptr;
	{
		TGuardValue<bool> Batch(Graph->bBatchEditing, true);
		Branch = Graph->AddDefinition(Definition, NewNodePosition());
		if (Branch)
		{
			Definition.Kind = ENexusSpatialGraphNodeKind::Result;
			Graph->AddDefinition(Definition, FVector2f(Branch->NodePosX + 600.f, Branch->NodePosY));
			if (UEdGraphNode* Previous = Graph->FindNode(Tail))
			{
				Graph->GetSchema()->TryCreateConnection(Previous->FindPin(TEXT("FallbackOut"), EGPD_Output),
					Branch->FindPin(TEXT("FallbackIn"), EGPD_Input));
			}
		}
	}
	if (Branch)
	{
		Graph->Changed();
		SelectNode(Branch->NodeGuid);
	}
	return FReply::Handled();
}

FReply SSpatialNativeGraph::AddContext(int64 InputId)
{
	FNexusSpatialGraphNode Definition;
	Definition.Kind = ENexusSpatialGraphNodeKind::Context;
	Definition.InputId = InputId;
	AddDefinition(MoveTemp(Definition));
	return FReply::Handled();
}

FReply SSpatialNativeGraph::AddResult()
{
	FNexusSpatialGraphNode Definition;
	Definition.Kind = ENexusSpatialGraphNodeKind::Result;
	AddDefinition(MoveTemp(Definition));
	return FReply::Handled();
}

FReply SSpatialNativeGraph::AddComment()
{
	FNexusSpatialGraphNode Definition;
	Definition.Kind = ENexusSpatialGraphNodeKind::Comment;
	Definition.Label = TEXT("Comment");
	Definition.Size = FIntPoint(340, 220);
	AddDefinition(MoveTemp(Definition));
	return FReply::Handled();
}

TSet<FGuid> SSpatialNativeGraph::SelectedIds() const
{
	TSet<FGuid> Ids;
	if (GraphEditor)
	{
		for (UObject* Object : GraphEditor->GetSelectedNodes())
		{
			if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Object))
			{
				Ids.Add(Node->NodeGuid);
			}
		}
	}
	return Ids;
}

bool SSpatialNativeGraph::CanDelete() const
{
	if (GraphEditor)
	{
		for (UObject* Object : GraphEditor->GetSelectedNodes())
		{
			if (const UEdGraphNode* Node = Cast<UEdGraphNode>(Object))
			{
				if (Node->CanUserDeleteNode())
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool SSpatialNativeGraph::CanCopy() const
{
	return CanDelete();
}

void SSpatialNativeGraph::ExecuteDelete()
{
	DeleteSelected();
}

FReply SSpatialNativeGraph::DeleteSelected()
{
	const TSet<FGuid> Selection = SelectedIds();
	if (GraphEditor)
	{
		GraphEditor->ClearSelectionSet();
	}
	Graph->DeleteNodes(Selection);
	return FReply::Handled();
}

FNexusSpatialQueryGraph SSpatialNativeGraph::CopySelected() const
{
	FNexusSpatialQueryGraph Clipboard;
	Clipboard.Version = FNexusSpatialQueryGraph::CurrentVersion;
	if (const UNexusSpatialQueryProgram* Asset = Graph->Asset.Get())
	{
		const TSet<FGuid> Selection = SelectedIds();
		TSet<FGuid> Copied;
		for (const FNexusSpatialGraphNode& Record : Asset->AuthoringGraph.Nodes)
		{
			if (Record.Kind != ENexusSpatialGraphNodeKind::Root && Selection.Contains(Record.Id))
			{
				Clipboard.Nodes.Add(Record);
				Copied.Add(Record.Id);
			}
		}
		for (const FNexusSpatialGraphLink& Link : Asset->AuthoringGraph.Links)
		{
			if (Copied.Contains(Link.From) && Copied.Contains(Link.To))
			{
				Clipboard.Links.Add(Link);
			}
		}
	}
	return Clipboard;
}

void SSpatialNativeGraph::Copy()
{
	const FNexusSpatialQueryGraph Clipboard = CopySelected();
	FString Json;
	if (!Clipboard.Nodes.IsEmpty() && FJsonObjectConverter::UStructToJsonObjectString(Clipboard, Json))
	{
		if (const UNexusSpatialQueryProgram* Asset = Graph->Asset.Get())
		{
			FPlatformApplicationMisc::ClipboardCopy(*(FString(ClipboardPrefix) + Asset->GetPathName() + TEXT("\n") + Json));
		}
	}
}

void SSpatialNativeGraph::Cut()
{
	Copy();
	DeleteSelected();
}

void SSpatialNativeGraph::Paste()
{
	FString Json;
	FPlatformApplicationMisc::ClipboardPaste(Json);
	if (Json.Len() > 2 * 1024 * 1024 || !Json.RemoveFromStart(ClipboardPrefix))
	{
		return;
	}
	FString SourceAsset;
	FString GraphJson;
	if (!Json.Split(TEXT("\n"), &SourceAsset, &GraphJson))
	{
		return;
	}
	FNexusSpatialQueryGraph Clipboard;
	const UNexusSpatialQueryProgram* Asset = Graph->Asset.Get();
	if (!Asset || !FJsonObjectConverter::JsonObjectStringToUStruct(GraphJson, &Clipboard))
	{
		return;
	}
	if (SourceAsset != Asset->GetPathName() && Clipboard.Nodes.ContainsByPredicate([](const FNexusSpatialGraphNode& Node)
	{
		return Node.Kind == ENexusSpatialGraphNodeKind::Context;
	}))
	{
		return;
	}
	PasteGraph(Clipboard);
}

void SSpatialNativeGraph::Duplicate()
{
	PasteGraph(CopySelected());
}

void SSpatialNativeGraph::PasteGraph(const FNexusSpatialQueryGraph& Clipboard)
{
	UNexusSpatialQueryProgram* Asset = Graph->Asset.Get();
	if (!Asset || Clipboard.Version != FNexusSpatialQueryGraph::CurrentVersion || Clipboard.Nodes.IsEmpty()
		|| Clipboard.Nodes.Num() > 512 || Clipboard.Links.Num() > 4096)
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("PasteNodes", "Paste spatial graph nodes"));
	const FVector2f Origin = NewNodePosition();
	const FIntPoint Offset = Clipboard.Nodes[0].Position;
	TMap<FGuid, FGuid> Remapped;
	GraphEditor->ClearSelectionSet();
	{
		TGuardValue<bool> Batch(Graph->bBatchEditing, true);
		for (FNexusSpatialGraphNode Definition : Clipboard.Nodes)
		{
			const FGuid OldId = Definition.Id;
			if (Remapped.Contains(OldId) || !OldId.IsValid())
			{
				continue;
			}
			const FVector2f Location = Origin + FVector2f(static_cast<float>(static_cast<int64>(Definition.Position.X) - Offset.X),
				static_cast<float>(static_cast<int64>(Definition.Position.Y) - Offset.Y));
			if (UEdGraphNode* Node = Graph->AddDefinition(Definition, Location))
			{
				Remapped.Add(OldId, Node->NodeGuid);
			}
		}
		TArray<FNexusSpatialGraphLink> OrderedLinks = Clipboard.Links;
		OrderedLinks.StableSort([](const FNexusSpatialGraphLink& A, const FNexusSpatialGraphLink& B) { return A.Order < B.Order; });
		for (const FNexusSpatialGraphLink& Link : OrderedLinks)
		{
			const FGuid* From = Remapped.Find(Link.From);
			const FGuid* To = Remapped.Find(Link.To);
			if (!From || !To)
			{
				continue;
			}
			UEdGraphNode* FromNode = Graph->FindNode(*From);
			UEdGraphNode* ToNode = Graph->FindNode(*To);
			const UEnum* Enum = StaticEnum<ENexusSpatialGraphPin>();
			if (FromNode && ToNode)
			{
				Graph->GetSchema()->TryCreateConnection(
					FromNode->FindPin(FName(*Enum->GetNameStringByValue(static_cast<int64>(Link.FromPin))), EGPD_Output),
					ToNode->FindPin(FName(*Enum->GetNameStringByValue(static_cast<int64>(Link.ToPin))), EGPD_Input));
			}
		}
	}
	if (!Remapped.IsEmpty())
	{
		Graph->Changed();
		for (const TPair<FGuid, FGuid>& Item : Remapped)
		{
			if (UEdGraphNode* Node = Graph->FindNode(Item.Value))
			{
				GraphEditor->SetNodeSelection(Node, true);
			}
		}
	}
}

FReply SSpatialNativeGraph::AutoLayout()
{
	UNexusSpatialQueryProgram* Asset = Graph->Asset.Get();
	if (!Asset)
	{
		return FReply::Handled();
	}
	const FScopedTransaction Transaction(LOCTEXT("AutoLayout", "Auto-layout spatial graph"));
	Asset->Modify();
	FNexusSpatialQueryGraph& Model = Asset->AuthoringGraph;
	TSet<FGuid> Placed;
	auto Place = [&Model, &Placed](FGuid Id, FIntPoint Position)
	{
		if (FNexusSpatialGraphNode* Node = Model.Nodes.FindByPredicate([Id](const FNexusSpatialGraphNode& Item) { return Item.Id == Id; }))
		{
			Node->Position = Position;
			Placed.Add(Id);
		}
	};
	const FNexusSpatialGraphNode* Root = Model.Nodes.FindByPredicate([](const FNexusSpatialGraphNode& Item)
	{
		return Item.Kind == ENexusSpatialGraphNodeKind::Root;
	});
	int32 Row = 0;
	if (Root)
	{
		FGuid Branch = Root->Id;
		Place(Branch, FIntPoint(0, 0));
		while (const FNexusSpatialGraphLink* Fallback = FindOutputLink(Model, Branch, ENexusSpatialGraphPin::FallbackOut))
		{
			Branch = Fallback->To;
			if (Placed.Contains(Branch) || !FindRecord(Model, Branch))
			{
				break;
			}
			Place(Branch, FIntPoint(320, Row));
			FGuid Stage = Branch;
			int32 Column = 640;
			while (const FNexusSpatialGraphLink* Link = FindOutputLink(Model, Stage, ENexusSpatialGraphPin::FlowOut))
			{
				Stage = Link->To;
				if (Placed.Contains(Stage) || !FindRecord(Model, Stage))
				{
					break;
				}
				Place(Stage, FIntPoint(Column, Row));
				Column += 320;
			}
			Row += 300;
		}
	}
	int32 UnplacedColumn = 0;
	for (FNexusSpatialGraphNode& Record : Model.Nodes)
	{
		if (!Placed.Contains(Record.Id) && Record.Kind != ENexusSpatialGraphNodeKind::Comment)
		{
			Record.Position = FIntPoint(UnplacedColumn * 320, Record.Kind == ENexusSpatialGraphNodeKind::Context ? -300 : Row);
			++UnplacedColumn;
		}
	}
	Asset->MarkPackageDirty();
	Graph->CopyLayoutFromAsset();
	return FReply::Handled();
}
}
#undef LOCTEXT_NAMESPACE
