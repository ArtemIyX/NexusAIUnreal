#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
struct FNexusSpatialQueryGraph;
class SWidget;
class SButton;
class UEdGraph;
struct FKeyEvent;
struct FInputChord;
enum class ENexusSpatialProgramStageKind : uint8;

namespace Nexus::Spatial::Editor
{
// Construct the production Slate workspace without opening an asset-editor window.
NEXUSAIEDITOR_API TSharedPtr<SWidget> MakeSpatialWorkspaceForAutomation(UObject& Asset);
// Virtualized list rows may be off-screen in a headless workspace; use the production row button.
NEXUSAIEDITOR_API TSharedPtr<SButton> MakeSpatialPaletteButtonForAutomation(const TSharedRef<SWidget>& Workspace, ENexusSpatialProgramStageKind Kind);
// Execute the production deferred refresh in an unattached headless workspace.
NEXUSAIEDITOR_API void FlushSpatialWorkspaceForAutomation(const TSharedRef<SWidget>& Workspace);
NEXUSAIEDITOR_API UEdGraph* GetSpatialEdGraphForAutomation(const TSharedRef<SWidget>& Workspace);
NEXUSAIEDITOR_API void RefreshSpatialWorkspaceForAutomation(const TSharedRef<SWidget>& Workspace);
NEXUSAIEDITOR_API bool SelectSpatialGraphNodesForAutomation(const TSharedRef<SWidget>& Workspace, TConstArrayView<FGuid> NodeIds);
NEXUSAIEDITOR_API FNexusSpatialQueryGraph CopySelectedSpatialGraphForAutomation(const TSharedRef<SWidget>& Workspace);
NEXUSAIEDITOR_API void PasteSpatialGraphForAutomation(const TSharedRef<SWidget>& Workspace,
	const FNexusSpatialQueryGraph& Clipboard, bool bSameAsset);
NEXUSAIEDITOR_API bool ProcessSpatialGraphShortcutForAutomation(const TSharedRef<SWidget>& Workspace, const FKeyEvent& Event);
NEXUSAIEDITOR_API bool SpawnSpatialGraphShortcutForAutomation(const TSharedRef<SWidget>& Workspace, const FInputChord& Chord, const FVector2f& Location);
}
#endif
