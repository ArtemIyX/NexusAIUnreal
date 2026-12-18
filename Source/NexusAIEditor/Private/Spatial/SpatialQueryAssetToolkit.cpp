#include "SpatialQueryAssetToolkit.h"
#include "Spatial/SpatialEditorTestSupport.h"
#include "SSpatialQueryEditor.h"
#include "SSpatialProgramEditor.h"
#include "SpatialEditorWidgets.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Misc/TransactionObjectEvent.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Docking/SDockTab.h"

namespace Nexus::Spatial::Editor
{
const FName FSpatialQueryAssetToolkit::WorkspaceTab(TEXT("NexusSpatial.Workspace"));

FSpatialQueryAssetToolkit::~FSpatialQueryAssetToolkit()
{
	if (bRegisteredForUndo && GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

bool FSpatialQueryAssetToolkit::CanOpen()
{
	return IsInGameThread() && !IsRunningCommandlet() && FApp::CanEverRender() && GEditor && FSlateApplication::IsInitialized();
}

bool FSpatialQueryAssetToolkit::Open(UObject& InAsset)
{
	if (!CanOpen() || !IsValid(&InAsset) || (!InAsset.IsA<UNexusSpatialQuery>() && !InAsset.IsA<UNexusSpatialQueryProgram>()))
	{
		return false;
	}
	UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!Editors)
	{
		return false;
	}
	if (IAssetEditorInstance* Existing = Editors->FindEditorForAsset(&InAsset, false))
	{
		Existing->FocusWindow(&InAsset);
		return true;
	}
	const TSharedRef<FSpatialQueryAssetToolkit> Toolkit = MakeShared<FSpatialQueryAssetToolkit>();
	Toolkit->Initialize(InAsset);
	return true;
}

void FSpatialQueryAssetToolkit::Initialize(UObject& InAsset)
{
	Asset = &InAsset;
	InAsset.SetFlags(RF_Transactional);
	bProgram = InAsset.IsA<UNexusSpatialQueryProgram>();
	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout(
		bProgram ? TEXT("NexusSpatialProgramEditor_v1") : TEXT("NexusSpatialQueryEditor_v1"))
		->AddArea(FTabManager::NewPrimaryArea()->Split(FTabManager::NewStack()->AddTab(WorkspaceTab, ETabState::OpenedTab)));
	InitAssetEditor(EToolkitMode::Standalone, {}, GetToolkitFName(), Layout, true, false, &InAsset);
	GEditor->RegisterForUndo(this);
	bRegisteredForUndo = true;
}

FName FSpatialQueryAssetToolkit::GetToolkitFName() const
{
	return bProgram ? FName(TEXT("NexusSpatialProgramEditor")) : FName(TEXT("NexusSpatialQueryEditor"));
}

FText FSpatialQueryAssetToolkit::GetBaseToolkitName() const
{
	return bProgram ? Text(TEXT("Custom Spatial Query")) : Text(TEXT("Spatial Query"));
}

FText FSpatialQueryAssetToolkit::GetToolkitName() const
{
	return Asset.IsValid() ? FText::Format(NSLOCTEXT("NexusSpatial", "ToolkitName", "{0} · {1}"),
		Text(Asset->GetName()), GetBaseToolkitName()) : GetBaseToolkitName();
}

FText FSpatialQueryAssetToolkit::GetToolkitToolTipText() const
{
	return Asset.IsValid() ? Text(Asset->GetPathName()) : GetBaseToolkitName();
}

FString FSpatialQueryAssetToolkit::GetWorldCentricTabPrefix() const
{
	return GetBaseToolkitName().ToString();
}

FLinearColor FSpatialQueryAssetToolkit::GetWorldCentricTabColorScale() const
{
	return FStyle::Color(TEXT("Accent"));
}

void FSpatialQueryAssetToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	FAssetEditorToolkit::RegisterTabSpawners(Manager);
	Manager->RegisterTabSpawner(WorkspaceTab, FOnSpawnTab::CreateSP(this, &FSpatialQueryAssetToolkit::SpawnWorkspace))
		.SetDisplayName(GetBaseToolkitName());
}

void FSpatialQueryAssetToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	Manager->UnregisterTabSpawner(WorkspaceTab);
	FAssetEditorToolkit::UnregisterTabSpawners(Manager);
}

