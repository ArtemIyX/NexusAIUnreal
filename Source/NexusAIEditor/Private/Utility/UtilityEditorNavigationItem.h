#pragma once

#include "Internationalization/Text.h"

namespace Nexus::Utility
{
struct FUtilityEditorNavigationItem
{
	int32 Index = INDEX_NONE;
	int32 Id = 0;
	bool bIsOption = false;
	FText Label;
};
}
