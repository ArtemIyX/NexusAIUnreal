#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
class SWidget;
class SButton;
class UEdGraph;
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
}
#endif