TSharedRef<SDockTab> FSpatialQueryAssetToolkit::SpawnWorkspace(const FSpawnTabArgs&)
{
	const FSimpleDelegate Save = FSimpleDelegate::CreateSP(this, &FSpatialQueryAssetToolkit::SaveQuery);
	TSharedRef<SWidget> Content = SNullWidget::NullWidget;
	if (UNexusSpatialQueryProgram* Program = Cast<UNexusSpatialQueryProgram>(Asset.Get()))
	{
		Content = SAssignNew(ProgramEditor, SSpatialProgramEditor).Asset(Program).OnSave(Save);
	}
	else if (UNexusSpatialQuery* Query = Cast<UNexusSpatialQuery>(Asset.Get()))
	{
		Content = SAssignNew(QueryEditor, SSpatialQueryEditor).Asset(Query).OnSave(Save);
	}

	return SNew(SDockTab).Label(GetBaseToolkitName()).TabRole(ETabRole::PanelTab)[Content];
}

bool FSpatialQueryAssetToolkit::MatchesContext(const FTransactionContext&,
	const TArray<TPair<UObject*, FTransactionObjectEvent>>& Objects) const
{
	return Objects.ContainsByPredicate([this](const auto& Entry) { return Entry.Key == Asset.Get(); });
}

void FSpatialQueryAssetToolkit::Refresh()
{
	if (QueryEditor)
	{
		QueryEditor->Refresh();
	}
	if (ProgramEditor)
	{
		ProgramEditor->Refresh();
	}
}

void FSpatialQueryAssetToolkit::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		Refresh();
	}
}

void FSpatialQueryAssetToolkit::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

void FSpatialQueryAssetToolkit::SaveQuery()
{
	SaveAsset_Execute();
}

void FSpatialQueryAssetToolkit::OnAssetsSaved(const TArray<UObject*>& SavedObjects)
{
	if (SavedObjects.Contains(Asset.Get()))
	{
		Refresh();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SWidget> MakeSpatialWorkspaceForAutomation(UObject& Asset)
{
	if (auto* Program = Cast<UNexusSpatialQueryProgram>(&Asset))
	{
		return SNew(SSpatialProgramEditor).Asset(Program);
	}
	if (auto* Query = Cast<UNexusSpatialQuery>(&Asset))
	{
		return SNew(SSpatialQueryEditor).Asset(Query);
	}
	return {};
}

TSharedPtr<SButton> MakeSpatialPaletteButtonForAutomation(const TSharedRef<SWidget>& Workspace, ENexusSpatialProgramStageKind Kind)
{
	if (Workspace->GetType() != FName(TEXT("SSpatialProgramEditor")))
	{
		return {};
	}
	return StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->MakePaletteButtonForAutomation(Kind);
}

UEdGraph* GetSpatialEdGraphForAutomation(const TSharedRef<SWidget>& Workspace)
{
	return Workspace->GetType() == FName(TEXT("SSpatialProgramEditor"))
		? StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->GetEdGraphForAutomation() : nullptr;
}

bool SelectSpatialGraphNodesForAutomation(const TSharedRef<SWidget>& Workspace, TConstArrayView<FGuid> NodeIds)
{
	return Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")) &&
		StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->SelectNodesForAutomation(NodeIds);
}

FNexusSpatialQueryGraph CopySelectedSpatialGraphForAutomation(const TSharedRef<SWidget>& Workspace)
{
	if (Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")))
	{
		return StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->CopySelectedGraphForAutomation();
	}
	return {};
}

void PasteSpatialGraphForAutomation(const TSharedRef<SWidget>& Workspace, const FNexusSpatialQueryGraph& Clipboard, bool bSameAsset)
{
	if (Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")))
	{
		StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->PasteGraphForAutomation(Clipboard, bSameAsset);
	}
}

bool ProcessSpatialGraphShortcutForAutomation(const TSharedRef<SWidget>& Workspace, const FKeyEvent& Event)
{
	return Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")) &&
		StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->ProcessShortcutForAutomation(Event);
}

bool SpawnSpatialGraphShortcutForAutomation(const TSharedRef<SWidget>& Workspace, const FInputChord& Chord, const FVector2f& Location)
{
	return Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")) &&
		StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->SpawnShortcutForAutomation(Chord, Location);
}

void RefreshSpatialWorkspaceForAutomation(const TSharedRef<SWidget>& Workspace)
{
	if (Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")))
	{
		const TSharedRef<SSpatialProgramEditor> Editor = StaticCastSharedRef<SSpatialProgramEditor>(Workspace);
		Editor->Refresh();
		Editor->FlushRefreshForAutomation();
	}
}

void FlushSpatialWorkspaceForAutomation(const TSharedRef<SWidget>& Workspace)
{
	if (Workspace->GetType() == FName(TEXT("SSpatialProgramEditor")))
	{
		StaticCastSharedRef<SSpatialProgramEditor>(Workspace)->FlushRefreshForAutomation();
	}
}
#endif
}
