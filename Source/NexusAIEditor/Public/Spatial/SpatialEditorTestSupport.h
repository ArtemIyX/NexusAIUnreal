#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
class SWidget;

namespace Nexus::Spatial::Editor
{
// Construct the production Slate workspace without opening an asset-editor window.
NEXUSAIEDITOR_API TSharedPtr<SWidget> MakeSpatialWorkspaceForAutomation(UObject& Asset);
}
#endif
