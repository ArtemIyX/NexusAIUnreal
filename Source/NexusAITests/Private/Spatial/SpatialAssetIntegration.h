#pragma once

#include "Containers/UnrealString.h"

namespace Nexus::Spatial::Tests
{
[[nodiscard]] bool AuditSpatialAssets();
[[nodiscard]] bool AuditSpatialAssetLifecycle();
[[nodiscard]] bool AuditSpatialClassConstraints();
[[nodiscard]] bool WriteSpatialPackageSmokeFixtures();
[[nodiscard]] bool RemoveSpatialPackageSmokeFixtures(const FString& Root);
}
