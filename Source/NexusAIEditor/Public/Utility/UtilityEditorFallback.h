#pragma once

#include "Internationalization/Text.h"

class UNexusUtilityProfile;

namespace Nexus::Utility
{
class NEXUSAIEDITOR_API FUtilityEditorFallback
{
public:
	[[nodiscard]] static FText DescribeIssue(const UNexusUtilityProfile& Asset);
	[[nodiscard]] static FText CreateAndAssign(UNexusUtilityProfile& Asset);
};
}
