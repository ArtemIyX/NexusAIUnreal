#pragma once

#include "Utility/UtilityFixtureResult.h"
#include "Utility/UtilityRuntimeProfile.h"

namespace Nexus::Utility
{
struct FUtilityEditorPreview
{
	FUtilityRuntimeProfileLease Profile;
	FUtilityFixtureResult Fixture;
};
}
