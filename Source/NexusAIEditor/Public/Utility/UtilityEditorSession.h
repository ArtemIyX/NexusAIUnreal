#pragma once

#include "Utility/UtilityDecisionCapture.h"
#include "Utility/UtilityEditorPreview.h"
#include "Utility/UtilityFixtureRunner.h"

class UNexusUtilityAgentComponent;
class UNexusUtilityProfile;

namespace Nexus::Utility
{
// Shared by the asset toolkit and editor workflows that need a preview without widgets.
class NEXUSAIEDITOR_API FUtilityEditorSession
{
public:
	[[nodiscard]] static bool CanOpenToolkit();
	[[nodiscard]] static bool Open(UNexusUtilityProfile& Profile, UNexusUtilityFixtureSet* FixtureSet = nullptr);
	[[nodiscard]] FUtilityEditorPreview Preview(const UNexusUtilityProfile& Profile, const FNexusUtilityDecisionFixture& Inputs,
		bool bAsFixture = false);
	[[nodiscard]] bool Freeze(const UNexusUtilityAgentComponent& Agent);
	[[nodiscard]] FUtilityEditorPreview Replay();
	[[nodiscard]] bool CopyFrozenInputs(FNexusUtilityDecisionFixture& Out) const;
	[[nodiscard]] const FUtilityDecisionCapture& GetFrozen() const { return Frozen; }

private:
	FUtilityFixtureRunner Runner;
	FUtilityDecisionCapture Frozen;
};
}
