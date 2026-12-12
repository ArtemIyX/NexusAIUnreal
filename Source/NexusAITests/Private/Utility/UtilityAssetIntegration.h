#pragma once

#include "Containers/Set.h"
#include "UObject/ObjectKey.h"

class UWorld;

namespace Nexus::Utility::Tests
{
class FUtilityAssetWorldScope
{
public:
	FUtilityAssetWorldScope();
	~FUtilityAssetWorldScope();
	[[nodiscard]] bool WasPresent(const UWorld& World) const;
	void Cleanup();

private:
	TSet<FObjectKey> ExistingWorlds;
	bool bCleaned = false;
};

[[nodiscard]] bool AuditUtilityAssets();
[[nodiscard]] bool AuditUtilityAssetLifecycle();
[[nodiscard]] bool WriteUtilityPackageSmokeFixtures();
}
