#pragma once

#include "EditorUndoClient.h"
#include "Toolkits/AssetEditorToolkit.h"

namespace Nexus::Spatial::Editor
{
class SSpatialQueryEditor;
class SSpatialProgramEditor;

class FSpatialQueryAssetToolkit final : public FAssetEditorToolkit, public FEditorUndoClient
{
public:
	virtual ~FSpatialQueryAssetToolkit() override;
	static bool CanOpen();
	static bool Open(UObject& Asset);

	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FText GetToolkitName() const override;
	virtual FText GetToolkitToolTipText() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	virtual bool MatchesContext(const FTransactionContext& Context,
		const TArray<TPair<UObject*, FTransactionObjectEvent>>& Objects) const override;
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

protected:
	virtual void OnAssetsSaved(const TArray<UObject*>& SavedObjects) override;

private:
	void Initialize(UObject& InAsset);
	TSharedRef<SDockTab> SpawnWorkspace(const FSpawnTabArgs& Args);
	void Refresh();
	void SaveQuery();

	TWeakObjectPtr<UObject> Asset;
	TSharedPtr<SSpatialQueryEditor> QueryEditor;
	TSharedPtr<SSpatialProgramEditor> ProgramEditor;
	bool bProgram = false;
	bool bRegisteredForUndo = false;
	static const FName WorkspaceTab;
};
}
